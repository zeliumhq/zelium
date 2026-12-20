package main

// The ActionCache is local to this process. Upstream's ActionCache is never
// consulted by serve: an action result is the one thing that decides which
// bytes end up in the build, and the cache server is untrusted. Entries come
// only from attested manifests (-load-ac) and from this build's own siso
// (UpdateActionResult with -allow-write).

import (
	"bytes"
	"cmp"
	"context"
	"encoding/hex"
	"errors"
	"fmt"
	"slices"
	"strings"
	"sync"
	"sync/atomic"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/proto"
)

type acKey struct {
	instance string
	hash     string // lowercase hex sha256 of the Action
	size     int64
}

type acEntry struct {
	result  []byte        // serialized, validated ActionResult
	lastGen atomic.Uint64 // generation of the run that last wrote or hit it
}

type actionCache struct {
	rpb.UnimplementedActionCacheServer

	mu      sync.RWMutex
	entries map[acKey]*acEntry

	// gen counts runs: a saved manifest carries the generation of the run that
	// wrote it, and every entry the generation that last used it. -max-ac-entries
	// evicts the least recently used generations first.
	loadedGen uint64
	gen       uint64

	allowWrite bool
	// presentUpstream, if set (-verify-cas-on-hit), turns hits whose outputs
	// upstream no longer has into misses.
	rememberOutputs func(string, []*rpb.Digest)
	presentUpstream func(ctx context.Context, instance string, digests []*rpb.Digest) bool
	stats           *stats
}

func newActionCache(allowWrite bool, st *stats) *actionCache {
	return &actionCache{entries: map[acKey]*acEntry{}, allowWrite: allowWrite, stats: st, gen: 1}
}

// load merges a verified manifest. On a key present in both, the entry used
// more recently wins; on a tie, the later manifest.
func (c *actionCache) load(m *manifest) error {
	c.mu.Lock()
	defer c.mu.Unlock()
	for _, e := range m.Entries {
		if err := validateEntry(e); err != nil {
			return err
		}
		k := acKey{e.Instance, hex.EncodeToString(e.Hash[:]), e.Size}
		if old := c.entries[k]; old != nil && old.lastGen.Load() > e.LastGen {
			continue
		}
		ne := &acEntry{result: e.Result}
		ne.lastGen.Store(e.LastGen)
		c.entries[k] = ne
	}
	c.loadedGen = max(c.loadedGen, m.Generation)
	c.gen = c.loadedGen + 1
	return nil
}

// validateEntry checks one manifest entry as serve would serve it.
func validateEntry(e manifestEntry) error {
	if checkInstance(e.Instance) != nil {
		return fmt.Errorf("entry %x: reserved instance %q", e.Hash, e.Instance)
	}
	ar := &rpb.ActionResult{}
	if err := proto.Unmarshal(e.Result, ar); err != nil {
		return fmt.Errorf("entry %x: %w", e.Hash, err)
	}
	if err := validateActionResult(ar); err != nil {
		return fmt.Errorf("entry %x: %w", e.Hash, err)
	}
	return nil
}

func (c *actionCache) len() int {
	c.mu.RLock()
	defer c.mu.RUnlock()
	return len(c.entries)
}

func (c *actionCache) GetActionResult(ctx context.Context, req *rpb.GetActionResultRequest) (*rpb.ActionResult, error) {
	if err := checkInstance(req.InstanceName); err != nil {
		return nil, err
	}
	if err := checkRequest(req.DigestFunction, req.ActionDigest); err != nil {
		return nil, err
	}
	k := acKey{req.InstanceName, req.ActionDigest.Hash, req.ActionDigest.SizeBytes}
	c.mu.RLock()
	e := c.entries[k]
	c.mu.RUnlock()
	if e == nil {
		c.stats.acMisses.Add(1)
		return nil, status.Error(codes.NotFound, "not in the verified local action cache")
	}
	ar := &rpb.ActionResult{}
	if err := proto.Unmarshal(e.result, ar); err != nil {
		return nil, status.Errorf(codes.Internal, "stored result: %v", err)
	}
	if c.presentUpstream != nil && !c.presentUpstream(ctx, req.InstanceName, outputDigests(ar)) {
		c.stats.acMisses.Add(1)
		c.stats.acEvicted.Add(1)
		return nil, status.Error(codes.NotFound, "outputs no longer in the remote CAS")
	}
	if c.rememberOutputs != nil {
		c.rememberOutputs(req.InstanceName, outputDigests(ar))
	}
	e.lastGen.Store(c.gen)
	c.stats.acHits.Add(1)
	return ar, nil
}

