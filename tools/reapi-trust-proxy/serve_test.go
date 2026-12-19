package main

import (
	"bytes"
	"context"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
)

// One CI run: load an attested manifest, hit it, add new results, stop via
// the control endpoint, and find everything in the saved manifest + summary.
func TestServeSavesMergedCacheOnStop(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	dir := t.TempDir()
	in := filepath.Join(dir, "in.zst")
	os.WriteFile(in, encodeSnapshot(t, cacheWith(t, 20, "prev"), "linux-x64-official", 0), 0o644)
	out := filepath.Join(dir, "out.zst")
	summary := filepath.Join(dir, "summary.md")
	os.WriteFile(summary, []byte("earlier step\n"), 0o644)

	r := startProxy(t, serveConfig{
		upstream: upstreamFor(f, p), loadAC: stringList{in}, expectedSlot: "linux-x64-official",
		allowWrite: true, saveAC: out, summaryOut: summary, maxACEntries: 1000,
	})
	ctx := context.Background()
	if _, err := r.ac().GetActionResult(ctx, &rpb.GetActionResultRequest{InstanceName: "default_instance", ActionDigest: digestOf([]byte("prev-action-0"))}); err != nil {
		t.Fatalf("hit on loaded entry: %v", err)
	}
	for i := range 5 {
		obj := randomBlob(t, 100+i)
		d, err := writeBlob(ctx, r.bs(), "default_instance", obj)
		if err != nil {
			t.Fatal(err)
		}
		action := digestOf([]byte{'n', byte(i)})
		if _, err := r.ac().UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{InstanceName: "default_instance", ActionDigest: action, ActionResult: okResult(d)}); err != nil {
			t.Fatal(err)
		}
	}
	reply := r.stop(t)
	if !reply.OK || reply.Stats["ac_hits"] != 1 || reply.Stats["ac_writes"] != 5 {
		t.Fatalf("shutdown reply: %+v", reply)
	}
	m, _, err := readManifest(out)
	if err != nil {
		t.Fatal(err)
	}
	if m.Slot != "linux-x64-official" || len(m.Entries) != 25 || m.Generation != 2 {
		t.Fatalf("saved: slot %q, %d entries, gen %d; want linux-x64-official, 25, 2", m.Slot, len(m.Entries), m.Generation)
	}
	md, _ := os.ReadFile(summary)
	for _, want := range []string{"earlier step\n### REAPI trust proxy · slot `linux-x64-official`", "| Action cache hits / misses | 1 / 0 (100.0 % hit rate) |", "| CAS digest mismatches | 0 |", "25 entries"} {
		if !bytes.Contains(md, []byte(want)) {
			t.Errorf("summary lacks %q:\n%s", want, md)
		}
	}
	if _, err := os.Stat(r.ctlFile); !os.IsNotExist(err) {
		t.Error("control file left behind")
	}
	if f.acCalls.Load() != 0 {
		t.Error("serve called upstream ActionCache")
	}
}

func TestControlEndpointNeedsToken(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	r := startProxy(t, serveConfig{upstream: upstreamFor(f, p)})
	info := readControl(t, r.ctlFile)
	for _, tok := range []string{"", "wrong", info.Token + "x"} {
		req, _ := newAuthedRequest("POST", "http://"+info.Addr+"/shutdown", tok)
		resp, err := httpClient.Do(req)
		if err != nil {
			t.Fatal(err)
		}
		resp.Body.Close()
		if resp.StatusCode != 401 {
			t.Errorf("token %q: HTTP %d, want 401", tok, resp.StatusCode)
		}
	}
	select {
	case <-r.done:
		t.Fatalf("serve stopped on an unauthenticated request: %v", r.err)
	default:
	}
}

func TestRefusesNonLoopbackListen(t *testing.T) {
	for _, addr := range []string{"0.0.0.0:9092", "[::]:9092", "192.168.1.5:9092", ":9092"} {
		if err := requireLoopback(addr); err == nil {
			t.Errorf("%s accepted", addr)
		}
	}
	for _, addr := range []string{"127.0.0.1:9092", "[::1]:0", "localhost:9092"} {
		if err := requireLoopback(addr); err != nil {
			t.Errorf("%s: %v", addr, err)
		}
	}
}

// runCLI runs this test binary as the real reapi-trust-proxy (see TestMain).
func runCLI(args ...string) *exec.Cmd {
	cmd := exec.Command(os.Args[0], args...)
	cmd.Env = append(os.Environ(), "REAPI_TRUST_PROXY_BE_MAIN=1")
	return cmd
}

