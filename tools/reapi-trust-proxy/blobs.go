package main

// blobStore: the proxy's access to the untrusted upstream CAS. Reads go
// through copyVerified (verify.go) and are spooled in RAM or a temp file;
// writes are compressed with zstd when upstream supports it.

import (
	"bytes"
	"context"
	"crypto/rand"
	"errors"
	"fmt"
	"io"
	"log"
	"os"
	"path"
	"strconv"
	"sync/atomic"
	"time"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"github.com/klauspost/compress/zstd"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	spb "google.golang.org/genproto/googleapis/rpc/status"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

const (
	chunkSize = 1 << 20 // ByteStream message payload, both directions
	// batchBytes bounds one upstream BatchReadBlobs made by the proxy itself
	// (GetTree). siso's own batches are forwarded as they come.
	batchBytes = 2 << 20
	// inMemoryMax is the largest blob held in RAM; bigger ones spool to disk.
	inMemoryMax = 64 << 20
)

// ---- spooling ----

// memBudget caps the RAM held by in-flight blobs. Blobs that do not fit go to
// a temp file instead of waiting, so a burst of reads never blocks on memory.
type memBudget struct {
	limit int64
	used  atomic.Int64
}

func (b *memBudget) tryAcquire(n int64) bool {
	for {
		u := b.used.Load()
		if u+n > b.limit {
			return false
		}
		if b.used.CompareAndSwap(u, u+n) {
			return true
		}
	}
}

func (b *memBudget) release(n int64) { b.used.Add(-n) }

// spool holds one blob, in memory or in a temp file.
type spool struct {
	mem      []byte
	file     *os.File
	budget   *memBudget
	reserved int64
}

func (s *spool) Write(p []byte) (int, error) {
	if s.file != nil {
		return s.file.Write(p)
	}
	s.mem = append(s.mem, p...)
	return len(p), nil
}

func (s *spool) reader(off, n int64) io.Reader {
	if s.file != nil {
		return io.NewSectionReader(s.file, off, n)
	}
	return bytes.NewReader(s.mem[off : off+n])
}

// chunks calls send with consecutive pieces of [off, off+n). Each piece is a
// fresh slice or an immutable view, so gRPC may keep it after Send returns.
func (s *spool) chunks(off, n int64, send func([]byte) error) error {
	r := s.reader(off, n)
	for n > 0 {
		k := min(n, chunkSize)
		var buf []byte
		if s.file != nil {
			buf = make([]byte, k)
			if _, err := io.ReadFull(r, buf); err != nil {
				return status.Errorf(codes.Internal, "spool: %v", err)
			}
		} else {
			buf = s.mem[off : off+k]
		}
		if err := send(buf); err != nil {
			return err
		}
		off, n = off+k, n-k
	}
	return nil
}

func (s *spool) Close() {
	if s.file != nil {
		name := s.file.Name()
		s.file.Close()
		os.Remove(name)
	}
	s.budget.release(s.reserved)
	s.mem, s.file, s.reserved = nil, nil, 0
}

// ---- blob store ----

// blobStore is the proxy's view of the upstream CAS: reads verified, writes
// compressed when upstream supports it.
type blobStore struct {
	hints    outputHints
	up       *upstream
	stats    *stats
	budget   *memBudget
	spoolDir string
}

func newBlobStore(up *upstream, st *stats, memLimit int64, spoolDir string) *blobStore {
	return &blobStore{up: up, stats: st, budget: &memBudget{limit: memLimit}, spoolDir: spoolDir}
}

func (b *blobStore) newSpool(size int64) (*spool, error) {
	if size <= inMemoryMax && b.budget.tryAcquire(size) {
		return &spool{mem: make([]byte, 0, size), budget: b.budget, reserved: size}, nil
	}
	f, err := os.CreateTemp(b.spoolDir, "reapi-trust-proxy-*.blob")
	if err != nil {
		return nil, status.Errorf(codes.ResourceExhausted, "spool: %v", err)
	}
	return &spool{file: f, budget: b.budget}, nil
}

// reject turns a failed upstream read into the error siso sees: corrupt
// data is counted, logged and reported as DataLoss.
func (b *blobStore) reject(instance string, d *rpb.Digest, err error) error {
	var me *mismatchError
	if errors.As(err, &me) {
		n := b.stats.casMismatch.Add(1)
		log.Printf("SECURITY: rejected corrupt blob from upstream (mismatch #%d) instance=%q: %v", n, instance, me)
		return status.Error(codes.DataLoss, me.Error())
	}
	if s, ok := status.FromError(err); ok {
		if s.Code() != codes.NotFound && s.Code() != codes.Canceled {
			b.stats.upstreamErrors.Add(1)
		}
		return err
	}
	return status.Errorf(codes.Internal, "%v", err)
}

// A dropped connection can fail many concurrent reads. Retry once through
// the pool, within the original deadline. Never replay a write or retry
// missing data, a verification failure, or a request the caller canceled.
func retryRead[T any](ctx context.Context, st *stats, read func() (T, error)) (T, error) {
	value, err := read()
	if status.Code(err) != codes.Unavailable || ctx.Err() != nil {
		return value, err
	}
	select {
	case <-ctx.Done():
		return value, status.FromContextError(ctx.Err()).Err()
	case <-time.After(250 * time.Millisecond):
	}
	st.readRetries.Add(1)
	value, err = read()
	if err == nil {
		st.readRecovered.Add(1)
	}
	return value, err
}

// fetch reads a whole blob via ByteStream and returns it only after its
// SHA-256 and size matched d. The caller must Close the spool.
func (b *blobStore) fetch(ctx context.Context, instance string, d *rpb.Digest) (*spool, error) {
	ctx, cancel := withTransferDeadline(ctx, d.SizeBytes)
	defer cancel()
	sp, err := retryRead(ctx, b.stats, func() (*spool, error) {
		return b.fetchOnce(ctx, instance, d)
	})
	if err != nil {
		return nil, b.reject(instance, d, err)
	}
	return sp, nil
}

// Each attempt gets its own spool, verifier and stream, even after a partial read.
func (b *blobStore) fetchOnce(ctx context.Context, instance string, d *rpb.Digest) (*spool, error) {
	ctx, cancel := context.WithCancel(ctx)
	defer cancel()
	sp, err := b.newSpool(d.SizeBytes)
	if err != nil {
		return nil, err
	}
	if d.SizeBytes == 0 {
		if d.Hash != emptyHash {
			sp.Close()
			return nil, status.Errorf(codes.NotFound, "blob %s/0 cannot exist", d.Hash)
		}
		return sp, nil
	}
	c := rpb.Compressor_IDENTITY
	if b.up.zstd {
		c = rpb.Compressor_ZSTD
	}
	stream, err := b.up.bytestream().Read(ctx, &bpb.ReadRequest{ResourceName: readResource(instance, d, c)})
	if err == nil {
		err = copyVerified(sp, &streamReader{stream: stream}, c, d)
	}
	if err != nil {
		sp.Close()
		return nil, err
	}
	b.stats.verifiedBlobs.Add(1)
	b.stats.verifiedBytes.Add(d.SizeBytes)
	return sp, nil
}

// batchRead reads blobs with one upstream BatchReadBlobs and returns a
// response per distinct digest: verified data, or a non-OK status. Data that
// fails verification is never returned.
func (b *blobStore) batchRead(ctx context.Context, instance string, digests []*rpb.Digest) (map[digestKey]*rpb.BatchReadBlobsResponse_Response, error) {
	out := make(map[digestKey]*rpb.BatchReadBlobsResponse_Response, len(digests))
	want := make(map[digestKey]*rpb.Digest, len(digests))
	var ask []*rpb.Digest
	for _, d := range digests {
		k := keyOf(d)
		if _, dup := want[k]; dup {
			continue
		}
		want[k] = d
		switch {
		case d.SizeBytes == 0 && d.Hash == emptyHash:
			out[k] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: &spb.Status{}}
		case d.SizeBytes == 0:
			out[k] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: statusProto(codes.NotFound, "empty blob with a non-empty hash")}
		case d.SizeBytes > maxMessageSize:
			// No batch response can carry it, and buf.Grow below must never
			// be sized from it.
			out[k] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: statusProto(codes.InvalidArgument, "blob too large for a batch read, use ByteStream")}
		default:
			ask = append(ask, d)
		}
	}
	if len(ask) == 0 {
		return out, nil
	}
	req := &rpb.BatchReadBlobsRequest{InstanceName: instance, Digests: ask, DigestFunction: rpb.DigestFunction_SHA256}
	if b.up.zstd {
		req.AcceptableCompressors = []rpb.Compressor_Value{rpb.Compressor_ZSTD}
	}
	resp, err := retryRead(ctx, b.stats, func() (*rpb.BatchReadBlobsResponse, error) {
		return b.up.cas().BatchReadBlobs(ctx, req)
	})
	if err != nil {
		return nil, b.reject(instance, nil, err)
	}
	for _, r := range resp.GetResponses() {
		k := keyOf(r.GetDigest())
		d, asked := want[k]
		if !asked || out[k] != nil {
			continue // not requested, or a duplicate: ignore
		}
		if code := codes.Code(r.GetStatus().GetCode()); code != codes.OK {
			out[k] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: statusProto(code, "upstream: "+r.GetStatus().GetMessage())}
			continue
		}
		var buf bytes.Buffer
		buf.Grow(int(min(d.SizeBytes, maxMessageSize)))
		if err := copyVerified(&buf, bytes.NewReader(r.GetData()), r.GetCompressor(), d); err != nil {
			st := status.Convert(b.reject(instance, d, err))
			out[k] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: st.Proto()}
			continue
		}
		b.stats.verifiedBlobs.Add(1)
		b.stats.verifiedBytes.Add(d.SizeBytes)
		out[k] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Data: buf.Bytes(), Status: &spb.Status{}}
	}
	for k, d := range want {
		if out[k] == nil {
			out[k] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: statusProto(codes.NotFound, "not returned by upstream")}
		}
	}
	return out, nil
}

