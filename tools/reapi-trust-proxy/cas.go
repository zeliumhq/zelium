package main

// The REAPI services siso talks to: Capabilities, ContentAddressableStorage
// and ByteStream. Reads are answered only with verified bytes (blobs.go);
// writes are verified against their digest before they go upstream.

import (
	"context"
	"io"
	"strconv"
	"strings"

	rpb "github.com/bazelbuild/remote-apis/build/bazel/remote/execution/v2"
	semver "github.com/bazelbuild/remote-apis/build/bazel/semver"
	bpb "google.golang.org/genproto/googleapis/bytestream"
	spb "google.golang.org/genproto/googleapis/rpc/status"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/proto"
)

// maxBatchTotal is advertised to siso; it matches siso's own default.
const maxBatchTotal = 4 << 20

// maxDirectorySize bounds one Directory blob in GetTree. Real ones are a few
// KiB; the cap keeps a hostile tree from pulling huge blobs into RAM.
const maxDirectorySize = 16 << 20

// errWritesDisabled answers every CAS upload when serve runs without
// -allow-write: a read-only job must not put anything into the shared cache.
var errWritesDisabled = status.Error(codes.PermissionDenied, "CAS writes are disabled (serve -allow-write)")

// checkInstance keeps siso away from the instances that push-manifest,
// pull-manifest, push-file and pull-file reserve for their pointers: every
// name that starts with reservedInstancePrefix.
func checkInstance(instance string) error {
	if strings.HasPrefix(instance, reservedInstancePrefix) {
		return status.Errorf(codes.InvalidArgument, "instance %q is reserved", instance)
	}
	return nil
}

// capabilitiesService answers from the proxy's own policy, not upstream's:
// SHA-256 only (the one function we verify), no compression on the loopback
// hop, AC updates exactly when -allow-write is set, and no absolute symlinks
// (Chromium's outputs all live under the build directory).
type capabilitiesService struct {
	rpb.UnimplementedCapabilitiesServer
	allowWrite bool
}

func (s *capabilitiesService) GetCapabilities(_ context.Context, req *rpb.GetCapabilitiesRequest) (*rpb.ServerCapabilities, error) {
	if err := checkInstance(req.InstanceName); err != nil {
		return nil, err
	}
	return &rpb.ServerCapabilities{
		CacheCapabilities: &rpb.CacheCapabilities{
			DigestFunctions:               []rpb.DigestFunction_Value{rpb.DigestFunction_SHA256},
			ActionCacheUpdateCapabilities: &rpb.ActionCacheUpdateCapabilities{UpdateEnabled: s.allowWrite},
			MaxBatchTotalSizeBytes:        maxBatchTotal,
			SymlinkAbsolutePathStrategy:   rpb.SymlinkAbsolutePathStrategy_DISALLOWED,
		},
		LowApiVersion:  &semver.SemVer{Major: 2, Minor: 0},
		HighApiVersion: &semver.SemVer{Major: 2, Minor: 3},
	}, nil
}

type casService struct {
	rpb.UnimplementedContentAddressableStorageServer
	blobs      *blobStore
	allowWrite bool
}

func (s *casService) FindMissingBlobs(ctx context.Context, req *rpb.FindMissingBlobsRequest) (*rpb.FindMissingBlobsResponse, error) {
	if err := checkInstance(req.InstanceName); err != nil {
		return nil, err
	}
	if err := checkRequest(req.DigestFunction, req.BlobDigests...); err != nil {
		return nil, err
	}
	missing, err := s.blobs.findMissing(ctx, req.InstanceName, req.BlobDigests)
	if err != nil {
		return nil, err
	}
	return &rpb.FindMissingBlobsResponse{MissingBlobDigests: missing}, nil
}

