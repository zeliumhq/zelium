package main

import (
	"context"
	"sync"
	"testing"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

func TestPrefetchActionOutputs(t *testing.T) {
	forEachUpstream(t, func(t *testing.T, f *fakeUpstream, p *testPKI) {
		r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true})
		ctx := context.Background()
		a, b := f.put([]byte("object")), f.put([]byte("deps"))
		action := digestOf([]byte("compile"))
		ar := okResult(a)
		ar.OutputFiles = append(ar.OutputFiles, &rpb.OutputFile{Path: "obj/a.d", Digest: b})
		if _, err := r.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{ActionDigest: action, ActionResult: ar}); err != nil {
			t.Fatal(err)
		}
		hit := func() {
			t.Helper()
			if _, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{ActionDigest: action}); err != nil {
				t.Fatal(err)
			}
		}
		read := func(instance string, d *rpb.Digest) (string, error) {
			data, err := readAll(ctx, r.bs(), &bpb.ReadRequest{ResourceName: readResource(instance, d, rpb.Compressor_IDENTITY)})
			return string(data), err
		}
		before := f.casCalls.Load()
		hit()
		if f.casCalls.Load() != before {
			t.Fatal("lookup alone fetched blobs")
		}
		var wg sync.WaitGroup
		for d, want := range map[*rpb.Digest]string{a: "object", b: "deps"} {
			wg.Go(func() {
				if got, err := read("", d); err != nil || got != want {
					t.Errorf("read %q: %q, %v", want, got, err)
				}
			})
		}
		wg.Wait()
		if f.casCalls.Load() != before+1 || r.stats(t)["cas_prefetch_hits"] != 1 {
			t.Fatal("expected one batch for both streams")
		}
		f.setTamper(flipFirstByte)
		if _, err := read("another", a); status.Code(err) != codes.DataLoss {
			t.Fatalf("cross-instance read: %v", err)
		}
		hit()
		if got, err := read("", b); got != "" || status.Code(err) != codes.DataLoss {
			t.Fatalf("corrupt read: %q, %v", got, err)
		}
		if got := r.stats(t)["cas_mismatch_count"]; got != 3 {
			t.Fatalf("mismatches = %d, want 3", got)
		}
	})
}

func TestPrefetchLimits(t *testing.T) {
	b := newBlobStore(nil, &stats{}, 8, t.TempDir())
	d := digestOf([]byte("large"))
	b.rememberOutputs("", []*rpb.Digest{d, d})
	if b.hints.groups != 0 || b.budget.used.Load() != 0 {
		t.Fatal("memory budget exceeded")
	}
}

func TestWindowsMixedReads(t *testing.T) {
	forEachUpstream(t, func(t *testing.T, f *fakeUpstream, p *testPKI) {
		r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), expectedSlot: "win-x64-official", allowWrite: true})
		ctx := context.Background()
		object, deps := f.put([]byte("object")), f.put([]byte("deps"))
		action := digestOf([]byte("compile"))
		ar := okResult(object)
		ar.OutputFiles = append(ar.OutputFiles, &rpb.OutputFile{Path: "obj/a.d", Digest: deps})
		if _, err := r.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{ActionDigest: action, ActionResult: ar}); err != nil {
			t.Fatal(err)
		}
		if _, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{ActionDigest: action}); err != nil {
			t.Fatal(err)
		}
		// A batch and a stream for the two outputs must not transfer the object twice.
		got, err := r.cas().BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{Digests: []*rpb.Digest{object}})
		if err != nil || len(got.Responses) != 1 || string(got.Responses[0].Data) != "object" {
			t.Fatalf("batch: %v, %v", got, err)
		}
		req := &bpb.ReadRequest{ResourceName: readResource("", deps, rpb.Compressor_IDENTITY)}
		if data, err := readAll(ctx, r.bs(), req); err != nil || string(data) != "deps" {
			t.Fatalf("stream: %q, %v", data, err)
		}
		if n := r.stats(t)["cas_verified_bytes"]; n != object.SizeBytes+deps.SizeBytes {
			t.Fatalf("verified %d bytes for %d requested", n, object.SizeBytes+deps.SizeBytes)
		}
		f.setTamper(flipFirstByte)
		if data, err := readAll(ctx, r.bs(), req); len(data) != 0 || status.Code(err) != codes.DataLoss {
			t.Fatalf("corrupt read: %q, %v", data, err)
		}
	})
}
