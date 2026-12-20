package main

import (
	"context"
	"crypto/rand"
	"crypto/subtle"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"strings"
	"sync"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	"google.golang.org/grpc"
	"google.golang.org/grpc/keepalive"
)

type serveConfig struct {
	listen         string
	allowPrivate   bool // -allow-private-listen
	upstream       upstreamFlags
	loadAC         stringList
	loadACSlot     slotFiles // -load-ac-slot SLOT=PATH
	expectedSlot   string
	allowWrite     bool
	saveAC         string
	summaryOut     string
	maxACEntries   int
	verifyCASOnHit bool
	controlFile    string
	controlAddr    string
	memMiB         int64
	spoolDir       string
	grace          time.Duration
}

func parseServeFlags(args []string) (serveConfig, error) {
	var c serveConfig
	fs := flag.NewFlagSet("serve", flag.ContinueOnError)
	fs.StringVar(&c.listen, "listen", "127.0.0.1:9092", "address for siso (plain gRPC, no auth: loopback only, see -allow-private-listen)")
	fs.BoolVar(&c.allowPrivate, "allow-private-listen", false, "also allow -listen on a private (RFC 1918, fc00::/7) or link-local IP, e.g. a Docker bridge; never 0.0.0.0 or a public IP")
	c.upstream.register(fs)
	fs.Var(&c.loadAC, "load-ac", "attested manifest to load into the local action cache (repeatable)")
	fs.Var(&c.loadACSlot, "load-ac-slot", "SLOT=PATH: an attested manifest of SLOT, which is -expected-slot or -expected-slot followed by '.' and more, to load as well; it must carry SLOT (repeatable)")
	fs.StringVar(&c.expectedSlot, "expected-slot", "", "slot every -load-ac manifest must carry; also stamped into -save-ac")
	fs.BoolVar(&c.allowWrite, "allow-write", false, "accept CAS uploads (sent upstream) and UpdateActionResult (local action cache) from siso; without it both are refused")
	fs.StringVar(&c.saveAC, "save-ac", "", "on shutdown, write the merged action cache manifest here")
	fs.StringVar(&c.summaryOut, "summary-out", "", "on shutdown, append a Markdown summary here (e.g. $GITHUB_STEP_SUMMARY)")
	fs.IntVar(&c.maxACEntries, "max-ac-entries", 250000, "cap for -save-ac, least recently used entries go first (0: no cap)")
	fs.BoolVar(&c.verifyCASOnHit, "verify-cas-on-hit", false, "report an action cache hit only if upstream still has its outputs (one FindMissingBlobs per hit)")
	fs.StringVar(&c.controlFile, "control-file", "", "enable the loopback control endpoint and write its address and token here (for `stop`)")
	fs.StringVar(&c.controlAddr, "control-addr", "127.0.0.1:0", "loopback address of the control endpoint")
	fs.Int64Var(&c.memMiB, "mem-budget-mib", 1024, "RAM for blobs in flight; beyond it blobs spool to temp files")
	fs.StringVar(&c.spoolDir, "spool-dir", "", "directory for spooled blobs (default: system temp dir)")
	fs.DurationVar(&c.grace, "grace", 30*time.Second, "on shutdown, how long in-flight RPCs may take before they are cut")
	if err := fs.Parse(args); err != nil {
		return c, err
	}
	if fs.NArg() > 0 {
		return c, fmt.Errorf("serve: unexpected arguments %q", fs.Args())
	}
	if c.expectedSlot != "" {
		if err := validSlot(c.expectedSlot); err != nil {
			return c, err
		}
	}
	if (c.saveAC != "" || len(c.loadAC) > 0 || len(c.loadACSlot) > 0) && c.expectedSlot == "" {
		return c, errors.New("serve: -load-ac, -load-ac-slot and -save-ac need -expected-slot")
	}
	for _, sf := range c.loadACSlot {
		if !inSlotFamily(sf.slot, c.expectedSlot) {
			return c, fmt.Errorf("serve: -load-ac-slot %s: not %q or a slot under it (%q)", sf.slot, c.expectedSlot, c.expectedSlot+".…")
		}
	}
	if err := checkListen(c.listen, c.allowPrivate); err != nil {
		return c, fmt.Errorf("serve: -listen: %w", err)
	}
	if err := requireLoopback(c.controlAddr); err != nil {
		return c, fmt.Errorf("serve: -control-addr: %w", err)
	}
	return c, nil
}

type loadedManifest struct {
	path, sha256, slot string
	entries            int
}

