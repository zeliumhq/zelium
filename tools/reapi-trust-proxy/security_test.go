package main

// Hardening tests: read-only CAS, the reserved manifest instance, limits on
// hostile sizes and streams, output path checks, inspect, the listen policy,
// TLS 1.3, upstream deadlines, and keeping the upstream address out of logs.

import (
	"bytes"
	"context"
	"crypto/sha256"
	"crypto/tls"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"log"
	"math"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"testing"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/proto"
)

// ---- H4: read-only serve ----

// Without -allow-write nothing reaches the shared cache: both upload paths
// fail before upstream is contacted, and reads keep working.
func TestReadOnlyServeRefusesCASWrites(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
	ctx := context.Background()
	data := randomBlob(t, 5000)
	d := digestOf(data)

	_, err := r.cas().BatchUpdateBlobs(ctx, &rpb.BatchUpdateBlobsRequest{InstanceName: "default_instance",
		Requests: []*rpb.BatchUpdateBlobsRequest_Request{{Digest: d, Data: data}}})
	if status.Code(err) != codes.PermissionDenied {
		t.Errorf("BatchUpdateBlobs: %v, want PermissionDenied", err)
	}
	if _, err := writeBlob(ctx, r.bs(), "default_instance", data); status.Code(err) != codes.PermissionDenied {
		t.Errorf("ByteStream Write: %v, want PermissionDenied", err)
	}
	if n := f.casWriteCalls.Load(); n != 0 || f.has(d) {
		t.Errorf("upstream saw %d write calls (has blob: %t), want none", n, f.has(d))
	}
	if s := r.stats(t); s["cas_writes_rejected"] != 2 || s["cas_uploaded_blobs"] != 0 {
		t.Errorf("stats = %v", s)
	}

	f.put(data)
	resp, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: []*rpb.Digest{d}})
	if err != nil || !bytes.Equal(resp.Responses[0].Data, data) {
		t.Errorf("read from a read-only serve: %v", err)
	}
	st, err := r.bs().QueryWriteStatus(ctx, &bpb.QueryWriteStatusRequest{ResourceName: writeResource("", d, rpb.Compressor_IDENTITY)})
	if err != nil || !st.Complete {
		t.Errorf("QueryWriteStatus from a read-only serve: %v %v", st, err)
	}

	st2 := &stats{}
	st2.casWritesRejected.Store(2)
	if md := renderSummary("s", nil, nil, st2, 0, time.Second); !strings.Contains(md, "| CAS uploads refused (no -allow-write) | 2 |") {
		t.Errorf("summary lacks the refused uploads:\n%s", md)
	}
}

// ---- M1: sizes that come from requests and blobs ----

// BatchReadBlobs with sizes no batch can carry is refused before anything is
// allocated or asked upstream, and the proxy keeps serving.
func TestBatchReadRefusesOversizedDigests(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
	ctx := context.Background()
	h1, h2 := digestOf([]byte("1")).Hash, digestOf([]byte("2")).Hash
	small := f.put([]byte("small blob"))
	for _, ds := range [][]*rpb.Digest{
		{{Hash: h1, SizeBytes: maxMessageSize + 1}},
		{{Hash: h1, SizeBytes: 1 << 40}},
		{{Hash: h1, SizeBytes: math.MaxInt64}},
		{{Hash: h1, SizeBytes: maxMessageSize}, {Hash: h2, SizeBytes: math.MaxInt64}}, // a naive sum overflows
		{small, {Hash: h1, SizeBytes: maxMessageSize}},
	} {
		if _, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: ds}); status.Code(err) != codes.InvalidArgument {
			t.Errorf("BatchReadBlobs %v: %v, want InvalidArgument", ds, err)
		}
	}
	if n := f.casCalls.Load(); n != 0 {
		t.Errorf("upstream was asked %d times", n)
	}
	resp, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: []*rpb.Digest{small}})
	if err != nil || string(resp.Responses[0].Data) != "small blob" {
		t.Fatalf("proxy unusable after oversized requests: %v", err)
	}
}

