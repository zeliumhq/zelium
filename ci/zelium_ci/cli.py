"""The commands of `python3 -m zelium_ci` (or `python3 ci/zelium_ci`), one per module."""

import importlib
import sys

# command: (module, summary). Each module's main(argv) parses its own arguments.
COMMANDS = {
    'retry': ('retry', 'run a command until it succeeds, with backoff'),
    'attest': ('attest', 'gh attestation verify: verified, rejected or unchecked'),
    'artifact': ('artifact', "SHA-256 digests that bind artifacts from job to job; delete a "
                             "run's artifacts"),
    'slot': ('slots', "build, take apart and check the remote cache's slot names"),
    'siso-flags': ('siso', "siso's flags for the remote cache"),
    'proxy': ('proxy', 'build reapi-trust-proxy in the job; scan its logs for SECURITY: lines'),
    'cache': ('cache', 'the remote cache around a build, and its publish jobs'),
    'thinlto': ('thinlto', "the linker's ThinLTO cache: pack, check, restore, compare, plan, "
                           'gate'),
    'warm': ('warm', "the remote cache's warm-up: apply zelium file by file, pick a shard"),
    'gn-args': ('gn_args', 'merge GN args files into one args.gn'),
    'smoke': ('smoke', 'the smoke test of a packaged browser'),
    'release': ('release', 'release tag and anchor, package verification, publishing, notes'),
    'chain': ('chain', 'write the build-chain workflow of a platform, or check it'),
    'platform': ('platforms', "a platform adapter's data, as JSON"),
}


def usage():
    width = max(len(name) for name in COMMANDS)
    lines = ['usage: python3 -m zelium_ci COMMAND [ARGS...]', '', 'commands:']
    lines += [f'  {name:<{width}}  {summary}' for name, (_, summary) in COMMANDS.items()]
    lines += ['', 'COMMAND --help describes one.']
    return '\n'.join(lines)


def main(argv=None):
    # Windows defaults redirected stdout/stderr to the legacy code page (cp1252), which cannot
    # encode thin spaces (\u2009) or other UTF-8 characters echoed from reapi-trust-proxy logs.
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(encoding='utf-8', errors='replace')
    argv = sys.argv[1:] if argv is None else list(argv)
    if not argv or argv[0] in ('-h', '--help', 'help'):
        print(usage())
        return 0 if argv else 2
    command, rest = argv[0], argv[1:]
    if command not in COMMANDS:
        print(f'zelium_ci: unknown command {command!r}\n\n{usage()}', file=sys.stderr)
        return 2
    module = importlib.import_module(f'{__package__}.{COMMANDS[command][0]}')
    status = module.main(rest)
    return 0 if status is None else status
