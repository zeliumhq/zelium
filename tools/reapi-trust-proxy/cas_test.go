package main

import (
	"bytes"
	"context"
	"fmt"
	"io"
	"sync"
	"testing"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/proto"
)

// forEachUpstream runs a test against an upstream with and without zstd.
func forEachUpstream(t *testing.T, fn func(t *testing.T, f *fakeUpstream, p *testPKI)) {
	for _, z := range []bool{false, true} {
		t.Run(fmt.Sprintf("zstd=%t", z), func(t *testing.T) {
			p := newPKI(t)
			fn(t, startFakeUpstream(t, p, z), p)
		})
	}
}

func TestCapabilitiesAreProxyPolicy(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	for _, allow := range []bool{false, true} {
		r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: allow})
		caps, err := rpb.NewCapabilitiesClient(r.conn).GetCapabilities(context.Background(), &rpb.GetCapabilitiesRequest{InstanceName: "default_instance"})
		if err != nil {
			t.Fatal(err)
		}
		cc := caps.GetCacheCapabilities()
		if fns := cc.GetDigestFunctions(); len(fns) != 1 || fns[0] != rpb.DigestFunction_SHA256 {
			t.Errorf("digest functions = %v, want [SHA256]", fns)
		}
		if len(cc.GetSupportedCompressors()) != 0 || len(cc.GetSupportedBatchUpdateCompressors()) != 0 {
			t.Errorf("compressors advertised to siso: %v / %v", cc.GetSupportedCompressors(), cc.GetSupportedBatchUpdateCompressors())
		}
		if got := cc.GetActionCacheUpdateCapabilities().GetUpdateEnabled(); got != allow {
			t.Errorf("update_enabled = %t with -allow-write=%t", got, allow)
		}
		if caps.GetExecutionCapabilities().GetExecEnabled() {
			t.Error("execution must not be advertised")
		}
		if got := cc.GetSymlinkAbsolutePathStrategy(); got != rpb.SymlinkAbsolutePathStrategy_DISALLOWED {
			t.Errorf("symlink_absolute_path_strategy = %v, want DISALLOWED", got)
		}
	}
}

func TestBatchRoundTrip(t *testing.T) {
	forEachUpstream(t, func(t *testing.T, f *fakeUpstream, p *testPKI) {
		r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true})
		ctx := context.Background()
		var reqs []*rpb.BatchUpdateBlobsRequest_Request
		var digests []*rpb.Digest
		blobs := map[string][]byte{}
		for _, n := range []int{0, 1, 100, 4096, 200 << 10} {
			data := randomBlob(t, n)
			d := digestOf(data)
			blobs[d.Hash] = data
			digests = append(digests, d)
			reqs = append(reqs, &rpb.BatchUpdateBlobsRequest_Request{Digest: d, Data: data})
		}
		up, err := r.cas().BatchUpdateBlobs(ctx, &rpb.BatchUpdateBlobsRequest{InstanceName: "default_instance", Requests: reqs})
		if err != nil {
			t.Fatal(err)
		}
		for _, resp := range up.Responses {
			if resp.Status.GetCode() != 0 {
				t.Fatalf("upload %s: %v", resp.Digest.Hash, resp.Status)
			}
		}
		missing, err := r.cas().FindMissingBlobs(ctx, &rpb.FindMissingBlobsRequest{BlobDigests: digests})
		if err != nil || len(missing.MissingBlobDigests) != 0 {
			t.Fatalf("FindMissingBlobs after upload: %v %v", missing, err)
		}
		got, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{InstanceName: "default_instance", Digests: digests})
		if err != nil {
			t.Fatal(err)
		}
		if len(got.Responses) != len(digests) {
			t.Fatalf("%d responses for %d digests", len(got.Responses), len(digests))
		}
		for _, resp := range got.Responses {
			if resp.Status.GetCode() != 0 || !bytes.Equal(resp.Data, blobs[resp.Digest.Hash]) {
				t.Errorf("read %s/%d: status %v, %d bytes", resp.Digest.Hash, resp.Digest.SizeBytes, resp.Status, len(resp.Data))
			}
		}
		if f.zstd && (f.compressedPuts.Load() == 0 || f.compressedReads.Load() == 0) {
			t.Error("zstd upstream: proxy did not use compression on the WAN hop")
		}
		if s := r.stats(t); s["cas_mismatch_count"] != 0 {
			t.Errorf("mismatches: %v", s)
		}
	})
}

