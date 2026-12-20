"""The commands of `python3 -m zelium_ci` (or `python3 ci/zelium_ci`), one per module."""

import importlib
import sys

# command: (module, summary). Each module's main(argv) parses its own arguments.
COMMANDS = {
    'retry': ('retry', 'run a command until it succeeds, with backoff'),
    'attest': ('attest', 'gh attestation verify: verified, rejected or unchecked'),
    'slot': ('slots', "build, take apart and check the remote cache's slot names"),
    'siso-flags': ('siso', "siso's flags for the remote cache"),
    'proxy': ('proxy', 'build reapi-trust-proxy in the job; scan its logs for SECURITY: lines'),
    'cache': ('cache', 'the remote cache around a build, and its publish jobs'),
    'artifact': ('artifact', 'SHA-256 digests that bind artifacts from one job to the next'),
    'gn-args': ('gn_args', 'merge GN args files into one args.gn'),
    'smoke': ('smoke', 'the smoke test of a packaged browser'),
    'platform': ('platforms', "a platform adapter's data, as JSON"),
    'thinlto': ('thinlto', "the linker's ThinLTO cache: pack, restore, check, plan, gate"),
    'warm': ('warm', "the remote cache's warm-up: apply zelium file by file, pick a shard"),
    'release': ('release', 'release anchor and tag, package verification, publishing, notes'),
    'chain': ('chain', 'write the build-chain workflow of a platform, or check it'),
}


def usage():
    width = max(len(name) for name in COMMANDS)
    lines = ['usage: python3 -m zelium_ci COMMAND [ARGS...]', '', 'commands:']
    lines += [f'  {name:<{width}}  {summary}' for name, (_, summary) in COMMANDS.items()]
    lines += ['', 'COMMAND --help describes one.']
    return '\n'.join(lines)


def main(argv=None):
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