// batchRead itself never sizes a buffer from a digest it cannot serve, even
// if upstream claims to have such a blob. This used to panic in buf.Grow.
func TestBatchReadGuardsItsBuffer(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	huge := &rpb.Digest{Hash: digestOf([]byte("x")).Hash, SizeBytes: 1 << 50}
	f.mu.Lock()
	f.blobs[keyOf(huge)] = []byte("x") // upstream answers OK for it
	f.mu.Unlock()
	small := f.put([]byte("small"))
	ctx := context.Background()
	up, err := dialUpstream(ctx, upstreamFor(f, p))
	if err != nil {
		t.Fatal(err)
	}
	defer up.close()
	res, err := newBlobStore(up, &stats{}, 1<<20, t.TempDir()).batchRead(ctx, "", []*rpb.Digest{huge, small})
	if err != nil {
		t.Fatal(err)
	}
	if c := codes.Code(res[keyOf(huge)].GetStatus().GetCode()); c != codes.InvalidArgument || len(res[keyOf(huge)].Data) != 0 {
		t.Errorf("huge digest: %v, want InvalidArgument", res[keyOf(huge)].GetStatus())
	}
	if string(res[keyOf(small)].GetData()) != "small" {
		t.Errorf("small digest: %v", res[keyOf(small)].GetStatus())
	}
}

func TestGetTreeCapsDirectorySize(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
	ctx := context.Background()
	getTree := func(root *rpb.Digest) error {
		stream, err := r.cas().GetTree(ctx, &rpb.GetTreeRequest{RootDigest: root})
		if err != nil {
			return err
		}
		for {
			if _, err := stream.Recv(); err == io.EOF {
				return nil
			} else if err != nil {
				return err
			}
		}
	}
	bigRoot := &rpb.Digest{Hash: digestOf([]byte("x")).Hash, SizeBytes: maxDirectorySize + 1}
	if err := getTree(bigRoot); status.Code(err) != codes.InvalidArgument {
		t.Errorf("GetTree of a %d byte root: %v, want InvalidArgument", bigRoot.SizeBytes, err)
	}
	b, _ := proto.Marshal(&rpb.Directory{Directories: []*rpb.DirectoryNode{
		{Name: "huge", Digest: &rpb.Digest{Hash: digestOf([]byte("y")).Hash, SizeBytes: 1 << 40}},
	}})
	if err := getTree(f.put(b)); status.Code(err) != codes.InvalidArgument {
		t.Errorf("GetTree with a 1 TiB child directory: %v, want InvalidArgument", err)
	}
}

func TestPullManifestMaxSize(t *testing.T) {
	if defaultMaxManifestSize != 128<<20 {
		t.Errorf("default -max-size = %d, want 128 MiB", defaultMaxManifestSize)
	}
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	data := encodeSnapshot(t, cacheWith(t, 20, "m"), "__selftest", 0)
	if _, err := pushManifest(context.Background(), upstreamFor(f, p), "__selftest", data); err != nil {
		t.Fatal(err)
	}
	out := filepath.Join(t.TempDir(), "pulled.zst")
	pull := func(maxSize int) int {
		return run([]string{"pull-manifest", "-slot", "__selftest", "-out", out, "-max-size", strconv.Itoa(maxSize),
			"-upstream", f.addr, "-upstream-ca", p.ca, "-upstream-cert", p.cert, "-upstream-key", p.key}, io.Discard)
	}
	if code := pull(len(data) - 1); code != exitFailure {
		t.Errorf("pull over -max-size: exit %d, want %d", code, exitFailure)
	}
	if _, err := os.Stat(out); !os.IsNotExist(err) {
		t.Error("pull over -max-size wrote a file")
	}
	if code := pull(len(data)); code != exitOK {
		t.Fatalf("pull at -max-size: exit %d", code)
	}
	if got, _ := os.ReadFile(out); !bytes.Equal(got, data) {
		t.Error("pulled manifest differs")
	}
}