// readMany reads any number of blobs, batching small ones and streaming big
// ones into RAM. Used by GetTree, which caps each digest at maxDirectorySize.
func (b *blobStore) readMany(ctx context.Context, instance string, digests []*rpb.Digest) (map[digestKey]*rpb.BatchReadBlobsResponse_Response, error) {
	out := make(map[digestKey]*rpb.BatchReadBlobsResponse_Response, len(digests))
	var batch []*rpb.Digest
	var size int64
	flush := func() error {
		if len(batch) == 0 {
			return nil
		}
		res, err := b.batchRead(ctx, instance, batch)
		for k, r := range res {
			out[k] = r
		}
		batch, size = nil, 0
		return err
	}
	for _, d := range digests {
		if d.SizeBytes > batchBytes {
			sp, err := b.fetch(ctx, instance, d)
			if err != nil {
				out[keyOf(d)] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: status.Convert(err).Proto()}
				continue
			}
			data, err := io.ReadAll(sp.reader(0, d.SizeBytes))
			sp.Close()
			if err != nil {
				out[keyOf(d)] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Status: statusProto(codes.Internal, "spool: "+err.Error())}
				continue
			}
			out[keyOf(d)] = &rpb.BatchReadBlobsResponse_Response{Digest: d, Data: data, Status: &spb.Status{}}
			continue
		}
		if size+d.SizeBytes > batchBytes || len(batch) >= 1000 {
			if err := flush(); err != nil {
				return nil, err
			}
		}
		batch = append(batch, d)
		size += d.SizeBytes
	}
	if err := flush(); err != nil {
		return nil, err
	}
	return out, nil
}

