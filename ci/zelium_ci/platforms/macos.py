"""zelium-macos: Helium's macOS build on GitHub's macOS runners in parts, packaged as an ad-hoc
signed disk image.

The build jobs run on macos-26-intel by default (4 cores, 14 GiB) and cross-compile arm64 there;
macos-26 (arm64) runs the smoke test of the arm64 image. The app's executable, the framework and
the helpers are under obj/ of the build directory, with spaces in their names (`Zelium Helper
(GPU)`), which build.ninja escapes as `$ `.
"""

import re

from .base import PlatformAdapter
from .linux import CLANG

# The link edges of the framework, the app's executable and its helpers (whatever the product's
# name), and of the other binaries the app ships that link with the ThinLTO cache. The first
# output, `$ ` and all, is the target; thinlto/salt.py holds its own copy of this pattern.
LINK_EDGE = re.compile(
    rb'^build (?:\./)?((?:obj/chrome/chrome_(?:framework_shared_library|app_executable|'
    rb'helper_app_[a-z_]+_executable)/(?:[^\s$:|]|\$[ $:])+|chrome_crashpad_handler|'
    rb'app_mode_loader|web_app_shortcut_copier|libaperitif\.dylib|libvulkan\.dylib))'
    rb'(?=[ :|])[^\n]*?: (?:link|solink) ', re.M)

MACOS = PlatformAdapter(
    name='macos',
    aliases=('mac',),
    ci_repository='zeliumhq/zelium-macos',
    helium_platform='helium-macos',
    slot_prefix='mac',
    build_signer='build-parts.yml',
    # chrome builds the app bundle, chromedriver included in none of it.
    roots=('chrome',),
    # The compiles of the target toolchain and of the host's (clang_x64_*, the arm64 build's V8
    # snapshot tools), C, C++ and Objective-C, by the tree's clang: 77,715 of chrome's graph for
    # arm64 on Chromium 159.
    compile_rule=re.compile(r'(.*_)?(cc|cxx|cxx_module|objc|objcxx)'),
    compiler=re.compile(r'\A' + re.escape(CLANG)),
    link_edge=LINK_EDGE,
    link_rules=(b'link', b'solink'),
    # The framework and the app's executable; check.py adds the helpers and the other shipped
    # binaries. Paths from out/Default, as Ninja names its targets.
    linked=('obj/chrome/chrome_framework_shared_library/Zelium Framework',
            'obj/chrome/chrome_app_executable/Zelium'),
    thinlto_format='zelium-thinlto-mac-1',
    # helium-macos' configure_siso exports this instance when a REAPI address is set; the proxy
    # runs on the runner itself.
    siso_instance='main',
    proxy_address='loopback',
    # As on Windows: clang modules' compiles stay out of the cache. The tree also sets
    # enable_dsyms=false and symbol_level=0 (Helium's flags), which the cache does not require.
    cache_gn_args={'use_clang_modules': 'false'},
    gn_order='first',
    gn_style='compact',
)