// rawZstdFrame wraps data in one zstd frame of raw blocks that declares a
// window of 1<<windowLog bytes.
func rawZstdFrame(data []byte, windowLog uint) []byte {
	out := []byte{0x28, 0xb5, 0x2f, 0xfd, 0x00, byte(windowLog-10) << 3}
	for first := true; first || len(data) > 0; first = false {
		n := min(len(data), 128<<10)
		hdr := uint32(n) << 3 // raw block
		if n == len(data) {
			hdr |= 1 // last block
		}
		out = append(out, byte(hdr), byte(hdr>>8), byte(hdr>>16))
		out = append(out, data[:n]...)
		data = data[n:]
	}
	return out
}

func TestManifestRejectsHugeZstdWindow(t *testing.T) {
	raw, err := decodeZstd(encodeSnapshot(t, cacheWith(t, 3, "w"), "s", 0))
	if err != nil {
		t.Fatal(err)
	}
	if _, err := decodeManifest(rawZstdFrame(raw, 20)); err != nil {
		t.Fatalf("manifest with a 1 MiB window: %v", err)
	}
	if _, err := decodeManifest(rawZstdFrame(raw, 27)); err == nil {
		t.Fatal("manifest with a 128 MiB zstd window was decoded")
	}
}

// ---- M2: compressed input is bounded ----

var skippableFrame = func() []byte {
	b := []byte{0x50, 0x2a, 0x4d, 0x18, 0, 0, 0, 0}
	binary.LittleEndian.PutUint32(b[4:], 64<<10)
	return append(b, make([]byte, 64<<10)...)
}()

// skippableFrames is an endless stream of zstd skippable frames: valid zstd
// that decodes to nothing, forever.
type skippableFrames struct{ pos int }

func (s *skippableFrames) Read(p []byte) (int, error) {
	n := 0
	for n < len(p) {
		c := copy(p[n:], skippableFrame[s.pos:])
		n += c
		s.pos = (s.pos + c) % len(skippableFrame)
	}
	return n, nil
}

type countingReader struct {
	r io.Reader
	n int64
}

func (c *countingReader) Read(p []byte) (int, error) {
	n, err := c.r.Read(p)
	c.n += int64(n)
	return n, err
}

// A server that pads a zstd stream with skippable frames used to keep the
// proxy reading (and siso waiting) forever.
func TestCopyVerifiedBoundsCompressedInput(t *testing.T) {
	data := randomBlob(t, 100<<10)
	d := digestOf(data)
	frame := zstdBatch.EncodeAll(data, nil)
	for name, tc := range map[string]struct {
		src         io.Reader
		mayVerifyOK bool // the blob itself was complete before the padding
	}{
		"only skippable frames":       {src: &skippableFrames{}},
		"skippable frames after blob": {src: io.MultiReader(bytes.NewReader(frame), &skippableFrames{}), mayVerifyOK: true},
	} {
		cr := &countingReader{r: tc.src}
		done := make(chan error, 1)
		go func() { done <- copyVerified(io.Discard, cr, rpb.Compressor_ZSTD, d) }()
		select {
		case err := <-done:
			var me *mismatchError
			if !errors.As(err, &me) && !(tc.mayVerifyOK && err == nil) {
				t.Errorf("%s: %v, want a mismatch", name, err)
			}
		case <-time.After(30 * time.Second):
			t.Fatalf("%s: copyVerified still reading after 30 s", name)
		}
		if limit := maxCompressedSize(d.SizeBytes); cr.n > limit {
			t.Errorf("%s: read %d compressed bytes, limit %d", name, cr.n, limit)
		}
	}
	padded := append(bytes.Clone(frame), skippableFrame...)
	if err := copyVerified(io.Discard, bytes.NewReader(padded), rpb.Compressor_ZSTD, d); err != nil {
		t.Errorf("honest stream with one skippable frame: %v", err)
	}
	if got := maxCompressedSize(math.MaxInt64); got != math.MaxInt64 {
		t.Errorf("maxCompressedSize(MaxInt64) = %d", got)
	}
	if got := maxCompressedSize(10); got != 20+1<<20 {
		t.Errorf("maxCompressedSize(10) = %d", got)
	}
}

// ---- M3: reserved instance, output paths, inspect ----

