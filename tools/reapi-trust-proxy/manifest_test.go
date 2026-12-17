package main

import (
	"bytes"
	"context"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"google.golang.org/protobuf/proto"
)

func resultBytes(t *testing.T, out string) []byte {
	t.Helper()
	b, err := proto.MarshalOptions{Deterministic: true}.Marshal(okResult(digestOf([]byte(out))))
	if err != nil {
		t.Fatal(err)
	}
	return b
}

// cacheWith returns an action cache holding n entries written in one run.
func cacheWith(t *testing.T, n int, prefix string) *actionCache {
	t.Helper()
	c := newActionCache(true, &stats{})
	for i := range n {
		_, err := c.UpdateActionResult(context.Background(), &rpb.UpdateActionResultRequest{
			InstanceName: []string{"default_instance", ""}[i%2],
			ActionDigest: digestOf([]byte(fmt.Sprintf("%s-action-%d", prefix, i))),
			ActionResult: okResult(digestOf([]byte(fmt.Sprintf("%s-out-%d", prefix, i)))),
		})
		if err != nil {
			t.Fatal(err)
		}
	}
	return c
}

func encodeSnapshot(t *testing.T, c *actionCache, slot string, limit int) []byte {
	t.Helper()
	m, _ := c.snapshot(limit)
	m.Slot, m.CreatedUnix = slot, 1700000000
	data, err := encodeManifest(m)
	if err != nil {
		t.Fatal(err)
	}
	return data
}

func TestManifestIsDeterministic(t *testing.T) {
	c := cacheWith(t, 500, "a")
	first := encodeSnapshot(t, c, "win-x64-fast", 0)
	if !bytes.Equal(first, encodeSnapshot(t, c, "win-x64-fast", 0)) {
		t.Fatal("same cache encoded twice gives different bytes")
	}
	m, err := decodeManifest(first)
	if err != nil {
		t.Fatal(err)
	}
	if m.Slot != "win-x64-fast" || len(m.Entries) != 500 || m.Generation != 1 {
		t.Fatalf("decoded slot=%q entries=%d gen=%d", m.Slot, len(m.Entries), m.Generation)
	}
	reencoded, _ := encodeManifest(m)
	if !bytes.Equal(first, reencoded) {
		t.Fatal("decode+encode changed the bytes")
	}
	// Loading and saving again (a run with no activity) only bumps the generation.
	c2 := newActionCache(false, &stats{})
	if err := c2.load(m); err != nil {
		t.Fatal(err)
	}
	m2, _ := c2.snapshot(0)
	if m2.Generation != 2 || len(m2.Entries) != 500 {
		t.Fatalf("reloaded: gen=%d entries=%d", m2.Generation, len(m2.Entries))
	}
	for i := range m.Entries {
		if compareEntries(m.Entries[i], m2.Entries[i]) != 0 || !bytes.Equal(m.Entries[i].Result, m2.Entries[i].Result) {
			t.Fatalf("entry %d changed across save/load", i)
		}
	}
}

