package main

// Test harness: a throwaway PKI, a fake bazel-remote behind strict mTLS that
// can tamper with what it serves, and helpers to run serve in-process.

import (
	"bytes"
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/json"
	"encoding/pem"
	"io"
	"math/big"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"github.com/klauspost/compress/zstd"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	spb "google.golang.org/genproto/googleapis/rpc/status"
	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/status"
)

// TestMain lets a test re-run this binary as the real CLI (see runCLI).
func TestMain(m *testing.M) {
	if os.Getenv("REAPI_TRUST_PROXY_BE_MAIN") == "1" {
		main()
	}
	os.Exit(m.Run())
}

// ---- PKI ----

type testPKI struct {
	ca, cert, key string // files for the proxy
	server        *tls.Config
}

func writePEM(t *testing.T, path, typ string, der []byte) {
	t.Helper()
	if err := os.WriteFile(path, pem.EncodeToMemory(&pem.Block{Type: typ, Bytes: der}), 0o600); err != nil {
		t.Fatal(err)
	}
}

func newCA(t *testing.T, name string) (*x509.Certificate, *ecdsa.PrivateKey, []byte) {
	t.Helper()
	key, _ := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	tmpl := &x509.Certificate{
		SerialNumber: big.NewInt(1), Subject: pkix.Name{CommonName: name},
		NotBefore: time.Now().Add(-time.Hour), NotAfter: time.Now().Add(time.Hour),
		IsCA: true, BasicConstraintsValid: true, KeyUsage: x509.KeyUsageCertSign,
	}
	der, err := x509.CreateCertificate(rand.Reader, tmpl, tmpl, &key.PublicKey, key)
	if err != nil {
		t.Fatal(err)
	}
	cert, _ := x509.ParseCertificate(der)
	return cert, key, der
}

func issue(t *testing.T, ca *x509.Certificate, caKey *ecdsa.PrivateKey, serial int64, usage x509.ExtKeyUsage) (tls.Certificate, []byte, []byte) {
	t.Helper()
	key, _ := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	tmpl := &x509.Certificate{
		SerialNumber: big.NewInt(serial), Subject: pkix.Name{CommonName: "test"},
		NotBefore: time.Now().Add(-time.Hour), NotAfter: time.Now().Add(time.Hour),
		ExtKeyUsage: []x509.ExtKeyUsage{usage}, KeyUsage: x509.KeyUsageDigitalSignature,
		IPAddresses: []net.IP{net.ParseIP("127.0.0.1")},
	}
	der, err := x509.CreateCertificate(rand.Reader, tmpl, ca, &key.PublicKey, caKey)
	if err != nil {
		t.Fatal(err)
	}
	keyDER, _ := x509.MarshalECPrivateKey(key)
	return tls.Certificate{Certificate: [][]byte{der}, PrivateKey: key}, der, keyDER
}

// newPKI makes a CA, a server cert for 127.0.0.1 and a client cert, like the
// real deployment. The server requires a client certificate.
func newPKI(t *testing.T) *testPKI {
	dir := t.TempDir()
	ca, caKey, caDER := newCA(t, "test-ca")
	serverCert, _, _ := issue(t, ca, caKey, 2, x509.ExtKeyUsageServerAuth)
	_, clientDER, clientKey := issue(t, ca, caKey, 3, x509.ExtKeyUsageClientAuth)
	p := &testPKI{ca: filepath.Join(dir, "ca.crt"), cert: filepath.Join(dir, "client.crt"), key: filepath.Join(dir, "client.key")}
	writePEM(t, p.ca, "CERTIFICATE", caDER)
	writePEM(t, p.cert, "CERTIFICATE", clientDER)
	writePEM(t, p.key, "EC PRIVATE KEY", clientKey)
	pool := x509.NewCertPool()
	pool.AddCert(ca)
	p.server = &tls.Config{
		Certificates: []tls.Certificate{serverCert}, ClientCAs: pool,
		ClientAuth: tls.RequireAndVerifyClientCert, MinVersion: tls.VersionTLS12,
	}
	return p
}