func TestByteStreamRoundTrip(t *testing.T) {
	forEachUpstream(t, func(t *testing.T, f *fakeUpstream, p *testPKI) {
		// 1 MiB memory budget: the 5 MiB blob must take the temp-file path.
		r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), memMiB: 1, allowWrite: true})
		ctx := context.Background()
		for _, n := range []int{0, 1, 3<<20 + 7, 5<<20 + 3} {
			data := randomBlob(t, n)
			d, err := writeBlob(ctx, r.bs(), "default_instance", data)
			if err != nil {
				t.Fatalf("write %d bytes: %v", n, err)
			}
			if !f.has(d) && n > 0 {
				t.Fatalf("upstream lacks the %d-byte blob after Write", n)
			}
			name := readResource("default_instance", d, rpb.Compressor_IDENTITY)
			got, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: name})
			if err != nil || !bytes.Equal(got, data) {
				t.Fatalf("read %d bytes: got %d bytes, err %v", n, len(got), err)
			}
			if n < 10 {
				continue
			}
			// Partial reads come from the verified copy.
			for _, rr := range []struct{ off, limit int64 }{{0, 1}, {5, 0}, {int64(n) - 3, 0}, {1000, 1 << 20}, {int64(n), 0}} {
				want := data[rr.off:]
				if rr.limit > 0 && rr.limit < int64(len(want)) {
					want = want[:rr.limit]
				}
				got, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: name, ReadOffset: rr.off, ReadLimit: rr.limit})
				if err != nil || !bytes.Equal(got, want) {
					t.Errorf("read off=%d limit=%d: %d bytes (want %d), err %v", rr.off, rr.limit, len(got), len(want), err)
				}
			}
			st, err := r.bs().QueryWriteStatus(ctx, &bpb.QueryWriteStatusRequest{ResourceName: writeResource("default_instance", d, rpb.Compressor_IDENTITY)})
			if err != nil || !st.Complete || st.CommittedSize != d.SizeBytes {
				t.Errorf("QueryWriteStatus = %v, %v", st, err)
			}
		}
		_, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource("default_instance", digestOf([]byte("nope")), rpb.Compressor_IDENTITY)})
		if status.Code(err) != codes.NotFound {
			t.Errorf("missing blob: %v, want NotFound", err)
		}
	})
}

// The core promise: a single flipped byte upstream is caught, counted and
// never reaches siso, for both read paths and both transfer encodings.
func TestTamperedBlobsAreRejected(t *testing.T) {
	tampers := map[string]func(digestKey, []byte) []byte{
		"flip":     flipFirstByte,
		"truncate": func(_ digestKey, b []byte) []byte { return b[:len(b)-1] },
		"extend":   func(_ digestKey, b []byte) []byte { return append(b, 0) },
	}
	forEachUpstream(t, func(t *testing.T, f *fakeUpstream, p *testPKI) {
		r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
		ctx := context.Background()
		want := int64(0)
		for name, tamper := range tampers {
			for _, size := range []int{1000, 3<<20 + 1} {
				data := randomBlob(t, size)
				d := f.put(data)
				f.setTamper(tamper)

				got, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource("i", d, rpb.Compressor_IDENTITY)})
				want++
				if status.Code(err) != codes.DataLoss || len(got) != 0 {
					t.Errorf("%s/%d ByteStream: %d bytes delivered, err %v; want 0 bytes and DataLoss", name, size, len(got), err)
				}
				got, err = readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource("i", d, rpb.Compressor_IDENTITY), ReadOffset: 10, ReadLimit: 5})
				want++
				if status.Code(err) != codes.DataLoss || len(got) != 0 {
					t.Errorf("%s/%d ByteStream partial: %d bytes delivered, err %v", name, size, len(got), err)
				}
				if size <= maxBatchTotal {
					resp, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: []*rpb.Digest{d}})
					want++
					if err != nil {
						t.Fatal(err)
					}
					res := resp.Responses[0]
					if codes.Code(res.Status.GetCode()) != codes.DataLoss || len(res.Data) != 0 {
						t.Errorf("%s/%d BatchRead: status %v with %d bytes; want DataLoss, 0 bytes", name, size, res.Status, len(res.Data))
					}
				}
				f.setTamper(nil)
				if got, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource("i", d, rpb.Compressor_IDENTITY)}); err != nil || !bytes.Equal(got, data) {
					t.Errorf("%s/%d: clean read after tampering stopped failed: %v", name, size, err)
				}
			}
		}
		if got := r.stats(t)["cas_mismatch_count"]; got != want {
			t.Errorf("cas_mismatch_count = %d, want %d", got, want)
		}
	})
}