func (s *casService) BatchUpdateBlobs(ctx context.Context, req *rpb.BatchUpdateBlobsRequest) (*rpb.BatchUpdateBlobsResponse, error) {
	if !s.allowWrite {
		s.blobs.stats.casWritesRejected.Add(1)
		return nil, errWritesDisabled
	}
	if err := checkInstance(req.InstanceName); err != nil {
		return nil, err
	}
	if err := checkRequest(req.DigestFunction); err != nil {
		return nil, err
	}
	resp := &rpb.BatchUpdateBlobsResponse{}
	var valid []*rpb.BatchUpdateBlobsRequest_Request
	for _, r := range req.Requests {
		st := checkUpload(r)
		if st == nil {
			valid = append(valid, r)
			continue
		}
		resp.Responses = append(resp.Responses, &rpb.BatchUpdateBlobsResponse_Response{Digest: r.Digest, Status: st})
	}
	if len(valid) == 0 {
		return resp, nil
	}
	statuses, err := s.blobs.batchUpdate(ctx, req.InstanceName, valid)
	if err != nil {
		return nil, err
	}
	for _, r := range valid {
		resp.Responses = append(resp.Responses, &rpb.BatchUpdateBlobsResponse_Response{Digest: r.Digest, Status: statuses[keyOf(r.Digest)]})
	}
	return resp, nil
}

// checkUpload verifies one batch upload from siso. siso is trusted, but a
// blob that does not match its digest must never reach the shared cache.
func checkUpload(r *rpb.BatchUpdateBlobsRequest_Request) *spb.Status {
	if err := validDigest(r.Digest); err != nil {
		return statusProto(codes.InvalidArgument, err.Error())
	}
	if r.Compressor != rpb.Compressor_IDENTITY {
		return statusProto(codes.InvalidArgument, "compressed uploads are not accepted, see capabilities")
	}
	v := newVerifier(r.Digest)
	if _, err := v.Write(r.Data); err != nil {
		return statusProto(codes.InvalidArgument, err.Error())
	}
	if err := v.verify(); err != nil {
		return statusProto(codes.InvalidArgument, "data does not match digest")
	}
	return nil
}

func (s *casService) BatchReadBlobs(ctx context.Context, req *rpb.BatchReadBlobsRequest) (*rpb.BatchReadBlobsResponse, error) {
	if err := checkInstance(req.InstanceName); err != nil {
		return nil, err
	}
	if err := checkRequest(req.DigestFunction, req.Digests...); err != nil {
		return nil, err
	}
	// The answer is one gRPC message; past maxMessageSize it cannot be sent,
	// and the spec says such requests are INVALID_ARGUMENT. Sizes are >= 0
	// here and each is checked before it is added, so total cannot overflow.
	var total int64
	for _, d := range req.Digests {
		if d.SizeBytes > maxMessageSize-total {
			return nil, status.Errorf(codes.InvalidArgument, "batch read of more than %d bytes, use ByteStream", maxMessageSize)
		}
		total += d.SizeBytes
	}
	s.blobs.stats.batchReads.Add(1)
	res, err := s.blobs.batchRead(ctx, req.InstanceName, req.Digests)
	if err != nil {
		return nil, err
	}
	resp := &rpb.BatchReadBlobsResponse{}
	for _, d := range req.Digests {
		resp.Responses = append(resp.Responses, res[keyOf(d)])
	}
	return resp, nil
}