func (c *actionCache) UpdateActionResult(ctx context.Context, req *rpb.UpdateActionResultRequest) (*rpb.ActionResult, error) {
	if !c.allowWrite {
		c.stats.acRejected.Add(1)
		return nil, status.Error(codes.PermissionDenied, "action cache writes are disabled (serve -allow-write)")
	}
	if err := checkInstance(req.InstanceName); err != nil {
		c.stats.acRejected.Add(1)
		return nil, err
	}
	if err := checkRequest(req.DigestFunction, req.ActionDigest); err != nil {
		c.stats.acRejected.Add(1)
		return nil, err
	}
	ar := proto.CloneOf(req.ActionResult)
	if err := c.acceptable(ar); err != nil {
		c.stats.acRejected.Add(1)
		return nil, status.Error(codes.InvalidArgument, err.Error())
	}
	// Timestamps and worker names make manifests bigger and not
	// reproducible, and siso does not read them on a cache hit.
	ar.ExecutionMetadata = nil
	data, err := proto.MarshalOptions{Deterministic: true}.Marshal(ar)
	if err != nil {
		return nil, status.Errorf(codes.Internal, "marshal: %v", err)
	}
	e := &acEntry{result: data}
	e.lastGen.Store(c.gen)
	k := acKey{req.InstanceName, req.ActionDigest.Hash, req.ActionDigest.SizeBytes}
	c.mu.Lock()
	c.entries[k] = e
	c.mu.Unlock()
	c.stats.acWrites.Add(1)
	return ar, nil
}

func (c *actionCache) acceptable(ar *rpb.ActionResult) error {
	if ar == nil {
		return fmt.Errorf("missing action_result")
	}
	return validateActionResult(ar)
}

// validateActionResult checks that the action succeeded, that every digest is a
// well-formed SHA-256 digest, that inline contents (stdout, stderr, files)
// match their digests, and that every output path stays inside the action's
// working directory.
func validateActionResult(ar *rpb.ActionResult) error {
	if ar.ExitCode != 0 {
		return fmt.Errorf("refusing failed action (exit code %d)", ar.ExitCode)
	}
	for _, f := range ar.OutputFiles {
		if err := validOutputPath(f.Path); err != nil {
			return fmt.Errorf("output %q: %w", f.Path, err)
		}
		if err := validDigest(f.Digest); err != nil {
			return fmt.Errorf("output %q: %w", f.Path, err)
		}
		if err := inlineMatches(f.Contents, f.Digest); err != nil {
			return fmt.Errorf("output %q: %w", f.Path, err)
		}
	}
	for _, d := range ar.OutputDirectories {
		if err := validOutputPath(d.Path); err != nil {
			return fmt.Errorf("output dir %q: %w", d.Path, err)
		}
		if err := validDigest(d.TreeDigest); err != nil {
			return fmt.Errorf("output dir %q: %w", d.Path, err)
		}
		if d.RootDirectoryDigest != nil {
			if err := validDigest(d.RootDirectoryDigest); err != nil {
				return fmt.Errorf("output dir %q: %w", d.Path, err)
			}
		}
	}
	for _, links := range [][]*rpb.OutputSymlink{ar.OutputFileSymlinks, ar.OutputDirectorySymlinks, ar.OutputSymlinks} {
		for _, l := range links {
			if err := validOutputPath(l.Path); err != nil {
				return fmt.Errorf("output symlink %q: %w", l.Path, err)
			}
			if err := validSymlinkTarget(l.Target); err != nil {
				return fmt.Errorf("output symlink %q: %w", l.Path, err)
			}
		}
	}
	for _, s := range []struct {
		name string
		raw  []byte
		d    *rpb.Digest
	}{{"stdout", ar.StdoutRaw, ar.StdoutDigest}, {"stderr", ar.StderrRaw, ar.StderrDigest}} {
		if s.d == nil {
			continue
		}
		if err := validDigest(s.d); err != nil {
			return fmt.Errorf("%s: %w", s.name, err)
		}
		if err := inlineMatches(s.raw, s.d); err != nil {
			return fmt.Errorf("%s: %w", s.name, err)
		}
	}
	return nil
}

