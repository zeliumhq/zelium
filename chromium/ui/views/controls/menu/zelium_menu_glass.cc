// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/controls/menu/zelium_menu_glass.h"

#include <memory>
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
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host_platform.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animation_observer.h"
#include "ui/compositor/layer_animation_sequence.h"
#include "ui/compositor/layer_animator.h"
#include "ui/platform_window/extensions/zelium_background_blur_extension.h"
#include "ui/platform_window/platform_window.h"
#include "ui/views/view.h"

namespace views {
class MenuBlur;
}  // namespace views

DEFINE_UI_CLASS_PROPERTY_TYPE(views::MenuBlur*)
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
// The blur extension of the platform window `window` is shown in, or null
// where the platform has none (X11).
ui::ZeliumBackgroundBlurExtension* GetBlurExtension(aura::Window* window) {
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

#if BUILDFLAG(IS_LINUX) && defined(USE_AURA)
// The blur region of a frosted menu and whether its surface may have it yet.
// The surface gets the region only while the menu is shown and Chromium's
// fade-in of it (wm's FADE visibility animation on the widget's window) has
// ended. The compositor blurs at full strength from the first frame it has a
// region, so a region sent with the first frame showed a bright blurred patch
// under a card still nearly transparent. Owned by the widget's window,
// `window`.
class MenuBlur : public ui::LayerAnimationObserver {
 public:
  explicit MenuBlur(aura::Window& window) : window_(window) {}
  MenuBlur(const MenuBlur&) = delete;
  MenuBlur& operator=(const MenuBlur&) = delete;
  ~MenuBlur() override { StopWaiting(); }

  void SetRegion(std::vector<gfx::Rect> region_px) {
    region_px_ = std::move(region_px);
    if (!held_) {
      Send(region_px_);
    }
  }

  // Lets the surface have the region once the opacity of the widget's window
  // is no longer animating, at once if it isn't.
  void Shown() {
    StopWaiting();
    ui::LayerAnimator* const animator =
        window_->layer() ? window_->layer()->GetAnimator() : nullptr;
    if (animator && animator->IsAnimatingProperty(
                        ui::LayerAnimationElement::OPACITY)) {
      held_ = true;
      animator_ = animator;
      animator_->AddObserver(this);
      return;
    }
    Release();
  }

  // Takes the region away until the menu is shown again.
  void Hiding() {
    StopWaiting();
    held_ = true;
    Send({});
  }

  // ui::LayerAnimationObserver:
  void OnLayerAnimationEnded(ui::LayerAnimationSequence* sequence) override {
    OnFadeDone(*sequence);
  }
  void OnLayerAnimationAborted(ui::LayerAnimationSequence* sequence) override {
    OnFadeDone(*sequence);
  }
  void OnLayerAnimationScheduled(
      ui::LayerAnimationSequence* sequence) override {}

 private:
  // Releases the region from a task of its own: the window completes its
  // animations as it is destroyed, before it deletes this.
  void OnFadeDone(const ui::LayerAnimationSequence& sequence) {
    if (sequence.properties() & ui::LayerAnimationElement::OPACITY) {
      StopWaiting();
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&MenuBlur::Release,
                                    weak_factory_.GetWeakPtr()));
    }
  }

  // Sends the region and asks for a frame, which commits it with the
  // surface's pending state.
  void Release() {
    held_ = false;
    Send(region_px_);
    if (Widget* const widget =
            Widget::GetWidgetForNativeWindow(&window_.get())) {
      if (View* const root = widget->GetRootView()) {
        root->SchedulePaint();
      }
    }
  }

  // Stops waiting for a fade-in, and drops a release already posted for one.
  void StopWaiting() {
    if (animator_) {
      animator_->RemoveObserver(this);
      animator_ = nullptr;
    }
    weak_factory_.InvalidateWeakPtrs();
  }

  void Send(const std::vector<gfx::Rect>& region_px) {
    if (ui::ZeliumBackgroundBlurExtension* const blur =
            GetBlurExtension(&window_.get())) {
      blur->SetBackgroundBlurRegion(region_px);
    }
  }

  const raw_ref<aura::Window> window_;
  std::vector<gfx::Rect> region_px_;
  // True until the menu is shown and has faded in, and again as it hides.
  bool held_ = true;
  // The animator of the fade-in being waited for, kept alive while observed.
  scoped_refptr<ui::LayerAnimator> animator_;
  base::WeakPtrFactory<MenuBlur> weak_factory_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(MenuBlur, kMenuBlurKey)

// The blur state of a frosted menu's widget, made on first use, or null for
// a menu that is not frosted or a widget without a window.
MenuBlur* GetMenuBlur(Widget& menu_widget) {
  aura::Window* const window = menu_widget.GetNativeWindow();
  if (!window || !IsMenuGlass(menu_widget)) {
    return nullptr;
  }
  if (MenuBlur* const blur = window->GetProperty(kMenuBlurKey)) {
    return blur;
  }
  return window->SetProperty(kMenuBlurKey, std::make_unique<MenuBlur>(*window));
}

}  // namespace
#endif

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
          GetBlurExtension(menu_widget.GetNativeWindow())) {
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
  MenuBlur* const blur = GetMenuBlur(menu_widget);
  if (!blur) {
    return;
  }
  const ui::Compositor* const compositor = menu_widget.GetCompositor();
  const float scale = compositor ? compositor->device_scale_factor() : 1.0f;
  // Rects in whole DIP come back from Wayland's conversion into the
  // surface's coordinates as they were, as the window's glass does it. The
  // region keeps the DIP whose four corners all lie in the card, tested 1/16
  // DIP inside the DIP so a straight edge on whole DIP keeps its row, since a
  // DIP that only had its middle in the curve showed bare blur past the edge.
  constexpr float kToCorner = 0.5f - 1.0f / 16;
  const SkRegion clip(card.getBounds().roundOut());
  SkRegion region(clip);
  for (const float dx : {-kToCorner, kToCorner}) {
    for (const float dy : {-kToCorner, kToCorner}) {
      SkRegion corners;
      corners.setPath(card.makeOffset(dx, dy), clip);
      region.op(corners, SkRegion::kIntersect_Op);
    }
  }
  std::vector<gfx::Rect> region_px;
  for (SkRegion::Iterator it(region); !it.done(); it.next()) {
    region_px.push_back(
        gfx::ScaleToEnclosingRect(gfx::SkIRectToRect(it.rect()), scale));
  }
  blur->SetRegion(std::move(region_px));
#endif
}

void OnMenuShown(Widget& menu_widget) {
#if BUILDFLAG(IS_LINUX) && defined(USE_AURA)
  if (MenuBlur* const blur = GetMenuBlur(menu_widget)) {
    blur->Shown();
  }
#endif
}

void OnMenuHiding(Widget& menu_widget) {
#if BUILDFLAG(IS_LINUX) && defined(USE_AURA)
  if (MenuBlur* const blur = GetMenuBlur(menu_widget)) {
    blur->Hiding();
  }
#endif
}

}  // namespace views
