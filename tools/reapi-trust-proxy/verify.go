package main

// The security core: digest checks for everything read from upstream.
//
// copyVerified decompresses (if upstream chose zstd), size-limits, SHA-256
// hashes and compares each blob with the digest that was asked for. Callers
// get bytes only after that check passed; a mismatch becomes codes.DataLoss
// and bumps cas_mismatch_count (see blobStore.reject).

import (
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"hash"
	"io"
	"math"
	"sync"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	"github.com/klauspost/compress/zstd"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

const emptyHash = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"

// ---- digests ----

type digestKey struct {
	hash string
	size int64
}

func keyOf(d *rpb.Digest) digestKey { return digestKey{d.GetHash(), d.GetSizeBytes()} }

func validDigest(d *rpb.Digest) error {
	if d == nil {
		return errors.New("missing digest")
	}
	if len(d.Hash) != sha256.Size*2 || !isLowerHex(d.Hash) {
		return fmt.Errorf("invalid sha256 hash %q", d.Hash)
	}
	if d.SizeBytes < 0 {
		return fmt.Errorf("invalid size %d", d.SizeBytes)
	}
	return nil
}

func isLowerHex(s string) bool {
	for _, c := range []byte(s) {
		if (c < '0' || c > '9') && (c < 'a' || c > 'f') {
			return false
		}
	}
	return true
}

func digestOf(data []byte) *rpb.Digest {
	sum := sha256.Sum256(data)
	return &rpb.Digest{Hash: hex.EncodeToString(sum[:]), SizeBytes: int64(len(data))}
}

// checkRequest rejects anything but SHA-256: it is the only function the proxy
// verifies, so it is the only one it serves.
func checkRequest(fn rpb.DigestFunction_Value, digests ...*rpb.Digest) error {
	if fn != rpb.DigestFunction_UNKNOWN && fn != rpb.DigestFunction_SHA256 {
		return status.Errorf(codes.InvalidArgument, "digest function %s not supported, only SHA256", fn)
	}
	for _, d := range digests {
		if err := validDigest(d); err != nil {
			return status.Error(codes.InvalidArgument, err.Error())
		}
	}
	return nil
}

// ---- verification ----

// mismatchError means upstream sent bytes that are not the blob we asked for.
type mismatchError struct {
	d      digestKey
	reason string
}

func (e *mismatchError) Error() string {
	return fmt.Sprintf("upstream sent corrupt data for blob %s/%d: %s", e.d.hash, e.d.size, e.reason)
}

// verifier hashes and counts what is written to it and refuses to go past
// the expected size.
type verifier struct {
	want digestKey
	h    hash.Hash
	n    int64
}

func newVerifier(d *rpb.Digest) *verifier { return &verifier{want: keyOf(d), h: sha256.New()} }

func (v *verifier) Write(p []byte) (int, error) {
	if v.n+int64(len(p)) > v.want.size {
		return 0, fmt.Errorf("more than the expected %d bytes", v.want.size)
	}
	v.h.Write(p)
	v.n += int64(len(p))
	return len(p), nil
}

func (v *verifier) verify() error {
	if v.n != v.want.size {
		return &mismatchError{v.want, fmt.Sprintf("got %d bytes", v.n)}
	}
	if got := hex.EncodeToString(v.h.Sum(nil)); got != v.want.hash {
		return &mismatchError{v.want, "sha256 is " + got}
	}
	return nil
}

var zstdDecoders = sync.Pool{New: func() any {
	// Synchronous decoding; the window cap bounds what a hostile frame header
	// can make us allocate (encoders at normal levels use <= 8 MiB).
	d, err := zstd.NewReader(nil, zstd.WithDecoderConcurrency(1), zstd.WithDecoderMaxWindow(64<<20))
	if err != nil {
		panic(err)
	}
	return d
}}

var zstdEncoders = sync.Pool{New: func() any {
	e, err := zstd.NewWriter(nil, zstd.WithEncoderConcurrency(1))
	if err != nil {
		panic(err)
	}
	return e
}}

// zstdBatch compresses whole batch-upload payloads; EncodeAll is goroutine-safe.
var zstdBatch, _ = zstd.NewWriter(nil, zstd.WithEncoderConcurrency(1))

// maxCompressedSize bounds the compressed bytes read for a blob of size
// bytes. zstd adds a few bytes per 128 KiB block plus a frame header, so twice
// the size plus 1 MiB fits any honest encoder, while a server that pads the
// stream (e.g. with endless skippable frames, which produce no output) is cut
// off instead of being read forever.
func maxCompressedSize(size int64) int64 {
	const slack = 1 << 20
	if size > (math.MaxInt64-slack)/2 {
		return math.MaxInt64
	}
	return 2*max(size, 0) + slack
}

// copyVerified decodes src (compressed with c) into dst and returns nil only
// if the result is exactly blob d. Errors from src are returned as they are
// (gRPC status from upstream), errors from dst too; anything else, including
// a broken zstd stream, is a *mismatchError.
//
// dst may already hold bytes when this fails: callers must discard it then.
func copyVerified(dst io.Writer, src io.Reader, c rpb.Compressor_Value, d *rpb.Digest) error {
	in := &errReader{r: src}
	out := &errWriter{w: dst}
	v := newVerifier(d)
	sink := io.MultiWriter(v, out)
	var err error
	switch c {
	case rpb.Compressor_IDENTITY:
		_, err = io.Copy(sink, io.LimitReader(in, d.SizeBytes+1))
	case rpb.Compressor_ZSTD:
		dec := zstdDecoders.Get().(*zstd.Decoder)
		if err = dec.Reset(io.LimitReader(in, maxCompressedSize(d.SizeBytes))); err == nil {
			_, err = io.Copy(sink, io.LimitReader(dec, d.SizeBytes+1))
		}
		dec.Reset(nil)
		zstdDecoders.Put(dec)
	default:
		err = fmt.Errorf("unexpected compressor %s", c)
	}
	switch {
	case in.err != nil && in.err != io.EOF:
		return in.err
	case out.err != nil:
		return out.err
	case err != nil:
		return &mismatchError{keyOf(d), err.Error()}
	}
	return v.verify()
}

type errReader struct {
	r   io.Reader
	err error
}

func (e *errReader) Read(p []byte) (int, error) {
	n, err := e.r.Read(p)
	if err != nil {
		e.err = err
	}
	return n, err
}

type errWriter struct {
	w   io.Writer
	err error
}

func (e *errWriter) Write(p []byte) (int, error) {
	n, err := e.w.Write(p)
	if err != nil {
		e.err = err
	}
	return n, err
}
