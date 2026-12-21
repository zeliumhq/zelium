"""siso's flags for zelium's remote cache: look compiles up, execute nothing remotely.

The cache is reached through reapi-trust-proxy, never directly (tools/reapi-trust-proxy). With
the tree generated with use_remoteexec=true, siso looks its remote rules (the C/C++ compiles, and
the generators of the zelium-generators config) up there and never executes remotely, so a miss,
or a hit whose blob is gone or fails its SHA-256 check, runs locally. Outputs come down when a
step hits (-output_local_strategy=full), which is where that fallback works; lazier strategies
fail a later step instead. In write mode siso also stores what it ran.

Without the cache siso gets --offline, and every step runs locally. Both get an empty -project:
with use_remoteexec, autoninja takes siso's RBE project from build/config/siso/.sisoenv, which
Chromium's tarball sets to Google's, and refuses to build with it outside Google; without a
project siso doesn't look for Google credentials either.

-reapi_insecure means plain gRPC: only the proxy may be at the address, on loopback (Windows and
macOS: the proxy on the runner) or on a private address (Linux: the proxy on the Docker bridge's
gateway, the build in a container).

    python3 ci/zelium_ci siso-flags --platform linux|windows|macos --mode off|read|write
        [--address HOST:PORT] [--instance NAME] [--jobs N] [--args-gn PATH]

prints one flag per line.
"""

from __future__ import annotations

import argparse
import ipaddress
import re
import sys

MODES = ('off', 'read', 'write')
ADDRESS_KINDS = ('loopback', 'private')
# RFC 1918's three private IPv4 blocks: 10/8, 172.16/12 and 192.168/16.
PRIVATE_NETWORKS = tuple(ipaddress.IPv4Network(block) for block in (
    (10 << 24, 8), (172 << 24 | 16 << 16, 12), (192 << 24 | 168 << 16, 16)))
CONFIG = 'zelium-generators'


class SisoError(ValueError):
    """Flags that the remote cache cannot be used with as asked"""


def _host_port(address):
    host, sep, port = str(address).rpartition(':')
    if not sep or not host or not port.isdigit() or not 0 < int(port) < 65536:
        return None, None
    return host.strip('[]'), int(port)


def check_address(address, kind):
    """Raises SisoError unless address is HOST:PORT of the kind the platform's proxy listens on

    loopback: 127.0.0.0/8, ::1 or localhost. private: an IPv4 address in 10/8, 172.16/12 or
    192.168/16, as Docker's bridge gateway has.
    """
    if kind not in ADDRESS_KINDS:
        raise ValueError(f'unknown address kind {kind!r}')
    host, port = _host_port(address)
    if host is None:
        raise SisoError(f'the proxy address must be HOST:PORT, not {address!r}')
    if kind == 'loopback':
        if host == 'localhost':
            return address
        try:
            if ipaddress.ip_address(host).is_loopback:
                return address
        except ValueError:
            pass
        raise SisoError(f'the proxy address {address!r} is not a loopback address; the remote '
                        'cache is reached through reapi-trust-proxy on loopback')
    try:
        ip = ipaddress.IPv4Address(host)
    except ValueError:
        ip = None
    if ip is None or not any(ip in network for network in PRIVATE_NETWORKS):
        raise SisoError(f'the proxy address must be a private IPv4 address and port, not '
                        f'{address!r}')
    return address


def flags(mode, address=None, instance=None, *, address_kind='loopback', jobs=None):
    """siso ninja's flags for the remote cache in mode off, read or write

    jobs replaces autoninja's -j, which it passes on as -remote_jobs when use_remoteexec is set.
    """
    if mode not in MODES:
        raise SisoError(f'unknown remote cache mode {mode!r}; expected one of {", ".join(MODES)}')
    result = ['-project=']
    if mode == 'off':
        result.append('--offline')
    else:
        if not instance:
            raise SisoError('the remote cache needs a REAPI instance name')
        result += [
            f'-reapi_address={check_address(address, address_kind)}',
            f'-reapi_instance={instance}',
            '-reapi_insecure',
            '-re_exec_enable=false',
            '-output_local_strategy=full',
            # Route every CAS read (including /showIncludes stdout on Windows) over ByteStream's
            # separate connection pool so BatchReadBlobs never starves GetActionResult lookups.
            '-reapi_byte_stream_read_threshold=1',
            f'-config={CONFIG}',
        ]
        if mode == 'write':
            result.append('-re_cache_enable_write')
    if jobs:
        result.append(f'-local_jobs={int(jobs)}')
    return result


def uses_remoteexec(args_gn_text):
    """Whether args.gn sets use_remoteexec = true, without which siso consults no cache"""
    return re.search(r'^\s*use_remoteexec\s*=\s*true\b', args_gn_text, re.M) is not None


def check_gn_args(args, require=None):
    """Raises SisoError unless args.gn (parsed, see gn_args.parse) lets siso consult the cache

    Chromium's siso config makes every rule local without use_remoteexec=true, and a compiler
    wrapper would change every action. require: more args that must have the given values (the
    platform adapter's cache_gn_args).
    """
    problems = []
    if args.get('use_remoteexec') != 'true':
        problems.append('use_remoteexec is not true, so siso never consults the cache')
    for key, value in (require or {}).items():
        if args.get(key) != value:
            problems.append(f'{key} is not {value}')
    if args.get('use_siso') == 'false':
        problems.append('use_siso is false')
    if 'cc_wrapper' in args:
        problems.append(f'cc_wrapper is set ({args["cc_wrapper"]})')
    if problems:
        raise SisoError('args.gn does not fit the remote cache: ' + '; '.join(problems))


def main(argv=None):
    from . import platforms  # pylint: disable=import-outside-toplevel

    parser = argparse.ArgumentParser(prog='siso-flags', description=__doc__.split('\n\n', 1)[0])
    parser.add_argument('--platform', required=True, choices=platforms.names())
    parser.add_argument('--mode', required=True, choices=MODES)
    parser.add_argument('--address', help="the proxy's HOST:PORT (read and write)")
    parser.add_argument('--instance', help="the REAPI instance (default: the platform's)")
    parser.add_argument('--jobs', type=int, help='local jobs, instead of autoninja -j')
    parser.add_argument('--args-gn', help='print no flags unless this args.gn sets '
                        'use_remoteexec = true')
    args = parser.parse_args(argv)
    adapter = platforms.get(args.platform)
    if args.args_gn:
        try:
            with open(args.args_gn, encoding='utf-8') as file:
                if not uses_remoteexec(file.read()):
                    return 0
        except FileNotFoundError:
            return 0
    try:
        result = flags(args.mode, args.address, args.instance or adapter.siso_instance,
                       address_kind=adapter.proxy_address, jobs=args.jobs)
    except SisoError as error:
        print(f'siso-flags: error: {error}', file=sys.stderr)
        return 1
    print('\n'.join(result))
    return 0
