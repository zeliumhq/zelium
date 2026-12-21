import json
import re
import unittest

import support
from zelium_ci import attest, platforms, slots
from zelium_ci.platforms import PlatformAdapter

LINUX_CLANG = '../../third_party/llvm-build/Release+Asserts/bin/clang'


class RegistryTest(unittest.TestCase):
    def test_names_and_aliases(self):
        self.assertEqual(platforms.names(), ['linux', 'macos', 'windows'])
        self.assertIs(platforms.get('win'), platforms.WINDOWS)
        self.assertIs(platforms.get('Windows'), platforms.WINDOWS)
        self.assertIs(platforms.get('mac'), platforms.MACOS)
        self.assertIs(platforms.get(platforms.LINUX), platforms.LINUX)
        self.assertEqual([a.name for a in platforms.adapters()], ['linux', 'macos', 'windows'])
        with self.assertRaisesRegex(KeyError, 'unknown platform'):
            platforms.get('beos')

    def test_register(self):
        with self.assertRaises(ValueError):
            platforms.register(platforms.LINUX)
        with self.assertRaises(TypeError):
            platforms.register({'name': 'x'})

    def test_adapter_validation(self):
        with self.assertRaises(ValueError):
            PlatformAdapter(name='x', proxy_address='public')
        with self.assertRaises(ValueError):
            PlatformAdapter(name='x', gn_order='middle')

    def test_frozen(self):
        with self.assertRaises(Exception):
            platforms.LINUX.siso_instance = 'other'