func TestUploadsAreVerified(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true})
	ctx := context.Background()
	data := randomBlob(t, 5000)
	d := digestOf(data)
	wrong := append(bytes.Clone(data[:4999]), data[4999]^1)

	resp, err := r.cas().BatchUpdateBlobs(ctx, &rpb.BatchUpdateBlobsRequest{Requests: []*rpb.BatchUpdateBlobsRequest_Request{{Digest: d, Data: wrong}}})
	if err != nil || codes.Code(resp.Responses[0].Status.GetCode()) != codes.InvalidArgument {
		t.Errorf("batch upload of wrong data: %v %v", resp, err)
	}
	stream, _ := r.bs().Write(ctx)
	stream.Send(&bpb.WriteRequest{ResourceName: writeResource("", d, rpb.Compressor_IDENTITY), Data: wrong, FinishWrite: true})
	if _, err := stream.CloseAndRecv(); status.Code(err) != codes.InvalidArgument {
		t.Errorf("ByteStream upload of wrong data: %v", err)
	}
	if f.has(d) {
		t.Error("wrong data reached upstream")
	}
}

func TestRejectsUnverifiableRequests(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
	ctx := context.Background()
	d := f.put([]byte("hello"))
	for _, name := range []string{
		"i/compressed-blobs/zstd/" + d.Hash + "/5",
		"i/blobs/blake3/" + d.Hash + "/5",
		"i/blobs/" + d.Hash[:10] + "/5",
		"i/blobs/" + d.Hash + "/-1",
	} {
		if _, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: name}); status.Code(err) != codes.InvalidArgument {
			t.Errorf("%s: %v, want InvalidArgument", name, err)
		}
	}
	_, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: []*rpb.Digest{d}, DigestFunction: rpb.DigestFunction_BLAKE3})
	if status.Code(err) != codes.InvalidArgument {
		t.Errorf("BLAKE3 batch read: %v", err)
	}
}

// GetTree is assembled from verified directory blobs; a corrupt directory
// fails the call instead of being passed on.
func TestGetTreeIsVerified(t *testing.T) {
	forEachUpstream(t, func(t *testing.T, f *fakeUpstream, p *testPKI) {
		r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
		ctx := context.Background()
		putDir := func(dir *rpb.Directory) *rpb.Digest {
			b, _ := proto.MarshalOptions{Deterministic: true}.Marshal(dir)
			return f.put(b)
		}
		file := f.put([]byte("file"))
		leaf := putDir(&rpb.Directory{Files: []*rpb.FileNode{{Name: "f", Digest: file}}})
		mid := putDir(&rpb.Directory{Directories: []*rpb.DirectoryNode{{Name: "leaf", Digest: leaf}}})
		root := putDir(&rpb.Directory{Directories: []*rpb.DirectoryNode{{Name: "a", Digest: mid}, {Name: "b", Digest: leaf}}})

		getTree := func() (int, error) {
			stream, err := r.cas().GetTree(ctx, &rpb.GetTreeRequest{RootDigest: root})
			if err != nil {
				return 0, err
			}
			n := 0
			for {
				resp, err := stream.Recv()
				if err == io.EOF {
					return n, nil
				}
				if err != nil {
					return n, err
				}
				n += len(resp.Directories)
			}
		}
		if n, err := getTree(); err != nil || n != 3 {
			t.Fatalf("GetTree: %d directories, %v; want 3", n, err)
		}
		f.setTamper(func(k digestKey, b []byte) []byte {
			if k.hash == leaf.Hash {
				b[len(b)-1] ^= 1
			}
			return b
		})
		if _, err := getTree(); status.Code(err) != codes.DataLoss {
			t.Errorf("GetTree with a corrupt subdirectory: %v, want DataLoss", err)
		}
	})
}

