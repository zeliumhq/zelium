# The development build

The `dev` pre-release holds `zelium-dev.tar.zst`: `out/Dev` of a development build
([development.md](development.md)) with a launcher (`zelium-dev`) and an installer for the menu
entry. It is a component build (`flags.dev.gn`: every component is a shared library), which links
in seconds and can be rebuilt all day. It is not what CI builds.

## Its own desktop entry

The installer writes `zelium-dev.desktop`, and the launcher sets `ZELIUM_DESKTOP` to that name.
Chromium takes the name of its desktop entry from `GetDesktopName()`
(`base/version_info/nix/version_extra_utils.cc`): it is the Wayland app id and X11 window class,
and the entry `xdg-settings check default-web-browser` and `xdg-settings set` are run with.
Chromium lets `CHROME_DESKTOP` override it; Helium reads `HELIUM_DESKTOP` there instead and
falls back to `helium.desktop`, and zelium's branding patch makes that `ZELIUM_DESKTOP` and
`zelium.desktop` (`docs/product-name.md`).

The launcher used to set `CHROME_DESKTOP`, which Helium ignores. Zelium then asked about
`helium.desktop`, so on a desktop where Helium is the default browser its settings said "Zelium is
your default browser" (the user's KDE desktop, 2026-12-14), and its windows had Helium's app id.
Until 2026-12-18 it set `HELIUM_DESKTOP`.

## No hardware video decoding in it

The launcher passes `--disable-accelerated-video-decode --disable-accelerated-video-encode`.

`//media/gpu/vaapi` is a `source_set` with state of its own: the pointers to libva's functions
that `InitializeStubs()` fills in (`va_stubs.cc`, generated from `va.sigs`). In a component build
three shared libraries get a copy each: `libmedia_gpu.so`, `libcontent.so` and
`libcomponents_viz_service.so` (`llvm-nm --defined-only` shows `vaDestroyBuffer_ptr` and 140 to
147 `media::VaapiWrapper::` symbols in each). Exported functions all bind to one copy, whose
pointers are filled in. A call inside a library binds to its own: `~ScopedVABuffer()` in
`libmedia_gpu.so` jumps through that library's `vaDestroyBuffer_ptr`, which nobody filled in.

So the GPU process died with SIGSEGV at address 0 on the first frame a VA-API decoder submitted:
`VP9VaapiVideoDecoderDelegate::SubmitDecode()` and `AV1VaapiVideoDecoderDelegate::SubmitDecode()`,
in both right after the call of `~ScopedVABuffer()` (the user's three core dumps of 2026-12-10,
symbolized against `out/Dev/libmedia_gpu.so`). Chromium restarts the GPU process, and turns
hardware acceleration off for the session after a few of those.

A build that isn't a component build has one copy and decodes with VA-API as Helium does. The
switches cost the development build CPU time on video and nothing else. Not tried on a machine
with VA-API: the machines it was tested on have none, which is why this wasn't seen there. `use_vaapi=false` in
`flags.dev.gn` would do the same at the price of a wide rebuild.

## Architectural & verification rules for frame/sidebar changes

1. **Upstream-First**: Before adding custom animation, clipping, or layout code in `zelium/`, find
   the Chromium/Helium mechanism (`BrowserAnimationController`, `views::AnimationDelegateViews`,
   `View::SetClipLayerToVisibleBounds`, `SidePanel::SetClipToVisibleArea`,
   `VerticalTabStripRegionView::UpdateInteriorMargin`) and build on it directly.
2. **Hard UI invariants**:
   - Shared sidebar metrics live only in `zelium/sidebar_metrics.h` — never copy-paste pixel sizes
     between files.
   - All `BrowserView` overlay child ordering goes through `zelium::RestackBrowserOverlays()` with
     `SetBrowserOverlayRole()` — never call `ReorderChildView()` directly on `BrowserView`.
   - Never mutate visibility, focus behavior, a11y ignored state, or zero-bounds hacks inside
     `Layout()`.
   - Never use bare 60 Hz `gfx::SlideAnimation` + `gfx::AnimationDelegate` for UI transitions — use
     `BrowserAnimationController` or `views::AnimationDelegateViews`.
   - Every child `View` with `SetPaintToLayer()` that can slide past `BrowserView`'s edges must
     clip its layer (`SetClipLayerToVisibleBounds(true)` and refresh clip on `VisibilityChanged` if
     it hides/shows without moving).
3. **Mandatory KWin verification matrix** before pushing frame/sidebar/toolbar changes (sway
   hides CSD shadow leaks, inactive-window bugs, and popup chrome):
   - Floating window under nested `kwin_wayland` (with CSD shadows) + maximized window; capture
     mid-animation frames (`t ≈ 100ms, 200ms`) and verify zero pixels leak into the shadow band.
   - Both layouts: `toolbar_on_top = false` and `toolbar_on_top = true` (check footer padding
     symmetry in normal and spacious density).
   - Both sidebar sides: left and right (`right_aligned = true`, testing `WindowControls` in strip).
   - Both frame states: `rounded_frame = true` and `rounded_frame = false` (including Essentials
     corner radius and `WindowControls` close-button alignment).
   - Compact mode hide/show (from docked via toggle button without moving cursor, from revealed
     floating card, with bookmarks bar visible, and with `top_bar_hide = 1` and `= 2` over a
     docked sidebar, `sidebar_hide = 0`).
   - Edge cases: `--force-ui-direction=rtl`, Powerbar over `WindowControls`/top bar with debugger
     chip active, rapid toolbar pin/unpin/repin churn.