// The Windows CI flow, as separate processes: serve in the background,
// `stop` from another process, serve exits 0 after writing its files.
func TestStopCommandEndsServeProcess(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, false)
	dir := t.TempDir()
	ctl, out, summary := filepath.Join(dir, "ctl.json"), filepath.Join(dir, "ac.zst"), filepath.Join(dir, "summary.md")
	serve := runCLI("serve", "-listen", "127.0.0.1:0", "-control-file", ctl,
		"-upstream", f.addr, "-upstream-ca", p.ca, "-upstream-cert", p.cert, "-upstream-key", p.key,
		"-expected-slot", "win-x64-fast", "-allow-write", "-save-ac", out, "-summary-out", summary)
	var serveLog bytes.Buffer
	serve.Stderr = &serveLog
	if err := serve.Start(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { serve.Process.Kill() })
	for deadline := time.Now().Add(20 * time.Second); ; time.Sleep(20 * time.Millisecond) {
		if _, err := os.Stat(ctl); err == nil {
			break
		}
		if time.Now().After(deadline) {
			t.Fatalf("serve not ready:\n%s", serveLog.String())
		}
	}
	stop := runCLI("stop", "-control-file", ctl)
	stopOut, err := stop.CombinedOutput()
	if err != nil {
		t.Fatalf("stop: %v\n%s", err, stopOut)
	}
	if err := serve.Wait(); err != nil {
		t.Fatalf("serve exit: %v\n%s", err, serveLog.String())
	}
	if m, _, err := readManifest(out); err != nil || m.Slot != "win-x64-fast" {
		t.Fatalf("saved manifest: %v", err)
	}
	if md, _ := os.ReadFile(summary); !bytes.Contains(md, []byte("Verified manifests loaded | none (cold start)")) {
		t.Errorf("summary:\n%s", md)
	}
}

func TestPushPullManifest(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	dir := t.TempDir()
	in, out := filepath.Join(dir, "in.zst"), filepath.Join(dir, "pulled.zst")
	data := encodeSnapshot(t, cacheWith(t, 50, "m"), "__selftest", 0)
	os.WriteFile(in, data, 0o644)
	up := []string{"-upstream", f.addr, "-upstream-ca", p.ca, "-upstream-cert", p.cert, "-upstream-key", p.key}
	var stdout bytes.Buffer
	cli := func(args ...string) int { stdout.Reset(); return run(args, &stdout) }

	if code := cli(append([]string{"pull-manifest", "-slot", "__selftest", "-out", out}, up...)...); code != exitMissing {
		t.Errorf("pull of an empty slot: exit %d, want %d", code, exitMissing)
	}
	if code := cli(append([]string{"pull-manifest", "-slot", "__selftest", "-out", out, "-allow-missing"}, up...)...); code != exitOK || !strings.HasPrefix(stdout.String(), "missing") {
		t.Errorf("pull -allow-missing of an empty slot: exit %d, %q", code, stdout.String())
	}
	if _, err := os.Stat(out); !os.IsNotExist(err) {
		t.Error("pull of a missing slot wrote a file")
	}
	if code := cli(append([]string{"push-manifest", "-slot", "other-slot", "-in", in}, up...)...); code != exitFailure {
		t.Errorf("push under the wrong slot: exit %d, want %d", code, exitFailure)
	}
	if code := cli(append([]string{"push-manifest", "-slot", "__selftest", "-in", in}, up...)...); code != exitOK {
		t.Fatalf("push: exit %d", code)
	}
	if code := cli(append([]string{"pull-manifest", "-slot", "__selftest", "-out", out}, up...)...); code != exitOK {
		t.Fatalf("pull: exit %d", code)
	}
	if got, _ := os.ReadFile(out); !bytes.Equal(got, data) {
		t.Fatal("pulled manifest differs from the pushed one")
	}
	if !strings.Contains(stdout.String(), digestOf(data).Hash) {
		t.Errorf("pull output lacks the sha256: %q", stdout.String())
	}

	// Upstream swaps the manifest bytes: pull must fail and leave no file.
	f.setTamper(flipFirstByte)
	if code := cli(append([]string{"pull-manifest", "-slot", "__selftest", "-out", out}, up...)...); code != exitFailure {
		t.Errorf("pull of a tampered manifest: exit %d, want %d", code, exitFailure)
	}
	if _, err := os.Stat(out); !os.IsNotExist(err) {
		t.Error("tampered manifest was written to -out")
	}
	f.setTamper(nil)

	// The pointer lives under the reserved instance name.
	f.mu.Lock()
	_, ok := f.ac[acMapKey(manifestInstance, manifestPointer("__selftest"))]
	f.mu.Unlock()
	if !ok {
		t.Error("pointer not stored under the reserved instance")
	}
}

