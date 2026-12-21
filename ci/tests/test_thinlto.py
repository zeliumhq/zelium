import datetime
import hashlib
import io
import json
import os
import shutil
import subprocess
import tarfile
import unittest
import unittest.mock
from pathlib import Path

import support
from zelium_ci import platforms, thinlto
from zelium_ci.thinlto import archive, cache, check, policy, salt
from zelium_ci.thinlto.files import Refused

KEY = '0.23.0.1-0123456789ab'
LINUX = 'zelium-thinlto-1'
WINDOWS = 'zelium-thinlto-win-1'
MACOS = 'zelium-thinlto-mac-1'
SLOT = 'linux-x86_64-official.thinlto'
HAS_ZSTD = shutil.which('zstd') is not None

# The salts the platforms' own scripts computed for these trees: a cache packed before the move to
# the shared package must still restore after it.
GOLDEN = {
    ('linux', 0): '0a08505df9c985cce1971a82776886445b2152444d1442cee94423c884182652',
    ('linux', 1): 'a2c26e1fdb43c154f0102989bea6748465442533f50ca836e838f941b3b2443c',
    ('linux', 2): 'a0e9ed8da3fb9ab9acd1bf9a0b2539c88cc9426d02bf06444d119744fda05383',
    ('linux', 3): '2d870d8f6c4c21e08f093ba61ef77a0ad8851543e48ce6f329682c8be72b2721',
    ('windows', 0): 'f764ed9c0d8ab981a2beb6a94ccef263e347eff5c8b3ae07f09e892bc734095c',
    ('windows', 1): 'cb7eaed9f67951446be8b6cced868e2820c778ad4ba727e3826109df50b49a36',
    ('windows', 2): '1d129dc7d287816db0a5e63d687db2cacba168c8fcbc31b14386d1f26f9ecdf2',
    ('windows', 3): 'f764ed9c0d8ab981a2beb6a94ccef263e347eff5c8b3ae07f09e892bc734095c',
    # The macOS format's own, from its first version on: 1 is 0 in another checkout.
    ('macos', 0): 'a844d0c8d0b097df314fbc824cfe6bb3492d25b79f98fdeb1fb16d717f997489',
    ('macos', 1): 'a844d0c8d0b097df314fbc824cfe6bb3492d25b79f98fdeb1fb16d717f997489',
    ('macos', 2): '75b6f81582f001d4f3cf56e018294cb1c06bcaa94b86ce90a2ba5de9d11642ca',
    ('macos', 3): '05d8e8baba475dc29faa5a79070a67f5cb4c9fb572802c61d4eff5750d348ca9',
    ('macos', 4): 'ff18b8f460f52224fbcc24e2d3b8596e6930d1edcb4ef5cdfaa93b739b5d717f',
}


def enter(test, context):
    """test.enterContext() of Python 3.11, for 3.10"""
    value = context.__enter__()
    test.addCleanup(context.__exit__, None, None, None)
    return value


def write(path, data):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def linux_tree(root, variant=0):
    """src/out/Default of a Linux build, as GN writes it"""
    src = Path(root) / 'src'
    out = src / 'out' / 'Default'
    write(src / 'third_party/llvm-build/Release+Asserts/cr_build_revision',
          b'llvmorg-21-init-1234-gabcdef-1\n')
    write(out / 'toolchain.ninja',
          b'rule cxx\n  command = clang++ -c $in\n  description = CXX $out\n'
          b'rule link\n  command = "python3" "../../build/toolchain/gcc_link_wrapper.py" '
          b'--output=$output -- ../../third_party/llvm-build/Release+Asserts/bin/clang++ '
          b'$ldflags -o $output @$rspfile $solibs $libs\n  description = LINK $output\n'
          b'  rspfile = $output.rsp\n  pool = link_pool\n'
          b'rule solink\n  command = solink $in\n\n')
    browser = b'zelium' if variant != 1 else b'helium'
    write(out / 'obj/chrome' / (browser.decode() + '.ninja'),
          b'defines = -DNDEBUG\n'
          b'build ./' + browser + b': link obj/chrome/main.o obj/chrome/lib.a | ../../tools/x\n'
          b'  ldflags = -Wl,--thinlto-cache-dir=thinlto-cache -flto=thin -Wl,-O2\n'
          b'  libs = -ldl -lpthread -lrt\n'
          b'  frameworks =\n'
          b'  output_extension =\n'
          b'\nbuild obj/chrome/x.o: cxx ../../chrome/x.cc\n')
    write(out / 'obj/chrome/test/chromedriver.ninja',
          b'build ./chromedriver.unstripped: link obj/chrome/test/driver.o\n'
          b'  ldflags = -Wl,--icf=all -flto=thin\n'
          b'  libs = -lm\n')
    # Not a link edge of a linked binary: not in the salt.
    write(out / 'obj/content/shell.ninja',
          b'build ./content_shell: link obj/content/shell.o\n  ldflags = -Wl,-z,now\n  libs =\n')
    write(out / 'obj/README', b'not ninja\n')
    if variant == 2:
        write(out / 'obj/chrome/test/chromedriver.ninja',
              b'build ./chromedriver.unstripped: link obj/chrome/test/driver.o\n'
              b'  ldflags = -Wl,--icf=none -flto=thin\n'
              b'  libs = -lm\n')
    if variant == 3:
        # No libs line, a CR in ldflags, and an edge as the file's last line without a line end.
        write(out / 'obj/chrome/test/chromedriver.ninja',
              b'build ./chromedriver: link obj/chrome/test/driver.o\n'
              b'  ldflags = -flto=thin\r\n'
              b'  pool = link_pool\n'
              b'build ./chromedriver.unstripped: link y')
    return out


def windows_tree(root, variant=0):
    """src/out/Default of a Windows build"""
    src = Path(root) / 'src'
    out = src / 'out' / 'Default'
    llvm = src / 'third_party/llvm-build/Release+Asserts'
    if variant == 2:
        write(llvm / 'bin/lld-link.exe', b'MZ\x90\x00 not really lld-link\n')
    else:
        write(llvm / 'cr_build_revision', b'llvmorg-21-init-5678-g123456-1\n')
    python = (b'C:\\hostedtoolcache\\windows\\Python\\3.12.10\\x64\\python.exe'
              if variant != 1 else b'"C:\\Python313\\python3.13.exe"')
    write(out / 'toolchain.ninja',
          b'rule cxx\n  command = clang-cl /c $in\n'
          b'rule link\n  command = ' + python + b' ../../build/toolchain/win/tool_wrapper.py '
          b'link-wrapper environment.x64 False ../../third_party/llvm-build/Release+Asserts/bin/'
          b'lld-link.exe /nologo /OUT:$output /PDB:$pdbname @$rspfile\r\n'
          b'  description = LINK $output\n  rspfile = $output.rsp\n  pool = link_pool\n'
          b'rule solink\n  command = ' + python + b' ../../build/toolchain/win/tool_wrapper.py '
          b'link-wrapper environment.x64 False lld-link.exe /nologo /IMPLIB:$output.lib /DLL '
          b'/OUT:$output @$rspfile\n  description = LINK(DLL) $output\n  restat = 1\n')
    stamp = b'1766000000' if variant != 3 else b'1766999999'
    write(out / 'obj/chrome/chrome_dll.ninja',
          b'build ./chrome.dll chrome.dll.lib chrome.dll.pdb: solink obj/chrome/a.obj | x\r\n'
          b'  ldflags = /lldltocache:thinlto-cache /OPT:REF /TIMESTAMP:' + stamp
          + b' /DYNAMICBASE\r\n'
          b'  libs = advapi32.lib user32.lib\r\n'
          b'  output_extension = .dll\r\n')
    write(out / 'obj/chrome/chrome_exe.ninja',
          b'build chrome.exe chrome.exe.pdb: link obj/chrome/main.obj chrome.dll.lib\n'
          b'  ldflags = /lldltocache:thinlto-cache /TIMESTAMP:' + stamp + b'\n'
          b'  libs = kernel32.lib\n')
    write(out / 'obj/chrome/installer/setup/setup.ninja',
          b'build ./setup.exe: link obj/s/setup.obj\n  ldflags = /SUBSYSTEM:WINDOWS\n')
    write(out / 'obj/chrome/installer/mini_installer/mini_installer.ninja',
          b'build mini_installer.exe | mini_installer.exe.pdb: link obj/m/mini.obj\n'
          b'  libs = setupapi.lib\n  ldflags = /FIXED:NO\n')
    write(out / 'obj/content/shell.ninja',
          b'build ./content_shell.exe: link obj/shell.obj\n  ldflags = /X\n')
    return out