func TestManifestMergeAndCap(t *testing.T) {
	old := cacheWith(t, 100, "old")
	mOld, _ := old.snapshot(0)
	mOld.Slot = "s"

	// A new run loads the old manifest, uses 10 old entries and writes 50 new ones.
	run := newActionCache(true, &stats{})
	if err := run.load(mOld); err != nil {
		t.Fatal(err)
	}
	ctx := context.Background()
	for i := range 10 {
		_, err := run.GetActionResult(ctx, &rpb.GetActionResultRequest{
			InstanceName: []string{"default_instance", ""}[i%2],
			ActionDigest: digestOf([]byte(fmt.Sprintf("old-action-%d", i))),
		})
		if err != nil {
			t.Fatal(err)
		}
	}
	fresh := cacheWith(t, 50, "new")
	mNew, _ := fresh.snapshot(0)
	for _, e := range mNew.Entries {
		run.entries[acKey{e.Instance, fmt.Sprintf("%x", e.Hash), e.Size}] = &acEntry{result: e.Result}
		run.entries[acKey{e.Instance, fmt.Sprintf("%x", e.Hash), e.Size}].lastGen.Store(run.gen)
	}

	full, dropped := run.snapshot(0)
	if len(full.Entries) != 150 || dropped != 0 {
		t.Fatalf("merged: %d entries, %d dropped", len(full.Entries), dropped)
	}
	capped, dropped := run.snapshot(60)
	if len(capped.Entries) != 60 || dropped != 90 {
		t.Fatalf("capped: %d entries, %d dropped", len(capped.Entries), dropped)
	}
	for _, e := range capped.Entries {
		if e.LastGen != run.gen {
			t.Fatalf("cap kept an entry from generation %d over this run's (%d)", e.LastGen, run.gen)
		}
	}
	a, _ := run.snapshot(60)
	ea, _ := encodeManifest(&manifest{Slot: "s", Generation: a.Generation, Entries: a.Entries})
	eb, _ := encodeManifest(&manifest{Slot: "s", Generation: capped.Generation, Entries: capped.Entries})
	if !bytes.Equal(ea, eb) {
		t.Fatal("capping is not deterministic")
	}

	// Two manifests with the same key: the more recently used entry wins.
	k := mOld.Entries[0]
	newer := k
	newer.LastGen, newer.Result = 7, resultBytes(t, "newer")
	c := newActionCache(false, &stats{})
	c.load(&manifest{Slot: "s", Generation: 7, Entries: []manifestEntry{newer}})
	c.load(&manifest{Slot: "s", Generation: 1, Entries: []manifestEntry{k}})
	got, _ := c.snapshot(0)
	if !bytes.Equal(got.Entries[0].Result, newer.Result) || got.Generation != 8 {
		t.Fatalf("merge kept the older entry (gen %d)", got.Generation)
	}
}

func TestManifestRejectsCorruption(t *testing.T) {
	good := encodeSnapshot(t, cacheWith(t, 3, "x"), "s", 0)
	m, _ := decodeManifest(good)
	unsorted := *m
	unsorted.Entries = []manifestEntry{m.Entries[1], m.Entries[0]}
	raw := func(mutate func([]byte) []byte) []byte {
		dec, _ := decodeZstd(good)
		return zstdBatch.EncodeAll(mutate(dec), nil)
	}
	cases := map[string][]byte{
		"garbage":   []byte("not zstd at all"),
		"bad magic": raw(func(b []byte) []byte { b[0] = 'X'; return b }),
		"truncated": raw(func(b []byte) []byte { return b[:len(b)-5] }),
		"trailing":  raw(func(b []byte) []byte { return append(b, 0) }),
		"corrupt zstd": func() []byte {
			b := bytes.Clone(good)
			b[len(b)/2] ^= 0xff
			return b
		}(),
	}
	for name, data := range cases {
		if _, err := decodeManifest(data); err == nil {
			t.Errorf("%s: decoded without error", name)
		}
	}
	if _, err := encodeManifest(&unsorted); err == nil {
		t.Error("encoded unsorted entries")
	}
	bad := cacheWith(t, 1, "y")
	mb, _ := bad.snapshot(0)
	mb.Slot = "s"
	mb.Entries[0].Result = []byte("\xff\xff not a proto")
	data, _ := encodeManifest(mb)
	path := filepath.Join(t.TempDir(), "bad.zst")
	os.WriteFile(path, data, 0o644)
	if err := runServe(context.Background(), serveConfig{loadAC: stringList{path}, expectedSlot: "s"}); err == nil {
		t.Error("serve loaded a manifest with an unparsable ActionResult")
	}
}