func TestConcurrentReads(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), memMiB: 4})
	ctx := context.Background()
	var ds []*rpb.Digest
	var datas [][]byte
	for i := range 64 {
		data := randomBlob(t, 1000+i*5000)
		datas = append(datas, data)
		ds = append(ds, f.put(data))
	}
	var wg sync.WaitGroup
	errs := make(chan error, 512)
	for i := range 512 {
		wg.Go(func() {
			j := i % len(ds)
			if i%2 == 0 {
				got, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource("", ds[j], rpb.Compressor_IDENTITY)})
				if err != nil || !bytes.Equal(got, datas[j]) {
					errs <- fmt.Errorf("stream read %d: %v", j, err)
				}
				return
			}
			resp, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: []*rpb.Digest{ds[j]}})
			if err != nil || !bytes.Equal(resp.Responses[0].Data, datas[j]) {
				errs <- fmt.Errorf("batch read %d: %v", j, err)
			}
		})
	}
	wg.Wait()
	close(errs)
	for err := range errs {
		t.Error(err)
	}
}

// The proxy pins the CA: an upstream with a certificate from another CA gets
// no requests through, and siso sees an error, not data.
func TestUpstreamCAIsPinned(t *testing.T) {
	good := newPKI(t)
	other := newPKI(t)
	f := startFakeUpstream(t, other, false)
	d := f.put([]byte("secret"))
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, good)})
	got, err := readAll(context.Background(), r.bs(), &bpb.ReadRequest{ResourceName: readResource("", d, rpb.Compressor_IDENTITY)})
	if status.Code(err) != codes.Unavailable || len(got) != 0 {
		t.Errorf("read via upstream with a foreign CA: %d bytes, %v; want Unavailable", len(got), err)
	}
}

func TestRetryPartialStreamFromScratch(t *testing.T) {
	forEachUpstream(t, func(t *testing.T, f *fakeUpstream, p *testPKI) {
		up, err := dialUpstream(t.Context(), upstreamFor(f, p))
		if err != nil {
			t.Fatal(err)
		}
		defer up.close()
		st := &stats{}
		data := bytes.Repeat([]byte("sample object"), 512)
		b := newBlobStore(up, st, int64(len(data)), t.TempDir())
		f.interruptRead.Store(true)
		sp, err := b.fetch(t.Context(), "main", f.put(data))
		if err != nil {
			t.Fatal(err)
		}
		got, err := io.ReadAll(sp.reader(0, int64(len(data))))
		sp.Close()
		if err != nil || !bytes.Equal(got, data) || b.budget.used.Load() != 0 {
			t.Fatal("did not discard partial read")
		}
		if st.readRetries.Load() != 1 || st.readRecovered.Load() != 1 || st.casMismatch.Load() != 0 || st.upstreamErrors.Load() != 0 || f.casCalls.Load() != 2 {
			t.Fatalf("unexpected retry statistics: %v, calls %d", st.values(), f.casCalls.Load())
		}
	})
}

func TestReadRetryPolicy(t *testing.T) {
	for _, code := range []codes.Code{codes.DataLoss, codes.NotFound, codes.PermissionDenied, codes.DeadlineExceeded, codes.Canceled, codes.Unavailable} {
		calls, want := 0, 1
		if code == codes.Unavailable {
			want = 2
		}
		_, err := retryRead(t.Context(), &stats{}, func() (int, error) {
			calls++
			return 0, status.Error(code, "read failed")
		})
		if status.Code(err) != code || calls != want {
			t.Errorf("%v: %v after %d calls", code, err, calls)
		}
	}
}
