package main

// push-manifest / pull-manifest keep each slot's manifest in the upstream
// cache itself, under a reserved instance name and a pointer action:
//
//	instance  "__zelium_manifest_v1"
//	action    Digest{sha256("manifest-slot:" + slot)}
//	result    ActionResult{output_files: [{path: "manifest.zst", digest}]}
//
// push-file / pull-file do the same for any other file CI keeps between
// builds (the linker's ThinLTO cache, say), under an instance of their own so
// that neither kind can stand in for the other (stat-file reads the pointer
// alone):
//
//	instance  "__zelium_file_v1"
//	action    Digest{sha256("file-slot:" + slot)}
//	result    ActionResult{output_files: [{path: "file", digest}]}
//
// This is untrusted transport. pull-manifest and pull-file only check that the
// downloaded bytes match the pointer's digest; CI must run `gh attestation
// verify` on the file before it uses it, and serve -expected-slot rejects a
// manifest of another slot.

import (
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"os"
	"path/filepath"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

const (
	manifestInstance = "__zelium_manifest_v1"
	manifestFile     = "manifest.zst"
	fileInstance     = "__zelium_file_v1"
	fileOutput       = "file"

	// reservedInstancePrefix starts every instance name the pointers use;
	// serve refuses all of them (see checkInstance).
	reservedInstancePrefix = "__zelium_"
)

// A store is where push-* keeps a slot's blob upstream and pull-* finds it.
type store struct {
	kind     string // "manifest" or "file", for messages
	instance string
	prefix   string // hashed with the slot into the pointer action's digest
	output   string // the pointer ActionResult's output path
}

var (
	manifestStore = store{"manifest", manifestInstance, "manifest-slot:", manifestFile}
	fileStore     = store{"file", fileInstance, "file-slot:", fileOutput}
)

func (s store) pointer(slot string) *rpb.Digest { return digestOf([]byte(s.prefix + slot)) }

func manifestPointer(slot string) *rpb.Digest { return manifestStore.pointer(slot) }

type transportFlags struct {
	upstream upstreamFlags
	slot     string
	file     string
	timeout  time.Duration
}

func parseTransportFlags(name, fileFlag, fileHelp string, timeout time.Duration, args []string, extra func(*flag.FlagSet)) (transportFlags, error) {
	var t transportFlags
	fs := flag.NewFlagSet(name, flag.ContinueOnError)
	t.upstream.register(fs)
	fs.StringVar(&t.slot, "slot", "", "slot, e.g. win-x64-official")
	if fileFlag != "" {
		fs.StringVar(&t.file, fileFlag, "", fileHelp)
	}
	fs.DurationVar(&t.timeout, "timeout", timeout, "overall timeout")
	if extra != nil {
		extra(fs)
	}
	if err := fs.Parse(args); err != nil {
		return t, err
	}
	if err := validSlot(t.slot); err != nil {
		return t, fmt.Errorf("%s: -slot: %w", name, err)
	}
	if fileFlag != "" && t.file == "" {
		return t, fmt.Errorf("%s: -%s is required", name, fileFlag)
	}
	if fs.NArg() > 0 {
		return t, fmt.Errorf("%s: unexpected arguments %q", name, fs.Args())
	}
	return t, nil
}

func cmdPushManifest(args []string, stdout io.Writer) int {
	t, err := parseTransportFlags("push-manifest", "in", "manifest file to upload", 10*time.Minute, args, nil)
	if err != nil {
		return usageError(err)
	}
	data, err := os.ReadFile(t.file)
	if err != nil {
		log.Print(err)
		return exitFailure
	}
	// Refuse to publish a file under the wrong slot's pointer.
	m, err := decodeManifest(data)
	if err != nil {
		log.Printf("push-manifest: %s: %v", t.file, err)
		return exitFailure
	}
	if m.Slot != t.slot {
		log.Printf("push-manifest: %s is for slot %q, not %q", t.file, m.Slot, t.slot)
		return exitFailure
	}
	ctx, cancel := context.WithTimeout(context.Background(), t.timeout)
	defer cancel()
	d, err := pushManifest(ctx, t.upstream, t.slot, data)
	if err != nil {
		log.Printf("push-manifest: %v", err)
		return exitFailure
	}
	fmt.Fprintf(stdout, "pushed slot=%s entries=%d size=%d sha256=%s\n", t.slot, len(m.Entries), d.SizeBytes, d.Hash)
	return exitOK
}

func pushManifest(ctx context.Context, f upstreamFlags, slot string, data []byte) (*rpb.Digest, error) {
	d := digestOf(data)
	return d, push(ctx, f, manifestStore, slot, d, bytes.NewReader(data))
}

// push uploads blob d from r and points the slot's pointer in st at it.
func push(ctx context.Context, f upstreamFlags, st store, slot string, d *rpb.Digest, r io.Reader) error {
	up, err := dialUpstream(ctx, f)
	if err != nil {
		return err
	}
	defer up.close()
	blobs := newBlobStore(up, &stats{}, inMemoryMax, "")
	if err := blobs.write(ctx, st.instance, d, r); err != nil {
		return fmt.Errorf("upload blob: %w", err)
	}
	_, err = up.actionCache().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{
		InstanceName:   st.instance,
		ActionDigest:   st.pointer(slot),
		ActionResult:   &rpb.ActionResult{OutputFiles: []*rpb.OutputFile{{Path: st.output, Digest: d}}},
		DigestFunction: rpb.DigestFunction_SHA256,
	})
	if err != nil {
		return fmt.Errorf("update pointer: %w", err)
	}
	return nil
}

