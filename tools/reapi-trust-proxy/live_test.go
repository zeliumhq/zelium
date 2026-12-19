package main

// Live test against the real cache server. Skipped unless both are set:
//
//	REAPI_LIVE_UPSTREAM=grpcs://host:443
//	REAPI_LIVE_PKI=/path/to/dir/with/ca.crt,client.crt,client.key
//
// It runs the whole CI round trip with the CLI as separate processes, in the
// reserved test slot "__selftest" so real slots are untouched.

import (
	"bytes"
	"context"
	"net"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/status"
)

const liveSlot = "__selftest"

func TestLiveRoundTrip(t *testing.T) {
	addr, pki := os.Getenv("REAPI_LIVE_UPSTREAM"), os.Getenv("REAPI_LIVE_PKI")
	if addr == "" || pki == "" {
		t.Skip("set REAPI_LIVE_UPSTREAM and REAPI_LIVE_PKI to run against a real server")
	}
	up := []string{"-upstream", addr,
		"-upstream-ca", filepath.Join(pki, "ca.crt"),
		"-upstream-cert", filepath.Join(pki, "client.crt"),
		"-upstream-key", filepath.Join(pki, "client.key")}
	dir := t.TempDir()
	saved, pulled := filepath.Join(dir, "saved.zst"), filepath.Join(dir, "pulled.zst")
	summary := filepath.Join(dir, "summary.md")
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Minute)
	defer cancel()
	const inst = "default_instance"

	// Run 1: cold, siso-like writes.
	conn, stop := liveServe(t, append(up, "-expected-slot", liveSlot, "-allow-write", "-save-ac", saved, "-summary-out", summary))
	caps, err := rpb.NewCapabilitiesClient(conn).GetCapabilities(ctx, &rpb.GetCapabilitiesRequest{InstanceName: inst})
	if err != nil || !caps.GetCacheCapabilities().GetActionCacheUpdateCapabilities().GetUpdateEnabled() {
		t.Fatalf("capabilities: %v %v", caps, err)
	}
	cas, bs, ac := rpb.NewContentAddressableStorageClient(conn), bpb.NewByteStreamClient(conn), rpb.NewActionCacheClient(conn)

	small := [][]byte{randomBlob(t, 1), randomBlob(t, 10_000), randomBlob(t, 300_000)}
	var reqs []*rpb.BatchUpdateBlobsRequest_Request
	var smallDigests []*rpb.Digest
	for _, b := range small {
		d := digestOf(b)
		smallDigests = append(smallDigests, d)
		reqs = append(reqs, &rpb.BatchUpdateBlobsRequest_Request{Digest: d, Data: b})
	}
	upResp, err := cas.BatchUpdateBlobs(ctx, &rpb.BatchUpdateBlobsRequest{InstanceName: inst, Requests: reqs})
	if err != nil {
		t.Fatal(err)
	}
	for _, r := range upResp.Responses {
		if r.Status.GetCode() != 0 {
			t.Fatalf("batch upload: %v", r.Status)
		}
	}
	big := randomBlob(t, 6<<20+123) // > 4 MiB: several ByteStream chunks
	bigDigest, err := writeBlob(ctx, bs, inst, big)
	if err != nil {
		t.Fatalf("ByteStream write: %v", err)
	}
	missing, err := cas.FindMissingBlobs(ctx, &rpb.FindMissingBlobsRequest{InstanceName: inst, BlobDigests: append(smallDigests, bigDigest)})
	if err != nil || len(missing.MissingBlobDigests) != 0 {
		t.Fatalf("FindMissingBlobs after upload: %v %v", missing, err)
	}
	checkLiveReads(ctx, t, cas, bs, small, smallDigests, big, bigDigest)

	action := digestOf(randomBlob(t, 64))
	result := &rpb.ActionResult{
		OutputFiles:  []*rpb.OutputFile{{Path: "obj/big.o", Digest: bigDigest}, {Path: "obj/small.o", Digest: smallDigests[1]}},
		StdoutDigest: smallDigests[0],
	}
	if _, err := ac.UpdateActionResult(ctx, &rpb.UpdateActionResultRequest{InstanceName: inst, ActionDigest: action, ActionResult: result}); err != nil {
		t.Fatal(err)
	}
	stop()
	if m, _, err := readManifest(saved); err != nil || m.Slot != liveSlot || len(m.Entries) != 1 {
		t.Fatalf("saved manifest: %+v %v", m, err)
	}

	// Transport through the cache server itself.
	if out, err := runCLI(append([]string{"push-manifest", "-slot", liveSlot, "-in", saved}, up...)...).CombinedOutput(); err != nil {
		t.Fatalf("push-manifest: %v\n%s", err, out)
	}
	out, err := runCLI(append([]string{"pull-manifest", "-slot", liveSlot, "-out", pulled}, up...)...).CombinedOutput()
	if err != nil {
		t.Fatalf("pull-manifest: %v\n%s", err, out)
	}
	a, _ := os.ReadFile(saved)
	b, _ := os.ReadFile(pulled)
	if !bytes.Equal(a, b) || !strings.Contains(string(out), digestOf(a).Hash) {
		t.Fatalf("pulled manifest differs from the pushed one; pull said %s", out)
	}
	// (CI runs `gh attestation verify` on the pulled file here.)

	// A manifest is never accepted for another slot.
	if out, err := runCLI(append([]string{"serve", "-listen", "127.0.0.1:0", "-load-ac", pulled, "-expected-slot", "linux-x64-official"}, up...)...).CombinedOutput(); err == nil || !strings.Contains(string(out), "cross-slot") {
		t.Fatalf("serve accepted a %s manifest for linux-x64-official: %v\n%s", liveSlot, err, out)
	}

	// Run 2: warm, read-only, from the pulled manifest.
	conn, stop = liveServe(t, append(up, "-load-ac", pulled, "-expected-slot", liveSlot, "-verify-cas-on-hit", "-summary-out", summary))
	cas, bs, ac = rpb.NewContentAddressableStorageClient(conn), bpb.NewByteStreamClient(conn), rpb.NewActionCacheClient(conn)
	got, err := ac.GetActionResult(ctx, &rpb.GetActionResultRequest{InstanceName: inst, ActionDigest: action})
	if err != nil || got.OutputFiles[0].Digest.Hash != bigDigest.Hash {
		t.Fatalf("AC hit after restart: %v %v", got, err)
	}
	if _, err := ac.GetActionResult(ctx, &rpb.GetActionResultRequest{InstanceName: inst, ActionDigest: digestOf([]byte("never written"))}); err == nil {
		t.Fatal("hit for an action that was never written")
	}
	checkLiveReads(ctx, t, cas, bs, small, smallDigests, big, bigDigest)
	// Read-only: nothing goes into the shared cache.
	_, err = cas.BatchUpdateBlobs(ctx, &rpb.BatchUpdateBlobsRequest{InstanceName: inst, Requests: reqs})
	if status.Code(err) != codes.PermissionDenied {
		t.Errorf("upload to a read-only serve: %v, want PermissionDenied", err)
	}
	stop()

	md, _ := os.ReadFile(summary)
	t.Logf("summary:\n%s", md)
	for _, want := range []string{
		"| Action cache writes accepted / rejected | 1 / 0 |",
		"| Action cache hits / misses | 1 / 1 (50.0 % hit rate) |",
		"| CAS digest mismatches | 0 |",
		"Verified manifest loaded | `pulled.zst`: 1 entry",
	} {
		if !bytes.Contains(md, []byte(want)) {
			t.Errorf("summary lacks %q", want)
		}
	}
}

