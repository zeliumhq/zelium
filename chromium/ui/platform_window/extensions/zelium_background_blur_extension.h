// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_PLATFORM_WINDOW_EXTENSIONS_ZELIUM_BACKGROUND_BLUR_EXTENSION_H_
#define UI_PLATFORM_WINDOW_EXTENSIONS_ZELIUM_BACKGROUND_BLUR_EXTENSION_H_

#include <optional>
#include <vector>

#include "base/component_export.h"
#include "ui/gfx/geometry/rect.h"

namespace ui {

class PlatformWindow;

// zelium: a window whose compositor can blur what is behind its translucent
// pixels, as KWin does for the windows that ask it to with
// ext-background-effect-v1 (wayland-protocols, staging). zelium's frosted
// window asks it for its frame and docked sidebar. A header of its own, as
// wayland_extension.h is included by every file of Ozone's Wayland platform
// and some of views. See docs/glass.md.
class COMPONENT_EXPORT(PLATFORM_WINDOW) ZeliumBackgroundBlurExtension {
 public:
  // Whether the compositor blurs what is behind the window where it is
  // asked to (SetBackgroundBlurRegion()), or blurs every translucent window
  // on its own, as Hyprland does. A window that asks while this is false
  // gets no blur: its translucent pixels show the desktop as it is.
  virtual bool SupportsBackgroundBlur() const = 0;

  // Sets the part of the window behind which the compositor blurs, in
  // physical pixels from the window's top left corner, as
  // PlatformWindow::SetOpaqueRegion() takes its region. Nothing or no rects
  // takes the blur away. The region goes with the next frame, as the opaque
  // region does.
  virtual void SetBackgroundBlurRegion(
      std::optional<std::vector<gfx::Rect>> region_px) = 0;

 protected:
  virtual ~ZeliumBackgroundBlurExtension();

  // Makes `extension` the one GetZeliumBackgroundBlurExtension() gives for
  // `window`.
  void SetZeliumBackgroundBlurExtension(
      PlatformWindow* window,
      ZeliumBackgroundBlurExtension* extension);
};

// The extension of `window`, or null for a window that can't be blurred
// behind (X11, and any platform but Wayland).
COMPONENT_EXPORT(PLATFORM_WINDOW)
ZeliumBackgroundBlurExtension* GetZeliumBackgroundBlurExtension(
    const PlatformWindow& window);

}  // namespace ui

#endif  // UI_PLATFORM_WINDOW_EXTENSIONS_ZELIUM_BACKGROUND_BLUR_EXTENSION_H_
