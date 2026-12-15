package main

// push-manifest / pull-manifest keep each slot's manifest in the upstream
// cache itself, under a reserved instance name and a pointer action:
//
//	instance  "__zelium_manifest_v1"
//	action    Digest{sha256("manifest-slot:" + slot)}
//	result    ActionResult{output_files: [{path: "manifest.zst", digest}]}
//
// This is untrusted transport. pull-manifest only checks that the downloaded
// bytes match the pointer's digest; CI must run `gh attestation verify` on
// the file before giving it to serve -load-ac, and serve -expected-slot
// rejects a manifest of another slot.

import (
	"bytes"
	"context"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"os"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

const (
	manifestInstance = "__zelium_manifest_v1"
	manifestFile     = "manifest.zst"
)

func manifestPointer(slot string) *rpb.Digest { return digestOf([]byte("manifest-slot:" + slot)) }

type transportFlags struct {
	upstream upstreamFlags
	slot     string
	file     string
	timeout  time.Duration
}

func parseTransportFlags(name, fileFlag, fileHelp string, args []string, extra func(*flag.FlagSet)) (transportFlags, error) {
	var t transportFlags
	fs := flag.NewFlagSet(name, flag.ContinueOnError)
	t.upstream.register(fs)
	fs.StringVar(&t.slot, "slot", "", "manifest slot, e.g. win-x64-official")
	fs.StringVar(&t.file, fileFlag, "", fileHelp)
	fs.DurationVar(&t.timeout, "timeout", 10*time.Minute, "overall timeout")
	if extra != nil {
		extra(fs)
	}
	if err := fs.Parse(args); err != nil {
		return t, err
	}
	if err := validSlot(t.slot); err != nil {
		return t, fmt.Errorf("%s: -slot: %w", name, err)
	}
	if t.file == "" {
		return t, fmt.Errorf("%s: -%s is required", name, fileFlag)
	}
	return t, nil
}

func cmdPushManifest(args []string, stdout io.Writer) int {
	t, err := parseTransportFlags("push-manifest", "in", "manifest file to upload", args, nil)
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
	up, err := dialUpstream(ctx, f)
	if err != nil {
		return nil, err
	}
	defer up.close()
	blobs := newBlobStore(up, &stats{}, inMemoryMax, "")
	d := digestOf(data)
	if err := blobs.write(ctx, manifestInstance, d, bytes.NewReader(data)); err != nil {
		return nil, fmt.Errorf("upload blob: %w", err)
	}
	_, err = up.actionCache().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{
		InstanceName:   manifestInstance,
		ActionDigest:   manifestPointer(slot),
		ActionResult:   &rpb.ActionResult{OutputFiles: []*rpb.OutputFile{{Path: manifestFile, Digest: d}}},
		DigestFunction: rpb.DigestFunction_SHA256,
	})
	if err != nil {
		return nil, fmt.Errorf("update pointer: %w", err)
	}
	return d, nil
}

var errNoManifest = errors.New("no manifest for this slot upstream")

// defaultMaxManifestSize is pull-manifest's -max-size. serve's default
// -max-ac-entries cap of 250 000 should keep manifests far below it.
const defaultMaxManifestSize = 128 << 20

func cmdPullManifest(args []string, stdout io.Writer) int {
	var allowMissing bool
	var maxSize int64
	t, err := parseTransportFlags("pull-manifest", "out", "where to write the manifest", args, func(fs *flag.FlagSet) {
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
	d, err := pullManifest(ctx, t.upstream, t.slot, t.file, maxSize)
	switch {
	case errors.Is(err, errNoManifest) && allowMissing:
		fmt.Fprintf(stdout, "missing slot=%s\n", t.slot)
		return exitOK
	case errors.Is(err, errNoManifest):
		log.Printf("pull-manifest: slot %q: %v", t.slot, err)
		return exitMissing
	case err != nil:
		log.Printf("pull-manifest: %v", err)
		return exitFailure
	}
	fmt.Fprintf(stdout, "pulled slot=%s size=%d sha256=%s\n", t.slot, d.SizeBytes, d.Hash)
	return exitOK
}

func pullManifest(ctx context.Context, f upstreamFlags, slot, out string, maxSize int64) (*rpb.Digest, error) {
	up, err := dialUpstream(ctx, f)
	if err != nil {
		return nil, err
	}
	defer up.close()
	ar, err := up.actionCache().GetActionResult(ctx, &rpb.GetActionResultRequest{
		InstanceName:   manifestInstance,
		ActionDigest:   manifestPointer(slot),
		DigestFunction: rpb.DigestFunction_SHA256,
	})
	if status.Code(err) == codes.NotFound {
		return nil, errNoManifest
	}
	if err != nil {
		return nil, fmt.Errorf("read pointer: %w", err)
	}
	var d *rpb.Digest
	for _, f := range ar.GetOutputFiles() {
		if f.GetPath() == manifestFile {
			d = f.GetDigest()
		}
	}
	if err := validDigest(d); err != nil {
		return nil, fmt.Errorf("pointer has no valid %s: %v", manifestFile, err)
	}
	if d.SizeBytes > maxSize {
		return nil, fmt.Errorf("manifest is %d bytes, over -max-size", d.SizeBytes)
	}
	blobs := newBlobStore(up, &stats{}, inMemoryMax, "")
	sp, err := blobs.fetch(ctx, manifestInstance, d)
	if status.Code(err) == codes.NotFound {
		return nil, errNoManifest // pointer outlived its blob
	}
	if err != nil {
		return nil, err
	}
	defer sp.Close()
	// Stream the verified copy to disk: a big manifest sits in a spool file,
	// and must not be read into RAM a second time.
	if err := writeFileAtomicFrom(out, sp.reader(0, d.SizeBytes), 0o644); err != nil {
		return nil, err
	}
	return d, nil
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
