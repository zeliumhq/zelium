package main

import (
	"context"
	"crypto/tls"
	"crypto/x509"
	"errors"
	"flag"
	"fmt"
	"log"
	"net"
	"os"
	"slices"
	"strings"
	"sync/atomic"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	"google.golang.org/grpc"
	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/keepalive"
)

// maxMessageSize bounds every gRPC message in both directions. Large blobs
// travel as ByteStream chunks, so this only has to fit batch calls.
const maxMessageSize = 64 << 20

// upstreamFlags configures the mTLS connection to the untrusted cache server.
type upstreamFlags struct {
	addr       string
	caFile     string
	certFile   string
	keyFile    string
	serverName string
	conns      int
}

func (f *upstreamFlags) register(fs *flag.FlagSet) {
	fs.StringVar(&f.addr, "upstream", "", "upstream cache, grpcs://host:port (TLS is mandatory)")
	fs.StringVar(&f.caFile, "upstream-ca", "", "PEM CA certificate(s) that must have signed the upstream server certificate (no system roots)")
	fs.StringVar(&f.certFile, "upstream-cert", "", "PEM client certificate for mTLS")
	fs.StringVar(&f.keyFile, "upstream-key", "", "PEM client key for mTLS")
	fs.StringVar(&f.serverName, "upstream-server-name", "", "name to verify in the server certificate (default: host of -upstream)")
	fs.IntVar(&f.conns, "upstream-conns", 8, "HTTP/2 connections to upstream (spreads siso's concurrent streams)")
}

// upstream is a pool of mTLS connections to the cache server plus what it
// advertised about compression. Nothing it returns is trusted.
type upstream struct {
	conns []*grpc.ClientConn
	next  atomic.Uint64

	zstd      bool // ByteStream compressed-blobs/zstd
	batchZstd bool // BatchUpdateBlobs with ZSTD
}

func dialUpstream(ctx context.Context, f upstreamFlags) (*upstream, error) {
	host, ok := strings.CutPrefix(f.addr, "grpcs://")
	if !ok || host == "" {
		return nil, fmt.Errorf("-upstream must be grpcs://host:port, got %q", f.addr)
	}
	if f.caFile == "" || f.certFile == "" || f.keyFile == "" {
		return nil, errors.New("-upstream-ca, -upstream-cert and -upstream-key are all required")
	}
	serverName := f.serverName
	if serverName == "" {
		h, _, err := net.SplitHostPort(host)
		if err != nil {
			return nil, fmt.Errorf("-upstream: %w", err)
		}
		serverName = h
	}
	caPEM, err := os.ReadFile(f.caFile)
	if err != nil {
		return nil, err
	}
	roots := x509.NewCertPool()
	if !roots.AppendCertsFromPEM(caPEM) {
		return nil, fmt.Errorf("no certificates in %s", f.caFile)
	}
	cert, err := tls.LoadX509KeyPair(f.certFile, f.keyFile)
	if err != nil {
		return nil, fmt.Errorf("client certificate: %w", err)
	}
	tlsConfig := &tls.Config{
		MinVersion:   tls.VersionTLS12,
		RootCAs:      roots, // pinned: only our CA, never the system store
		Certificates: []tls.Certificate{cert},
		ServerName:   serverName,
	}
	opts := []grpc.DialOption{
		grpc.WithTransportCredentials(credentials.NewTLS(tlsConfig)),
		grpc.WithKeepaliveParams(keepalive.ClientParameters{Time: 30 * time.Second, Timeout: 20 * time.Second}),
		grpc.WithDefaultCallOptions(grpc.MaxCallRecvMsgSize(maxMessageSize), grpc.MaxCallSendMsgSize(maxMessageSize)),
	}
	u := &upstream{}
	for range max(f.conns, 1) {
		cc, err := grpc.NewClient("dns:///"+host, opts...)
		if err != nil {
			u.close()
			return nil, err
		}
		u.conns = append(u.conns, cc)
	}
	u.probe(ctx)
	return u, nil
}

// probe asks upstream which compressors it accepts. Failure is not fatal:
// identity always works, and an unreachable upstream just means cache misses.
func (u *upstream) probe(ctx context.Context) {
	ctx, cancel := context.WithTimeout(ctx, 15*time.Second)
	defer cancel()
	caps, err := rpb.NewCapabilitiesClient(u.conn()).GetCapabilities(ctx, &rpb.GetCapabilitiesRequest{})
	if err != nil {
		log.Printf("upstream capabilities unavailable, using uncompressed transfers: %v", err)
		return
	}
	cc := caps.GetCacheCapabilities()
	u.zstd = slices.Contains(cc.GetSupportedCompressors(), rpb.Compressor_ZSTD)
	u.batchZstd = slices.Contains(cc.GetSupportedBatchUpdateCompressors(), rpb.Compressor_ZSTD)
	log.Printf("upstream: zstd bytestream=%t batch=%t", u.zstd, u.batchZstd)
}

func (u *upstream) conn() *grpc.ClientConn {
	return u.conns[u.next.Add(1)%uint64(len(u.conns))]
}

func (u *upstream) cas() rpb.ContentAddressableStorageClient {
	return rpb.NewContentAddressableStorageClient(u.conn())
}

func (u *upstream) bytestream() bpb.ByteStreamClient { return bpb.NewByteStreamClient(u.conn()) }

// actionCache is only used by push-manifest/pull-manifest for the reserved
// manifest pointer. serve never calls it.
func (u *upstream) actionCache() rpb.ActionCacheClient { return rpb.NewActionCacheClient(u.conn()) }

func (u *upstream) close() {
	for _, cc := range u.conns {
		cc.Close()
	}
}