// A manifest attested by the same workflow but made for another slot must
// not be served: -expected-slot refuses it before anything listens.
func TestCrossSlotReplayIsRejected(t *testing.T) {
	if _, err := parseServeFlags([]string{"-load-ac", "m.zst"}); err == nil {
		t.Error("-load-ac without -expected-slot was accepted")
	}
	path := filepath.Join(t.TempDir(), "fast.zst")
	if err := os.WriteFile(path, encodeSnapshot(t, cacheWith(t, 5, "f"), "win-x64-fast", 0), 0o644); err != nil {
		t.Fatal(err)
	}
	err := runServe(context.Background(), serveConfig{loadAC: stringList{path}, expectedSlot: "win-x64-official", listen: "127.0.0.1:0"})
	if err == nil || !strings.Contains(err.Error(), "cross-slot") {
		t.Fatalf("serve -expected-slot win-x64-official with a win-x64-fast manifest: %v", err)
	}
}

// -load-ac-slot loads the manifests of other slots of the same family (a cache
// warm-up's shards) next to the slot's own: each must carry the slot it is
// named with, and that slot must be -expected-slot or lie under it.
func TestLoadACSlotFamily(t *testing.T) {
	for _, args := range [][]string{
		{"-load-ac-slot", "linux-x64-official.w1=m.zst"},                                    // no -expected-slot
		{"-expected-slot", "linux-x64-official", "-load-ac-slot", "m.zst"},                  // not SLOT=PATH
		{"-expected-slot", "linux-x64-official", "-load-ac-slot", "linux-x64-official.w1="}, // no path
		{"-expected-slot", "linux-x64-official", "-load-ac-slot", "linux x64=m.zst"},        // invalid slot
		{"-expected-slot", "linux-x64-official", "-load-ac-slot", "linux-x64-official-nopgo.w1=m.zst"},
		{"-expected-slot", "linux-x64-official", "-load-ac-slot", "win-x64-official.w1=m.zst"},
		{"-expected-slot", "linux-x64-official", "-load-ac-slot", "linux-x64-officia.w1=m.zst"},
	} {
		if _, err := parseServeFlags(args); err == nil {
			t.Errorf("serve %q was accepted", args)
		}
	}
	for _, slot := range []string{"linux-x64-official", "linux-x64-official.helium-0.23.3.1.shard-8"} {
		c, err := parseServeFlags([]string{"-expected-slot", "linux-x64-official", "-load-ac-slot", slot + "=a=b.zst"})
		if err != nil || len(c.loadACSlot) != 1 || c.loadACSlot[0] != (slotFile{slot, "a=b.zst"}) {
			t.Errorf("-load-ac-slot %s: %+v, %v", slot, c.loadACSlot, err)
		}
	}

	dir := t.TempDir()
	warm := "linux-x64-official.helium-0.23.3.1.shard-1"
	other := filepath.Join(dir, "other.zst")
	os.WriteFile(other, encodeSnapshot(t, cacheWith(t, 3, "o"), "linux-x64-official.helium-0.23.1.1.shard-1", 0), 0o644)
	// A manifest of another slot of the family, named as this one: the server
	// swapped it in, or CI pulled the wrong slot.
	err := runServe(context.Background(), serveConfig{
		loadACSlot: slotFiles{{warm, other}}, expectedSlot: "linux-x64-official", listen: "127.0.0.1:0"})
	if err == nil || !strings.Contains(err.Error(), "cross-slot") {
		t.Errorf("-load-ac-slot %s with a manifest of another slot: %v", warm, err)
	}
	// The family is checked again where it is used, not only by the flag parser.
	err = runServe(context.Background(), serveConfig{
		loadACSlot: slotFiles{{"win-x64-official.x", other}}, expectedSlot: "linux-x64-official", listen: "127.0.0.1:0"})
	if err == nil || !strings.Contains(err.Error(), "not \"linux-x64-official\"") {
		t.Errorf("-load-ac-slot outside the family: %v", err)
	}
}

