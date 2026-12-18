// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_GLASS_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_GLASS_PREFS_H_

namespace zelium {

// The material of what zelium floats over the page: solid, as Chromium paints
// it, or frosted glass that blurs the page under it. Settings > Appearance >
// Layout > Window. See docs/glass.md.

// A boolean pref of the profile: frosted glass when true, the default, and
// solid when false.
inline constexpr char kGlassEnabledPref[] = "zelium.glass_enabled";

// A boolean pref of the profile: the blur reads a third of the page's pixels,
// for a laptop without a discrete GPU. False by default, the page's own
// resolution. "Reduced blur quality".
inline constexpr char kGlassLowGpuPref[] = "zelium.glass_low_gpu";

// A boolean pref of the profile: the window itself is translucent, so the
// docked sidebar, the top bar and the margins around the page show the
// desktop. Pages stay opaque. True by default, whether kGlassEnabledPref is on
// or not. "Solid" under "Window background" turns it off. See docs/glass.md.
inline constexpr char kGlassWindowPref[] = "zelium.glass_window";

// Whether the compositor blurs the desktop behind a translucent window, the
// values of the integer pref kGlassWindowBlurPref. Any other value counts as
// kStandard, which on KWin moves the blur region to the visible frame
// (window_glass.cc). Floating surfaces blur on their own either way.
enum class WindowBlur {
  kStandard = 0,
  kOff = 1,
};
inline constexpr char kGlassWindowBlurPref[] = "zelium.glass_window_blur";

// An integer pref of the profile: the opacity of the window's own tint, in
// percent. 100 is a solid window. Values outside
// kMinGlassWindowOpacity to kMaxGlassWindowOpacity count as the nearest of
// them. Only the window's glass takes it, not what floats over the page.
// "Window opacity", under "Window background".
inline constexpr char kGlassWindowOpacityPref[] = "zelium.glass_window_opacity";
// At this the sidebar's text keeps a contrast of 3:1 over a mid-grey desktop
// in either theme. See docs/glass.md.
inline constexpr int kMinGlassWindowOpacity = 25;
inline constexpr int kMaxGlassWindowOpacity = 100;
// Most of the desktop is hidden: the glass's own 72% to 76% let too much of it
// through for a window.
inline constexpr int kDefaultGlassWindowOpacity = 85;

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_GLASS_PREFS_H_