// ---- fake upstream ----

// fakeUpstream behaves like bazel-remote (CAS, ByteStream, ActionCache,
// zstd) and can tamper with blobs it serves.
type fakeUpstream struct {
	rpb.UnimplementedContentAddressableStorageServer
	rpb.UnimplementedActionCacheServer
	rpb.UnimplementedCapabilitiesServer
	bpb.UnimplementedByteStreamServer

	addr string
	zstd bool

	mu     sync.Mutex
	blobs  map[digestKey][]byte
	ac     map[string]*rpb.ActionResult
	tamper func(k digestKey, data []byte) []byte // applied to served blobs (before compression)

	acCalls         atomic.Int64
	casCalls        atomic.Int64 // CAS and ByteStream calls of any kind
	casWriteCalls   atomic.Int64 // BatchUpdateBlobs and ByteStream Write
	compressedReads atomic.Int64
	compressedPuts  atomic.Int64
	interruptRead   atomic.Bool
}

func startFakeUpstream(t *testing.T, p *testPKI, useZstd bool) *fakeUpstream {
	t.Helper()
	f := &fakeUpstream{zstd: useZstd, blobs: map[digestKey][]byte{}, ac: map[string]*rpb.ActionResult{}}
	lis, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	srv := grpc.NewServer(grpc.Creds(credentials.NewTLS(p.server)), grpc.MaxRecvMsgSize(maxMessageSize))
	rpb.RegisterContentAddressableStorageServer(srv, f)
	rpb.RegisterActionCacheServer(srv, f)
	rpb.RegisterCapabilitiesServer(srv, f)
	bpb.RegisterByteStreamServer(srv, f)
	go srv.Serve(lis)
	t.Cleanup(srv.Stop)
	f.addr = "grpcs://" + lis.Addr().String()
	return f
}

func (f *fakeUpstream) put(data []byte) *rpb.Digest {
	d := digestOf(data)
	f.mu.Lock()
	f.blobs[keyOf(d)] = bytes.Clone(data)
	f.mu.Unlock()
	return d
}

func (f *fakeUpstream) has(d *rpb.Digest) bool {
	f.mu.Lock()
	defer f.mu.Unlock()
	_, ok := f.blobs[keyOf(d)]
	return ok
}

func (f *fakeUpstream) get(k digestKey) ([]byte, bool) {
	f.mu.Lock()
	defer f.mu.Unlock()
	data, ok := f.blobs[k]
	if ok && f.tamper != nil {
		data = f.tamper(k, bytes.Clone(data))
	}
	return data, ok
}

func (f *fakeUpstream) setTamper(fn func(k digestKey, data []byte) []byte) {
	f.mu.Lock()
	f.tamper = fn
	f.mu.Unlock()
}

func flipFirstByte(_ digestKey, data []byte) []byte {
	if len(data) > 0 {
		data[0] ^= 0x01
	}
	return data
}

func (f *fakeUpstream) GetCapabilities(context.Context, *rpb.GetCapabilitiesRequest) (*rpb.ServerCapabilities, error) {
	cc := &rpb.CacheCapabilities{DigestFunctions: []rpb.DigestFunction_Value{rpb.DigestFunction_SHA256}}
	if f.zstd {
		cc.SupportedCompressors = []rpb.Compressor_Value{rpb.Compressor_ZSTD}
		cc.SupportedBatchUpdateCompressors = []rpb.Compressor_Value{rpb.Compressor_ZSTD}
	}
	return &rpb.ServerCapabilities{CacheCapabilities: cc}, nil
}