// runServe serves until ctx is done, the control endpoint asks to stop, or
// the server fails; then it saves the action cache and the summary.
func runServe(ctx context.Context, cfg serveConfig) error {
	start := time.Now()
	st := &stats{}
	ac := newActionCache(cfg.allowWrite, st)

	var loaded []loadedManifest
	for _, path := range cfg.loadAC {
		m, sum, err := readManifest(path)
		if err != nil {
			return fmt.Errorf("-load-ac %s: %w", path, err)
		}
		if m.Slot != cfg.expectedSlot {
			return fmt.Errorf("-load-ac %s: manifest is for slot %q, not %q: refusing cross-slot replay", path, m.Slot, cfg.expectedSlot)
		}
		if err := ac.load(m); err != nil {
			return fmt.Errorf("-load-ac %s: %w", path, err)
		}
		loaded = append(loaded, loadedManifest{path, sum, m.Slot, len(m.Entries)})
		log.Printf("loaded %s: slot %q, %s, sha256 %s", path, m.Slot, entries(len(m.Entries)), sum)
	}
	// Manifests of other slots of the same family (a cache warm-up's, say): each must carry the
	// slot CI pulled and verified it as, which must lie under -expected-slot.
	for _, sf := range cfg.loadACSlot {
		if !inSlotFamily(sf.slot, cfg.expectedSlot) {
			return fmt.Errorf("-load-ac-slot %s: not %q or a slot under it", sf.slot, cfg.expectedSlot)
		}
		m, sum, err := readManifest(sf.path)
		if err != nil {
			return fmt.Errorf("-load-ac-slot %s=%s: %w", sf.slot, sf.path, err)
		}
		if m.Slot != sf.slot {
			return fmt.Errorf("-load-ac-slot %s=%s: manifest is for slot %q, not %q: refusing cross-slot replay", sf.slot, sf.path, m.Slot, sf.slot)
		}
		if err := ac.load(m); err != nil {
			return fmt.Errorf("-load-ac-slot %s=%s: %w", sf.slot, sf.path, err)
		}
		loaded = append(loaded, loadedManifest{sf.path, sum, m.Slot, len(m.Entries)})
		log.Printf("loaded %s: slot %q, %s, sha256 %s", sf.path, m.Slot, entries(len(m.Entries)), sum)
	}

	if err := checkListen(cfg.listen, cfg.allowPrivate); err != nil {
		return fmt.Errorf("-listen: %w", err)
	}
	up, err := dialUpstream(ctx, cfg.upstream)
	if err != nil {
		return err
	}
	defer up.close()
	blobs := newBlobStore(up, st, cfg.memMiB<<20, cfg.spoolDir)
	// Windows Siso mixes BatchReadBlobs and ByteStream for related outputs.
	// Prefetching the whole group on a stream can download an object again
	// even when the client has already requested it in a batch.
	if !strings.HasPrefix(cfg.expectedSlot, "win-") {
		ac.rememberOutputs = blobs.rememberOutputs
	}
	if cfg.verifyCASOnHit {
		ac.presentUpstream = func(ctx context.Context, instance string, ds []*rpb.Digest) bool {
			missing, err := blobs.findMissing(ctx, instance, ds)
			return err == nil && len(missing) == 0
		}
	}

	lis, err := net.Listen("tcp", cfg.listen)
	if err != nil {
		return err
	}
	srv := newGRPCServer(blobs, ac, cfg.allowWrite)
	serveErr := make(chan error, 1)
	go func() { serveErr <- srv.Serve(lis) }()

	ctl, err := startControl(cfg.controlAddr, cfg.controlFile, lis.Addr().String(), st)
	if err != nil {
		srv.Stop()
		return err
	}
	// The upstream address stays out of the log: CI logs are public.
	log.Printf("serving REAPI on %s for siso; verified action cache: %s; writes allowed: %t",
		lis.Addr(), entries(ac.len()), cfg.allowWrite)
	if !isLoopbackAddr(lis.Addr()) {
		what := "read the cache"
		if cfg.allowWrite {
			what = "read and write the cache"
		}
		log.Printf("WARNING: REAPI listens on non-loopback %s: every host that can reach it can %s", lis.Addr(), what)
	}

	select {
	case <-ctx.Done():
		log.Print("shutting down: signal")
	case <-ctl.stopRequested():
		log.Print("shutting down: control request")
	case err := <-serveErr:
		log.Printf("shutting down: server failed: %v", err)
	}
	stopGRPC(srv, cfg.grace)
	result := finish(cfg, ac, st, loaded, time.Since(start))
	ctl.close(result)
	return result
}