// GetTree is rebuilt from verified directory blobs instead of trusting
// upstream's GetTree. Missing subtrees are omitted, as the spec allows; a
// corrupt one fails the call.
func (s *casService) GetTree(req *rpb.GetTreeRequest, stream rpb.ContentAddressableStorage_GetTreeServer) error {
	if err := checkInstance(req.InstanceName); err != nil {
		return err
	}
	if err := checkRequest(req.DigestFunction, req.RootDigest); err != nil {
		return err
	}
	if req.PageToken != "" {
		return status.Error(codes.InvalidArgument, "page tokens are not issued by this server")
	}
	if req.RootDigest.SizeBytes > maxDirectorySize {
		return status.Errorf(codes.InvalidArgument, "root directory %s is %d bytes, over the %d byte limit", req.RootDigest.Hash, req.RootDigest.SizeBytes, maxDirectorySize)
	}
	ctx := stream.Context()
	var page []*rpb.Directory
	var pageSize int
	flush := func() error {
		if len(page) == 0 {
			return nil
		}
		err := stream.Send(&rpb.GetTreeResponse{Directories: page})
		page, pageSize = nil, 0
		return err
	}
	seen := map[digestKey]bool{keyOf(req.RootDigest): true}
	level := []*rpb.Digest{req.RootDigest}
	for depth := 0; len(level) > 0; depth++ {
		res, err := s.blobs.readMany(ctx, req.InstanceName, level)
		if err != nil {
			return err
		}
		var next []*rpb.Digest
		for _, d := range level {
			r := res[keyOf(d)]
			code := codes.Code(r.GetStatus().GetCode())
			switch {
			case code == codes.NotFound && depth > 0:
				continue
			case code != codes.OK:
				return status.ErrorProto(r.GetStatus())
			}
			dir := &rpb.Directory{}
			if err := proto.Unmarshal(r.Data, dir); err != nil {
				return status.Errorf(codes.InvalidArgument, "blob %s is not a Directory: %v", d.Hash, err)
			}
			for _, child := range dir.Directories {
				if err := validDigest(child.Digest); err != nil {
					return status.Errorf(codes.InvalidArgument, "directory %s: %v", d.Hash, err)
				}
				if child.Digest.SizeBytes > maxDirectorySize {
					return status.Errorf(codes.InvalidArgument, "directory %s: child %s is %d bytes, over the %d byte limit", d.Hash, child.Digest.Hash, child.Digest.SizeBytes, maxDirectorySize)
				}
				if k := keyOf(child.Digest); !seen[k] {
					seen[k] = true
					next = append(next, child.Digest)
				}
			}
			page = append(page, dir)
			pageSize += len(r.Data)
			if len(page) >= 1000 || pageSize >= batchBytes {
				if err := flush(); err != nil {
					return err
				}
			}
		}
		level = next
	}
	return flush()
}

type byteStreamService struct {
	bpb.UnimplementedByteStreamServer
	blobs      *blobStore
	allowWrite bool
}

// Read fetches and verifies the whole blob before the first byte goes to
// siso, then serves the requested range from the verified copy.
func (s *byteStreamService) Read(req *bpb.ReadRequest, stream bpb.ByteStream_ReadServer) error {
	instance, d, err := parseResource(req.ResourceName, false)
	if err != nil {
		return err
	}
	off, limit := req.ReadOffset, req.ReadLimit
	switch {
	case off < 0 || limit < 0:
		return status.Error(codes.InvalidArgument, "negative read_offset or read_limit")
	case off > d.SizeBytes:
		return status.Errorf(codes.OutOfRange, "read_offset %d beyond blob size %d", off, d.SizeBytes)
	}
	s.blobs.stats.streamReads.Add(1)
	sp, err := s.blobs.streamBlob(stream.Context(), instance, d)
	if err != nil {
		return err
	}
	defer sp.Close()
	n := d.SizeBytes - off
	if limit > 0 && limit < n {
		n = limit
	}
	return sp.chunks(off, n, func(b []byte) error {
		return stream.Send(&bpb.ReadResponse{Data: b})
	})
}

