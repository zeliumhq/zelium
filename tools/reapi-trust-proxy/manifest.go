package main

// Manifest: the action cache of one slot, as a file CI can attest.
//
// File = zstd( raw ), with zstd's own checksum. raw is:
//
//	magic        "ZLMACv1\n" (8 bytes)
//	version      uvarint, 1
//	slot         string                       e.g. "win-x64-official"
//	created_unix varint                       seconds, informational
//	generation   uvarint                      run counter, see actioncache.go
//	count        uvarint
//	count x entry, strictly increasing by (instance, hash, size):
//	  instance   string
//	  hash       32 bytes                     sha256 of the Action
//	  size       uvarint                      size of the Action
//	  last_gen   uvarint                      generation that last used it
//	  result     bytes                        serialized ActionResult
//
// string/bytes = uvarint length + data. The same entries always encode to the
// same bytes; decoding rejects unsorted or duplicate entries and trailing data.
// Integrity and origin are NOT checked here: that is `gh attestation verify`'s
// job, done by CI before the file is passed to serve -load-ac.

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"strings"

	"github.com/klauspost/compress/zstd"
)

const (
	manifestMagic   = "ZLMACv1\n"
	manifestVersion = 1

	maxManifestRaw = 1 << 30
	maxInstanceLen = 1 << 10
	maxResultLen   = 16 << 20
	// maxManifestWindow caps the zstd window a manifest may declare.
	// encodeManifest uses at most 8 MiB.
	maxManifestWindow = 64 << 20
)

var slotPattern = regexp.MustCompile(`^[A-Za-z0-9_.-]{1,64}$`)

func validSlot(s string) error {
	if !slotPattern.MatchString(s) {
		return fmt.Errorf("invalid slot %q (want 1-64 of [A-Za-z0-9_.-])", s)
	}
	return nil
}

// inSlotFamily reports whether slot is family itself or a slot under it,
// family + "." + more: "linux-x64-official.helium-0.23.3.1.shard-1" is under
// "linux-x64-official", "linux-x64-official-nopgo" is not.
func inSlotFamily(slot, family string) bool {
	return validSlot(slot) == nil && validSlot(family) == nil &&
		(slot == family || strings.HasPrefix(slot, family+"."))
}

type manifest struct {
	Slot        string
	CreatedUnix int64
	Generation  uint64
	Entries     []manifestEntry
}

type manifestEntry struct {
	Instance string
	Hash     [32]byte
	Size     int64
	LastGen  uint64
	Result   []byte
}

var manifestEncoder, _ = zstd.NewWriter(nil,
	zstd.WithEncoderConcurrency(1), zstd.WithEncoderLevel(zstd.SpeedBetterCompression))

func encodeManifest(m *manifest) ([]byte, error) {
	if err := validSlot(m.Slot); err != nil {
		return nil, err
	}
	raw := []byte(manifestMagic)
	raw = binary.AppendUvarint(raw, manifestVersion)
	raw = appendBytes(raw, []byte(m.Slot))
	raw = binary.AppendVarint(raw, m.CreatedUnix)
	raw = binary.AppendUvarint(raw, m.Generation)
	raw = binary.AppendUvarint(raw, uint64(len(m.Entries)))
	for i, e := range m.Entries {
		if i > 0 && compareEntries(m.Entries[i-1], e) >= 0 {
			return nil, errors.New("entries not strictly sorted")
		}
		if len(e.Instance) > maxInstanceLen || len(e.Result) > maxResultLen || e.Size < 0 {
			return nil, fmt.Errorf("entry %x out of bounds", e.Hash)
		}
		raw = appendBytes(raw, []byte(e.Instance))
		raw = append(raw, e.Hash[:]...)
		raw = binary.AppendUvarint(raw, uint64(e.Size))
		raw = binary.AppendUvarint(raw, e.LastGen)
		raw = appendBytes(raw, e.Result)
	}
	return manifestEncoder.EncodeAll(raw, nil), nil
}

func appendBytes(b, s []byte) []byte {
	return append(binary.AppendUvarint(b, uint64(len(s))), s...)
}