# What toolchain.ninja's Info.plist steps pass of the SDK and Xcode, as Chromium 159 on the
# macos-26 images writes it.
MAC_PLIST_VALUES = (b'-s=MAC_SDK_BUILD=25F70 -s=MAC_SDK_NAME=macosx26.5 -s=XCODE_BUILD=17F42 '
                    b'-s=XCODE_VERSION=2650')


def macos_tree(root, variant=0):
    """src/out/Default of a macOS build: binaries under obj/ with spaces in their names"""
    src = Path(root) / 'src'
    out = src / 'out' / 'Default'
    write(src / 'third_party/llvm-build/Release+Asserts/cr_build_revision',
          b'llvmorg-22-init-9012-g345678-1\n')
    # 1: another checkout, with a space in its path, a while later.
    stamp = b'1766000000' if variant != 1 else b'1766999999'
    build_dir = (b'/opt/work/zelium-macos/build/src/out/Default'
                 if variant != 1 else b'/opt/work/other\\$ dir/build/src/out/Default')
    values = MAC_PLIST_VALUES if variant != 2 else MAC_PLIST_VALUES.replace(b'25F70', b'25F71')
    driver = (b'TOOL_VERSION=' + stamp + b' "python3" ../../build/toolchain/apple/'
              b'linker_driver.py -Wcrl,driver,../../third_party/llvm-build/Release+Asserts/bin/'
              b'clang++ ')
    write(out / 'toolchain.ninja',
          b'rule cxx\n  command = ../../third_party/llvm-build/Release+Asserts/bin/clang++ -c '
          b'$in\n  description = CXX $out\n'
          b'rule link\n  command = ' + driver + b'$ldflags -o "$output" "@$rspfile" $solibs '
          b'$libs $frameworks $swiftmodules\n  description = LINK $output\n'
          b'  rspfile = $output.rsp\n  pool = link_pool\n'
          b'rule solink\n  command = ' + driver + b'-shared $ldflags -o "$output" "@$rspfile" '
          b'$solibs $libs $frameworks\n  description = SOLINK $output\n  restat = 1\n'
          b'rule copy_bundle_data\n  command = ln -f $in $out\n'
          b'rule chrome_app_plist\n  command = python3 ../../build/apple/plist_util.py merge '
          + values + b' -s=CHROMIUM_SHORT_NAME=Zelium -o $out $in\n'
          b'rule chrome_helper_plist\n  command = python3 ../../build/apple/plist_util.py merge '
          + values + b' -s=EXECUTABLE_NAME=Zelium\\$ Helper -o $out $in\n')
    ldflags = (b'  ldflags = -Wcrl,unstripped,' + build_dir + b' -isysroot '
               b'sdk/xcode_links/MacOSX26.5.sdk -Wl,-cache_path_lto,thinlto-cache -flto=thin\n')
    write(out / 'obj/chrome/chrome_framework_shared_library.ninja',
          b'build obj/chrome/chrome_framework_shared_library/Zelium$ Framework '
          b'obj/chrome/chrome_framework_shared_library/Zelium$ Framework.TOC '
          b'./Zelium$ Framework.unstripped: solink obj/chrome/a.o | ../../tools/x\n'
          + ldflags +
          b'  libs = -lbsm -lcups\n'
          b'  frameworks = -framework AppKit'
          + (b' -framework Metal' if variant == 4 else b'') + b'\n'
          b'  swiftmodules =\n  output_extension =\n')
    write(out / 'obj/chrome/chrome_app_executable.ninja',
          b'build obj/chrome/chrome_app_executable/Zelium | '
          b'obj/chrome/chrome_app_executable/Zelium.unstripped: link obj/chrome/main.o\n'
          + ldflags + b'  frameworks =\n')
    write(out / 'obj/chrome/chrome_helper_app_gpu_executable.ninja',
          b'build obj/chrome/chrome_helper_app_gpu_executable/Zelium$ Helper$ (GPU): '
          b'link obj/chrome/helper.o\n'
          + (ldflags if variant != 3 else ldflags.replace(b'-flto=thin', b'-flto=thin -Wl,-x'))
          + b'  libs =\n')
    write(out / 'obj/third_party/vulkan-loader/libvulkan.ninja',
          b'build libvulkan.dylib libvulkan.dylib.TOC: solink obj/v.o\n' + ldflags)
    # Not shipped, so not in the salt: ui/gl's link-time stub, and the updater.
    write(out / 'obj/ui/gl/egl.ninja',
          b'build libEGL.dylib libEGL.dylib.TOC: solink obj/e.o\n  ldflags = -Wl,-x\n')
    write(out / 'obj/chrome/updater/updater.ninja',
          b'build obj/chrome/updater/mac/Zelium$ Updater: link obj/u.o\n  ldflags = -Wl,-y\n')
    return out


TREES = {'linux': (linux_tree, LINUX), 'windows': (windows_tree, WINDOWS),
         'macos': (macos_tree, MACOS)}


def entry(n):
    return 'llvmcache-' + hashlib.sha1(str(n).encode()).hexdigest().upper()


def quiet(function, *args, **kwargs):
    with support.captured():
        return function(*args, **kwargs)


def outputs(text):
    return dict(line.split('=', 1) for line in text.splitlines() if '=' in line)


