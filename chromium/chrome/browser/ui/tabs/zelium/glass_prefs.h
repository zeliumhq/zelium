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

// How frosted glass looks, the values of the integer pref kGlassPresetPref.
// Any other value counts as kArcFrost.
enum class GlassPreset {
  // Arc's sidebar: a strong blur under a tint that keeps text clear. The
  // default.
  kArcFrost = 0,
  // A lighter blur and tint: more of the page shows through.
  kSubtle = 1,
  // The strongest blur under the strongest tint: little more than the
  // page's colours shows through.
  kHeavy = 2,
};
inline constexpr char kGlassPresetPref[] = "zelium.glass_preset";

// A boolean pref of the profile: the blur reads a third of the page's pixels,
// for a laptop without a discrete GPU. False by default, the page's own
// resolution. "Reduced blur quality".
inline constexpr char kGlassLowGpuPref[] = "zelium.glass_low_gpu";

// A boolean pref of the profile: while frosted glass is on, the window itself
// is glass too, where the compositor blurs what is behind it: the docked
// sidebar, the top bar and the margins around the page show the desktop.
// Pages stay opaque. True by default; it only counts while
// kGlassEnabledPref is on. See docs/glass.md.
inline constexpr char kGlassWindowPref[] = "zelium.glass_window";

// Only the desktop behind the window. Floating surfaces blur independently.
// Older KWin effects expect the region relative to the visible frame.
enum class WindowBlur {
  kStandard = 0,
  kOff = 1,
  kKWin = 2,
};
inline constexpr char kGlassWindowBlurPref[] = "zelium.glass_window_blur";

// An integer pref of the profile: the opacity of the window's own tint, in
// percent, whatever kGlassPresetPref is. 100 is a solid window. Values outside
// kMinGlassWindowOpacity to kMaxGlassWindowOpacity count as the nearest of
// them. Only the window's glass takes it, not what floats over the page.
// "Window opacity", under "Window background".
inline constexpr char kGlassWindowOpacityPref[] = "zelium.glass_window_opacity";
// At this the sidebar's text keeps a contrast of 3:1 over a mid-grey desktop
// in either theme. See docs/glass.md.
inline constexpr int kMinGlassWindowOpacity = 25;
inline constexpr int kMaxGlassWindowOpacity = 100;
// Most of the desktop is hidden: the presets' 40% to 76% let too much of it
// through for a window.
inline constexpr int kDefaultGlassWindowOpacity = 85;

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_GLASS_PREFS_H_