// The manifest pointers live under a reserved instance. serve refuses it in
// every RPC, before anything is asked upstream.
func TestServeRejectsManifestInstance(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true})
	ctx := context.Background()
	d := f.put([]byte("blob"))
	for _, inst := range []string{manifestInstance, manifestInstance + "/sub", fileInstance, "__zelium_other"} {
		for name, call := range map[string]func() error{
			"GetCapabilities": func() error {
				_, err := rpb.NewCapabilitiesClient(r.conn).GetCapabilities(ctx, &rpb.GetCapabilitiesRequest{InstanceName: inst})
				return err
			},
			"FindMissingBlobs": func() error {
				_, err := r.cas().FindMissingBlobs(ctx, &rpb.FindMissingBlobsRequest{InstanceName: inst, BlobDigests: []*rpb.Digest{d}})
				return err
			},
			"BatchUpdateBlobs": func() error {
				_, err := r.cas().BatchUpdateBlobs(ctx, &rpb.BatchUpdateBlobsRequest{InstanceName: inst,
					Requests: []*rpb.BatchUpdateBlobsRequest_Request{{Digest: d, Data: []byte("blob")}}})
				return err
			},
			"BatchReadBlobs": func() error {
				_, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{InstanceName: inst, Digests: []*rpb.Digest{d}})
				return err
			},
			"GetTree": func() error {
				stream, err := r.cas().GetTree(ctx, &rpb.GetTreeRequest{InstanceName: inst, RootDigest: d})
				if err == nil {
					_, err = stream.Recv()
				}
				return err
			},
			"ByteStream.Read": func() error {
				_, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource(inst, d, rpb.Compressor_IDENTITY)})
				return err
			},
			"ByteStream.Write": func() error {
				_, err := writeBlob(ctx, r.bs(), inst, []byte("blob"))
				return err
			},
			"QueryWriteStatus": func() error {
				_, err := r.bs().QueryWriteStatus(ctx, &bpb.QueryWriteStatusRequest{ResourceName: writeResource(inst, d, rpb.Compressor_IDENTITY)})
				return err
			},
			"GetActionResult": func() error {
				_, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{InstanceName: inst, ActionDigest: manifestPointer("s")})
				return err
			},
			"UpdateActionResult": func() error {
				_, err := r.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{InstanceName: inst, ActionDigest: manifestPointer("s"), ActionResult: okResult(d)})
				return err
			},
		} {
			if err := call(); status.Code(err) != codes.InvalidArgument {
				t.Errorf("%s on %q: %v, want InvalidArgument", name, inst, err)
			}
		}
	}
	if n := f.casCalls.Load() + f.acCalls.Load(); n != 0 {
		t.Errorf("upstream got %d calls for the reserved instance", n)
	}
}

func TestActionResultPathsAreValidated(t *testing.T) {
	out := digestOf([]byte("out"))
	file := func(p string) *rpb.ActionResult {
		return &rpb.ActionResult{OutputFiles: []*rpb.OutputFile{{Path: p, Digest: out}}}
	}
	dir := func(p string) *rpb.ActionResult {
		return &rpb.ActionResult{OutputDirectories: []*rpb.OutputDirectory{{Path: p, TreeDigest: out}}}
	}
	link := func(p, target string) *rpb.ActionResult {
		return &rpb.ActionResult{OutputSymlinks: []*rpb.OutputSymlink{{Path: p, Target: target}}}
	}
	for name, ar := range map[string]*rpb.ActionResult{
		"empty path":              file(""),
		"absolute":                file("/etc/passwd"),
		"leading dotdot":          file("../../.bashrc"),
		"inner dotdot":            file("obj/../../x"),
		"trailing dotdot":         file("obj/.."),
		"backslash dotdot":        file(`obj\..\..\x`),
		"drive":                   file(`C:\Windows\x.dll`),
		"drive-relative":          file("c:x"),
		"UNC":                     file(`\\host\share\x`),
		"leading backslash":       file(`\x`),
		"NUL":                     file("obj/a\x00.o"),
		"dir dotdot":              dir("../gen"),
		"dir absolute":            dir("/tmp/gen"),
		"dir empty":               dir(""),
		"symlink dotdot":          link("../x", "y"),
		"symlink absolute target": link("x", "/etc/passwd"),
		"symlink drive target":    link("x", `C:\x`),
		"symlink empty target":    link("x", ""),
		"file symlink dotdot":     {OutputFileSymlinks: []*rpb.OutputSymlink{{Path: `a\..\..\x`, Target: "y"}}},
		"dir symlink absolute":    {OutputDirectorySymlinks: []*rpb.OutputSymlink{{Path: "/x", Target: "y"}}},
	} {
		if err := validateActionResult(ar); err == nil {
			t.Errorf("%s: accepted %v", name, ar)
		}
	}
	for name, ar := range map[string]*rpb.ActionResult{
		"nested":              file("obj/base/a.o"),
		"dots in names":       file("gen/..foo/x..y/.hidden"),
		"dot segment":         file("./obj/a.o"),
		"colon not a drive":   file("gen/a:b"),
		"relative symlink up": link("lib/libfoo.so", "../real/libfoo.so.1"),
		"output directory":    dir("gen/out"),
	} {
		if err := validateActionResult(ar); err != nil {
			t.Errorf("%s: %v", name, err)
		}
	}

	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true})
	_, err := r.ac().UpdateActionResult(context.Background(), &rpb.UpdateActionResultRequest{ActionDigest: digestOf([]byte("a")), ActionResult: file("../../evil.o")})
	if status.Code(err) != codes.InvalidArgument {
		t.Errorf("UpdateActionResult with a traversal: %v, want InvalidArgument", err)
	}
}

