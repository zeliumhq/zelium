package main

import (
	"context"
	"crypto/tls"
	"crypto/x509"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"regexp"
	"slices"
	"strings"
	"sync/atomic"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	"google.golang.org/grpc"
	"google.golang.org/grpc/connectivity"
	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/keepalive"
	"google.golang.org/grpc/metadata"
	"google.golang.org/grpc/status"
)

// maxMessageSize bounds every gRPC message in both directions. Large blobs
// travel as ByteStream chunks, so this only has to fit batch calls.
const maxMessageSize = 64 << 20

// Deadlines for upstream calls whose caller set none (siso's own deadline
// reaches upstream through the incoming context). They keep a stalled server
// from holding a siso request forever.
const (
	upstreamUnaryTimeout = 5 * time.Minute
	// A blob transfer gets upstreamTransferBase plus one second per
	// upstreamTransferRate bytes, capped at upstreamTransferMax.
	upstreamTransferBase = 2 * time.Minute
	upstreamTransferRate = 1 << 20
	upstreamTransferMax  = 2 * time.Hour
)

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
	fs.StringVar(&f.addr, "upstream", "", "upstream cache, grpcs://host:port (TLS 1.3 is mandatory; never logged)")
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

// dialUpstream connects to the cache server. Its address is kept out of every
// log line and error (see redactor): CI logs are public, and the address is a
// secret there.
func dialUpstream(ctx context.Context, f upstreamFlags) (*upstream, error) {
	host, ok := strings.CutPrefix(f.addr, "grpcs://")
	if !ok || host == "" {
		return nil, errors.New("-upstream must be grpcs://host:port")
	}
	if f.caFile == "" || f.certFile == "" || f.keyFile == "" {
		return nil, errors.New("-upstream-ca, -upstream-cert and -upstream-key are all required")
	}
	hostOnly, _, err := net.SplitHostPort(host)
	if err != nil || hostOnly == "" {
		return nil, errors.New("-upstream must be grpcs://host:port")
	}
	serverName := f.serverName
	if serverName == "" {
		serverName = hostOnly
	}
	red := newRedactor(host, hostOnly, serverName)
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
		MinVersion:   tls.VersionTLS13, // the server speaks 1.3 only
		RootCAs:      roots,            // pinned: only our CA, never the system store
		Certificates: []tls.Certificate{cert},
		ServerName:   serverName,
	}
	opts := []grpc.DialOption{
		grpc.WithTransportCredentials(credentials.NewTLS(tlsConfig)),
		grpc.WithKeepaliveParams(keepalive.ClientParameters{Time: 30 * time.Second, Timeout: 20 * time.Second}),
		grpc.WithDefaultCallOptions(grpc.MaxCallRecvMsgSize(maxMessageSize), grpc.MaxCallSendMsgSize(maxMessageSize)),
		grpc.WithChainUnaryInterceptor(unaryDeadline, red.unary),
		grpc.WithChainStreamInterceptor(red.stream),
	}
	u := &upstream{}
	for range max(f.conns, 1) {
		cc, err := grpc.NewClient("dns:///"+host, opts...)
		if err != nil {
			u.close()
			return nil, red.err(err)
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
	// Keep opening idle connections, but avoid sending every nth request
	// to a connection that is backing off while another is ready.
	i := int(u.next.Add(1) % uint64(len(u.conns)))
	cc := u.conns[i]
	if cc.GetState() == connectivity.TransientFailure {
		for j := 1; j < len(u.conns); j++ {
			candidate := u.conns[(i+j)%len(u.conns)]
			if candidate.GetState() == connectivity.Ready {
				return candidate
			}
		}
	}
	return cc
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

// unaryDeadline gives an upstream unary call upstreamUnaryTimeout unless its
// context already has a deadline.
func unaryDeadline(ctx context.Context, method string, req, reply any, cc *grpc.ClientConn, invoker grpc.UnaryInvoker, opts ...grpc.CallOption) error {
	if _, ok := ctx.Deadline(); !ok {
		var cancel context.CancelFunc
		ctx, cancel = context.WithTimeout(ctx, upstreamUnaryTimeout)
		defer cancel()
	}
	return invoker(ctx, method, req, reply, cc, opts...)
}

// withTransferDeadline bounds one streamed transfer of a blob of size bytes,
// unless ctx already has a deadline. The caller must call cancel.
func withTransferDeadline(ctx context.Context, size int64) (context.Context, context.CancelFunc) {
	if _, ok := ctx.Deadline(); ok {
		return context.WithCancel(ctx)
	}
	return context.WithTimeout(ctx, transferTimeout(size))
}

func transferTimeout(size int64) time.Duration {
	secs := max(size, 0) / upstreamTransferRate
	if secs >= int64(upstreamTransferMax/time.Second) {
		return upstreamTransferMax
	}
	return min(upstreamTransferBase+time.Duration(secs)*time.Second, upstreamTransferMax)
}

// ---- keeping the upstream address out of logs ----

var (
	ipv4Literal = regexp.MustCompile(`\b\d{1,3}(?:\.\d{1,3}){3}(?::\d{1,5})?\b`)
	// Candidates only; a match is redacted if it parses as an IPv6 address.
	ipv6Literal = regexp.MustCompile(`\[?(?i:[0-9a-f]{0,4}:){2,7}[0-9a-f]{0,4}(?:%[\w.-]+)?\]?(?::\d{1,5})?`)
	ipv6Port    = regexp.MustCompile(`:\d{1,5}$`)
)

// redactor rewrites errors from upstream calls so they never carry the
// server's name, address or port: gRPC puts the dialed address into
// connection errors ("dial tcp 203.0.113.7:443: connect: ..."), and those
// reach the log and siso.
type redactor struct {
	names []string // longest first
}

func newRedactor(names ...string) *redactor {
	r := &redactor{}
	for _, n := range names {
		if n != "" && !slices.Contains(r.names, n) {
			r.names = append(r.names, n)
		}
	}
	slices.SortFunc(r.names, func(a, b string) int { return len(b) - len(a) })
	return r
}

func (r *redactor) text(s string) string {
	for _, n := range r.names {
		s = strings.ReplaceAll(s, n, "<upstream>")
	}
	s = ipv4Literal.ReplaceAllString(s, "<addr>")
	return ipv6Literal.ReplaceAllStringFunc(s, func(m string) string {
		// The match may carry a port or the colon of "addr: message".
		for _, ip := range []string{m, ipv6Port.ReplaceAllString(m, ""), strings.TrimSuffix(m, ":")} {
			if isIPLiteral(ip) {
				return "<addr>" + m[len(ip):]
			}
		}
		return m
	})
}

// isIPLiteral reports whether s is an IP, optionally as "[ip]", "[ip]:port"
// or with a zone.
func isIPLiteral(s string) bool {
	s = strings.TrimPrefix(s, "[")
	if i := strings.IndexByte(s, ']'); i >= 0 {
		s = s[:i]
	}
	if i := strings.IndexByte(s, '%'); i >= 0 {
		s = s[:i]
	}
	return net.ParseIP(s) != nil
}

// err returns err with a redacted message, keeping its gRPC code, io.EOF and
// context errors as they are.
func (r *redactor) err(err error) error {
	if err == nil || err == io.EOF || errors.Is(err, context.Canceled) || errors.Is(err, context.DeadlineExceeded) {
		return err
	}
	if st, ok := status.FromError(err); ok {
		msg := r.text(st.Message())
		if msg == st.Message() {
			return err
		}
		p := st.Proto()
		p.Message = msg
		return status.ErrorProto(p)
	}
	if msg := r.text(err.Error()); msg != err.Error() {
		return errors.New(msg)
	}
	return err
}

func (r *redactor) unary(ctx context.Context, method string, req, reply any, cc *grpc.ClientConn, invoker grpc.UnaryInvoker, opts ...grpc.CallOption) error {
	return r.err(invoker(ctx, method, req, reply, cc, opts...))
}

func (r *redactor) stream(ctx context.Context, desc *grpc.StreamDesc, cc *grpc.ClientConn, method string, streamer grpc.Streamer, opts ...grpc.CallOption) (grpc.ClientStream, error) {
	cs, err := streamer(ctx, desc, cc, method, opts...)
	if err != nil {
		return nil, r.err(err)
	}
	return &redactedStream{ClientStream: cs, r: r}, nil
}

type redactedStream struct {
	grpc.ClientStream
	r *redactor
}

func (s *redactedStream) SendMsg(m any) error { return s.r.err(s.ClientStream.SendMsg(m)) }
func (s *redactedStream) RecvMsg(m any) error { return s.r.err(s.ClientStream.RecvMsg(m)) }
func (s *redactedStream) CloseSend() error    { return s.r.err(s.ClientStream.CloseSend()) }
func (s *redactedStream) Header() (metadata.MD, error) {
	md, err := s.ClientStream.Header()
	return md, s.r.err(err)
}