func newGRPCServer(blobs *blobStore, ac *actionCache, allowWrite bool) *grpc.Server {
	srv := grpc.NewServer(
		grpc.MaxRecvMsgSize(maxMessageSize),
		grpc.MaxSendMsgSize(maxMessageSize),
		grpc.MaxConcurrentStreams(4096),
		// siso pings every 30 s; grpc-go's default policy (5 min) would
		// answer that with GOAWAY too_many_pings.
		grpc.KeepaliveEnforcementPolicy(keepalive.EnforcementPolicy{MinTime: 10 * time.Second, PermitWithoutStream: true}),
	)
	rpb.RegisterCapabilitiesServer(srv, &capabilitiesService{allowWrite: allowWrite})
	rpb.RegisterContentAddressableStorageServer(srv, &casService{blobs: blobs, allowWrite: allowWrite})
	rpb.RegisterActionCacheServer(srv, ac)
	bpb.RegisterByteStreamServer(srv, &byteStreamService{blobs: blobs, allowWrite: allowWrite})
	return srv
}

func stopGRPC(srv *grpc.Server, grace time.Duration) {
	done := make(chan struct{})
	go func() { srv.GracefulStop(); close(done) }()
	select {
	case <-done:
	case <-time.After(grace):
		log.Printf("in-flight RPCs still running after %s, cutting them", grace)
		srv.Stop()
		<-done
	}
}

// finish saves the action cache and appends the summary.
func finish(cfg serveConfig, ac *actionCache, st *stats, loaded []loadedManifest, uptime time.Duration) error {
	var errs []error
	var saved *savedManifest
	if cfg.saveAC != "" {
		m, dropped := ac.snapshot(cfg.maxACEntries)
		m.Slot = cfg.expectedSlot
		m.CreatedUnix = time.Now().Unix()
		data, err := encodeManifest(m)
		if err == nil {
			err = writeFileAtomic(cfg.saveAC, data, 0o644)
		}
		if err != nil {
			errs = append(errs, fmt.Errorf("-save-ac: %w", err))
		} else {
			saved = &savedManifest{path: cfg.saveAC, sha256: digestOf(data).Hash, size: len(data), entries: len(m.Entries), dropped: dropped, generation: m.Generation}
			log.Printf("saved %s: %s (%d dropped by -max-ac-entries), %d bytes, sha256 %s", saved.path, entries(saved.entries), dropped, saved.size, saved.sha256)
		}
	}
	if cfg.summaryOut != "" {
		md := renderSummary(cfg.expectedSlot, loaded, saved, st, cfg.maxACEntries, uptime)
		if err := appendFile(cfg.summaryOut, md); err != nil {
			errs = append(errs, fmt.Errorf("-summary-out: %w", err))
		}
	}
	b, _ := json.Marshal(st.values())
	log.Printf("final stats: %s", b)
	return errors.Join(errs...)
}

func appendFile(path, s string) error {
	f, err := os.OpenFile(path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o644)
	if err != nil {
		return err
	}
	_, err = io.WriteString(f, s)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return err
}

// requireLoopback refuses non-loopback addresses: neither the REAPI endpoint
// nor the control endpoint authenticates its callers beyond that. The control
// endpoint is always held to it.
func requireLoopback(addr string) error {
	host, _, err := net.SplitHostPort(addr)
	if err != nil {
		return err
	}
	if host == "localhost" {
		return nil
	}
	if ip := net.ParseIP(host); ip == nil || !ip.IsLoopback() {
		return fmt.Errorf("%q is not a loopback address", addr)
	}
	return nil
}

// checkListen validates the REAPI -listen address: loopback, or with
// allowPrivate also an IP literal in a private or link-local range, so siso in
// a Docker container without --network=host can reach serve on the bridge
// (e.g. 172.17.0.1). Host names, the unspecified address (0.0.0.0, ::, or an
// empty host) and public IPs are always refused.
func checkListen(addr string, allowPrivate bool) error {
	if !allowPrivate {
		return requireLoopback(addr)
	}
	if requireLoopback(addr) == nil {
		return nil
	}
	host, _, err := net.SplitHostPort(addr)
	if err != nil {
		return err
	}
	ip := net.ParseIP(host)
	if ip == nil || !(ip.IsPrivate() || ip.IsLinkLocalUnicast()) {
		return fmt.Errorf("%q is neither loopback nor a private or link-local IP", addr)
	}
	return nil
}

func isLoopbackAddr(a net.Addr) bool {
	ta, ok := a.(*net.TCPAddr)
	return ok && ta.IP.IsLoopback()
}

// ---- control endpoint ----
//
// A loopback HTTP endpoint so CI can stop serve cleanly on every OS (Windows
// has no SIGTERM for background processes). serve writes its address and a
// random bearer token to -control-file; `stop` reads it and POSTs /shutdown,
// which answers once the manifest and summary are written.

type controlInfo struct {
	Addr  string `json:"addr"`  // control endpoint
	Token string `json:"token"` // bearer token for it
	REAPI string `json:"reapi"` // where siso should connect (useful with -listen 127.0.0.1:0)
	PID   int    `json:"pid"`
}