var errMissing = errors.New("nothing upstream for this slot")

// defaultMaxManifestSize is pull-manifest's -max-size. serve's default
// -max-ac-entries cap of 250 000 should keep manifests far below it.
const defaultMaxManifestSize = 128 << 20

func cmdPullManifest(args []string, stdout io.Writer) int {
	var allowMissing bool
	var maxSize int64
	t, err := parseTransportFlags("pull-manifest", "out", "where to write the manifest", 10*time.Minute, args, func(fs *flag.FlagSet) {
		fs.BoolVar(&allowMissing, "allow-missing", false, "exit 0 (and write nothing) when the slot has no manifest yet")
		fs.Int64Var(&maxSize, "max-size", defaultMaxManifestSize, "refuse manifests bigger than this many bytes")
	})
	if err != nil {
		return usageError(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), t.timeout)
	defer cancel()
	// Never leave an older file behind for a later -load-ac to pick up.
	os.Remove(t.file)
	d, err := pull(ctx, t.upstream, manifestStore, t.slot, t.file, maxSize, "")
	switch {
	case errors.Is(err, errMissing) && allowMissing:
		fmt.Fprintf(stdout, "missing slot=%s\n", t.slot)
		return exitOK
	case errors.Is(err, errMissing):
		log.Printf("pull-manifest: slot %q: %v", t.slot, err)
		return exitMissing
	case err != nil:
		log.Printf("pull-manifest: %v", err)
		return exitFailure
	}
	fmt.Fprintf(stdout, "pulled slot=%s size=%d sha256=%s\n", t.slot, d.SizeBytes, d.Hash)
	return exitOK
}