class DataTest(unittest.TestCase):
    """The adapters hold what the CI repositories had in their own copies"""

    def test_linux(self):
        linux = platforms.get('linux')
        self.assertEqual(linux.ci_repository, 'zeliumhq/zelium-linux')
        self.assertEqual(linux.helium_chromium_path, 'helium-linux/helium-chromium')
        self.assertEqual(linux.roots, ('chrome', 'chromedriver'))
        self.assertEqual(linux.siso_instance, 'default_instance')
        self.assertEqual(linux.proxy_address, 'private')
        self.assertEqual(linux.thinlto_format, 'zelium-thinlto-1')
        self.assertEqual(linux.build_signer, 'build-parts.yml')
        self.assertEqual(linux.warm_signer, 'warm-helium-shard.yml')
        self.assertEqual((linux.gn_order, linux.gn_style), ('last', 'spaced'))
        self.assertEqual(linux.cache_gn_args, {})

    def test_windows(self):
        windows = platforms.get('windows')
        self.assertEqual(windows.ci_repository, 'zeliumhq/zelium-windows')
        self.assertEqual(windows.helium_chromium_path, 'helium-windows/helium-chromium')
        self.assertEqual(windows.roots, ('chrome', 'setup', 'mini_installer'))
        self.assertEqual(windows.siso_instance, 'main')
        self.assertEqual(windows.proxy_address, 'loopback')
        self.assertEqual(windows.thinlto_format, 'zelium-thinlto-win-1')
        self.assertEqual(windows.build_signer, 'build-steps.yml')
        self.assertEqual((windows.gn_order, windows.gn_style), ('first', 'compact'))
        self.assertEqual(windows.cache_gn_args, {'use_clang_modules': 'false'})
        self.assertEqual(windows.exe_suffix, '.exe')

    def test_macos(self):
        macos = platforms.get('macos')
        self.assertEqual(macos.ci_repository, 'zeliumhq/zelium-macos')
        self.assertEqual(macos.helium_chromium_path, 'helium-macos/helium-chromium')
        self.assertEqual(macos.roots, ('chrome',))
        self.assertEqual(macos.siso_instance, 'main')
        self.assertEqual(macos.proxy_address, 'loopback')
        self.assertEqual(macos.thinlto_format, 'zelium-thinlto-mac-1')
        self.assertEqual(macos.build_signer, 'build-parts.yml')
        self.assertEqual(macos.warm_signer, 'warm-helium-shard.yml')
        self.assertEqual((macos.gn_order, macos.gn_style), ('first', 'compact'))
        self.assertEqual(macos.cache_gn_args, {'use_clang_modules': 'false'})
        self.assertEqual(macos.exe_suffix, '')
        self.assertEqual(macos.linked, ('obj/chrome/chrome_framework_shared_library/'
                                        'Zelium Framework', 'obj/chrome/chrome_app_executable/'
                                        'Zelium'))
        # No two platforms share a slot, a format or a repository.
        for field in ('slot_prefix', 'thinlto_format', 'ci_repository', 'helium_platform'):
            values = [getattr(adapter, field) for adapter in platforms.adapters()]
            self.assertEqual(len(values), len(set(values)), field)

    def test_macos_compiles(self):
        macos = platforms.get('macos')
        command = f'{LINUX_CLANG}++ -MD -c ../../base/a.mm -o obj/base/a.o'
        for rule in ('cxx', 'cc', 'cxx_module', 'objc', 'objcxx', 'clang_x64_cxx'):
            self.assertTrue(macos.is_compile(rule, command), rule)
        for rule in ('link', 'solink', 'asm', 'swift', 'copy_bundle_data', 'compile_xcassets'):
            self.assertFalse(macos.is_compile(rule, command), rule)
        self.assertFalse(macos.is_compile('objcxx', 'ccache ' + command))
        self.assertFalse(macos.is_compile('cxx', '/usr/bin/clang++ -c a.cc'))

    def test_linux_compiles(self):
        linux = platforms.get('linux')
        command = f'{LINUX_CLANG}++ -MD -c ../../base/a.cc -o obj/base/a.o'
        for rule in ('cxx', 'cc', 'cxx_module', 'objc', 'objcxx', 'clang_x64_cxx'):
            self.assertTrue(linux.is_compile(rule, command), rule)
        for rule in ('link', 'solink', 'asm', 'rust_bin', 'stamp', 'cxxx'):
            self.assertFalse(linux.is_compile(rule, command), rule)
        self.assertFalse(linux.is_compile('cxx', 'ccache ' + command))
        self.assertFalse(linux.is_compile('cxx', '/usr/bin/clang++ -c a.cc'))

    def test_windows_compiles(self):
        windows = platforms.get('windows')
        command = ('ninja -t msvc -e environment.x64 -- '
                   '..\\..\\third_party\\llvm-build\\Release+Asserts\\bin\\clang-cl.exe /c a.cc')
        for rule in ('cc', 'cxx', 'win_clang_x64_cxx'):
            self.assertTrue(windows.is_compile(rule, command), rule)
        for rule in ('cxx_module', 'objc', 'asm', 'rc', 'link'):
            self.assertFalse(windows.is_compile(rule, command), rule)
        self.assertTrue(windows.is_compile('cxx', '"C:/llvm/bin/clang-cl" /c a.cc'))
        self.assertFalse(windows.is_compile('cxx', 'ml64.exe /c a.asm'))
        self.assertFalse(windows.is_compile('cxx', 'clang-cl-wrapper /c a.cc'))

    def test_link_edges(self):
        linux = platforms.get('linux').link_edge
        ninja = (b'build ./zelium: link obj/a.o\n'
                 b'build ./chromedriver.unstripped: link obj/b.o\n'
                 b'build ./other: link obj/c.o\n'
                 b'build ./helium: solink obj/d.o\n')
        self.assertEqual(linux.findall(ninja), [b'zelium', b'chromedriver.unstripped'])
        windows = platforms.get('windows').link_edge
        ninja = (b'build chrome.dll chrome.dll.lib chrome.dll.pdb: solink obj/a.obj\n'
                 b'build ./setup.exe | setup.exe.pdb: link obj/b.obj\n'
                 b'build mini_installer.exe: link obj/c.obj\n'
                 b'build chrome.exe.manifest: copy x\n'
                 b'build chrome_elf.dll: solink obj/d.obj\n')
        self.assertEqual(windows.findall(ninja),
                         [b'chrome.dll', b'setup.exe', b'mini_installer.exe'])
        # macOS: names with spaces, escaped as Ninja does; implicit outputs after the first.
        macos = platforms.get('macos').link_edge
        ninja = (b'build obj/chrome/chrome_framework_shared_library/Zelium$ Framework '
                 b'obj/chrome/chrome_framework_shared_library/Zelium$ Framework.TOC '
                 b'./Zelium$ Framework.unstripped: solink obj/a.o\n'
                 b'build obj/chrome/chrome_app_executable/Zelium | '
                 b'obj/chrome/chrome_app_executable/Zelium.unstripped: link obj/b.o\n'
                 b'build obj/chrome/chrome_helper_app_gpu_executable/Zelium$ Helper$ (GPU): '
                 b'link obj/c.o\n'
                 b'build ./chrome_crashpad_handler: link obj/d.o\n'
                 b'build libvulkan.dylib libvulkan.dylib.TOC: solink obj/e.o\n'
                 b'build libEGL.dylib libEGL.dylib.TOC: solink obj/f.o\n'
                 b'build ./chromedriver.unstripped: link obj/g.o\n'
                 b'build obj/chrome/updater/mac/Zelium$ Updater: link obj/h.o\n'
                 b'build obj/chrome/chrome_framework_shared_library/Zelium$ Framework.stamp: '
                 b'stamp x\n')
        self.assertEqual(macos.findall(ninja), [
            b'obj/chrome/chrome_framework_shared_library/Zelium$ Framework',
            b'obj/chrome/chrome_app_executable/Zelium',
            b'obj/chrome/chrome_helper_app_gpu_executable/Zelium$ Helper$ (GPU)',
            b'chrome_crashpad_handler', b'libvulkan.dylib'])

    def test_slots(self):
        self.assertEqual(platforms.get('linux').build_slot('x64', pgo=False),
                         'linux-x64-official-nopgo')
        self.assertEqual(platforms.get('windows').build_slot('arm64'), 'win-arm64-official')
        self.assertEqual(platforms.get('windows').repro_slot('x64', 255), 'win-x64-repro-ff')
        self.assertEqual(platforms.get('macos').build_slot('arm64'), 'mac-arm64-official')
        self.assertEqual(platforms.get('macos').build_slot('x64', pgo=False, repro=True,
                                                           epoch=3),
                         'mac-x64-official-nopgo-repro_e3')
        self.assertEqual(platforms.get('macos').repro_slot('x64', 255), 'mac-x64-repro-ff')
        self.assertEqual(slots.parse(platforms.get('linux').build_slot('x64', epoch=4)).epoch, 4)

    def test_signers(self):
        windows = platforms.get('windows')
        self.assertEqual(windows.signer_identity(),
                         'https://github.com/zeliumhq/zelium-windows/.github/workflows/'
                         'build-steps.yml@refs/heads/main')
        self.assertTrue(windows.signer_identity(windows.warm_signer).endswith(
            '/warm-helium-shard.yml@refs/heads/main'))
        macos = platforms.get('macos')
        self.assertEqual(macos.signer_identity(),
                         'https://github.com/zeliumhq/zelium-macos/.github/workflows/'
                         'build-parts.yml@refs/heads/main')
        self.assertEqual(macos.signer_identity(macos.warm_signer),
                         'https://github.com/zeliumhq/zelium-macos/.github/workflows/'
                         'warm-helium-shard.yml@refs/heads/main')
        policy = macos.attest_policy(
            run_invocation_uri=attest.run_invocation_uri('zeliumhq/zelium-macos', 7))
        self.assertEqual(policy.repo, 'zeliumhq/zelium-macos')
        self.assertTrue(policy.deny_self_hosted_runners)
        policy = platforms.get('linux').attest_policy(
            run_invocation_uri=attest.run_invocation_uri('zeliumhq/zelium-linux', 7))
        self.assertEqual(policy.repo, 'zeliumhq/zelium-linux')
        self.assertTrue(policy.cert_identity.endswith('/build-parts.yml@refs/heads/main'))
        self.assertEqual(policy.source_ref, 'refs/heads/main')
        self.assertTrue(policy.deny_self_hosted_runners)

    def test_describe_is_json(self):
        for adapter in platforms.adapters():
            data = json.loads(json.dumps(adapter.describe()))
            self.assertEqual(data['name'], adapter.name)
            re.compile(data['compile_rule'])
            re.compile(data['link_edge'].encode())

    def test_main(self):
        with support.captured() as (out, _):
            self.assertEqual(platforms.main(['win']), 0)
        self.assertEqual(json.loads(out.getvalue())['slot_prefix'], 'win')
        with support.captured():
            self.assertEqual(platforms.main(['beos']), 2)
            self.assertEqual(platforms.main([]), 2)


if __name__ == '__main__':
    unittest.main()