type shutdownReply struct {
	OK    bool             `json:"ok"`
	Error string           `json:"error,omitempty"`
	Stats map[string]int64 `json:"stats"`
}

type control struct {
	srv   *http.Server
	file  string
	stats *stats
	stopc chan struct{}
	once  sync.Once
	done  chan struct{}
	err   error // set before done is closed
}

func startControl(addr, file, reapiAddr string, st *stats) (*control, error) {
	if file == "" {
		return nil, nil
	}
	if err := requireLoopback(addr); err != nil {
		return nil, fmt.Errorf("-control-addr: %w", err)
	}
	lis, err := net.Listen("tcp", addr)
	if err != nil {
		return nil, err
	}
	var tok [32]byte
	rand.Read(tok[:])
	token := hex.EncodeToString(tok[:])
	c := &control{file: file, stats: st, stopc: make(chan struct{}), done: make(chan struct{})}
	auth := func(h http.HandlerFunc) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			if subtle.ConstantTimeCompare([]byte(r.Header.Get("Authorization")), []byte("Bearer "+token)) != 1 {
				http.Error(w, "unauthorized", http.StatusUnauthorized)
				return
			}
			h(w, r)
		}
	}
	mux := http.NewServeMux()
	mux.HandleFunc("POST /shutdown", auth(c.shutdown))
	mux.HandleFunc("GET /stats", auth(func(w http.ResponseWriter, _ *http.Request) {
		writeJSON(w, st.values())
	}))
	c.srv = &http.Server{Handler: mux, ReadHeaderTimeout: 10 * time.Second}
	go c.srv.Serve(lis)

	info, _ := json.Marshal(controlInfo{Addr: lis.Addr().String(), Token: token, REAPI: reapiAddr, PID: os.Getpid()})
	if err := writeFileAtomic(file, info, 0o600); err != nil {
		c.srv.Close()
		return nil, fmt.Errorf("-control-file: %w", err)
	}
	return c, nil
}

func (c *control) stopRequested() <-chan struct{} {
	if c == nil {
		return nil
	}
	return c.stopc
}

func (c *control) shutdown(w http.ResponseWriter, r *http.Request) {
	c.once.Do(func() { close(c.stopc) })
	select {
	case <-c.done:
	case <-r.Context().Done():
		return
	}
	reply := shutdownReply{OK: c.err == nil, Stats: c.stats.values()}
	if c.err != nil {
		reply.Error = c.err.Error()
	}
	writeJSON(w, reply)
}

// close reports the shutdown result to a waiting /shutdown request, then
// stops the endpoint and removes the control file.
func (c *control) close(result error) {
	if c == nil {
		return
	}
	c.err = result
	close(c.done)
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	c.srv.Shutdown(ctx)
	os.Remove(c.file)
}

func writeJSON(w http.ResponseWriter, v any) {
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(v)
}

// cmdStop asks a running serve to shut down and waits for its result.
func cmdStop(args []string, stdout io.Writer) int {
	fs := flag.NewFlagSet("stop", flag.ContinueOnError)
	file := fs.String("control-file", "", "control file written by serve -control-file")
	timeout := fs.Duration("timeout", 10*time.Minute, "how long to wait for serve to save and exit")
	if err := fs.Parse(args); err != nil {
		return usageError(err)
	}
	if *file == "" {
		return usageError(errors.New("stop: -control-file is required"))
	}
	reply, err := requestShutdown(*file, *timeout)
	if err != nil {
		log.Printf("stop: %v", err)
		return exitFailure
	}
	b, _ := json.Marshal(reply.Stats)
	fmt.Fprintf(stdout, "stats: %s\n", b)
	if !reply.OK {
		log.Printf("stop: serve failed to save: %s", reply.Error)
		return exitFailure
	}
	return exitOK
}

func requestShutdown(file string, timeout time.Duration) (*shutdownReply, error) {
	data, err := os.ReadFile(file)
	if err != nil {
		return nil, err
	}
	var info controlInfo
	if err := json.Unmarshal(data, &info); err != nil {
		return nil, fmt.Errorf("%s: %w", file, err)
	}
	if err := requireLoopback(info.Addr); err != nil {
		return nil, fmt.Errorf("%s: %w", file, err)
	}
	req, err := http.NewRequest(http.MethodPost, "http://"+info.Addr+"/shutdown", nil)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Authorization", "Bearer "+info.Token)
	resp, err := (&http.Client{Timeout: timeout}).Do(req)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		body, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<10))
		return nil, fmt.Errorf("control endpoint: %s: %s", resp.Status, body)
	}
	var reply shutdownReply
	if err := json.NewDecoder(resp.Body).Decode(&reply); err != nil {
		return nil, err
	}
	return &reply, nil
}