func (f *fakeUpstream) FindMissingBlobs(_ context.Context, req *rpb.FindMissingBlobsRequest) (*rpb.FindMissingBlobsResponse, error) {
	f.casCalls.Add(1)
	resp := &rpb.FindMissingBlobsResponse{}
	for _, d := range req.BlobDigests {
		if !f.has(d) {
			resp.MissingBlobDigests = append(resp.MissingBlobDigests, d)
		}
	}
	return resp, nil
}

func decodeZstd(data []byte) ([]byte, error) {
	dec, _ := zstd.NewReader(nil)
	defer dec.Close()
	return dec.DecodeAll(data, nil)
}

func (f *fakeUpstream) store(d *rpb.Digest, data []byte) error {
	if got := digestOf(data); got.Hash != d.Hash || got.SizeBytes != d.SizeBytes {
		return status.Error(codes.InvalidArgument, "digest mismatch")
	}
	f.put(data)
	return nil
}

func (f *fakeUpstream) BatchUpdateBlobs(_ context.Context, req *rpb.BatchUpdateBlobsRequest) (*rpb.BatchUpdateBlobsResponse, error) {
	f.casCalls.Add(1)
	f.casWriteCalls.Add(1)
	resp := &rpb.BatchUpdateBlobsResponse{}
	for _, r := range req.Requests {
		data := r.Data
		if r.Compressor == rpb.Compressor_ZSTD {
			f.compressedPuts.Add(1)
			var err error
			if data, err = decodeZstd(data); err != nil {
				return nil, err
			}
		}
		st := status.Convert(f.store(r.Digest, data)).Proto()
		resp.Responses = append(resp.Responses, &rpb.BatchUpdateBlobsResponse_Response{Digest: r.Digest, Status: st})
	}
	return resp, nil
}

func (f *fakeUpstream) BatchReadBlobs(_ context.Context, req *rpb.BatchReadBlobsRequest) (*rpb.BatchReadBlobsResponse, error) {
	f.casCalls.Add(1)
	resp := &rpb.BatchReadBlobsResponse{}
	compress := f.zstd && len(req.AcceptableCompressors) > 0 && req.AcceptableCompressors[0] == rpb.Compressor_ZSTD
	for _, d := range req.Digests {
		data, ok := f.get(keyOf(d))
		r := &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: &spb.Status{}}
		switch {
		case !ok:
			r.Status = statusProto(codes.NotFound, "missing")
		case compress:
			f.compressedReads.Add(1)
			r.Data, r.Compressor = zstdBatch.EncodeAll(data, nil), rpb.Compressor_ZSTD
		default:
			r.Data = data
		}
		resp.Responses = append(resp.Responses, r)
	}
	return resp, nil
}

// fakeResource parses "[inst/][uploads/uuid/](blobs|compressed-blobs/zstd)/hash/size".
func fakeResource(name string) (d *rpb.Digest, compressed bool) {
	parts := strings.Split(name, "/")
	for i, p := range parts {
		if p == "blobs" || p == "compressed-blobs" {
			rest := parts[i+1:]
			if p == "compressed-blobs" {
				compressed, rest = true, rest[1:]
			}
			size, _ := strconv.ParseInt(rest[1], 10, 64)
			return &rpb.Digest{Hash: rest[0], SizeBytes: size}, compressed
		}
	}
	return nil, false
}

func (f *fakeUpstream) Read(req *bpb.ReadRequest, stream bpb.ByteStream_ReadServer) error {
	f.casCalls.Add(1)
	d, compressed := fakeResource(req.ResourceName)
	data, ok := f.get(keyOf(d))
	if !ok {
		return status.Error(codes.NotFound, "missing")
	}
	if compressed {
		f.compressedReads.Add(1)
		data = zstdBatch.EncodeAll(data, nil)
	}
	if f.interruptRead.Swap(false) {
		if err := stream.Send(&bpb.ReadResponse{Data: data[:len(data)/2]}); err != nil {
			return err
		}
		return status.Error(codes.Unavailable, "connection lost")
	}
	data = data[req.ReadOffset:]
	if req.ReadLimit > 0 && req.ReadLimit < int64(len(data)) {
		data = data[:req.ReadLimit]
	}
	for len(data) > 0 {
		n := min(len(data), 64<<10)
		if err := stream.Send(&bpb.ReadResponse{Data: data[:n]}); err != nil {
			return err
		}
		data = data[n:]
	}
	return nil
}

