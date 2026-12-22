package main

import (
	"fmt"
	"path/filepath"
	"strings"
	"sync/atomic"
	"time"
)

// stats are the proxy's counters, exposed by /stats, `stop` and the summary.
type stats struct {
	acHits     atomic.Int64
	acMisses   atomic.Int64
	acEvicted  atomic.Int64 // hits turned into misses by -verify-cas-on-hit
	acWrites   atomic.Int64
	acRejected atomic.Int64

	casMismatch     atomic.Int64 // upstream sent bytes that did not match the digest
	prefetchBatches atomic.Int64
	prefetchHits    atomic.Int64
	batchReads      atomic.Int64
	streamReads     atomic.Int64
	verifiedBlobs   atomic.Int64
	verifiedBytes   atomic.Int64
	uploadedBlobs   atomic.Int64
	uploadedBytes   atomic.Int64
	upstreamErrors  atomic.Int64
	readRetries     atomic.Int64
	readRecovered   atomic.Int64
	// CAS uploads refused because serve runs without -allow-write.
	casWritesRejected atomic.Int64
}

func (s *stats) values() map[string]int64 {
	return map[string]int64{
		"ac_hits":                 s.acHits.Load(),
		"ac_misses":               s.acMisses.Load(),
		"ac_hits_evicted":         s.acEvicted.Load(),
		"ac_writes":               s.acWrites.Load(),
		"ac_writes_rejected":      s.acRejected.Load(),
		"cas_mismatch_count":      s.casMismatch.Load(),
		"cas_prefetch_batches":    s.prefetchBatches.Load(),
		"cas_prefetch_hits":       s.prefetchHits.Load(),
		"cas_batch_reads":         s.batchReads.Load(),
		"cas_stream_reads":        s.streamReads.Load(),
		"cas_verified_blobs":      s.verifiedBlobs.Load(),
		"cas_verified_bytes":      s.verifiedBytes.Load(),
		"cas_uploaded_blobs":      s.uploadedBlobs.Load(),
		"cas_uploaded_bytes":      s.uploadedBytes.Load(),
		"cas_writes_rejected":     s.casWritesRejected.Load(),
		"upstream_errors":         s.upstreamErrors.Load(),
		"upstream_read_retries":   s.readRetries.Load(),
		"upstream_read_recovered": s.readRecovered.Load(),
	}
}

type savedManifest struct {
	path, sha256  string
	size, entries int
	dropped       int
	generation    uint64
}

func renderSummary(slot string, loaded []loadedManifest, saved *savedManifest, st *stats, maxEntries int, uptime time.Duration) string {
	var b strings.Builder
	if slot == "" {
		slot = "(none)"
	}
	fmt.Fprintf(&b, "### REAPI trust proxy · slot `%s`\n\n", slot)
	if n := st.casMismatch.Load(); n > 0 {
		fmt.Fprintf(&b, "> [!CAUTION]\n> The remote cache sent **%d** blob(s) that did not match their SHA-256 digest. "+
			"They were rejected and rebuilt locally, but the cache server is corrupt or tampered with.\n\n", n)
	}
	b.WriteString("| | |\n|---|---|\n")
	row := func(k, v string) { fmt.Fprintf(&b, "| %s | %s |\n", k, v) }

	if len(loaded) == 0 {
		row("Verified manifests loaded", "none (cold start)")
	}
	for _, m := range loaded {
		of := ""
		if m.slot != slot {
			of = fmt.Sprintf(" of slot `%s`", m.slot)
		}
		row("Verified manifest loaded", fmt.Sprintf("`%s`%s: %s, sha256 `%.16s…`", filepath.Base(m.path), of, entries(m.entries), m.sha256))
	}
	hits, misses := st.acHits.Load(), st.acMisses.Load()
	rate := "–"
	if hits+misses > 0 {
		rate = fmt.Sprintf("%.1f %%", 100*float64(hits)/float64(hits+misses))
	}
	row("Action cache hits / misses", fmt.Sprintf("%s / %s (%s hit rate)", num(hits), num(misses), rate))
	if n := st.acEvicted.Load(); n > 0 {
		row("Hits dropped, outputs evicted upstream", num(n))
	}
	row("Action cache writes accepted / rejected", fmt.Sprintf("%s / %s", num(st.acWrites.Load()), num(st.acRejected.Load())))
	if saved != nil {
		capNote := "no cap"
		if maxEntries > 0 {
			capNote = fmt.Sprintf("cap %s, %s dropped", num(int64(maxEntries)), num(int64(saved.dropped)))
		}
		row("Saved manifest", fmt.Sprintf("`%s`: %s (%s), %s, generation %d, sha256 `%.16s…`",
			filepath.Base(saved.path), entries(saved.entries), capNote, bytesHuman(int64(saved.size)), saved.generation, saved.sha256))
	}
	row("CAS blobs verified", fmt.Sprintf("%s (%s)", num(st.verifiedBlobs.Load()), bytesHuman(st.verifiedBytes.Load())))
	row("CAS blobs uploaded", fmt.Sprintf("%s (%s)", num(st.uploadedBlobs.Load()), bytesHuman(st.uploadedBytes.Load())))
	if n := st.casWritesRejected.Load(); n > 0 {
		row("CAS uploads refused (no -allow-write)", num(n))
	}
	mismatch := num(st.casMismatch.Load())
	if st.casMismatch.Load() > 0 {
		mismatch = "**" + mismatch + "**"
	}
	row("CAS digest mismatches", mismatch)
	row("Read RPCs recovered / retried", num(st.readRecovered.Load())+" / "+num(st.readRetries.Load()))
	row("Upstream errors", num(st.upstreamErrors.Load()))
	row("Uptime", uptime.Round(time.Second).String())
	b.WriteString("\n")
	return b.String()
}

func entries(n int) string {
	if n == 1 {
		return "1 entry"
	}
	return num(int64(n)) + " entries"
}

// num formats n with thin spaces between thousands: 1 234 567.
func num(n int64) string {
	s := fmt.Sprint(n)
	if n < 0 {
		return s
	}
	for i := len(s) - 3; i > 0; i -= 3 {
		s = s[:i] + " " + s[i:]
	}
	return s
}

func bytesHuman(n int64) string {
	const unit = 1024
	if n < unit {
		return fmt.Sprintf("%d B", n)
	}
	v, i := float64(n), 0
	for v >= unit && i < 4 {
		v /= unit
		i++
	}
	return fmt.Sprintf("%.1f %ciB", v, "KMGT"[i-1])
}