func TestOutputDigestsIncludeRootDirectory(t *testing.T) {
	tree, root := digestOf([]byte("tree")), digestOf([]byte("root"))
	ds := outputDigests(&rpb.ActionResult{OutputDirectories: []*rpb.OutputDirectory{{Path: "gen", TreeDigest: tree, RootDirectoryDigest: root}}})
	if len(ds) != 2 || ds[0].Hash != tree.Hash || ds[1].Hash != root.Hash {
		t.Errorf("outputDigests = %v, want tree and root", ds)
	}
}

// manifestWith encodes a one-entry manifest without going through
// UpdateActionResult, the way a hostile or buggy writer could.
func manifestWith(t *testing.T, slot, instance string, ar *rpb.ActionResult) []byte {
	t.Helper()
	res, err := proto.Marshal(ar)
	if err != nil {
		t.Fatal(err)
	}
	data, err := encodeManifest(&manifest{Slot: slot, Generation: 1, Entries: []manifestEntry{
		{Instance: instance, Hash: sha256.Sum256([]byte("action")), Size: 6, Result: res},
	}})
	if err != nil {
		t.Fatal(err)
	}
	return data
}

// inspect is the CI gate before attestation: exit 0 only for a well-formed
// manifest of the expected slot whose every entry serve would accept.
func TestInspect(t *testing.T) {
	const slot = "linux-x64-official"
	dir := t.TempDir()
	file := func(name string, data []byte) string {
		path := filepath.Join(dir, name)
		if err := os.WriteFile(path, data, 0o644); err != nil {
			t.Fatal(err)
		}
		return path
	}
	good := file("good.zst", encodeSnapshot(t, cacheWith(t, 3, "i"), slot, 0))
	evil := &rpb.ActionResult{OutputFiles: []*rpb.OutputFile{{Path: "../../evil.o", Digest: digestOf([]byte("o"))}}}
	traversal := file("traversal.zst", manifestWith(t, slot, "default_instance", evil))
	reserved := file("reserved.zst", manifestWith(t, slot, manifestInstance, okResult(digestOf([]byte("o")))))
	corrupt := file("corrupt.zst", []byte("not a manifest"))

	var stdout bytes.Buffer
	inspect := func(args ...string) int {
		stdout.Reset()
		return run(append([]string{"inspect"}, args...), &stdout)
	}
	if code := inspect("-in", good, "-expected-slot", slot); code != exitOK ||
		!strings.HasPrefix(stdout.String(), "ok slot="+slot+" ") || !strings.Contains(stdout.String(), " entries=3 ") {
		t.Errorf("good manifest: exit %d, %q", code, stdout.String())
	}
	for name, args := range map[string][]string{
		"wrong slot":        {"-in", good, "-expected-slot", "linux-x64-fast"},
		"path traversal":    {"-in", traversal, "-expected-slot", slot},
		"reserved instance": {"-in", reserved, "-expected-slot", slot},
		"corrupt":           {"-in", corrupt, "-expected-slot", slot},
		"missing file":      {"-in", filepath.Join(dir, "nope.zst"), "-expected-slot", slot},
	} {
		if code := inspect(args...); code != exitFailure || stdout.Len() != 0 {
			t.Errorf("%s: exit %d, %q; want %d and no output", name, code, stdout.String(), exitFailure)
		}
	}
	for name, args := range map[string][]string{
		"no -in":            {"-expected-slot", slot},
		"no -expected-slot": {"-in", good},
		"positional file":   {good},
		"invalid slot":      {"-in", good, "-expected-slot", "../x"},
	} {
		if code := inspect(args...); code != exitUsage {
			t.Errorf("%s: exit %d, want %d", name, code, exitUsage)
		}
	}
	// serve refuses the same manifests.
	for _, path := range []string{traversal, reserved} {
		if err := runServe(context.Background(), serveConfig{loadAC: stringList{path}, expectedSlot: slot}); err == nil {
			t.Errorf("serve loaded %s", filepath.Base(path))
		}
	}
}