// validOutputPath accepts a relative path that cannot leave the working
// directory on any OS siso runs on: not empty, no NUL, not absolute (/x, \x,
// C:\x, C:x, \\host\share), and no ".." segment with either separator.
func validOutputPath(p string) error {
	if err := notAbsolute(p); err != nil {
		return err
	}
	for seg := range strings.FieldsFuncSeq(p, isPathSep) {
		if seg == ".." {
			return errors.New(`path has a ".." segment`)
		}
	}
	return nil
}

// validSymlinkTarget accepts a relative target. ".." is allowed, as in
// "../lib/libfoo.so"; absolute targets are refused (capabilities advertise
// SymlinkAbsolutePathStrategy DISALLOWED).
func validSymlinkTarget(t string) error {
	if err := notAbsolute(t); err != nil {
		return fmt.Errorf("target %q: %w", t, err)
	}
	return nil
}

func notAbsolute(p string) error {
	switch {
	case p == "":
		return errors.New("empty path")
	case strings.IndexByte(p, 0) >= 0:
		return errors.New("path contains NUL")
	case isPathSep(rune(p[0])):
		return errors.New("absolute path")
	case len(p) >= 2 && p[1] == ':' && isASCIILetter(p[0]):
		return errors.New("path has a drive letter")
	}
	return nil
}

func isASCIILetter(c byte) bool { return 'a' <= c && c <= 'z' || 'A' <= c && c <= 'Z' }

func isPathSep(r rune) bool { return r == '/' || r == '\\' }

func inlineMatches(data []byte, d *rpb.Digest) error {
	if len(data) == 0 {
		return nil
	}
	if got := digestOf(data); got.Hash != d.Hash || got.SizeBytes != d.SizeBytes {
		return fmt.Errorf("inline contents do not match digest %s/%d", d.Hash, d.SizeBytes)
	}
	return nil
}

// outputDigests lists the CAS blobs a hit makes siso download first.
// Files inside output directory trees are not listed.
func outputDigests(ar *rpb.ActionResult) []*rpb.Digest {
	var ds []*rpb.Digest
	for _, f := range ar.OutputFiles {
		if len(f.Contents) == 0 {
			ds = append(ds, f.Digest)
		}
	}
	for _, d := range ar.OutputDirectories {
		ds = append(ds, d.TreeDigest)
		if d.RootDirectoryDigest != nil {
			ds = append(ds, d.RootDirectoryDigest)
		}
	}
	if ar.StdoutDigest != nil && len(ar.StdoutRaw) == 0 {
		ds = append(ds, ar.StdoutDigest)
	}
	if ar.StderrDigest != nil && len(ar.StderrRaw) == 0 {
		ds = append(ds, ar.StderrDigest)
	}
	return ds
}

// snapshot returns the entries to save, sorted by key. With limit > 0 it keeps
// the most recently used ones (ties broken by key, so the result is
// deterministic) and reports how many it dropped.
func (c *actionCache) snapshot(limit int) (m *manifest, dropped int) {
	c.mu.RLock()
	entries := make([]manifestEntry, 0, len(c.entries))
	for k, e := range c.entries {
		me := manifestEntry{Instance: k.instance, Size: k.size, LastGen: e.lastGen.Load(), Result: e.result}
		hex.Decode(me.Hash[:], []byte(k.hash)) // validated on the way in
		entries = append(entries, me)
	}
	c.mu.RUnlock()
	if limit > 0 && len(entries) > limit {
		slices.SortFunc(entries, func(a, b manifestEntry) int {
			return cmp.Or(cmp.Compare(b.LastGen, a.LastGen), compareEntries(a, b))
		})
		dropped = len(entries) - limit
		entries = entries[:limit]
	}
	slices.SortFunc(entries, compareEntries)
	return &manifest{Generation: c.gen, Entries: entries}, dropped
}

func compareEntries(a, b manifestEntry) int {
	return cmp.Or(cmp.Compare(a.Instance, b.Instance), bytes.Compare(a.Hash[:], b.Hash[:]), cmp.Compare(a.Size, b.Size))
}
