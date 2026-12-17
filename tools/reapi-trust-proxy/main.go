// Command reapi-trust-proxy is a local REAPI v2 endpoint for siso that treats
// the remote cache server as untrusted storage.
//
//   - CAS reads from upstream are SHA-256 verified before a single byte reaches
//     siso (see blobs.go).
//   - The ActionCache never comes from upstream: it lives in this process,
//     seeded only from manifests that CI verified with `gh attestation verify`
//     (see actioncache.go, manifest.go).
//
// See README.md for the threat model and the CI flow.
package main

import (
	"context"
	"flag"
	"fmt"
	"io"
	"log"
	"os"
	"os/signal"
	"strings"
	"syscall"
)

const usage = `usage: reapi-trust-proxy <command> [flags]

commands:
  serve          run the local REAPI endpoint for siso
  stop           ask a running serve (via its control file) to save and exit
  push-manifest  upload a signed action-cache manifest to the upstream cache
  pull-manifest  download the action-cache manifest of a slot from upstream
  push-file      upload a file CI keeps between builds (signed apart) to the upstream cache
  pull-file      download a slot's file from upstream
  stat-file      print the digest of a slot's file upstream, without downloading it
  inspect        check a manifest (format, slot, every action result) before attesting it

run "reapi-trust-proxy <command> -h" for the flags of a command.
`

// Exit codes. exitMissing lets CI tell "no manifest yet" from real failures.
const (
	exitOK      = 0
	exitFailure = 1
	exitUsage   = 2
	exitMissing = 3
)

func main() {
	log.SetFlags(log.LstdFlags | log.Lmicroseconds)
	log.SetPrefix("reapi-trust-proxy: ")
	os.Exit(run(os.Args[1:], os.Stdout))
}

func run(args []string, stdout io.Writer) int {
	if len(args) == 0 {
		fmt.Fprint(os.Stderr, usage)
		return exitUsage
	}
	cmd, args := args[0], args[1:]
	switch cmd {
	case "serve":
		cfg, err := parseServeFlags(args)
		if err != nil {
			return usageError(err)
		}
		ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
		defer stop()
		if err := runServe(ctx, cfg); err != nil {
			log.Printf("serve: %v", err)
			return exitFailure
		}
		return exitOK
	case "stop":
		return cmdStop(args, stdout)
	case "push-manifest":
		return cmdPushManifest(args, stdout)
	case "pull-manifest":
		return cmdPullManifest(args, stdout)
	case "push-file":
		return cmdPushFile(args, stdout)
	case "pull-file":
		return cmdPullFile(args, stdout)
	case "stat-file":
		return cmdStatFile(args, stdout)
	case "inspect":
		return cmdInspect(args, stdout)
	case "-h", "-help", "--help", "help":
		fmt.Fprint(stdout, usage)
		return exitOK
	default:
		fmt.Fprintf(os.Stderr, "unknown command %q\n\n%s", cmd, usage)
		return exitUsage
	}
}

func usageError(err error) int {
	if err == flag.ErrHelp {
		return exitOK
	}
	log.Print(err)
	return exitUsage
}

// stringList is a repeatable string flag.
type stringList []string

func (s *stringList) String() string     { return fmt.Sprint(*s) }
func (s *stringList) Set(v string) error { *s = append(*s, v); return nil }

// slotFiles is a repeatable SLOT=PATH flag.
type slotFiles []slotFile

type slotFile struct{ slot, path string }

func (s *slotFiles) String() string { return fmt.Sprint(*s) }

func (s *slotFiles) Set(v string) error {
	slot, path, ok := strings.Cut(v, "=")
	if !ok || path == "" {
		return fmt.Errorf("%q is not SLOT=PATH", v)
	}
	if err := validSlot(slot); err != nil {
		return err
	}
	*s = append(*s, slotFile{slot, path})
	return nil
}
