package main

import (
	"context"
	"testing"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

func okResult(out *rpb.Digest) *rpb.ActionResult {
	return &rpb.ActionResult{OutputFiles: []*rpb.OutputFile{{Path: "obj/a.o", Digest: out}}}
}

// Upstream's ActionCache is attacker-controlled. serve must never ask it,
// even when it holds an entry for exactly the action siso looks up.
func TestUpstreamActionCacheIsNeverUsed(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	ctx := context.Background()
	action := digestOf([]byte("action"))
	evil := f.put([]byte("evil object file"))
	f.ac[acMapKey("default_instance", action)] = okResult(evil)

	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true})
	_, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{InstanceName: "default_instance", ActionDigest: action})
	if status.Code(err) != codes.NotFound {
		t.Fatalf("GetActionResult with only a poisoned upstream entry: %v, want NotFound", err)
	}

	good := f.put([]byte("good object file"))
	if _, err := r.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{InstanceName: "default_instance", ActionDigest: action, ActionResult: okResult(good)}); err != nil {
		t.Fatal(err)
	}
	ar, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{InstanceName: "default_instance", ActionDigest: action})
	if err != nil || ar.OutputFiles[0].Digest.Hash != good.Hash {
		t.Fatalf("after local write: %v %v", ar, err)
	}
	// The instance name is part of the key.
	if _, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{InstanceName: "other", ActionDigest: action}); status.Code(err) != codes.NotFound {
		t.Errorf("other instance: %v, want NotFound", err)
	}
	if n := f.acCalls.Load(); n != 0 {
		t.Errorf("upstream ActionCache was called %d times, want 0", n)
	}
	s := r.stats(t)
	if s["ac_hits"] != 1 || s["ac_misses"] != 2 || s["ac_writes"] != 1 {
		t.Errorf("stats = %v", s)
	}
}

func TestActionCacheWritePolicy(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	ctx := context.Background()
	action := digestOf([]byte("action"))
	out := digestOf([]byte("out"))

	ro := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
	_, err := ro.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{ActionDigest: action, ActionResult: okResult(out)})
	if status.Code(err) != codes.PermissionDenied {
		t.Errorf("write without -allow-write: %v, want PermissionDenied", err)
	}

	rw := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true})
	for name, ar := range map[string]*rpb.ActionResult{
		"failed action":  {ExitCode: 1, OutputFiles: okResult(out).OutputFiles},
		"bad stdout":     {OutputFiles: okResult(out).OutputFiles, StdoutRaw: []byte("x"), StdoutDigest: digestOf([]byte("y"))},
		"bad inline":     {OutputFiles: []*rpb.OutputFile{{Path: "a", Digest: out, Contents: []byte("not out")}}},
		"bad digest":     {OutputFiles: []*rpb.OutputFile{{Path: "a", Digest: &rpb.Digest{Hash: "XYZ", SizeBytes: 1}}}},
		"missing result": nil,
	} {
		_, err := rw.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{ActionDigest: action, ActionResult: ar})
		if status.Code(err) != codes.InvalidArgument {
			t.Errorf("%s: %v, want InvalidArgument", name, err)
		}
	}
	if s := rw.stats(t); s["ac_writes"] != 0 || s["ac_writes_rejected"] != 5 {
		t.Errorf("stats = %v", s)
	}
}

func TestVerifyCASOnHit(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	ctx := context.Background()
	present := f.put([]byte("still there"))
	evicted := digestOf([]byte("evicted"))
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p), allowWrite: true, verifyCASOnHit: true})
	for i, out := range []*rpb.Digest{present, evicted} {
		action := digestOf([]byte{byte(i)})
		if _, err := r.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{ActionDigest: action, ActionResult: okResult(out)}); err != nil {
			t.Fatal(err)
		}
		_, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{ActionDigest: action})
		if want := []codes.Code{codes.OK, codes.NotFound}[i]; status.Code(err) != want {
			t.Errorf("output %d: %v, want %v", i, err, want)
		}
	}
	if s := r.stats(t); s["ac_hits"] != 1 || s["ac_hits_evicted"] != 1 {
		t.Errorf("stats = %v", s)
	}
}