// The slot's own manifest and a warm-up's, loaded together: hits from both,
// the merged manifest is saved under -expected-slot, and the cap drops the
// warm-up's entries this build didn't use before the slot's own.
func TestServeLoadsWarmUpManifests(t *testing.T) {
	p := newPKI(t)
	f := startFakeUpstream(t, p, true)
	dir := t.TempDir()
	const slot = "linux-x64-official"
	warmSlot := slot + ".helium-0.23.3.1.shard-2"

	// The slot's own manifest, three builds old: generation 3, all entries used in its last run.
	own := cacheWith(t, 20, "own")
	own.gen = 3
	for _, e := range own.entries {
		e.lastGen.Store(3)
	}
	ownPath := filepath.Join(dir, "ac.zst")
	os.WriteFile(ownPath, encodeSnapshot(t, own, slot, 0), 0o644)
	// The warm-up's first run: generation 1.
	warmPath := filepath.Join(dir, "warm-2.zst")
	os.WriteFile(warmPath, encodeSnapshot(t, cacheWith(t, 10, "warm"), warmSlot, 0), 0o644)

	out := filepath.Join(dir, "out.zst")
	summary := filepath.Join(dir, "summary.md")
	r := startProxy(t, serveConfig{
		upstream: upstreamFor(f, p), loadAC: stringList{ownPath}, loadACSlot: slotFiles{{warmSlot, warmPath}},
		expectedSlot: slot, allowWrite: true, saveAC: out, summaryOut: summary, maxACEntries: 22,
	})
	ctx := context.Background()
	// cacheWith puts even entries in "default_instance", odd ones in "".
	for _, hit := range []struct {
		prefix string
		i      int
	}{{"own", 1}, {"warm", 2}, {"warm", 4}} {
		req := &rpb.GetActionResultRequest{
			InstanceName: []string{"default_instance", ""}[hit.i%2],
			ActionDigest: digestOf([]byte(fmt.Sprintf("%s-action-%d", hit.prefix, hit.i))),
		}
		if _, err := r.ac().GetActionResult(ctx, req); err != nil {
			t.Fatalf("hit on %s-action-%d: %v", hit.prefix, hit.i, err)
		}
	}
	reply := r.stop(t)
	if !reply.OK || reply.Stats["ac_hits"] != 3 {
		t.Fatalf("shutdown reply: %+v", reply)
	}
	m, _, err := readManifest(out)
	if err != nil {
		t.Fatal(err)
	}
	// 30 entries, capped at 22: the 8 warm-up entries this build didn't hit go, the slot's own
	// 20 (generation 3) and the 2 warm-up hits (now generation 4) stay.
	if m.Slot != slot || m.Generation != 4 || len(m.Entries) != 22 {
		t.Fatalf("saved: slot %q, generation %d, %d entries; want %s, 4, 22", m.Slot, m.Generation, len(m.Entries), slot)
	}
	kept := map[string]uint64{}
	for _, e := range m.Entries {
		kept[fmt.Sprintf("%x", e.Hash)] = e.LastGen
	}
	for i := range 20 {
		if _, ok := kept[digestOf([]byte(fmt.Sprintf("own-action-%d", i))).Hash]; !ok {
			t.Errorf("own-action-%d was dropped", i)
		}
	}
	for i := range 10 {
		g, ok := kept[digestOf([]byte(fmt.Sprintf("warm-action-%d", i))).Hash]
		if hit := i == 2 || i == 4; hit != ok || (hit && g != 4) {
			t.Errorf("warm-action-%d: kept %t with generation %d", i, ok, g)
		}
	}
	md, _ := os.ReadFile(summary)
	if !bytes.Contains(md, []byte("of slot `"+warmSlot+"`: 10 entries")) || bytes.Contains(md, []byte("of slot `"+slot+"`")) {
		t.Errorf("summary doesn't name the warm-up's slot (only):\n%s", md)
	}
}
