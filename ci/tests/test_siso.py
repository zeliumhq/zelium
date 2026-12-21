import ipaddress
import unittest

import support
from zelium_ci import platforms, siso
from zelium_ci.siso import SisoError

# The proxy on the gateway of Docker's default bridge network, 172.17/16 (Linux), and on loopback
# (Windows).
DOCKER_BRIDGE = ipaddress.IPv4Network((172 << 24 | 17 << 16, 16))
BRIDGE = f'{DOCKER_BRIDGE[1]}:9092'
LOOPBACK = '127.0.0.1:9092'

# What zelium-linux's scripts/shared.sh siso_cache_flags gave, in write mode.
LINUX_WRITE = ['-project=', f'-reapi_address={BRIDGE}', '-reapi_instance=default_instance',
               '-reapi_insecure', '-re_exec_enable=false', '-output_local_strategy=full',
               '-reapi_byte_stream_read_threshold=1', '-config=zelium-generators',
               '-re_cache_enable_write']
# What zelium-windows' remote_cache.siso_flags('read', jobs=8) gave.
WINDOWS_READ = ['-project=', f'-reapi_address={LOOPBACK}', '-reapi_instance=main',
                '-reapi_insecure', '-re_exec_enable=false', '-output_local_strategy=full',
                '-reapi_byte_stream_read_threshold=1', '-config=zelium-generators',
                '-local_jobs=8']


class FlagsTest(unittest.TestCase):
    def test_linux_parity(self):
        flags = platforms.get('linux').siso_flags('write', BRIDGE)
        self.assertEqual(flags, LINUX_WRITE)
        read = platforms.get('linux').siso_flags('read', BRIDGE)
        self.assertEqual(read, LINUX_WRITE[:-1])

    def test_windows_parity(self):
        flags = platforms.get('windows').siso_flags('read', LOOPBACK, jobs=8)
        self.assertEqual(sorted(flags), sorted(WINDOWS_READ))
        self.assertEqual(flags[:2], WINDOWS_READ[:2])
        write = platforms.get('windows').siso_flags('write', LOOPBACK)
        self.assertIn('-re_cache_enable_write', write)
        self.assertEqual(platforms.get('windows').siso_flags('read', LOOPBACK, instance='other')[2],
                         '-reapi_instance=other')

    def test_macos(self):
        # The proxy on the runner, as on Windows; the instance helium-macos' configure_siso
        # exports when a REAPI address is set.
        macos = platforms.get('macos')
        self.assertEqual(macos.siso_flags('read', LOOPBACK, jobs=8), WINDOWS_READ)
        self.assertEqual(macos.siso_flags('write', LOOPBACK)[-1], '-re_cache_enable_write')
        with self.assertRaises(SisoError):
            macos.siso_flags('read', BRIDGE)

    def test_offline(self):
        self.assertEqual(siso.flags('off'), ['-project=', '--offline'])
        self.assertEqual(siso.flags('off', jobs=4), ['-project=', '--offline', '-local_jobs=4'])

    def test_errors(self):
        with self.assertRaises(SisoError):
            siso.flags('rw', LOOPBACK, 'main')
        with self.assertRaises(SisoError):
            siso.flags('read', LOOPBACK, '')
        with self.assertRaises(SisoError):
            siso.flags('read', None, 'main')


class AddressTest(unittest.TestCase):
    def test_loopback(self):
        for address in ('127.0.0.1:9092', '127.1.2.3:1', 'localhost:80', '[::1]:9092'):
            self.assertEqual(siso.check_address(address, 'loopback'), address)
        for address in (BRIDGE, '0.0.0.0:9092', 'example.com:443', '127.0.0.1',
                        '127.0.0.1:0', '127.0.0.1:65536', ':9092', '127.0.0.1:x'):
            with self.assertRaises(SisoError, msg=address):
                siso.check_address(address, 'loopback')

    def test_private_blocks_are_rfc_1918(self):
        self.assertEqual([(int(n.network_address), n.prefixlen) for n in siso.PRIVATE_NETWORKS],
                         [(0x0A000000, 8), (0xAC100000, 12), (0xC0A80000, 16)])

    def test_private_like_the_shell_regex(self):
        # zelium-linux's shared.sh took 10/8, 172.16/12 and 192.168/16 and nothing else: in each
        # block its first, second and last address pass, the ones just outside it do not.
        for network in siso.PRIVATE_NETWORKS:
            for address in (network[0], network[1], network[-1]):
                self.assertEqual(siso.check_address(f'{address}:9092', 'private'),
                                 f'{address}:9092')
            for address in (network.network_address - 1, network.broadcast_address + 1):
                with self.assertRaises(SisoError, msg=str(address)):
                    siso.check_address(f'{address}:9092', 'private')
        self.assertEqual(siso.check_address(BRIDGE, 'private'), BRIDGE)
        for address in ('127.0.0.1:9092', '8.8.8.8:53', 'localhost:9092', '[fd00::1]:9092',
                        str(DOCKER_BRIDGE[1]), f'{DOCKER_BRIDGE[1]}:0'):
            with self.assertRaises(SisoError, msg=address):
                siso.check_address(address, 'private')
        with self.assertRaises(ValueError):
            siso.check_address(BRIDGE, 'public')