// pull writes the blob the slot's pointer in st names to out, once its
// SHA-256 matched. A blob bigger than inMemoryMax waits in a file in spoolDir
// (the system's temporary directory when empty) until then.
func pull(ctx context.Context, f upstreamFlags, st store, slot, out string, maxSize int64, spoolDir string) (*rpb.Digest, error) {
	up, err := dialUpstream(ctx, f)
	if err != nil {
		return nil, err
	}
	defer up.close()
	d, err := readPointer(ctx, up, st, slot)
	if err != nil {
		return nil, err
	}
	if d.SizeBytes > maxSize {
		return nil, fmt.Errorf("%s is %d bytes, over -max-size", st.kind, d.SizeBytes)
	}
	blobs := newBlobStore(up, &stats{}, inMemoryMax, spoolDir)
	sp, err := blobs.fetch(ctx, st.instance, d)
	if status.Code(err) == codes.NotFound {
		return nil, errMissing // pointer outlived its blob
	}
	if err != nil {
		return nil, err
	}
	defer sp.Close()
	// Stream the verified copy to disk: a big blob sits in a spool file, and
	// must not be read into RAM a second time.
	if err := writeFileAtomicFrom(out, sp.reader(0, d.SizeBytes), 0o644); err != nil {
		return nil, err
	}
	return d, nil
}

// readPointer returns the digest of the blob the slot's pointer in st names.
func readPointer(ctx context.Context, up *upstream, st store, slot string) (*rpb.Digest, error) {
	ar, err := up.actionCache().GetActionResult(ctx, &rpb.GetActionResultRequest{
		InstanceName:   st.instance,
		ActionDigest:   st.pointer(slot),
		DigestFunction: rpb.DigestFunction_SHA256,
	})
	if status.Code(err) == codes.NotFound {
		return nil, errMissing
	}
	if err != nil {
		return nil, fmt.Errorf("read pointer: %w", err)
	}
	var d *rpb.Digest
	for _, f := range ar.GetOutputFiles() {
		if f.GetPath() == st.output {
			d = f.GetDigest()
		}
	}
	if err := validDigest(d); err != nil {
		return nil, fmt.Errorf("pointer has no valid %s: %v", st.output, err)
	}
	return d, nil
}

// defaultMaxFileSize is pull-file's -max-size.
const defaultMaxFileSize = 16 << 30

func cmdPushFile(args []string, stdout io.Writer) int {
	t, err := parseTransportFlags("push-file", "in", "file to upload", 30*time.Minute, args, nil)
	if err != nil {
		return usageError(err)
	}
	in, err := os.Open(t.file)
	if err != nil {
		log.Printf("push-file: %v", err)
		return exitFailure
	}
	defer in.Close()
	// Hashed first, then sent from the start: the file may be far bigger than RAM.
	h := sha256.New()
	size, err := io.Copy(h, in)
	if err == nil {
		_, err = in.Seek(0, io.SeekStart)
	}
	if err != nil {
		log.Printf("push-file: %s: %v", t.file, err)
		return exitFailure
	}
	d := &rpb.Digest{Hash: hex.EncodeToString(h.Sum(nil)), SizeBytes: size}
	ctx, cancel := context.WithTimeout(context.Background(), t.timeout)
	defer cancel()
	// The upload reads exactly the bytes hashed above; a file that changed
	// since then fails upstream's digest check.
	if err := push(ctx, t.upstream, fileStore, t.slot, d, io.LimitReader(in, size)); err != nil {
		log.Printf("push-file: %v", err)
		return exitFailure
	}
	fmt.Fprintf(stdout, "pushed slot=%s size=%d sha256=%s\n", t.slot, d.SizeBytes, d.Hash)
	return exitOK
}

func cmdPullFile(args []string, stdout io.Writer) int {
	var allowMissing bool
	var maxSize int64
	t, err := parseTransportFlags("pull-file", "out", "where to write the file", 30*time.Minute, args, func(fs *flag.FlagSet) {
		fs.BoolVar(&allowMissing, "allow-missing", false, "exit 0 (and write nothing) when the slot has no file yet")
		fs.Int64Var(&maxSize, "max-size", defaultMaxFileSize, "refuse files bigger than this many bytes")
	})
	if err != nil {
		return usageError(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), t.timeout)
	defer cancel()
	// Never leave an older file behind for CI to pick up.
	os.Remove(t.file)
	// Spooled next to -out, not in the system's temporary directory: on a CI
	// runner that is the small disk.
	d, err := pull(ctx, t.upstream, fileStore, t.slot, t.file, maxSize, filepath.Dir(t.file))
	switch {
	case errors.Is(err, errMissing) && allowMissing:
		fmt.Fprintf(stdout, "missing slot=%s\n", t.slot)
		return exitOK
	case errors.Is(err, errMissing):
		log.Printf("pull-file: slot %q: %v", t.slot, err)
		return exitMissing
	case err != nil:
		log.Printf("pull-file: %v", err)
		return exitFailure
	}
	fmt.Fprintf(stdout, "pulled slot=%s size=%d sha256=%s\n", t.slot, d.SizeBytes, d.Hash)
	return exitOK
}