// ---- M6: listen policy ----

func TestPrivateListenPolicy(t *testing.T) {
	for _, addr := range []string{
		"172.17.0.1:9092", "10.1.2.3:9092", "192.168.1.5:0", "169.254.1.1:9092",
		"[fd00::1]:9092", "[fe80::1]:9092", "127.0.0.1:9092", "[::1]:0", "localhost:9092",
	} {
		if err := checkListen(addr, true); err != nil {
			t.Errorf("-allow-private-listen %s: %v", addr, err)
		}
	}
	for _, addr := range []string{
		"0.0.0.0:9092", "[::]:9092", ":9092", "8.8.8.8:9092", "172.32.0.1:9092",
		"[2001:4860:4860::8888]:9092", "224.0.0.1:9092", "255.255.255.255:9092",
		"docker-host:9092", "172.17.0.1",
	} {
		if err := checkListen(addr, true); err == nil {
			t.Errorf("-allow-private-listen %s accepted", addr)
		}
	}
	if err := checkListen("172.17.0.1:9092", false); err == nil {
		t.Error("private address accepted without -allow-private-listen")
	}

	if _, err := parseServeFlags([]string{"-allow-private-listen", "-listen", "172.17.0.1:9092"}); err != nil {
		t.Errorf("-allow-private-listen -listen 172.17.0.1:9092: %v", err)
	}
	for _, args := range [][]string{
		{"-listen", "172.17.0.1:9092"},
		{"-allow-private-listen", "-listen", "0.0.0.0:9092"},
		{"-allow-private-listen", "-listen", "[::]:9092"},
		{"-allow-private-listen", "-listen", "203.0.113.5:9092"},
		{"-allow-private-listen", "-listen", "172.17.0.1:9092", "-control-addr", "172.17.0.1:0"},
		{"-allow-private-listen", "-control-addr", "0.0.0.0:0"},
	} {
		if _, err := parseServeFlags(args); err == nil {
			t.Errorf("serve %v accepted", args)
		}
	}
	if _, err := startControl("10.0.0.1:0", filepath.Join(t.TempDir(), "ctl.json"), "", &stats{}); err == nil {
		t.Error("control endpoint accepted a private address")
	}
	if err := runServe(context.Background(), serveConfig{listen: "0.0.0.0:0", allowPrivate: true}); err == nil || !strings.Contains(err.Error(), "-listen") {
		t.Errorf("runServe on 0.0.0.0 with -allow-private-listen: %v", err)
	}
}