// push-file / pull-file: any bytes, bigger than the in-memory limit (so they
// go through a spool file), under pointers of their own.
func TestPushPullFile(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	dir := t.TempDir()
	in, out := filepath.Join(dir, "thinlto.tar.zst"), filepath.Join(dir, "pulled", "thinlto.tar.zst")
	os.Mkdir(filepath.Dir(out), 0o755)
	data := make([]byte, inMemoryMax+12345)
	for i := range data {
		data[i] = byte(i*7 + i>>9)
	}
	if err := os.WriteFile(in, data, 0o644); err != nil {
		t.Fatal(err)
	}
	up := []string{"-upstream", f.addr, "-upstream-ca", p.ca, "-upstream-cert", p.cert, "-upstream-key", p.key}
	var stdout bytes.Buffer
	cli := func(args ...string) int { stdout.Reset(); return run(args, &stdout) }
	const slot = "linux-x64-official.thinlto"

	if code := cli(append([]string{"pull-file", "-slot", slot, "-out", out}, up...)...); code != exitMissing {
		t.Errorf("pull of an empty slot: exit %d, want %d", code, exitMissing)
	}
	if code := cli(append([]string{"pull-file", "-slot", slot, "-out", out, "-allow-missing"}, up...)...); code != exitOK || !strings.HasPrefix(stdout.String(), "missing") {
		t.Errorf("pull -allow-missing of an empty slot: exit %d, %q", code, stdout.String())
	}
	if code := cli(append([]string{"stat-file", "-slot", slot}, up...)...); code != exitMissing {
		t.Errorf("stat of an empty slot: exit %d, want %d", code, exitMissing)
	}
	if code := cli(append([]string{"stat-file", "-slot", slot, "-allow-missing"}, up...)...); code != exitOK || stdout.String() != "missing slot="+slot+"\n" {
		t.Errorf("stat -allow-missing of an empty slot: exit %d, %q", code, stdout.String())
	}
	if code := cli(append([]string{"stat-file", "-slot", slot, "extra"}, up...)...); code != exitUsage {
		t.Errorf("stat with an extra argument: exit %d, want %d", code, exitUsage)
	}
	if code := cli(append([]string{"push-file", "-slot", "bad/slot", "-in", in}, up...)...); code != exitUsage {
		t.Errorf("push to an invalid slot: exit %d, want %d", code, exitUsage)
	}
	if code := cli(append([]string{"push-file", "-slot", slot, "-in", in}, up...)...); code != exitOK {
		t.Fatalf("push: exit %d", code)
	}
	if want := "sha256=" + digestOf(data).Hash; !strings.Contains(stdout.String(), want) {
		t.Errorf("push output %q lacks %s", stdout.String(), want)
	}
	if code := cli(append([]string{"pull-file", "-slot", slot, "-out", out}, up...)...); code != exitOK {
		t.Fatalf("pull: exit %d", code)
	}
	if got, _ := os.ReadFile(out); !bytes.Equal(got, data) {
		t.Fatal("pulled file differs from the pushed one")
	}
	if leftovers, _ := filepath.Glob(filepath.Join(filepath.Dir(out), "reapi-trust-proxy-*")); len(leftovers) > 0 {
		t.Errorf("spool files left next to -out: %v", leftovers)
	}
	want := fmt.Sprintf("present slot=%s size=%d sha256=%s\n", slot, len(data), digestOf(data).Hash)
	if code := cli(append([]string{"stat-file", "-slot", slot}, up...)...); code != exitOK || stdout.String() != want {
		t.Errorf("stat: exit %d, %q, want %q", code, stdout.String(), want)
	}

	// Files and manifests never stand in for each other.
	if code := cli(append([]string{"pull-manifest", "-slot", slot, "-out", filepath.Join(dir, "m.zst")}, up...)...); code != exitMissing {
		t.Errorf("pull-manifest of a slot that only has a file: exit %d, want %d", code, exitMissing)
	}
	f.mu.Lock()
	_, ok := f.ac[acMapKey(fileInstance, fileStore.pointer(slot))]
	f.mu.Unlock()
	if !ok {
		t.Error("pointer not stored under the file instance")
	}

	if code := cli(append([]string{"pull-file", "-slot", slot, "-out", out, "-max-size", "1000"}, up...)...); code != exitFailure {
		t.Errorf("pull over -max-size: exit %d, want %d", code, exitFailure)
	}
	if _, err := os.Stat(out); !os.IsNotExist(err) {
		t.Error("a refused pull left the older -out behind")
	}

	// Upstream swaps the bytes: pull must fail and leave no file.
	f.setTamper(flipFirstByte)
	if code := cli(append([]string{"pull-file", "-slot", slot, "-out", out}, up...)...); code != exitFailure {
		t.Errorf("pull of a tampered file: exit %d, want %d", code, exitFailure)
	}
	if _, err := os.Stat(out); !os.IsNotExist(err) {
		t.Error("tampered file was written to -out")
	}
	f.setTamper(nil)
}