func (f *fakeUpstream) Write(stream bpb.ByteStream_WriteServer) error {
	f.casCalls.Add(1)
	f.casWriteCalls.Add(1)
	var buf bytes.Buffer
	var d *rpb.Digest
	var compressed bool
	for {
		req, err := stream.Recv()
		if err == io.EOF {
			return status.Error(codes.InvalidArgument, "no finish_write")
		}
		if err != nil {
			return err
		}
		if d == nil {
			d, compressed = fakeResource(req.ResourceName)
		}
		buf.Write(req.Data)
		if req.FinishWrite {
			break
		}
	}
	data := buf.Bytes()
	if compressed {
		f.compressedPuts.Add(1)
		var err error
		if data, err = decodeZstd(data); err != nil {
			return err
		}
	}
	if err := f.store(d, data); err != nil {
		return err
	}
	return stream.SendAndClose(&bpb.WriteResponse{CommittedSize: d.SizeBytes})
}

func acMapKey(instance string, d *rpb.Digest) string {
	return instance + "/" + d.GetHash() + "/" + strconv.FormatInt(d.GetSizeBytes(), 10)
}

func (f *fakeUpstream) GetActionResult(_ context.Context, req *rpb.GetActionResultRequest) (*rpb.ActionResult, error) {
	f.acCalls.Add(1)
	f.mu.Lock()
	defer f.mu.Unlock()
	if ar, ok := f.ac[acMapKey(req.InstanceName, req.ActionDigest)]; ok {
		return ar, nil
	}
	return nil, status.Error(codes.NotFound, "no such action")
}

func (f *fakeUpstream) UpdateActionResult(_ context.Context, req *rpb.UpdateActionResultRequest) (*rpb.ActionResult, error) {
	f.acCalls.Add(1)
	f.mu.Lock()
	defer f.mu.Unlock()
	f.ac[acMapKey(req.InstanceName, req.ActionDigest)] = req.ActionResult
	return req.ActionResult, nil
}

// ---- running the proxy ----

func upstreamFor(f *fakeUpstream, p *testPKI) upstreamFlags {
	return upstreamFlags{addr: f.addr, caFile: p.ca, certFile: p.cert, keyFile: p.key, conns: 2}
}

type proxyRun struct {
	conn    *grpc.ClientConn
	ctlFile string
	done    chan struct{} // closed when runServe returned; err is then set
	err     error
}

func (r *proxyRun) cas() rpb.ContentAddressableStorageClient {
	return rpb.NewContentAddressableStorageClient(r.conn)
}
func (r *proxyRun) bs() bpb.ByteStreamClient  { return bpb.NewByteStreamClient(r.conn) }
func (r *proxyRun) ac() rpb.ActionCacheClient { return rpb.NewActionCacheClient(r.conn) }

func (r *proxyRun) stats(t *testing.T) map[string]int64 {
	t.Helper()
	info := readControl(t, r.ctlFile)
	req, _ := newAuthedRequest("GET", "http://"+info.Addr+"/stats", info.Token)
	resp, err := httpClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	defer resp.Body.Close()
	var m map[string]int64
	if err := json.NewDecoder(resp.Body).Decode(&m); err != nil {
		t.Fatal(err)
	}
	return m
}

// stop shuts serve down through the control endpoint, like CI does.
func (r *proxyRun) stop(t *testing.T) *shutdownReply {
	t.Helper()
	reply, err := requestShutdown(r.ctlFile, time.Minute)
	if err != nil {
		t.Fatal(err)
	}
	<-r.done
	if r.err != nil {
		t.Fatalf("runServe: %v", r.err)
	}
	return reply
}