// A real serve on a private interface address: siso reaches it there, the
// control endpoint stays on loopback.
func TestServeOnPrivateAddress(t *testing.T) {
	var ip net.IP
	addrs, _ := net.InterfaceAddrs()
	for _, a := range addrs {
		if n, ok := a.(*net.IPNet); ok && n.IP.To4() != nil && n.IP.IsPrivate() {
			ip = n.IP
			break
		}
	}
	if ip == nil {
		t.Skip("no private IPv4 address on this host")
	}
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	d := f.put([]byte("over the bridge"))
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), listen: net.JoinHostPort(ip.String(), "0"), allowPrivate: true})
	info := readControl(t, r.ctlFile)
	if host, _, _ := net.SplitHostPort(info.REAPI); host != ip.String() {
		t.Errorf("REAPI on %s, want %s", info.REAPI, ip)
	}
	if err := requireLoopback(info.Addr); err != nil {
		t.Errorf("control endpoint: %v", err)
	}
	got, err := readAll(context.Background(), r.bs(), &bpb.ReadRequest{ResourceName: readResource("", d, rpb.Compressor_IDENTITY)})
	if err != nil || string(got) != "over the bridge" {
		t.Errorf("read over %s: %q, %v", ip, got, err)
	}
}

// ---- L3: TLS 1.3 ----

func TestUpstreamNeedsTLS13(t *testing.T) {
	p := newPKI(t)
	p.server.MaxVersion = tls.VersionTLS12
	f := startFakeUpstream(t, p, false)
	d := f.put([]byte("data"))
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
	got, err := readAll(context.Background(), r.bs(), &bpb.ReadRequest{ResourceName: readResource("", d, rpb.Compressor_IDENTITY)})
	if status.Code(err) != codes.Unavailable || len(got) != 0 {
		t.Errorf("read via a TLS 1.2 upstream: %d bytes, %v; want Unavailable", len(got), err)
	}
	if n := f.casCalls.Load(); n != 0 {
		t.Errorf("TLS 1.2 upstream served %d calls", n)
	}
}

// ---- M2: deadlines on upstream calls ----

func TestUpstreamDeadlines(t *testing.T) {
	if got := transferTimeout(0); got != upstreamTransferBase {
		t.Errorf("transferTimeout(0) = %v", got)
	}
	if got := transferTimeout(1 << 30); got != upstreamTransferBase+1024*time.Second {
		t.Errorf("transferTimeout(1 GiB) = %v", got)
	}
	for _, n := range []int64{1 << 50, math.MaxInt64} {
		if got := transferTimeout(n); got != upstreamTransferMax {
			t.Errorf("transferTimeout(%d) = %v, want %v", n, got, upstreamTransferMax)
		}
	}

	ctx, cancel := withTransferDeadline(context.Background(), 0)
	dl, ok := ctx.Deadline()
	cancel()
	if left := time.Until(dl); !ok || left > upstreamTransferBase || left < upstreamTransferBase-time.Minute {
		t.Errorf("transfer without a caller deadline: %v %t", dl, ok)
	}
	parent, cancelParent := context.WithTimeout(context.Background(), time.Second)
	defer cancelParent()
	want, _ := parent.Deadline()
	ctx, cancel = withTransferDeadline(parent, 1<<40)
	if got, _ := ctx.Deadline(); !got.Equal(want) {
		t.Errorf("transfer replaced the caller's deadline: %v, want %v", got, want)
	}
	cancel()

	var seen time.Time
	var had bool
	invoker := func(ctx context.Context, _ string, _, _ any, _ *grpc.ClientConn, _ ...grpc.CallOption) error {
		seen, had = ctx.Deadline()
		return nil
	}
	unaryDeadline(context.Background(), "/m", nil, nil, nil, invoker)
	if left := time.Until(seen); !had || left > upstreamUnaryTimeout || left < upstreamUnaryTimeout-time.Minute {
		t.Errorf("unary call without a caller deadline: %v %t", seen, had)
	}
	unaryDeadline(parent, "/m", nil, nil, nil, invoker)
	if !seen.Equal(want) {
		t.Errorf("unary call replaced the caller's deadline: %v, want %v", seen, want)
	}
}

// ---- H2: the upstream address stays out of logs ----

type syncBuffer struct {
	mu sync.Mutex
	b  bytes.Buffer
}

func (s *syncBuffer) Write(p []byte) (int, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.b.Write(p)
}