// findMissing asks upstream which blobs it lacks. Its answer is only a hint:
// a lie costs an upload or a cache miss, never integrity.
func (b *blobStore) findMissing(ctx context.Context, instance string, digests []*rpb.Digest) ([]*rpb.Digest, error) {
	want := make(map[digestKey]*rpb.Digest, len(digests))
	var ask []*rpb.Digest
	for _, d := range digests {
		k := keyOf(d)
		if _, dup := want[k]; dup || (d.SizeBytes == 0 && d.Hash == emptyHash) {
			continue
		}
		want[k] = d
		ask = append(ask, d)
	}
	if len(ask) == 0 {
		return nil, nil
	}
	resp, err := retryRead(ctx, b.stats, func() (*rpb.FindMissingBlobsResponse, error) {
		return b.up.cas().FindMissingBlobs(ctx, &rpb.FindMissingBlobsRequest{
			InstanceName: instance, BlobDigests: ask, DigestFunction: rpb.DigestFunction_SHA256,
		})
	})
	if err != nil {
		return nil, b.reject(instance, nil, err)
	}
	var missing []*rpb.Digest
	for _, d := range resp.GetMissingBlobDigests() {
		k := keyOf(d)
		if w, ok := want[k]; ok {
			missing = append(missing, w)
			delete(want, k)
		}
	}
	return missing, nil
}

// write uploads blob d, read from r, with ByteStream.
func (b *blobStore) write(ctx context.Context, instance string, d *rpb.Digest, r io.Reader) error {
	if d.SizeBytes == 0 {
		return nil
	}
	ctx, cancel := withTransferDeadline(ctx, d.SizeBytes)
	defer cancel()
	stream, err := b.up.bytestream().Write(ctx)
	if err != nil {
		return b.reject(instance, d, err)
	}
	c := rpb.Compressor_IDENTITY
	if b.up.zstd {
		c = rpb.Compressor_ZSTD
	}
	ws := &writeSender{stream: stream, resource: writeResource(instance, d, c)}
	var copyErr error
	if c == rpb.Compressor_ZSTD {
		enc := zstdEncoders.Get().(*zstd.Encoder)
		enc.Reset(ws)
		if _, copyErr = io.Copy(enc, r); copyErr == nil {
			copyErr = enc.Close()
		}
		enc.Reset(nil)
		zstdEncoders.Put(enc)
	} else {
		_, copyErr = io.Copy(ws, r)
	}
	if copyErr == nil {
		copyErr = ws.send(true)
	}
	// io.EOF from Send means upstream ended the stream early (it already has
	// the blob, or failed); CloseAndRecv reports which.
	_, err = stream.CloseAndRecv()
	if copyErr != nil && !errors.Is(copyErr, io.EOF) {
		return status.Errorf(codes.Internal, "upload %s: %v", d.Hash, copyErr)
	}
	if err != nil {
		return b.reject(instance, d, err)
	}
	b.stats.uploadedBlobs.Add(1)
	b.stats.uploadedBytes.Add(d.SizeBytes)
	return nil
}

