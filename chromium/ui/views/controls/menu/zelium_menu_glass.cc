// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/controls/menu/zelium_menu_glass.h"

#include <utility>
#include <vector>

#include "build/build_config.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRegion.h"
#include "ui/compositor/compositor.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/widget/widget.h"

#if BUILDFLAG(IS_LINUX) && defined(USE_AURA)
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host_platform.h"
#include "ui/platform_window/extensions/zelium_background_blur_extension.h"
#include "ui/platform_window/platform_window.h"
#endif

namespace views {

namespace {

MenuGlassQuery g_query = nullptr;

// The native window property that keeps what IsMenuGlass() decided for a
// menu's widget, pointing at one of the two markers below.
constexpr char kMenuGlassProperty[] = "ZeliumMenuGlass";
char g_glass_marker;
char g_solid_marker;

#if BUILDFLAG(IS_LINUX) && defined(USE_AURA)
// The blur extension of the platform window `widget` is shown in, or null
// where the platform has none (X11).
ui::ZeliumBackgroundBlurExtension* GetBlurExtension(Widget& widget) {
  aura::Window* const window = widget.GetNativeWindow();
  if (!window || !window->GetHost()) {
    return nullptr;
  }
  aura::WindowTreeHostPlatform* const host =
      aura::WindowTreeHostPlatform::GetHostForWindow(window);
  ui::PlatformWindow* const platform_window =
      host ? host->platform_window() : nullptr;
  return platform_window
             ? ui::GetZeliumBackgroundBlurExtension(*platform_window)
             : nullptr;
}
#endif

}  // namespace

void SetMenuGlassQuery(MenuGlassQuery query) {
  g_query = query;
}

bool IsMenuGlass(Widget& menu_widget) {
  if (const void* const decided =
          menu_widget.GetNativeWindowProperty(kMenuGlassProperty)) {
    return decided == &g_glass_marker;
  }
  bool compositor_blurs = false;
#if BUILDFLAG(IS_LINUX) && defined(USE_AURA)
  if (const ui::ZeliumBackgroundBlurExtension* const blur =
          GetBlurExtension(menu_widget)) {
    compositor_blurs = blur->SupportsBackgroundBlur();
  }
#endif
  const bool glass = g_query && menu_widget.parent() &&
                     g_query(*menu_widget.parent(), compositor_blurs);
  menu_widget.SetNativeWindowProperty(
      kMenuGlassProperty, glass ? &g_glass_marker : &g_solid_marker);
  return glass;
}

void SetMenuBlurRegion(Widget& menu_widget, const SkPath& card) {
#if BUILDFLAG(IS_LINUX) && defined(USE_AURA)
  if (!IsMenuGlass(menu_widget)) {
    return;
  }
  ui::ZeliumBackgroundBlurExtension* const blur =
      GetBlurExtension(menu_widget);
  if (!blur) {
    return;
  }
  const ui::Compositor* const compositor = menu_widget.GetCompositor();
  const float scale = compositor ? compositor->device_scale_factor() : 1.0f;
  // Rects in whole DIP come back from Wayland's conversion into the
  // surface's coordinates as they were, as the window's glass does it.
  SkRegion region;
  region.setPath(card, SkRegion(card.getBounds().roundOut()));
  std::vector<gfx::Rect> region_px;
  for (SkRegion::Iterator it(region); !it.done(); it.next()) {
    region_px.push_back(
        gfx::ScaleToEnclosingRect(gfx::SkIRectToRect(it.rect()), scale));
  }
  blur->SetBackgroundBlurRegion(std::move(region_px));
#endif
}

}  // namespace views