class SaltTest(unittest.TestCase):

    def test_golden_salts_of_every_platform(self):
        for (platform, variant), digest in GOLDEN.items():
            make, fmt = TREES[platform]
            with self.subTest(platform=platform, variant=variant), support.temporary_dir() as d:
                out = make(d, variant)
                self.assertEqual(quiet(salt.salt, out, fmt, KEY), digest)

    def test_formats_are_the_adapters(self):
        for name in ('linux', 'windows', 'macos'):
            adapter = platforms.get(name)
            scheme = salt.scheme_of(adapter.thinlto_format)
            self.assertEqual(scheme.link_edge.pattern, adapter.link_edge.pattern)
            self.assertEqual(thinlto.format_of(name), adapter.thinlto_format)
        with self.assertRaises(Refused):
            salt.scheme_of('zelium-thinlto-0')

    def test_macos(self):
        with support.temporary_dir() as d:
            out = macos_tree(d)
            edges = quiet(salt.link_edges, out, salt.MACOS)
            # Ninja's escapes undone; the shipped binaries only.
            self.assertEqual(sorted(edges), [
                'libvulkan.dylib', 'obj/chrome/chrome_app_executable/Zelium',
                'obj/chrome/chrome_framework_shared_library/Zelium Framework',
                'obj/chrome/chrome_helper_app_gpu_executable/Zelium Helper (GPU)'])
            self.assertEqual(
                edges['obj/chrome/chrome_framework_shared_library/Zelium Framework'][b'frameworks'],
                b'-framework AppKit')
            for name in ('obj/chrome/chrome_app_executable/Zelium', 'libvulkan.dylib'):
                self.assertIn(name, check.default_binaries(platforms.get('macos')))
        # The variants differ from one another.
        self.assertEqual(len({GOLDEN[('macos', n)] for n in (0, 2, 3, 4)}), 4)
        # An SDK or Xcode value that toolchain.ninja does not pass, or passes twice over.
        for change in ((b'-s=MAC_SDK_BUILD=25F70 ', b''),
                       (b'-s=EXECUTABLE_NAME=', b'-s=XCODE_BUILD=17A1 -s=EXECUTABLE_NAME=')):
            with self.subTest(change=change), support.temporary_dir() as d:
                out = macos_tree(d)
                toolchain = (out / 'toolchain.ninja').read_bytes()
                self.assertIn(change[0], toolchain)
                write(out / 'toolchain.ninja', toolchain.replace(change[0], change[1]))
                with self.assertRaisesRegex(Refused, 'values of'):
                    quiet(salt.salt, out, MACOS, KEY)
        with support.temporary_dir() as d:
            out = macos_tree(d)
            (out / 'obj/chrome/chrome_framework_shared_library.ninja').unlink()
            with self.assertRaisesRegex(Refused, 'no link edge'):
                quiet(salt.salt, out, MACOS, KEY)
        # Without clang's stamp: lld itself.
        with support.temporary_dir() as d:
            out = macos_tree(d)
            llvm = Path(d) / 'src/third_party/llvm-build/Release+Asserts'
            (llvm / 'cr_build_revision').unlink()
            with self.assertRaises(Refused):
                quiet(salt.salt, out, MACOS, KEY)
            write(llvm / 'bin/lld', b'\xcf\xfa\xed\xfe not really lld\n')
            self.assertNotEqual(quiet(salt.salt, out, MACOS, KEY), GOLDEN[('macos', 0)])

    def test_key_from_the_environment_and_refused_when_bad(self):
        with support.temporary_dir() as d:
            out = linux_tree(d)
            want = GOLDEN[('linux', 0)]
            self.assertEqual(quiet(salt.salt, out, LINUX, environ={'HELIUM_KEY': KEY}), want)
            self.assertNotEqual(quiet(salt.salt, out, LINUX, '0.23.0.2-0123456789ab'), want)
            for bad in ('', '0.23.0.1', '0.23.0.1-0123456789AB', '0.23.0.1-0123456789ab\n'):
                with self.assertRaises(Refused):
                    salt.salt(out, LINUX, environ={'HELIUM_KEY': bad})

    def test_refuses_trees_it_cannot_trust(self):
        with support.temporary_dir() as d:
            out = linux_tree(d)
            # Two edges for one binary.
            write(out / 'obj/chrome/again.ninja', b'build ./zelium: link obj/x.o\n')
            with self.assertRaises(Refused):
                quiet(salt.salt, out, LINUX, KEY)
        with support.temporary_dir() as d:
            out = linux_tree(d)
            # A .ninja file that is a link: the build could point it anywhere.
            os.symlink(out / 'toolchain.ninja', out / 'obj/link.ninja')
            with self.assertRaises(Refused):
                quiet(salt.salt, out, LINUX, KEY)
        with support.temporary_dir() as d:
            out = linux_tree(d)
            (out / 'obj/chrome/zelium.ninja').unlink()
            with self.assertRaises(Refused):  # no browser edge
                quiet(salt.salt, out, LINUX, KEY)
        with support.temporary_dir() as d:
            out = windows_tree(d)
            write(out / 'toolchain.ninja', b'rule link\n  command = x\n')
            with self.assertRaises(Refused):  # no solink rule
                quiet(salt.salt, out, WINDOWS, KEY)


def tar_bytes(members):
    """A tar of (name, data or a TarInfo-tweaking callable) members"""
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode='w', format=tarfile.PAX_FORMAT) as tar:
        for name, data, kind in members:
            info = tarfile.TarInfo(name)
            if kind == 'file':
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
            else:
                info.type = {'symlink': tarfile.SYMTYPE, 'dir': tarfile.DIRTYPE,
                             'hardlink': tarfile.LNKTYPE}[kind]
                info.linkname = data.decode() if data else ''
                tar.addfile(info)
    return buffer.getvalue()


def zstd_file(path, data):
    with open(path, 'wb') as out:
        subprocess.run(['zstd', '-q', '-c'], input=data, stdout=out, check=True)


def meta(entries, total, fmt=LINUX, slot=SLOT, salt_digest='a' * 64):
    return archive.metadata(fmt, slot, salt_digest, entries, total)