// cmdStatFile prints the digest that a slot's file pointer names, without
// downloading the file: what CI compares before it replaces a file (a
// compare-and-swap among honest builds; upstream is untrusted, and this
// digest is only as good as its word). The blob itself may be gone.
func cmdStatFile(args []string, stdout io.Writer) int {
	var allowMissing bool
	t, err := parseTransportFlags("stat-file", "", "", 2*time.Minute, args, func(fs *flag.FlagSet) {
		fs.BoolVar(&allowMissing, "allow-missing", false, "exit 0 when the slot has no file")
	})
	if err != nil {
		return usageError(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), t.timeout)
	defer cancel()
	up, err := dialUpstream(ctx, t.upstream)
	if err != nil {
		log.Printf("stat-file: %v", err)
		return exitFailure
	}
	defer up.close()
	d, err := readPointer(ctx, up, fileStore, t.slot)
	switch {
	case errors.Is(err, errMissing) && allowMissing:
		fmt.Fprintf(stdout, "missing slot=%s\n", t.slot)
		return exitOK
	case errors.Is(err, errMissing):
		log.Printf("stat-file: slot %q: %v", t.slot, err)
		return exitMissing
	case err != nil:
		log.Printf("stat-file: %v", err)
		return exitFailure
	}
	fmt.Fprintf(stdout, "present slot=%s size=%d sha256=%s\n", t.slot, d.SizeBytes, d.Hash)
	return exitOK
}

// cmdInspect checks a manifest the way serve -load-ac would (format, slot,
// every ActionResult) without serving it. CI runs it on -save-ac's output
// before attesting the file, so a bad manifest is never signed.
func cmdInspect(args []string, stdout io.Writer) int {
	fs := flag.NewFlagSet("inspect", flag.ContinueOnError)
	in := fs.String("in", "", "manifest file to check")
	slot := fs.String("expected-slot", "", "slot the manifest must carry")
	if err := fs.Parse(args); err != nil {
		return usageError(err)
	}
	switch {
	case fs.NArg() > 0:
		return usageError(fmt.Errorf("inspect: unexpected arguments %q", fs.Args()))
	case *in == "":
		return usageError(errors.New("inspect: -in is required"))
	case *slot == "":
		return usageError(errors.New("inspect: -expected-slot is required"))
	}
	if err := validSlot(*slot); err != nil {
		return usageError(fmt.Errorf("inspect: -expected-slot: %w", err))
	}
	m, sum, err := readManifest(*in)
	if err != nil {
		log.Printf("inspect: %s: %v", *in, err)
		return exitFailure
	}
	if m.Slot != *slot {
		log.Printf("inspect: %s is for slot %q, not %q", *in, m.Slot, *slot)
		return exitFailure
	}
	for _, e := range m.Entries {
		if err := validateEntry(e); err != nil {
			log.Printf("inspect: %s: %v", *in, err)
			return exitFailure
		}
	}
	fmt.Fprintf(stdout, "ok slot=%s generation=%d created=%s entries=%d sha256=%s\n",
		m.Slot, m.Generation, time.Unix(m.CreatedUnix, 0).UTC().Format(time.RFC3339), len(m.Entries), sum)
	return exitOK
}