class GnArgsTest(unittest.TestCase):
    def test_uses_remoteexec(self):
        self.assertTrue(siso.uses_remoteexec('a=1\nuse_remoteexec=true\n'))
        self.assertTrue(siso.uses_remoteexec('use_remoteexec = true # yes\n'))
        self.assertFalse(siso.uses_remoteexec('use_remoteexec=false\n'))
        self.assertFalse(siso.uses_remoteexec('# use_remoteexec=true\n'))
        self.assertFalse(siso.uses_remoteexec('use_remoteexec=true_ish\n'))

    def test_check_gn_args(self):
        windows = platforms.get('windows').cache_gn_args
        good = {'use_remoteexec': 'true', 'use_clang_modules': 'false'}
        siso.check_gn_args(good, windows)
        siso.check_gn_args({'use_remoteexec': 'true'})  # Linux sets no use_clang_modules
        with self.assertRaisesRegex(SisoError, 'use_clang_modules is not false'):
            siso.check_gn_args({'use_remoteexec': 'true'}, windows)
        with self.assertRaisesRegex(SisoError, 'use_remoteexec is not true.*cc_wrapper is set'):
            siso.check_gn_args({'cc_wrapper': '"sccache"'})
        with self.assertRaisesRegex(SisoError, 'use_siso is false'):
            siso.check_gn_args({**good, 'use_siso': 'false'}, windows)
        # macOS: clang modules off too; dSYMs and symbols are Helium's business.
        macos = platforms.get('macos').cache_gn_args
        siso.check_gn_args({**good, 'enable_dsyms': 'false', 'symbol_level': '0'}, macos)
        with self.assertRaisesRegex(SisoError, 'use_clang_modules is not false'):
            siso.check_gn_args({'use_remoteexec': 'true', 'enable_dsyms': 'false'}, macos)


class MainTest(unittest.TestCase):
    def run_main(self, *args):
        with support.captured() as (out, err):
            status = siso.main(list(args))
        return status, out.getvalue().splitlines(), err.getvalue()

    def test_prints_flags(self):
        status, lines, _ = self.run_main('--platform', 'linux', '--mode', 'write', '--address',
                                         BRIDGE)
        self.assertEqual((status, lines), (0, LINUX_WRITE))
        status, lines, _ = self.run_main('--platform', 'windows', '--mode', 'off')
        self.assertEqual((status, lines), (0, ['-project=', '--offline']))
        status, lines, _ = self.run_main('--platform', 'macos', '--mode', 'read', '--address',
                                         LOOPBACK, '--jobs', '8')
        self.assertEqual((status, lines), (0, WINDOWS_READ))

    def test_wrong_address(self):
        status, lines, err = self.run_main('--platform', 'windows', '--mode', 'read',
                                           '--address', BRIDGE)
        self.assertEqual((status, lines), (1, []))
        self.assertIn('not a loopback address', err)

    def test_args_gn_without_remoteexec_gets_nothing(self):
        with support.temporary_dir() as path:
            args_gn = path / 'args.gn'
            args_gn.write_text('is_debug=false\n', encoding='utf-8')
            self.assertEqual(self.run_main('--platform', 'linux', '--mode', 'read', '--address',
                                           BRIDGE, '--args-gn', str(args_gn))[:2], (0, []))
            self.assertEqual(self.run_main('--platform', 'linux', '--mode', 'read', '--address',
                                           BRIDGE, '--args-gn', str(path / 'none'))[:2], (0, []))
            args_gn.write_text('use_remoteexec=true\n', encoding='utf-8')
            self.assertEqual(self.run_main('--platform', 'linux', '--mode', 'read', '--address',
                                           BRIDGE, '--args-gn', str(args_gn))[1],
                             LINUX_WRITE[:-1])


if __name__ == '__main__':
    unittest.main()