func (s *syncBuffer) String() string {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.b.String()
}

func captureLog(t *testing.T) *syncBuffer {
	buf := &syncBuffer{}
	log.SetOutput(buf)
	t.Cleanup(func() { log.SetOutput(os.Stderr) })
	return buf
}

func TestRedactor(t *testing.T) {
	r := newRedactor("cache.example.org:57796", "cache.example.org")
	for _, msg := range []string{
		`connection error: desc = "transport: Error while dialing: dial tcp 203.0.113.7:57796: connect: connection refused"`,
		`dial tcp [2001:db8::7]:57796: i/o timeout`,
		`x509: certificate is valid for 2001:db8::7, not cache.example.org`,
		`dial 2001:db8::7: unreachable`,
		`lookup cache.example.org on 127.0.0.53:53: no such host`,
		`authentication handshake failed: remote error: tls: cache.example.org:57796 said no`,
	} {
		got := r.text(msg)
		for _, secret := range []string{"203.0.113", "57796", "2001:db8", "cache.example.org"} {
			if strings.Contains(got, secret) {
				t.Errorf("%q -> %q still contains %q", msg, got, secret)
			}
		}
	}
	for _, msg := range []string{
		"blob 0a1b/12 missing at 15:04:05",
		"rpc error: code = NotFound desc = missing",
		"upload e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855: deadline",
	} {
		if got := r.text(msg); got != msg {
			t.Errorf("%q was changed to %q", msg, got)
		}
	}
	err := r.err(status.Error(codes.Unavailable, "dial tcp 203.0.113.7:443: refused"))
	if status.Code(err) != codes.Unavailable || strings.Contains(err.Error(), "203.0.113.7") {
		t.Errorf("redacted status: %v", err)
	}
	for _, e := range []error{nil, io.EOF, context.Canceled, context.DeadlineExceeded} {
		if got := r.err(e); got != e {
			t.Errorf("err(%v) = %v, want it unchanged", e, got)
		}
	}
}

// CI logs are public and the upstream address is a secret there. Neither
// serve's log nor the errors siso gets may contain it, even (especially)
// when connecting to it fails.
func TestUpstreamAddressStaysOutOfLogs(t *testing.T) {
	p := newPKI(t)
	lis, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	port := strconv.Itoa(lis.Addr().(*net.TCPAddr).Port)
	lis.Close() // nothing listens: every dial fails with the address in the error
	for _, host := range []string{"127.0.0.1", "localhost"} {
		t.Run(host, func(t *testing.T) {
			logs := captureLog(t)
			up := upstreamFlags{addr: "grpcs://" + net.JoinHostPort(host, port), caFile: p.ca, certFile: p.cert, keyFile: p.key, conns: 1}
			r := startProxy(t, serveConfig{upstream: up})
			if info := readControl(t, r.ctlFile); strings.HasSuffix(info.REAPI, ":"+port) || strings.HasSuffix(info.Addr, ":"+port) {
				t.Skip("the kernel gave serve the upstream's old port")
			}
			ctx := context.Background()
			d := digestOf([]byte("x"))
			_, err1 := r.cas().FindMissingBlobs(ctx, &rpb.FindMissingBlobsRequest{BlobDigests: []*rpb.Digest{d}})
			_, err2 := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource("", d, rpb.Compressor_IDENTITY)})
			_, err3 := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: []*rpb.Digest{d}})
			r.stop(t)
			for i, err := range []error{err1, err2, err3} {
				if status.Code(err) != codes.Unavailable {
					t.Errorf("call %d: %v, want Unavailable", i+1, err)
				}
			}
			text := logs.String() + fmt.Sprint(err1, err2, err3)
			if !strings.Contains(text, "serving REAPI") || !strings.Contains(text, "upstream capabilities unavailable") {
				t.Fatalf("log not captured:\n%s", text)
			}
			for _, secret := range []string{":" + port, net.JoinHostPort(host, port), "localhost"} {
				if strings.Contains(text, secret) {
					t.Errorf("upstream address %q leaked:\n%s", secret, text)
				}
			}
		})
	}
}