func decodeManifest(data []byte) (*manifest, error) {
	dec, err := zstd.NewReader(bytes.NewReader(data), zstd.WithDecoderConcurrency(1),
		zstd.WithDecoderMaxMemory(maxManifestRaw), zstd.WithDecoderMaxWindow(maxManifestWindow))
	if err != nil {
		return nil, err
	}
	defer dec.Close()
	raw, err := io.ReadAll(io.LimitReader(dec, maxManifestRaw+1))
	if err != nil {
		return nil, fmt.Errorf("zstd: %w", err)
	}
	if len(raw) > maxManifestRaw {
		return nil, errors.New("manifest too large")
	}
	r := &rawReader{b: raw}
	if string(r.take(len(manifestMagic))) != manifestMagic {
		return nil, errors.New("not a manifest (bad magic)")
	}
	if v := r.uvarint(); v != manifestVersion {
		return nil, fmt.Errorf("unsupported manifest version %d", v)
	}
	m := &manifest{Slot: string(r.bytes(64))}
	m.CreatedUnix = r.varint()
	m.Generation = r.uvarint()
	n := r.uvarint()
	if r.err == nil && n > uint64(len(raw))/34 { // an entry takes at least 34 bytes
		return nil, fmt.Errorf("entry count %d exceeds file size", n)
	}
	m.Entries = make([]manifestEntry, 0, n)
	for i := uint64(0); i < n && r.err == nil; i++ {
		var e manifestEntry
		e.Instance = string(r.bytes(maxInstanceLen))
		copy(e.Hash[:], r.take(32))
		size := r.uvarint()
		e.LastGen = r.uvarint()
		e.Result = r.bytes(maxResultLen)
		if size > 1<<62 {
			r.fail("bad action size")
		}
		e.Size = int64(size)
		if i > 0 && r.err == nil && compareEntries(m.Entries[i-1], e) >= 0 {
			r.fail("entries not strictly sorted")
		}
		m.Entries = append(m.Entries, e)
	}
	if r.err != nil {
		return nil, r.err
	}
	if len(r.b) != 0 {
		return nil, errors.New("trailing bytes after entries")
	}
	if err := validSlot(m.Slot); err != nil {
		return nil, err
	}
	return m, nil
}

// rawReader reads the raw manifest; the first error sticks.
type rawReader struct {
	b   []byte
	err error
}

func (r *rawReader) fail(msg string) {
	if r.err == nil {
		r.err = errors.New("corrupt manifest: " + msg)
	}
	r.b = nil
}

func (r *rawReader) take(n int) []byte {
	if r.err != nil || n > len(r.b) {
		r.fail("truncated")
		return nil
	}
	out := r.b[:n:n]
	r.b = r.b[n:]
	return out
}

func (r *rawReader) uvarint() uint64 {
	v, n := binary.Uvarint(r.b)
	if n <= 0 {
		r.fail("bad varint")
		return 0
	}
	r.b = r.b[n:]
	return v
}

func (r *rawReader) varint() int64 {
	v, n := binary.Varint(r.b)
	if n <= 0 {
		r.fail("bad varint")
		return 0
	}
	r.b = r.b[n:]
	return v
}

func (r *rawReader) bytes(limit int) []byte {
	n := r.uvarint()
	if n > uint64(limit) {
		r.fail("field too long")
		return nil
	}
	return r.take(int(n))
}

// readManifest reads and decodes a manifest file and returns its sha256.
func readManifest(path string) (*manifest, string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, "", err
	}
	m, err := decodeManifest(data)
	if err != nil {
		return nil, "", err
	}
	sum := sha256.Sum256(data)
	return m, hex.EncodeToString(sum[:]), nil
}

// writeFileAtomic writes data next to path and renames it into place, so
// readers never see a half-written file.
func writeFileAtomic(path string, data []byte, perm os.FileMode) error {
	return writeFileAtomicFrom(path, bytes.NewReader(data), perm)
}

// writeFileAtomicFrom is writeFileAtomic for data streamed from r.
func writeFileAtomicFrom(path string, r io.Reader, perm os.FileMode) error {
	f, err := os.CreateTemp(filepath.Dir(path), filepath.Base(path)+".tmp-*")
	if err != nil {
		return err
	}
	tmp := f.Name()
	_, err = io.Copy(f, r)
	if err == nil {
		err = f.Sync()
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err == nil {
		err = os.Chmod(tmp, perm)
	}
	if err == nil {
		err = os.Rename(tmp, path)
	}
	if err != nil {
		os.Remove(tmp)
	}
	return err
}