// batchUpdate uploads already verified blobs with one BatchUpdateBlobs.
func (b *blobStore) batchUpdate(ctx context.Context, instance string, blobs []*rpb.BatchUpdateBlobsRequest_Request) (map[digestKey]*spb.Status, error) {
	req := &rpb.BatchUpdateBlobsRequest{InstanceName: instance, DigestFunction: rpb.DigestFunction_SHA256}
	for _, blob := range blobs {
		r := &rpb.BatchUpdateBlobsRequest_Request{Digest: blob.Digest, Data: blob.Data}
		if b.up.batchZstd {
			r.Data = zstdBatch.EncodeAll(blob.Data, nil)
			r.Compressor = rpb.Compressor_ZSTD
		}
		req.Requests = append(req.Requests, r)
	}
	resp, err := b.up.cas().BatchUpdateBlobs(ctx, req)
	if err != nil {
		return nil, b.reject(instance, nil, err)
	}
	out := make(map[digestKey]*spb.Status, len(blobs))
	for _, r := range resp.GetResponses() {
		out[keyOf(r.GetDigest())] = r.GetStatus()
	}
	for _, blob := range blobs {
		k := keyOf(blob.Digest)
		st, ok := out[k]
		switch {
		case !ok:
			out[k] = statusProto(codes.Unavailable, "no status from upstream")
		case st.GetCode() == int32(codes.OK):
			b.stats.uploadedBlobs.Add(1)
			b.stats.uploadedBytes.Add(blob.Digest.SizeBytes)
		}
	}
	return out, nil
}

// ---- ByteStream plumbing ----

func readResource(instance string, d *rpb.Digest, c rpb.Compressor_Value) string {
	if c == rpb.Compressor_ZSTD {
		return path.Join(instance, "compressed-blobs/zstd", d.Hash, strconv.FormatInt(d.SizeBytes, 10))
	}
	return path.Join(instance, "blobs", d.Hash, strconv.FormatInt(d.SizeBytes, 10))
}

func writeResource(instance string, d *rpb.Digest, c rpb.Compressor_Value) string {
	return path.Join(instance, "uploads", newUUID(), readResource("", d, c))
}

func newUUID() string {
	var u [16]byte
	rand.Read(u[:])
	u[6] = u[6]&0x0f | 0x40
	u[8] = u[8]&0x3f | 0x80
	return fmt.Sprintf("%x-%x-%x-%x-%x", u[0:4], u[4:6], u[6:8], u[8:10], u[10:])
}

// streamReader turns a ByteStream Read response stream into an io.Reader.
type streamReader struct {
	stream bpb.ByteStream_ReadClient
	buf    []byte
}

func (s *streamReader) Read(p []byte) (int, error) {
	for len(s.buf) == 0 {
		resp, err := s.stream.Recv()
		if err != nil {
			return 0, err
		}
		s.buf = resp.GetData()
	}
	n := copy(p, s.buf)
	s.buf = s.buf[n:]
	return n, nil
}

// writeSender turns a ByteStream Write stream into an io.Writer that sends
// chunkSize messages. write_offset counts the bytes sent, which is what the
// spec asks for both plain and compressed uploads starting at offset 0.
type writeSender struct {
	stream   bpb.ByteStream_WriteClient
	resource string
	offset   int64
	started  bool
	buf      []byte
}

func (w *writeSender) Write(p []byte) (int, error) {
	n := len(p)
	for len(p) > 0 {
		if w.buf == nil {
			w.buf = make([]byte, 0, chunkSize)
		}
		take := min(chunkSize-len(w.buf), len(p))
		w.buf = append(w.buf, p[:take]...)
		p = p[take:]
		if len(w.buf) == chunkSize {
			if err := w.send(false); err != nil {
				return 0, err
			}
		}
	}
	return n, nil
}

func (w *writeSender) send(finish bool) error {
	req := &bpb.WriteRequest{WriteOffset: w.offset, Data: w.buf, FinishWrite: finish}
	if !w.started {
		req.ResourceName = w.resource
		w.started = true
	}
	w.offset += int64(len(w.buf))
	w.buf = nil // gRPC may still hold the sent slice
	return w.stream.Send(req)
}

func statusProto(c codes.Code, msg string) *spb.Status {
	return &spb.Status{Code: int32(c), Message: msg}
}