// startProxy runs serve in-process, by default on a random loopback port.
func startProxy(t *testing.T, cfg serveConfig) *proxyRun {
	t.Helper()
	if cfg.listen == "" {
		cfg.listen = "127.0.0.1:0"
	}
	cfg.controlAddr = "127.0.0.1:0"
	cfg.controlFile = filepath.Join(t.TempDir(), "control.json")
	if cfg.memMiB == 0 {
		cfg.memMiB = 256
	}
	if cfg.grace == 0 {
		cfg.grace = 5 * time.Second
	}
	ctx, cancel := context.WithCancel(context.Background())
	r := &proxyRun{ctlFile: cfg.controlFile, done: make(chan struct{})}
	go func() { r.err = runServe(ctx, cfg); close(r.done) }()
	deadline := time.Now().Add(20 * time.Second)
	for {
		if _, err := os.Stat(cfg.controlFile); err == nil {
			break
		}
		select {
		case <-r.done:
			t.Fatalf("serve exited early: %v", r.err)
		case <-time.After(10 * time.Millisecond):
		}
		if time.Now().After(deadline) {
			t.Fatal("serve did not become ready")
		}
	}
	info := readControl(t, cfg.controlFile)
	conn, err := grpc.NewClient(info.REAPI, grpc.WithTransportCredentials(insecure.NewCredentials()),
		grpc.WithDefaultCallOptions(grpc.MaxCallRecvMsgSize(maxMessageSize)))
	if err != nil {
		t.Fatal(err)
	}
	r.conn = conn
	t.Cleanup(func() {
		conn.Close()
		cancel()
		select {
		case <-r.done:
		case <-time.After(10 * time.Second):
		}
	})
	return r
}

func readControl(t *testing.T, path string) controlInfo {
	t.Helper()
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	var info controlInfo
	if err := json.Unmarshal(data, &info); err != nil {
		t.Fatal(err)
	}
	return info
}

func randomBlob(t *testing.T, n int) []byte {
	t.Helper()
	b := make([]byte, n)
	rand.Read(b)
	return b
}

// readAll reads a ByteStream resource and returns the bytes received before
// any error, so tests can assert that nothing leaked.
func readAll(ctx context.Context, c bpb.ByteStreamClient, req *bpb.ReadRequest) ([]byte, error) {
	stream, err := c.Read(ctx, req)
	if err != nil {
		return nil, err
	}
	var got []byte
	for {
		resp, err := stream.Recv()
		if err == io.EOF {
			return got, nil
		}
		if err != nil {
			return got, err
		}
		got = append(got, resp.Data...)
	}
}

// writeBlob uploads data through the proxy's ByteStream Write in 256 KiB pieces.
func writeBlob(ctx context.Context, c bpb.ByteStreamClient, instance string, data []byte) (*rpb.Digest, error) {
	d := digestOf(data)
	stream, err := c.Write(ctx)
	if err != nil {
		return nil, err
	}
	name := writeResource(instance, d, rpb.Compressor_IDENTITY)
	off := 0
	for first := true; first || off < len(data); first = false {
		n := min(len(data)-off, 256<<10)
		req := &bpb.WriteRequest{WriteOffset: int64(off), Data: data[off : off+n], FinishWrite: off+n == len(data)}
		if first {
			req.ResourceName = name
		}
		if err := stream.Send(req); err != nil {
			break
		}
		off += n
	}
	_, err = stream.CloseAndRecv()
	return d, err
}

var httpClient = &http.Client{Timeout: 30 * time.Second}

func newAuthedRequest(method, url, token string) (*http.Request, error) {
	req, err := http.NewRequest(method, url, nil)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Authorization", "Bearer "+token)
	return req, nil
}
