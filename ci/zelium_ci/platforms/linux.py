"""zelium-linux: Helium's Linux build in a container on ubuntu-latest, packaged as AppImage, .deb
and tarball."""

import re

from .base import PlatformAdapter

# The compiler of a compile step: the tree's own clang, by its path from out/Default.
CLANG = '../../third_party/llvm-build/Release+Asserts/bin/clang'

LINUX = PlatformAdapter(
    name='linux',
    ci_repository='zeliumhq/zelium-linux',
    helium_platform='helium-linux',
    slot_prefix='linux',
    build_signer='build-parts.yml',
    roots=('chrome', 'chromedriver'),
    compile_rule=re.compile(r'(.*_)?(cc|cxx|cxx_module|objc|objcxx)'),
    compiler=re.compile(r'\A' + re.escape(CLANG)),
    # The browser's binary is zelium since zelium's branding patch of 2026-12-18, helium before.
    link_edge=re.compile(
        rb'^build \./((?:zelium|helium|chromedriver)(?:\.unstripped)?): link ', re.M),
    link_rules=(b'link',),
    linked=('zelium', 'helium', 'chromedriver'),
    thinlto_format='zelium-thinlto-1',
    # The proxy listens on the Docker bridge's gateway, for the build in its container.
    siso_instance='default_instance',
    proxy_address='private',
    gn_order='last',
    gn_style='spaced',
)