@unittest.skipUnless(HAS_ZSTD, 'no zstd')
class ArchiveTest(unittest.TestCase):

    def setUp(self):
        self.dir = Path(enter(self, support.temporary_dir()))
        self.cache = self.dir / 'cache'
        self.cache.mkdir()
        self.names = [entry(n) for n in range(3)]
        for n, name in enumerate(self.names):
            (self.cache / name).write_bytes(b'object %d\n' % n * (n + 1))

    def test_round_trip(self):
        path = self.dir / 'a.tar.zst'
        total = archive.write(path, LINUX, SLOT, 'b' * 64, self.cache, self.names)
        found = archive.extract(path, LINUX, SLOT, self.dir / 'out')
        self.assertEqual(found['entries'], 3)
        self.assertEqual(found['bytes'], total)
        self.assertEqual(found['salt'], 'b' * 64)
        for name in self.names:
            self.assertEqual((self.dir / 'out' / name).read_bytes(),
                             (self.cache / name).read_bytes())
        # The metadata alone, without unpacking.
        self.assertEqual(archive.read(path, LINUX, SLOT, on_meta=lambda meta: False)['entries'], 3)
        with self.assertRaises(FileExistsError):  # never into a directory that exists
            archive.extract(path, LINUX, SLOT, self.dir / 'out')

    def test_refuses_other_formats_slots_and_names(self):
        path = self.dir / 'a.tar.zst'
        archive.write(path, LINUX, SLOT, 'b' * 64, self.cache, self.names)
        for fmt, slot in ((WINDOWS, SLOT), (LINUX, 'linux-arm64-official.thinlto')):
            with self.assertRaises(Refused):
                archive.read(path, fmt, slot)
        with self.assertRaises(Refused):
            archive.write(path, LINUX, SLOT, 'b' * 64, self.cache, ['../x'])

    def test_refuses_hostile_archives_and_leaves_nothing(self):
        good = self.names[0]
        cases = {
            'traversal': [('../evil', b'x', 'file')],
            'absolute': [('/tmp/evil', b'x', 'file')],
            'symlink': [(good, b'/etc/passwd', 'symlink')],
            'hardlink': [(good, b'zelium-thinlto.json', 'hardlink')],
            'directory': [(good, b'', 'dir')],
            'odd name': [('llvmcache-xyz', b'x', 'file')],
            'twice': [(good, b'x', 'file'), (good, b'x', 'file')],
        }
        for case, members in cases.items():
            with self.subTest(case):
                path = self.dir / f'{case}.tar.zst'
                count = len(members)
                zstd_file(path, tar_bytes([(archive.META, meta(count, count), 'file'),
                                           *members]))
                target = self.dir / f'out-{case}'
                with self.assertRaises(Refused):
                    archive.extract(path, LINUX, SLOT, target)
                self.assertFalse(target.exists())
                self.assertFalse((self.dir / 'evil').exists())

    def test_refuses_archives_that_disagree_with_their_metadata(self):
        one = [(self.names[0], b'x', 'file')]
        cases = {
            'no metadata first': [*one, (archive.META, meta(1, 1), 'file')],
            'more entries': [(archive.META, meta(0, 0), 'file'), *one],
            'fewer entries': [(archive.META, meta(2, 2), 'file'), *one],
            'more bytes': [(archive.META, meta(1, 0), 'file'), *one],
            'bad salt': [(archive.META, meta(1, 1, salt_digest='nope'), 'file'), *one],
            'empty': [],
        }
        for case, members in cases.items():
            with self.subTest(case):
                path = self.dir / 'x.tar.zst'
                zstd_file(path, tar_bytes(members))
                with self.assertRaises(Refused):
                    archive.read(path, LINUX, SLOT)
        path = self.dir / 'garbage.tar.zst'
        path.write_bytes(b'not zstd')
        with self.assertRaises(Refused):
            archive.read(path, LINUX, SLOT)

    def test_refuses_archives_cut_short_or_with_more_after_them(self):
        """What reads well up to the last entry is not enough: the whole file must be one
        archive, as zstd and tar end it"""
        path = self.dir / 'a.tar.zst'
        archive.write(path, LINUX, SLOT, 'b' * 64, self.cache, self.names)
        packed = path.read_bytes()
        plain = subprocess.run(['zstd', '-q', '-d', '-c', str(path)], capture_output=True,
                               check=True).stdout
        members = -(-len(plain.rstrip(b'\0')) // 512) * 512  # up to the end-of-archive blocks

        def compressed(data):
            return subprocess.run(['zstd', '-q', '-c'], input=data, capture_output=True,
                                  check=True).stdout

        cases = {
            'bytes appended': packed + b'more',
            'a frame appended': packed + compressed(b'x' * 4096),
            'cut short': packed[:-4],
            'no end-of-archive blocks': compressed(plain[:members]),
            'a block after the members': compressed(plain[:members] + b'x' * 512 + b'\0' * 1024),
            'too much padding': compressed(plain + b'\0' * (archive.MAX_TAIL + 1)),
        }
        for case, data in cases.items():
            with self.subTest(case):
                bad = self.dir / 'bad.tar.zst'
                bad.write_bytes(data)
                with support.captured(), self.assertRaises(Refused):
                    archive.read(bad, LINUX, SLOT)
        # NUL padding after the end, as tar writers pad records, is still the same archive.
        path.write_bytes(compressed(plain + b'\0' * 4096))
        self.assertEqual(archive.read(path, LINUX, SLOT)['entries'], 3)

    def test_refuses_what_is_not_a_regular_file_of_its_size(self):
        path = self.dir / 'a.tar.zst'
        archive.write(path, LINUX, SLOT, 'b' * 64, self.cache, self.names)
        with self.assertRaisesRegex(Refused, 'not a regular file'):
            archive.read(self.dir, LINUX, SLOT)
        with self.assertRaises(Refused):
            archive.read(self.dir / 'missing.tar.zst', LINUX, SLOT)
        if hasattr(os, 'symlink'):
            link = self.dir / 'link.tar.zst'
            try:
                os.symlink(path, link)
            except OSError:  # Windows without the privilege
                pass
            else:
                with self.assertRaisesRegex(Refused, 'not a regular file'):
                    archive.read(link, LINUX, SLOT)
        with unittest.mock.patch.object(archive, 'MAX_ARCHIVE', 10):
            with self.assertRaisesRegex(Refused, 'over 10'):
                archive.read(path, LINUX, SLOT)

    def test_reset_marker(self):
        path = self.dir / 'reset'
        path.write_bytes(archive.RESET_MARKER)
        self.assertTrue(archive.is_reset_marker(path))
        self.assertEqual(archive.reset_marker_slot(path), '')
        path.write_bytes(archive.RESET_MARKER + b'\n')
        self.assertFalse(archive.is_reset_marker(path))
        self.assertFalse(archive.is_reset_marker(self.dir / 'missing'))

    def test_bound_reset_marker(self):
        slot = 'linux-x86_64-official_e2.thinlto'
        marker = archive.reset_marker(slot)
        # Deterministic: what one job attests, another writes again byte for byte.
        self.assertEqual(marker, b'zelium-thinlto-reset-1 slot=' + slot.encode() + b'\n')
        self.assertEqual(marker, archive.reset_marker(slot))
        path = self.dir / 'reset'
        path.write_bytes(marker)
        self.assertTrue(archive.is_reset_marker(path))
        self.assertEqual(archive.reset_marker_slot(path), slot)
        for data in (marker[:-1], marker + b'\n', marker.replace(b' slot=', b' slot:'),
                     archive.RESET_MARKER + b' slot=a b\n', marker + b'x' * 200):
            path.write_bytes(data)
            self.assertIsNone(archive.reset_marker_slot(path), data)
        longest = 'a' * 64
        path.write_bytes(archive.reset_marker(longest))
        self.assertEqual(archive.reset_marker_slot(path), longest)
        for bad in ('', 'a b', 'a' * 65, 'ü'):
            with self.assertRaises(Refused):
                archive.reset_marker(bad)


class StateTest(unittest.TestCase):

    def tree(self, d, count=4):
        out = linux_tree(d)
        cache_dir = out / cache.CACHE_DIR
        cache_dir.mkdir()
        for n in range(count):
            (cache_dir / entry(n)).write_bytes(b'%d' % n)
        (cache_dir / 'not-an-entry').write_bytes(b'x')
        return out

    def test_mark_and_note_record_what_the_build_used(self):
        with support.temporary_dir() as d:
            out = self.tree(d)
            now = 1_800_000_000
            mode, count = cache.mark(out, now=now, sets_access_times=True)
            self.assertEqual((mode, count), ('atime', 4))
            info = os.stat(out / cache.CACHE_DIR / entry(0))
            self.assertEqual(int(info.st_mtime), now - cache.MARK_BACK)
            # The link read entry 1 and wrote entry 2 and a new one.
            os.utime(out / cache.CACHE_DIR / entry(1), (now + 5, now - cache.MARK_BACK))
            os.utime(out / cache.CACHE_DIR / entry(2), (now + 5, now + 5))
            (out / cache.CACHE_DIR / entry(9)).write_bytes(b'new')
            os.utime(out / cache.CACHE_DIR / entry(9), (now + 5, now + 5))
            state, entries, used = cache.note(out)
            self.assertEqual(used, {entry(1), entry(2), entry(9)})
            self.assertEqual(state['written'], {entry(2), entry(9)})
            self.assertEqual(len(entries), 5)
            # A later job adds to what the earlier ones recorded.
            cache.mark(out, now=now + 100, sets_access_times=True)
            os.utime(out / cache.CACHE_DIR / entry(3), (now + 200, now - cache.MARK_BACK))
            state, _, used = cache.note(out)
            self.assertEqual(used, {entry(3)})
            self.assertEqual(state['used'], {entry(1), entry(2), entry(3), entry(9)})

    def test_mark_probes_access_times_where_lld_does_not_set_them(self):
        with support.temporary_dir() as d:
            out = self.tree(d)
            mode, _ = cache.mark(out, sets_access_times=False)
            self.assertIn(mode, ('atime', 'all'))
            if mode == 'all':
                _, _, used = cache.note(out)
                self.assertEqual(len(used), 4)

    def test_note_needs_a_mark_and_ignores_a_tampered_state(self):
        with support.temporary_dir() as d:
            out = self.tree(d)
            with self.assertRaises(Refused):
                cache.note(out)
            (out / cache.STATE_FILE).write_text(json.dumps({
                'mode': 'atime', 'touched_after': 0, 'used': ['../x'], 'written': []}))
            self.assertIsNone(cache.load_state(out))

    def test_base(self):
        with support.temporary_dir() as d:
            out = Path(d)
            self.assertEqual(cache.read_base(out), 'cold')
            cache.write_base(out, 'restored ' + 'c' * 64)
            self.assertEqual(cache.base_digest(cache.read_base(out)), 'c' * 64)
            (out / cache.BASE_FILE).write_text('restored ../../x\n')
            self.assertEqual(cache.read_base(out), 'cold')


@unittest.skipUnless(HAS_ZSTD, 'no zstd')
class PackRestoreTest(unittest.TestCase):

    def packed(self, d, used=(1, 2)):
        out = StateTest.tree(None, Path(d) / 'one')
        now = 1_800_000_000
        cache.mark(out, now=now, sets_access_times=True)
        for n in used:
            os.utime(out / cache.CACHE_DIR / entry(n), (now + 5, now - cache.MARK_BACK))
        path = Path(d) / 'thinlto.tar.zst'
        return quiet(cache.pack, out, path, SLOT, LINUX, KEY), path

    def test_pack_and_restore(self):
        with support.temporary_dir() as d:
            done, path = self.packed(d)
            self.assertEqual((done['entries'], done['hits'], done['base']), (2, 2, 'cold'))
            self.assertEqual(done['sha256'], hashlib.sha256(path.read_bytes()).hexdigest())
            out = linux_tree(Path(d) / 'two')
            got = quiet(cache.restore, path, SLOT, out, LINUX, done['sha256'], KEY)
            self.assertEqual(got['status'], 'restored')
            self.assertEqual(sorted(os.listdir(out / cache.CACHE_DIR)), [entry(1), entry(2)])
            self.assertEqual(cache.read_base(out), f'restored {done["sha256"]}')
            self.assertFalse((out / (cache.CACHE_DIR + '.restore')).exists())

    def test_pack_of_nothing(self):
        with support.temporary_dir() as d:
            done, path = self.packed(d, used=())
            self.assertEqual((done['entries'], done['sha256']), (0, ''))
            self.assertFalse(path.exists())

    def test_restore_takes_nothing_it_should_not(self):
        with support.temporary_dir() as d:
            done, path = self.packed(d)
            # Another link configuration: stale, the build links cold.
            out = linux_tree(Path(d) / 'stale', variant=2)
            self.assertEqual(quiet(cache.restore, path, SLOT, out, LINUX, None, KEY)['status'],
                             'stale')
            self.assertFalse((out / cache.CACHE_DIR).exists())
            self.assertEqual(cache.read_base(out), 'cold')
            # Not the archive that was verified.
            out = linux_tree(Path(d) / 'swapped')
            with self.assertRaises(Refused):
                quiet(cache.restore, path, SLOT, out, LINUX, 'f' * 64, KEY)
            self.assertEqual(cache.read_base(out), 'cold')
            # A cache the tree has already stays: restore never mixes two.
            out = linux_tree(Path(d) / 'full')
            write(out / cache.CACHE_DIR / entry(7), b'x')
            with self.assertRaises(OSError):
                quiet(cache.restore, path, SLOT, out, LINUX, None, KEY)
            self.assertEqual(cache.read_base(out), 'cold')
            # The reset marker.
            marker = Path(d) / 'reset'
            marker.write_bytes(archive.RESET_MARKER)
            out = linux_tree(Path(d) / 'reset-tree')
            self.assertEqual(quiet(cache.restore, marker, SLOT, out, LINUX, None, KEY)['status'],
                             'reset')

    def test_before_build(self):
        with support.temporary_dir() as d:
            done, path = self.packed(d)
            out = linux_tree(Path(d) / 'two')
            self.assertIsNone(thinlto.before_build(out, 'linux', {}))
            environ = {'ZELIUM_THINLTO_SLOT': SLOT, 'ZELIUM_THINLTO_ARCHIVE': str(path),
                       'ZELIUM_THINLTO_SHA256': done['sha256'], 'ZELIUM_THINLTO_MARK': 'true',
                       'HELIUM_KEY': KEY}
            self.assertEqual(quiet(thinlto.before_build, out, 'linux', environ), 'restored')
            self.assertFalse(path.exists())  # the archive is not left in the tree's way
            self.assertIsNotNone(cache.load_state(out))
            # Later jobs only mark.
            self.assertIsNone(quiet(thinlto.before_build, out, 'linux', environ))
            cold = linux_tree(Path(d) / 'cold')
            self.assertEqual(quiet(thinlto.before_build, cold, 'linux', environ), 'cold')


class CheckTest(unittest.TestCase):

    def setUp(self):
        self.dir = Path(enter(self, support.temporary_dir()))
        self.out = self.dir / 'out'
        (self.out / cache.CACHE_DIR).mkdir(parents=True)
        for n in range(3):
            (self.out / cache.CACHE_DIR / entry(n)).write_bytes(b'%d' % n)
        for name in ('chrome.dll', 'chrome.exe', 'setup.exe', 'mini_installer.exe'):
            (self.out / name).write_bytes(name.encode())
        self.check = self.dir / 'check'
        quiet(check.aside, self.out, self.check, check.default_binaries(platforms.get('windows')),
              check.ADVISORY['windows'])

    def relink(self, entries=(0, 1, 2), changed=(), skip=()):
        (self.out / cache.CACHE_DIR).mkdir()
        for n in entries:
            (self.out / cache.CACHE_DIR / entry(n)).write_bytes(b'%d' % n)
        for name in ('chrome.dll', 'chrome.exe', 'setup.exe', 'mini_installer.exe'):
            if os.path.lexists(self.out / name):
                os.remove(self.out / name)
            if name not in skip:
                (self.out / name).write_bytes(name.encode() + (b'!' if name in changed else b''))

    def test_aside_takes_the_cache_and_the_binaries_that_are_there(self):
        self.assertFalse((self.out / cache.CACHE_DIR).exists())
        self.assertFalse((self.out / 'chrome.dll').exists())
        binaries, advisory = check.read_aside(self.check)
        self.assertEqual(binaries, ['chrome.dll', 'chrome.exe', 'setup.exe', 'mini_installer.exe'])
        self.assertEqual(advisory, {'mini_installer.exe'})
        self.assertEqual(check.default_binaries(platforms.get('linux'))[:3],
                         ('zelium', 'helium', 'chromedriver'))

    def test_verdicts(self):
        cases = [
            ({}, 'identical', 'identical'),
            ({'changed': ('chrome.exe',)}, 'differ', 'identical'),
            ({'changed': ('mini_installer.exe',)}, 'identical', 'identical'),
            ({'entries': (0, 1, 2, 5)}, 'differ', 'identical'),
            ({'entries': ()}, 'incomplete', 'identical'),
            ({'skip': ('setup.exe',)}, 'incomplete', 'identical'),
            ({'skip': ('chrome.dll',)}, 'incomplete', 'differ'),
        ]
        for kwargs, result, first in cases:
            with self.subTest(**kwargs):
                shutil.rmtree(self.out / cache.CACHE_DIR, ignore_errors=True)
                self.relink(**kwargs)
                found = quiet(check.verdict, self.check, self.out)
                self.assertEqual(found['result'], result)
                self.assertEqual(found['binary'], first)
                self.assertEqual(found['advisory-differ'],
                                 1 if 'mini_installer.exe' in kwargs.get('changed', ()) else 0)
        (self.out / cache.CACHE_DIR / entry(0)).write_bytes(b'other')
        self.assertEqual(quiet(check.verdict, self.check, self.out)['differ'], 1)

    def test_put_back(self):
        self.relink(entries=(0,), skip=('chrome.dll',))
        quiet(check.put_back, self.check, self.out)
        self.assertEqual(len(os.listdir(self.out / cache.CACHE_DIR)), 3)
        self.assertEqual((self.out / 'chrome.dll').read_bytes(), b'chrome.dll')

    def test_require_all(self):
        quiet(check.put_back, self.check, self.out)
        shutil.rmtree(self.check)
        binaries = check.default_binaries(platforms.get('windows'))
        self.assertIn('chrome_wer.dll', binaries)
        self.assertNotIn('vk_swiftshader.dll', binaries)
        self.assertNotIn('helium_update_helper.exe', binaries)
        # Without --require-all a binary the tree lacks is skipped; with it, the check fails
        # before it moves anything.
        with self.assertRaisesRegex(Refused, 'lacks chrome_elf.dll, chrome_proxy.exe'):
            check.aside(self.out, self.check, binaries, require_all=True)
        self.assertFalse(self.check.exists())
        self.assertTrue((self.out / cache.CACHE_DIR).is_dir())
        for name in binaries:
            (self.out / name).write_bytes(name.encode())
        present = quiet(check.aside, self.out, self.check, binaries, require_all=True)
        self.assertEqual(present, list(binaries))

    def test_alternatives(self):
        out = self.dir / 'linux'
        (out / cache.CACHE_DIR).mkdir(parents=True)
        binaries = check.default_binaries(platforms.get('linux'))
        alternatives = check.ALTERNATIVES['linux']
        for name in binaries:
            if name not in ('helium', 'helium_crashpad_handler'):
                (out / name).write_bytes(b'x')
        self.assertEqual(check.missing_binaries(out, binaries, alternatives), [])
        (out / 'zelium').unlink()
        self.assertEqual(check.missing_binaries(out, binaries, alternatives), ['zelium or helium'])
        (out / 'helium').write_bytes(b'x')
        (out / 'libEGL.so').unlink()
        self.assertEqual(check.missing_binaries(out, binaries, alternatives), ['libEGL.so'])

    def test_release_binaries(self):
        release = self.dir / 'chrome.release'
        release.write_text(
            '# Copyright\n[GENERAL]\n#\n# Chrome Application dir entries.\n#\n'
            'chrome.exe: %(ChromeDir)s\\\nchrome_proxy.exe: %(ChromeDir)s\\\n'
            'chrome.dll: %(VersionDir)s\\\nchrome_wer.dll: %(VersionDir)s\\\n'
            'helium_update_helper.exe: %(VersionDir)s\\\nresources.pak: %(VersionDir)s\\\n'
            'Locales\\*.pak: %(VersionDir)s\\Locales\nMEIPreload\\preloaded_data.pb: x\n'
            'vk_swiftshader.dll: %(VersionDir)s\\\nChrome.exe: %(ChromeDir)s\\\n'
            '[HIDPI]\nchrome_200_percent.pak: %(VersionDir)s\\\n'
            '[GOOGLE_CHROME]\ngoogle_only.dll: %(VersionDir)s\\\n')
        self.assertEqual(check.release_binaries(release),
                         ('chrome.exe', 'chrome_proxy.exe', 'chrome.dll', 'chrome_wer.dll',
                          'helium_update_helper.exe', 'vk_swiftshader.dll', 'Chrome.exe'))
        files = self.dir / 'FILES.cfg'
        files.write_text(
            '# a comment\nFILES = [\n'
            "  {'filename': 'chrome.exe', 'buildtype': ['dev', 'official']},\n"
            "  {'filename': 'chrome.dll', 'buildtype': ['dev', 'official']},\n"
            "  {'filename': 'chrome.dll.pdb', 'buildtype': ['dev', 'official']},\n"
            "  {'filename': 'dev_only.exe', 'buildtype': ['dev']},\n"
            "  {'filename': 'maybe.dll', 'buildtype': ['official'], 'optional': ['official']},\n"
            "  {'filename': 'x64_only.dll', 'buildtype': ['official'], 'arch': ['64bit']},\n"
            "  {'filename': 'Locales/en-US.pak', 'buildtype': ['official']},\n"
            "  {'filename': 'sub/dir.dll', 'buildtype': ['official']},\n"
            ']\n')
        self.assertEqual(check.release_binaries(files), ('chrome.exe', 'chrome.dll'))
        self.assertEqual(check.release_binaries(files, '64bit'),
                         ('chrome.exe', 'chrome.dll', 'x64_only.dll'))
        bad = (
            ('chrome.release', '[GENERAL]\nresources.pak: x\n'),
            ('chrome.release', 'no section: here\n'),
            ('FILES.cfg', 'FILES = [x for x in y]\n'),
            ('FILES.cfg', "FILES = [{'buildtype': ['official']}]\n"),
            ('FILES.cfg', 'OTHER = []\n'),
            ('FILES.cfg', 'FILES = [\n'),
        )
        for name, text in bad:
            with self.subTest(text=text):
                path = self.dir / 'bad' / name
                path.parent.mkdir(exist_ok=True)
                path.write_text(text)
                with self.assertRaises(Refused):
                    check.release_binaries(path)
        with self.assertRaises(Refused):
            check.release_binaries(self.dir / 'missing.release')

    def test_refuses_odd_names(self):
        for name in ('../x', 'a/b', 'C:x', '.'):
            with self.assertRaises(Refused):
                check.aside(self.out, self.dir / 'again', [name])
        (self.check / check.ASIDE).write_text('{"binaries": ["../evil"]}')
        with self.assertRaises(Refused):
            check.read_aside(self.check)


class NestedCheckTest(unittest.TestCase):
    """The check on macOS, whose binaries are paths under obj/ with spaces in their names"""

    def setUp(self):
        self.dir = Path(enter(self, support.temporary_dir()))
        self.out = self.dir / 'out'
        (self.out / cache.CACHE_DIR).mkdir(parents=True)
        for n in range(3):
            (self.out / cache.CACHE_DIR / entry(n)).write_bytes(b'%d' % n)
        self.binaries = check.default_binaries(platforms.get('macos'))
        self.write_binaries()
        self.check = self.dir / 'check'

    def write_binaries(self, changed=(), skip=()):
        for name in self.binaries:
            if name not in skip:
                write(self.out / name, name.encode() + (b'!' if name in changed else b''))

    def test_binaries(self):
        self.assertEqual(self.binaries[:2], platforms.get('macos').linked)
        self.assertEqual(len(self.binaries), 15)
        self.assertIn('obj/chrome/chrome_helper_app_aperitif_renderer_executable/'
                      'Zelium Helper (Aperitif Renderer)', self.binaries)
        for name in ('libEGL.dylib', 'libGLESv2.dylib', 'libVkICD_mock_icd.dylib',
                     'chromedriver', 'crashpad_handler'):
            self.assertNotIn(name, self.binaries)
        self.assertTrue(check.nested(platforms.get('macos')))
        self.assertFalse(check.nested(platforms.get('linux')))
        self.assertFalse(check.nested(None))

    def test_aside_verdict_and_put_back(self):
        present = quiet(check.aside, self.out, self.check, self.binaries, require_all=True,
                        nested_names=True)
        self.assertEqual(present, list(self.binaries))
        for name in self.binaries:
            self.assertFalse(os.path.lexists(self.out / name), name)
            self.assertEqual((self.check / name).read_bytes(), name.encode())
        self.assertEqual(check.read_aside(self.check, nested_names=True)[0], list(self.binaries))
        # The names are no file names: only with nested_names.
        with self.assertRaises(Refused):
            check.read_aside(self.check)
        # The link without the cache.
        (self.out / cache.CACHE_DIR).mkdir()
        for n in range(3):
            (self.out / cache.CACHE_DIR / entry(n)).write_bytes(b'%d' % n)
        self.write_binaries()
        found = quiet(check.verdict, self.check, self.out, nested_names=True)
        self.assertEqual((found['result'], found['binary']), ('identical', 'identical'))
        helper = 'obj/chrome/chrome_helper_app_gpu_executable/Zelium Helper (GPU)'
        self.write_binaries(changed=(helper,))
        found = quiet(check.verdict, self.check, self.out, nested_names=True)
        self.assertEqual(found['result'], 'differ')
        self.assertEqual(found['binaries'][helper], 'differ')
        os.remove(self.out / helper)
        found = quiet(check.verdict, self.check, self.out, nested_names=True)
        self.assertEqual((found['result'], found['binaries'][helper]), ('incomplete', 'missing'))
        # A link that did not finish: everything back where it was, directories and all.
        shutil.rmtree(self.out / 'obj')
        quiet(check.put_back, self.check, self.out, nested_names=True)
        for name in self.binaries:
            self.assertEqual((self.out / name).read_bytes(), name.encode(), name)
        self.assertEqual(len(os.listdir(self.out / cache.CACHE_DIR)), 3)

    def test_refuses_odd_paths(self):
        for name in ('', '/obj/x', 'obj//x', 'obj/./x', 'obj/../x', 'obj/x/', 'obj\\x',
                     'obj/C:x', 'obj/a\nb', 'obj/a\x7f', 'warm/x', check.WARM, check.ASIDE,
                     f'{check.ASIDE}/x', None, 7):
            with self.subTest(name=name), self.assertRaises(Refused):
                check.aside(self.out, self.dir / 'again', [name], nested_names=True)
        self.assertFalse((self.dir / 'again').exists())
        # Without nested_names, as on Linux and Windows, a path is no name.
        with self.assertRaises(Refused):
            check.aside(self.out, self.dir / 'again', [self.binaries[0]])

    def test_refuses_links_on_the_way(self):
        # A directory on the way that is a link: the build could point it anywhere.
        elsewhere = self.dir / 'elsewhere'
        shutil.move(self.out / 'obj/chrome/chrome_app_executable', elsewhere)
        os.symlink(elsewhere, self.out / 'obj/chrome/chrome_app_executable')
        with self.assertRaisesRegex(Refused, 'is not a directory'):
            check.aside(self.out, self.check, self.binaries, nested_names=True)
        self.assertTrue((self.out / cache.CACHE_DIR).is_dir())
        self.assertFalse(self.check.exists())
        os.remove(self.out / 'obj/chrome/chrome_app_executable')
        shutil.move(elsewhere, self.out / 'obj/chrome/chrome_app_executable')
        quiet(check.aside, self.out, self.check, self.binaries, nested_names=True)
        # Nor does put_back follow one in the build directory.
        shutil.rmtree(self.out / 'obj')
        elsewhere.mkdir()
        os.symlink(elsewhere, self.out / 'obj', target_is_directory=True)
        with self.assertRaisesRegex(Refused, 'is not a directory'):
            quiet(check.put_back, self.check, self.out, nested_names=True)
        self.assertEqual(os.listdir(elsewhere), [])

    def test_cli(self):
        cli = CliTest()
        code, found, text = cli.run_cli('aside', '--platform', 'mac', self.out, self.check,
                                        '--require-all')
        self.assertEqual(code, 0, text)
        # One a line, so that no one splits a name at its spaces.
        self.assertIn('binaries=' + '\n'.join(self.binaries) + '\n', text)
        code, _, text = cli.run_cli('targets', '--platform', 'macos', self.check)
        self.assertEqual((code, text.splitlines()), (0, list(self.binaries)))
        code, _, text = cli.run_cli('targets', self.check)
        self.assertEqual(code, 1)
        self.assertIn('is not the name of a binary', text)
        code, _, text = cli.run_cli('put-back', '--platform', 'macos', self.check, self.out)
        self.assertEqual(code, 0, text)
        self.assertTrue((self.out / self.binaries[0]).is_file())


def job(name, steps=(), conclusion='success', completed='2026-12-18T10:00:00Z'):
    return {'name': name, 'conclusion': conclusion, 'completed_at': completed,
            'steps': [{'name': step, 'conclusion': 'success', 'completed_at': completed}
                      for step in steps]}


PASSED = job('build (x64) / Publish the ThinLTO cache', [policy.VERDICT_PASSED])
DIFFERED = job('build (x64) / Publish the ThinLTO cache', [policy.VERDICT_DIFFER])
NO_VERDICT = job('build (x64) / Publish the ThinLTO cache', ['Decide what to publish'])
NOW = datetime.datetime(2026, 12, 20, tzinfo=datetime.timezone.utc)


class PolicyTest(unittest.TestCase):

    def test_streak_counts_verdict_steps(self):
        runs = [(9, [PASSED]), (8, [NO_VERDICT]), (7, [PASSED]), (6, [DIFFERED]), (5, [PASSED])]
        self.assertEqual(policy.streak(runs), (2, '2026-12-18T10:00:00Z'))
        self.assertEqual(policy.streak(runs, current_run=9)[0], 1)
        self.assertEqual(policy.streak([(1, [PASSED])] * 5)[0], policy.WANT)
        legacy = [(4, [job('x / Check the ThinLTO cache')]),
                  (3, [job('x / Check the ThinLTO cache', conclusion='failure')])]
        self.assertEqual(policy.streak(legacy)[0], 0)
        self.assertEqual(policy.streak(legacy, legacy_job='Check the ThinLTO cache')[0], 1)

    def test_decide(self):
        def decide(mode='auto', count=3, newest='2026-12-18T10:00:00Z', **kwargs):
            return policy.decide(mode, count, newest, NOW, **kwargs).value

        self.assertFalse(decide())
        self.assertTrue(decide(count=2))
        self.assertTrue(decide(newest='2026-12-01T10:00:00Z'))
        self.assertTrue(decide(newest='garbage'))
        self.assertTrue(decide(release=True))
        self.assertTrue(decide('never', release=True))
        self.assertFalse(decide('never'))
        self.assertTrue(decide('always'))
        self.assertTrue(decide('true'))
        self.assertFalse(decide('false'))
        self.assertFalse(decide('always', eligible=False))
        self.assertFalse(decide('always', base='cold'))
        self.assertTrue(decide('always', base='d' * 64))
        with self.assertRaises(ValueError):
            decide('sometimes')

    def test_plan(self):
        runs = [(9, [PASSED])] * 3
        self.assertFalse(policy.plan(runs=runs, run_id=10, now=NOW).value)
        self.assertTrue(policy.plan(runs=runs[:2], run_id=10, now=NOW).value)
        self.assertTrue(policy.plan(release=True).value)
        unreadable = policy.plan(repo=None, run_id=None)
        self.assertTrue(unreadable.value)
        self.assertIn('could not be read', unreadable.reason)

    def test_earlier_runs_reads_lazily_and_skips_the_current_run(self):
        listing = {'workflow_runs': [{'id': 10}, {'id': 9}, {'id': 8}, {'id': 7}]}
        page = json.dumps({'jobs': [PASSED]})
        runner = support.FakeRunner(
            support.Completed(0, json.dumps({'workflow_id': 42})),
            support.Completed(0, json.dumps(listing)),
            # gh --paginate prints one document a page, back to back.
            support.Completed(0, page + '\n' + json.dumps({'jobs': []})),
            support.Completed(0, page), support.Completed(0, page))
        decision = policy.plan(repo='o/r', run_id=10, now=NOW, runner=runner)
        self.assertFalse(decision.value)
        paths = [call[0][-1] for call in runner.calls]
        self.assertEqual(paths[:2], ['repos/o/r/actions/runs/10',
                                     'repos/o/r/actions/workflows/42/runs?branch=main&'
                                     'status=completed&per_page=40'])
        self.assertNotIn('repos/o/r/actions/runs/10/jobs?filter=latest&per_page=100', paths)
        self.assertEqual(len(paths), 5)

    def test_gh_json(self):
        runner = support.FakeRunner(support.Completed(1, '', 'HTTP 502'))
        with self.assertRaises(policy.GitHubError):
            policy.gh_json('x', runner=runner)
        runner = support.FakeRunner(support.Completed(0, '{"a": 1}{"a": 2}\n'))
        self.assertEqual(policy.gh_json('x', paginate=True, runner=runner), [{'a': 1}, {'a': 2}])

    def test_stage_plan(self):
        def plan(**kwargs):
            args = {'finished': True, 'restored': True, 'check': True, 'elapsed_seconds': 0,
                    'job_seconds': 360 * 60}
            args.update(kwargs)
            found = policy.stage_plan(**args)
            return found.check_required, found.check_here, found.package_here

        self.assertEqual(plan(), (True, True, True))
        self.assertEqual(plan(elapsed_seconds=200 * 60), (True, False, False))
        self.assertEqual(plan(check=False, elapsed_seconds=200 * 60), (False, False, True))
        self.assertEqual(plan(check=False, elapsed_seconds=290 * 60), (False, False, False))
        self.assertEqual(plan(finished=False), (False, False, False))
        self.assertEqual(plan(package_allowed=False), (True, False, False))
        self.assertEqual(plan(mark=False), (False, False, True))
        # A chain whose package job packages: the comparison alone, when there is time for it.
        self.assertEqual(plan(compare_only=True), (True, True, False))
        self.assertEqual(plan(compare_only=True, package_allowed=False), (True, True, False))
        self.assertEqual(plan(compare_only=True, elapsed_seconds=200 * 60), (True, False, False))
        self.assertEqual(plan(compare_only=True, elapsed_seconds=200 * 60,
                              check_reserve=120 * 60), (True, True, False))
        self.assertEqual(plan(compare_only=True, check=False), (False, False, False))
        self.assertEqual(plan(compare_only=True, finished=False), (False, False, False))
        self.assertTrue(policy.should_check_in_stage(policy.CHECK_RESERVE + 1))
        self.assertFalse(policy.should_check_in_stage(policy.CHECK_RESERVE))
        self.assertFalse(policy.should_check_in_stage(None))

    def test_publish_action(self):
        sha, base = 'a' * 64, 'b' * 64
        self.assertEqual(policy.publish_action('differ')[0], 'reset')
        self.assertEqual(policy.publish_action('differ', sha, base, True)[0], 'reset')
        self.assertEqual(policy.publish_action('', '', 'cold')[0], 'none')
        self.assertEqual(policy.publish_action('', sha, 'cold')[0], 'publish')
        self.assertEqual(policy.publish_action('identical', sha, base, True)[0], 'publish')
        self.assertEqual(policy.publish_action('identical', sha, base, False)[0], 'none')
        self.assertEqual(policy.publish_action('incomplete', sha, base, True)[0], 'none')
        self.assertEqual(policy.publish_action('', sha, base)[0], 'none')
        for bad in ((sha + sha, 'cold'), (sha, 'warm'), (sha, '')):
            with self.assertRaises(ValueError):
                policy.publish_action('', *bad)

    def test_gate(self):
        base = 'b' * 64
        self.assertTrue(policy.gate(release=False, base=base).value)
        self.assertTrue(policy.gate(release=True, base='cold').value)
        self.assertTrue(policy.gate(release=True, base='').value)
        self.assertTrue(policy.gate(release=True, base=base, verdict='identical').value)
        self.assertFalse(policy.gate(release=True, base=base).value)
        self.assertFalse(policy.gate(release=True, base=base, verdict='incomplete').value)
        self.assertFalse(policy.gate(release=True, base='restored').value)
        self.assertTrue(policy.gate(release=True, base=base,
                                    require_same_run_check=False).value)


class CliTest(unittest.TestCase):

    def run_cli(self, *argv):
        with support.captured() as (out, err), support.environment(
                GITHUB_OUTPUT=None, GITHUB_STEP_SUMMARY=None, GITHUB_ACTIONS=None):
            code = thinlto.main([*map(str, argv)])
        return code, outputs(out.getvalue()), out.getvalue() + err.getvalue()

    def test_salt(self):
        with support.temporary_dir() as d:
            out = windows_tree(d)
            code, _, text = self.run_cli('salt', '--platform', 'win', out, '--helium-key', KEY)
            self.assertEqual(code, 0)
            self.assertIn(GOLDEN[('windows', 0)], text)
            code, _, text = self.run_cli('salt', '--platform', 'windows', out,
                                         '--helium-key', 'bad')
            self.assertEqual(code, 1)

    def test_plan_gate_and_publish_action(self):
        code, found, _ = self.run_cli('plan', '--eligible', 'false', '--mode', 'always')
        self.assertEqual((code, found['check']), (0, 'false'))
        code, found, _ = self.run_cli('plan', '--release', 'true', '--schedule')
        self.assertEqual(found['check'], 'true')
        base = 'b' * 64
        code, found, _ = self.run_cli('gate', '--release', 'false', '--base', base)
        self.assertEqual((code, found['ok']), (0, 'false'))
        code, found, _ = self.run_cli('gate', '--release', 'true', '--base', base)
        self.assertEqual((code, found['ok']), (1, 'false'))
        code, found, _ = self.run_cli('gate', '--release', 'true', '--base', base,
                                      '--verdict', 'identical')
        self.assertEqual((code, found['ok']), (0, 'true'))
        code, found, _ = self.run_cli('publish-action', '--verdict', 'differ')
        self.assertEqual((code, found['action']), (0, 'reset'))
        code, _, _ = self.run_cli('publish-action', '--archive-sha256', 'x', '--base', 'cold')
        self.assertEqual(code, 1)

    def test_stage_plan(self):
        code, found, _ = self.run_cli('stage-plan', '--finished', 'true', '--restored', 'true',
                                      '--check', 'true', '--elapsed', '600', '--job-minutes',
                                      '360')
        self.assertEqual((code, found['check-here'], found['package-here']), (0, 'true', 'true'))
        code, found, _ = self.run_cli('stage-plan', '--finished', 'true', '--restored', 'true',
                                      '--check', 'true', '--elapsed', str(200 * 60),
                                      '--job-minutes', '360', '--compare-only',
                                      '--check-reserve-minutes', '120')
        self.assertEqual((code, found['check-required'], found['check-here'],
                          found['package-here']), (0, 'true', 'true', 'false'))

    def test_aside_options(self):
        with support.temporary_dir() as d:
            out = d / 'out'
            (out / cache.CACHE_DIR).mkdir(parents=True)
            for name in ('chrome.dll', 'chrome.exe', 'extra.dll'):
                (out / name).write_bytes(b'x')
            release = d / 'chrome.release'
            release.write_text('[GENERAL]\nchrome.exe: a\nextra.dll: a\nshipped.exe: a\n')
            code, _, text = self.run_cli('aside', '--platform', 'windows', out, d / 'check',
                                         '--binary', 'chrome.dll', '--from-release-file',
                                         release, '--require-all')
            self.assertEqual(code, 1)
            self.assertIn('lacks shipped.exe', text)
            (out / 'shipped.exe').write_bytes(b'x')
            code, found, _ = self.run_cli('aside', '--platform', 'windows', out, d / 'check',
                                          '--binary', 'chrome.dll', '--from-release-file',
                                          release, '--require-all')
            self.assertEqual((code, found['binaries']),
                             (0, 'chrome.dll chrome.exe extra.dll shipped.exe'))

    def test_reset_marker(self):
        with support.temporary_dir() as d:
            path = d / 'marker' / 'reset'
            slot = 'linux-x86_64-official.thinlto'
            code, found, _ = self.run_cli('reset-marker', '--out', path, '--slot', slot)
            self.assertEqual(code, 0)
            self.assertEqual(path.read_bytes(), archive.reset_marker(slot))
            self.assertEqual(found, {'path': str(path),
                                     'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
            self.assertEqual(archive.reset_marker_slot(path), slot)

    def test_verify_options(self):
        with support.temporary_dir() as d:
            path = d / 'a.tar.zst'
            path.write_bytes(b'archive')
            revoked = d / 'revoked.txt'
            revoked.write_text(hashlib.sha256(b'archive').hexdigest() + '\n')
            # Revoked: turned down without asking GitHub (no gh here).
            code, found, _ = self.run_cli('verify', '--platform', 'linux', path, SLOT,
                                          '--revoked-file', revoked, '--min-epoch', '',
                                          '--gh', d / 'no-gh')
            self.assertEqual((code, found['verdict']), (1, 'rejected'))
            # A list that does not read fails closed.
            revoked.write_text('nope\n')
            code, found, text = self.run_cli('verify', '--platform', 'linux', path, SLOT,
                                             '--revoked-file', revoked, '--gh', d / 'no-gh')
            self.assertEqual((code, found), (1, {}))
            self.assertIn('revoked digests cannot be read', text)
            code, found, _ = self.run_cli('verify', '--platform', 'linux', path, SLOT,
                                          '--revoked-file', d / 'none', '--revoked-file-optional',
                                          '--attempts', '1', '--gh', d / 'no-gh')
            self.assertEqual((code, found['verdict']), (2, 'unchecked'))

    @unittest.skipUnless(HAS_ZSTD, 'no zstd')
    def test_check(self):
        with support.temporary_dir() as d:
            cache_dir = d / 'cache'
            cache_dir.mkdir()
            (cache_dir / entry(0)).write_bytes(b'object')
            path = d / 'a.tar.zst'
            archive.write(path, LINUX, SLOT, 'b' * 64, cache_dir, [entry(0)])
            code, found, _ = self.run_cli('check', '--platform', 'linux', path, SLOT)
            self.assertEqual((code, found['entries'], found['bytes']), (0, '1', '6'))
            code, _, text = self.run_cli('check', '--platform', 'windows', path,
                                         'win-x64-official.thinlto')
            self.assertEqual(code, 1)
            self.assertIn('not zelium-thinlto-win-1', text)
            path.write_bytes(path.read_bytes() + b'more')
            code, _, text = self.run_cli('check', '--platform', 'linux', path, SLOT)
            self.assertEqual(code, 1)
            self.assertIn('zstd could not decompress all of the archive', text)
            # The reset marker is no archive: the publishing job writes it with cache reset-file.
            path.write_bytes(archive.RESET_MARKER)
            self.assertEqual(self.run_cli('check', '--platform', 'linux', path, SLOT)[0], 1)

    def test_reset_marker_needs_out_and_slot(self):
        for argv in (['reset-marker', 'm'], ['reset-marker', '--out', 'm'],
                     ['reset-marker', '--out', 'm', '--slot', 'not a slot']):
            with support.captured(), self.assertRaises(SystemExit):
                thinlto.main(argv)

    def test_usage_errors(self):
        with support.captured(), self.assertRaises(SystemExit):
            thinlto.main(['check', '--platform', 'solaris', 'a', SLOT])
        with support.captured(), self.assertRaises(SystemExit):
            thinlto.main(['check', '--platform', 'linux', 'a', 'not a slot'])


if __name__ == '__main__':
    unittest.main()
