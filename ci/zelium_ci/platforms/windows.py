"""zelium-windows: Helium's Windows build on windows-latest in stages, packaged as installer and
portable zip."""

import re

from .base import PlatformAdapter

WINDOWS = PlatformAdapter(
    name='windows',
    aliases=('win',),
    ci_repository='zeliumhq/zelium-windows',
    helium_platform='helium-windows',
    slot_prefix='win',
    build_signer='build-steps.yml',
    roots=('chrome', 'setup', 'mini_installer'),
    # cc and cxx, with or without a toolchain prefix (build/toolchain/win/toolchain.gni); of
    # their assembler and resource cousins siso only sends the clang-cl ones to the cache.
    compile_rule=re.compile(r'(.*_)?(cc|cxx)'),
    # The command starts with `ninja -t msvc -e environment.x64 --`; clang-cl comes after that.
    compiler=re.compile(r'(^|[\s"\\/])clang-cl(\.exe)?"?(\s|$)'),
    link_edge=re.compile(
        rb'^build (?:\./)?((?:chrome|setup|mini_installer)\.(?:dll|exe))(?=[ :|])[^\n]*?: '
        rb'(?:link|solink) ', re.M),
    link_rules=(b'link', b'solink'),
    linked=('chrome.dll', 'chrome.exe', 'setup.exe', 'mini_installer.exe'),
    thinlto_format='zelium-thinlto-win-1',
    # helium-windows' remoteexec.configure() writes this instance into .sisoenv when none is set;
    # the proxy runs on the runner itself.
    siso_instance='main',
    proxy_address='loopback',
    cache_gn_args={'use_clang_modules': 'false'},
    gn_order='first',
    gn_style='compact',
    exe_suffix='.exe',
)