func checkLiveReads(ctx context.Context, t *testing.T, cas rpb.ContentAddressableStorageClient, bs bpb.ByteStreamClient, small [][]byte, smallDigests []*rpb.Digest, big []byte, bigDigest *rpb.Digest) {
	t.Helper()
	resp, err := cas.BatchReadBlobs(ctx, &rpb.BatchReadBlobsRequest{InstanceName: "default_instance", Digests: smallDigests})
	if err != nil {
		t.Fatal(err)
	}
	for i, r := range resp.Responses {
		if r.Status.GetCode() != 0 || !bytes.Equal(r.Data, small[i]) {
			t.Fatalf("batch read %d: %v", i, r.Status)
		}
	}
	name := readResource("default_instance", bigDigest, rpb.Compressor_IDENTITY)
	got, err := readAll(ctx, bs, &bpb.ReadRequest{ResourceName: name})
	if err != nil || !bytes.Equal(got, big) {
		t.Fatalf("ByteStream read: %d bytes, %v", len(got), err)
	}
	got, err = readAll(ctx, bs, &bpb.ReadRequest{ResourceName: name, ReadOffset: 5 << 20, ReadLimit: 1000})
	if err != nil || !bytes.Equal(got, big[5<<20:5<<20+1000]) {
		t.Fatalf("ByteStream partial read: %d bytes, %v", len(got), err)
	}
}

// liveServe starts `serve` as a separate process and returns a client and a
// stop function that runs the `stop` command and waits for a clean exit.
func liveServe(t *testing.T, args []string) (*grpc.ClientConn, func()) {
	t.Helper()
	ctl := filepath.Join(t.TempDir(), "ctl.json")
	cmd := runCLI(append([]string{"serve", "-listen", "127.0.0.1:0", "-control-file", ctl}, args...)...)
	var logs bytes.Buffer
	cmd.Stderr = &logs
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { cmd.Process.Kill() })
	for deadline := time.Now().Add(30 * time.Second); ; time.Sleep(50 * time.Millisecond) {
		if _, err := os.Stat(ctl); err == nil {
			break
		}
		if time.Now().After(deadline) {
			t.Fatalf("serve not ready:\n%s", logs.String())
		}
	}
	conn, err := grpc.NewClient(readControl(t, ctl).REAPI, grpc.WithTransportCredentials(insecure.NewCredentials()))
	if err != nil {
		t.Fatal(err)
	}
	return conn, func() {
		t.Helper()
		conn.Close()
		if out, err := runCLI("stop", "-control-file", ctl).CombinedOutput(); err != nil {
			t.Fatalf("stop: %v\n%s\nserve log:\n%s", err, out, logs.String())
		}
		if err := cmd.Wait(); err != nil {
			t.Fatalf("serve exit: %v\n%s", err, logs.String())
		}
		// The address is a secret in public CI logs.
		if i := slices.Index(args, "-upstream"); i >= 0 && i+1 < len(args) {
			hostPort := strings.TrimPrefix(args[i+1], "grpcs://")
			host, _, _ := net.SplitHostPort(hostPort)
			for _, secret := range []string{hostPort, host} {
				if secret != "" && strings.Contains(logs.String(), secret) {
					t.Errorf("serve log contains the upstream address")
				}
			}
		}
		t.Logf("serve log:\n%s", logs.String())
	}
}
