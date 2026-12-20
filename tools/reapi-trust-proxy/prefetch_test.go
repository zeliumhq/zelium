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
