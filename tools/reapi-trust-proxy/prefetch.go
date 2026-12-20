package main

import (
	"context"
	"sync"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

// Siso often streams an object and its dependency file separately. Use the
// local ActionResult as a hint only. The first stream requests both digests
// through the usual verified BatchReadBlobs path. No speculative RPC runs
// for hits that siso never reads or that it already reads as a batch.
type outputGroup struct {
	digests []*rpb.Digest
	size    int64
	started bool
	ready   chan struct{}
	refs    int
	corrupt map[digestKey]bool
	data    map[digestKey][]byte
}

type outputHints struct {
	mu      sync.Mutex
	pending map[acKey]*outputGroup
	groups  int
	bytes   int64
}

func (b *blobStore) rememberOutputs(instance string, ds []*rpb.Digest) {
	if len(ds) < 2 || len(ds) > 8 || len(instance) > 256 {
		return
	}
	g := &outputGroup{ready: make(chan struct{}), refs: 1}
	for _, d := range ds {
		if d.GetSizeBytes() <= 0 || d.SizeBytes > (512<<10)-g.size {
			return
		}
		g.size += d.SizeBytes
		g.digests = append(g.digests, &rpb.Digest{Hash: d.Hash, SizeBytes: d.SizeBytes})
	}

	h := &b.hints
	h.mu.Lock()
	defer h.mu.Unlock()
	if h.groups >= 512 || h.bytes+g.size > 64<<20 || !b.budget.tryAcquire(g.size) {
		return
	}
	if h.pending == nil {
		h.pending = make(map[acKey]*outputGroup)
	}
	h.groups++
	h.bytes += g.size
	for _, d := range ds {
		h.pending[acKey{instance, d.Hash, d.SizeBytes}] = g
	}
	time.AfterFunc(3*time.Second, func() {
		h.mu.Lock()
		defer h.mu.Unlock()
		for _, d := range g.digests {
			k := acKey{instance, d.Hash, d.SizeBytes}
			if h.pending[k] == g {
				delete(h.pending, k)
			}
		}
		b.releaseGroup(g)
	})
}

// Caller holds hints.mu. A slow read can outlive the hint's timeout.
func (b *blobStore) releaseGroup(g *outputGroup) {
	g.refs--
	if g.refs == 0 {
		b.hints.groups--
		b.hints.bytes -= g.size
		b.budget.release(g.size)
	}
}

func (b *blobStore) streamBlob(ctx context.Context, instance string, d *rpb.Digest) (*spool, error) {
	h := &b.hints
	h.mu.Lock()
	g := h.pending[acKey{instance, d.Hash, d.SizeBytes}]
	if g == nil {
		h.mu.Unlock()
		return b.fetch(ctx, instance, d)
	}
	g.refs++
	first := !g.started
	g.started = true
	h.mu.Unlock()
	defer func() {
		h.mu.Lock()
		b.releaseGroup(g)
		h.mu.Unlock()
	}()
	if first {
		batchCtx, cancel := withTransferDeadline(ctx, g.size)
		b.stats.prefetchBatches.Add(1)
		res, err := b.batchRead(batchCtx, instance, g.digests)
		cancel()
		if err == nil {
			g.data = make(map[digestKey][]byte)
			g.corrupt = make(map[digestKey]bool)
			for k, r := range res {
				switch codes.Code(r.GetStatus().GetCode()) {
				case codes.OK:
					g.data[k] = r.Data
				case codes.DataLoss:
					g.corrupt[k] = true
				}
			}
		}
		close(g.ready)
	} else {
		select {
		case <-g.ready:
		case <-ctx.Done():
			return nil, status.FromContextError(ctx.Err()).Err()
		}
	}
	if g.corrupt[keyOf(d)] {
		return nil, status.Error(codes.DataLoss, "corrupt batch output")
	}
	if err := ctx.Err(); err != nil {
		return nil, status.FromContextError(err).Err()
	}
	data, ok := g.data[keyOf(d)]
	if !ok {
		// A batch may be unsupported, partial or a transient failure.
		// The stream path independently checks the exact requested digest.
		return b.fetch(ctx, instance, d)
	}
	if !first {
		b.stats.prefetchHits.Add(1)
	}
	// Keep the bytes charged to this reader even if the group expires.
	if b.budget.tryAcquire(d.SizeBytes) {
		return &spool{mem: data, budget: b.budget, reserved: d.SizeBytes}, nil
	}
	return b.fetch(ctx, instance, d)
}