// Write receives a whole upload, checks it against the digest in its
// resource name, and only then sends it upstream.
func (s *byteStreamService) Write(stream bpb.ByteStream_WriteServer) error {
	if !s.allowWrite {
		s.blobs.stats.casWritesRejected.Add(1)
		return errWritesDisabled
	}
	req, err := stream.Recv()
	if err != nil {
		return err
	}
	instance, d, err := parseResource(req.ResourceName, true)
	if err != nil {
		return err
	}
	sp, err := s.blobs.newSpool(d.SizeBytes)
	if err != nil {
		return err
	}
	defer sp.Close()
	v := newVerifier(d)
	sink := io.MultiWriter(v, sp)
	var got int64
	for {
		if req.WriteOffset != got {
			return status.Errorf(codes.InvalidArgument, "write_offset %d, expected %d (resumed writes are not supported)", req.WriteOffset, got)
		}
		if _, err := sink.Write(req.Data); err != nil {
			return status.Errorf(codes.InvalidArgument, "upload %s: %v", d.Hash, err)
		}
		got += int64(len(req.Data))
		if req.FinishWrite {
			break
		}
		if req, err = stream.Recv(); err == io.EOF {
			return status.Error(codes.InvalidArgument, "stream ended without finish_write")
		} else if err != nil {
			return err
		}
	}
	if err := v.verify(); err != nil {
		return status.Errorf(codes.InvalidArgument, "uploaded data does not match %s/%d", d.Hash, d.SizeBytes)
	}
	if err := s.blobs.write(stream.Context(), instance, d, sp.reader(0, d.SizeBytes)); err != nil {
		return err
	}
	return stream.SendAndClose(&bpb.WriteResponse{CommittedSize: d.SizeBytes})
}

// QueryWriteStatus: uploads are never resumable here, so the answer is
// "complete" if upstream has the blob and "nothing committed" otherwise.
func (s *byteStreamService) QueryWriteStatus(ctx context.Context, req *bpb.QueryWriteStatusRequest) (*bpb.QueryWriteStatusResponse, error) {
	instance, d, err := parseResource(req.ResourceName, true)
	if err != nil {
		return nil, err
	}
	missing, err := s.blobs.findMissing(ctx, instance, []*rpb.Digest{d})
	if err != nil {
		return nil, err
	}
	if len(missing) > 0 {
		return &bpb.QueryWriteStatusResponse{}, nil
	}
	return &bpb.QueryWriteStatusResponse{CommittedSize: d.SizeBytes, Complete: true}, nil
}

// parseResource parses "{instance}/blobs/{hash}/{size}" for reads and
// "{instance}/uploads/{uuid}/blobs/{hash}/{size}[/metadata]" for writes.
// compressed-blobs are refused (capabilities advertise identity only), and so
// is the reserved manifest instance.
func parseResource(name string, upload bool) (instance string, d *rpb.Digest, err error) {
	bad := func(why string) (string, *rpb.Digest, error) {
		return "", nil, status.Errorf(codes.InvalidArgument, "resource %q: %s", name, why)
	}
	parts := strings.Split(name, "/")
	i := 0
	for i < len(parts) && parts[i] != "blobs" && parts[i] != "compressed-blobs" {
		i++
	}
	switch {
	case i == len(parts):
		return bad("no blobs segment")
	case parts[i] == "compressed-blobs":
		return bad("compressed-blobs are not served, see capabilities")
	}
	prefix, rest := parts[:i], parts[i+1:]
	if upload {
		if len(prefix) < 2 || prefix[len(prefix)-2] != "uploads" {
			return bad("not an upload resource")
		}
		prefix = prefix[:len(prefix)-2]
	} else if len(rest) != 2 {
		return bad("expected blobs/{hash}/{size}")
	}
	if len(rest) < 2 {
		return bad("expected blobs/{hash}/{size}")
	}
	size, perr := strconv.ParseInt(rest[1], 10, 64)
	if perr != nil {
		return bad("bad size")
	}
	d = &rpb.Digest{Hash: rest[0], SizeBytes: size}
	if err := validDigest(d); err != nil {
		return bad(err.Error())
	}
	instance = strings.Join(prefix, "/")
	if err := checkInstance(instance); err != nil {
		return "", nil, err
	}
	return instance, d, nil
}
