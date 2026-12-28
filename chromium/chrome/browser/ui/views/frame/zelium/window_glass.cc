// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/window_glass.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/zelium/glass_prefs.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/window_corners.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "third_party/skia/include/core/SkRect.h"
#include "third_party/skia/include/core/SkRegion.h"
#include "third_party/skia/include/pathops/SkPathOps.h"
#include "ui/base/class_property.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/zelium_backdrop.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"

#if BUILDFLAG(IS_LINUX)
#include "base/environment.h"
#include "base/nix/xdg_util.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host_platform.h"
#include "ui/platform_window/extensions/zelium_background_blur_extension.h"
#include "ui/platform_window/platform_window.h"
#endif

namespace zelium {

class TopBarGlass;
class WindowGlass;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::TopBarGlass*)
DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::WindowGlass*)

namespace zelium {

namespace {

BrowserView* FindBrowserView(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  return widget ? BrowserView::GetBrowserViewForNativeWindow(
                      widget->GetNativeWindow())
                : nullptr;
}

// The pixels of the window, in DIP, whose middles lie in `rrect`, a rect with
// circular corners: whole rows less a few DIP at each end in the corners.
SkRegion GetPixelsIn(const SkRRect& rrect) {
  const SkIRect bounds = rrect.rect().round();
  SkRegion region(bounds);
  struct Corner {
    SkRRect::Corner corner;
    bool left;
    bool upper;
  };
  for (const Corner& corner :
       {Corner{SkRRect::kUpperLeft_Corner, true, true},
        Corner{SkRRect::kUpperRight_Corner, false, true},
        Corner{SkRRect::kLowerLeft_Corner, true, false},
        Corner{SkRRect::kLowerRight_Corner, false, false}}) {
    const float radius = rrect.radii(corner.corner).x();
    for (int row = 0; row < radius; ++row) {
      // How far in the arc is at the row's middle.
      const float from_centre = radius - (row + 0.5f);
      const int cut = base::ClampRound(
          radius - std::sqrt(std::max(0.0f, radius * radius -
                                                from_centre * from_centre)));
      if (cut <= 0) {
        // Further rows are cut less.
        break;
      }
      region.op(
          SkIRect::MakeXYWH(corner.left ? bounds.left() : bounds.right() - cut,
                            corner.upper ? bounds.top() + row
                                         : bounds.bottom() - 1 - row,
                            cut, 1),
          SkRegion::kDifference_Op);
    }
  }
  return region;
}

// The pages of the window of `browser_view` that are opaque for certain, in
// the widget's coordinates, in DIP: the web contents in each page card, or
// in the page that fills the contents area, less a square as large as the
// card's corners at each corner of a card, which a corner radius that changes
// before the region follows it stays within. A squircle corner reaches
// further along the edges than its radius (SquircleRect::GetExtents(),
// docs/squircles.md).
SkRegion GetOpaquePages(BrowserView& browser_view) {
  SkRegion pages;
  const MultiContentsView* const contents = browser_view.multi_contents_view();
  if (!contents || !contents->IsDrawn()) {
    return pages;
  }
  for (const ContentsContainerView* const page :
       contents->contents_container_views()) {
    if (!page || !page->IsDrawn()) {
      continue;
    }
    const gfx::Rect bounds =
        page->ConvertRectToWidget(page->GetContentsBounds());
    if (bounds.IsEmpty()) {
      continue;
    }
    SkRegion page_region(gfx::RectToSkIRect(bounds));
    const int card_radius = GetPageCardRadiusOf(*page);
    const int radius = std::min(
        {card_radius > 0
             ? base::ClampCeil(views::SquircleRect(gfx::RectF(bounds),
                                                   card_radius)
                                   .GetExtents()
                                   .upper_left())
             : card_radius,
         bounds.width() / 2, bounds.height() / 2});
    if (radius > 0) {
      for (const SkIRect& corner :
           {SkIRect::MakeXYWH(bounds.x(), bounds.y(), radius, radius),
            SkIRect::MakeXYWH(bounds.right() - radius, bounds.y(), radius,
                              radius),
            SkIRect::MakeXYWH(bounds.x(), bounds.bottom() - radius, radius,
                              radius),
            SkIRect::MakeXYWH(bounds.right() - radius,
                              bounds.bottom() - radius, radius, radius)}) {
        page_region.op(corner, SkRegion::kDifference_Op);
      }
    }
    pages.op(page_region, SkRegion::kUnion_Op);
  }
  return pages;
}

std::vector<gfx::Rect> ToPixels(const SkRegion& region_dip,
                                float scale,
                                bool enclosing) {
  std::vector<gfx::Rect> rects;
  for (SkRegion::Iterator it(region_dip); !it.done(); it.next()) {
    const gfx::Rect rect = gfx::SkIRectToRect(it.rect());
    rects.push_back(enclosing ? gfx::ScaleToEnclosingRect(rect, scale)
                              : gfx::ScaleToEnclosedRect(rect, scale));
  }
  return rects;
}

// The page cards of the window of `browser_view` under `rect`, in `view`'s
// coordinates: where the page shows under it. A card's shape reaches far
// enough down to cover the rect; the page that fills the contents area
// without a card is a plain rect.
SkPath GetPageUnder(BrowserView& browser_view,
                    const views::View& view,
                    const gfx::Rect& rect) {
  SkPath pages;
  if (rect.IsEmpty()) {
    return pages;
  }
  const MultiContentsView* const contents = browser_view.multi_contents_view();
  if (!contents || !contents->IsDrawn()) {
    return pages;
  }
  const gfx::RectF area = views::View::ConvertRectToTarget(
      contents, &view, gfx::RectF(contents->GetLocalBounds()));
  const std::optional<PageCards> cards = FindPageCards(browser_view);
  if (!cards) {
    pages = SkPath::Rect(gfx::RectFToSkRect(area));
  } else {
    SkOpBuilder builder;
    for (const PageCardTop& card : cards->cards) {
      gfx::RectF shape = views::View::ConvertRectToTarget(
          &browser_view, &view,
          gfx::RectF(card.left, card.top, card.right - card.left, 0));
      shape.set_height(std::max(0.0f, area.bottom() - shape.y()));
      // In the corner style, as the page's mask (docs/squircles.md).
      builder.add(views::SquircleRect(shape, card.radius).GetPath(),
                  kUnion_SkPathOp);
    }
    if (!builder.resolve(&pages)) {
      return SkPath();
    }
  }
  SkPath under;
  if (!Op(pages, SkPath::Rect(gfx::RectToSkRect(rect)), kIntersect_SkPathOp,
          &under)) {
    return SkPath();
  }
  return under;
}

// Paints the glass of a bar in `shape` over what its layer blurred: the tint,
// as the window's glass has over the desktop, and a hairline along the lower
// edge of `row`, as the floating sidebar's.
void PaintBarGlass(gfx::Canvas& canvas,
                   const SkPath& shape,
                   const gfx::Rect& row,
                   SkColor surface,
                   const GlassLook& look) {
  gfx::ScopedCanvas scoped_canvas(&canvas);
  canvas.ClipPath(shape, /*do_anti_alias=*/true);
  canvas.DrawColor(SkColorSetA(surface, look.tint_alpha));
  canvas.FillRect(gfx::Rect(row.x(), row.bottom() - 1, row.width(), 1),
                  SkColorSetA(SK_ColorBLACK,
                              base::ClampRound<SkAlpha>(
                                  look.hairline_alpha * SK_AlphaOPAQUE)));
}

// Whether the desktop is KDE Plasma, whose KWin, as of Plasma 6.8 (KDE bug
// 529559), and its Better Blur DX effect take the blur region from the
// origin of the window's visible frame rather than of its surface.
// TODO: once KWin 6.8.5 with the fix is common, leave newer KWin out.
bool IsKWin() {
#if BUILDFLAG(IS_LINUX)
  static const bool kwin = [] {
    const std::unique_ptr<base::Environment> env = base::Environment::Create();
    const base::nix::DesktopEnvironment desktop =
        base::nix::GetDesktopEnvironment(env.get());
    return desktop == base::nix::DESKTOP_ENVIRONMENT_KDE5 ||
           desktop == base::nix::DESKTOP_ENVIRONMENT_KDE6;
  }();
  return kwin;
#else
  return false;
#endif
}

}  // namespace

// The glass of one browser window, owned by its BrowserView: what the
// platform window allows (UpdateWindowGlassHints()), whether the window is
// glass, and the hints that follow the pages as they move.
class WindowGlass : public views::ViewObserver {
 public:
  explicit WindowGlass(BrowserView& browser_view)
      : browser_view_(&browser_view) {
    observations_.AddObservation(&browser_view);
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    // The window's corners and the page cards' follow the setting; the
    // cards take theirs first (window_corners.h), in a task of their own.
    pref_registrar_.Add(
        prefs::kZeliumWindowCornerRadius,
        base::BindRepeating(&WindowGlass::OnCornerRadiusChanged,
                            base::Unretained(this)));
  }
  WindowGlass(const WindowGlass&) = delete;
  WindowGlass& operator=(const WindowGlass&) = delete;
  ~WindowGlass() override = default;

  // Whether the platform window can be glass now.
  bool IsAllowed() const {
    // A Wayland window can be translucent without a blur protocol.
    return !fullscreen_ &&
           (supported_ || (wayland_ && browser_view_ &&
                           GetWindowBlur(*browser_view_) == WindowBlur::kOff));
  }

  // Whether it is glass as the hints have it (UpdateState()).
  bool glass() const { return glass_; }

  // What the platform window tells the host, and the opaque region the host
  // worked out for it, which the window has while it isn't glass.
  void SetHostHints(bool wayland,
                    bool supported,
                    bool fullscreen,
                    float scale,
                    bool showing_frame,
                    const std::vector<gfx::Rect>& opaque_region) {
    wayland_ = wayland;
    supported_ = supported;
    fullscreen_ = fullscreen;
    scale_ = scale;
    showing_frame_ = showing_frame;
    host_opaque_region_ = opaque_region;
    has_host_hints_ = true;
    ObservePages();
  }

  // Works out whether the window is glass now; returns whether that changed.
  bool UpdateState() {
    const bool glass = IsWindowGlass(browser_view_);
    if (glass == glass_) {
      return false;
    }
    glass_ = glass;
    return true;
  }

  // The window's opaque region, and its blur region: the host's and none
  // while it isn't glass, else the pages and all the rest of the window
  // inside its frame's shadow and rounded corners, in pixels.
  void GetRegions(std::vector<gfx::Rect>& opaque_region,
                  std::optional<std::vector<gfx::Rect>>& blur_region) {
    blur_region.reset();
    if (!glass_ || !browser_view_) {
      opaque_region = host_opaque_region_;
      return;
    }
    BrowserFrameView* const frame = GetFrameView();
    if (!frame) {
      opaque_region = host_opaque_region_;
      return;
    }
    ObserveFrame(*frame);
    // In DIP, whose rects the platform's pixels round-trip to: Wayland
    // takes the regions in DIP, as the enclosed rects of what it gets.
    const SkRRect clip = showing_frame_
                             ? frame->GetRestoredClipRegion()
                             : SkRRect::MakeRect(gfx::RectToSkRect(
                                   frame->GetLocalBounds()));
    if (clip != last_clip_) {
      // The frame paints the glass in the clip (PaintWindowGlass()).
      last_clip_ = clip;
      inside_ = GetPixelsIn(clip);
      frame->SchedulePaint();
    }
    SkRegion opaque = GetOpaquePages(*browser_view_);
    opaque.op(inside_, SkRegion::kIntersect_Op);
    opaque_region = ToPixels(opaque, scale_, /*enclosing=*/false);
    const WindowBlur mode = GetWindowBlur(*browser_view_);
    if (mode == WindowBlur::kOff) {
      return;
    }
    SkRegion blur = inside_;
    blur.op(opaque, SkRegion::kDifference_Op);
    if (showing_frame_ && IsKWin()) {
      // The region goes from the visible frame's origin, inside the client
      // shadow. Only the blur moves.
      const SkIRect frame_bounds = clip.rect().round();
      blur.translate(-frame_bounds.x(), -frame_bounds.y());
    }
    blur_region = ToPixels(blur, scale_, /*enclosing=*/true);
  }

#if BUILDFLAG(IS_LINUX)
  // Gives the platform window the regions of now.
  void ApplyRegions() {
    if (!has_host_hints_) {
      return;
    }
    ui::PlatformWindow* const window = GetPlatformWindow();
    if (!window) {
      return;
    }
    std::vector<gfx::Rect> opaque_region;
    std::optional<std::vector<gfx::Rect>> blur_region;
    GetRegions(opaque_region, blur_region);
    window->SetOpaqueRegion(std::move(opaque_region));
    if (ui::ZeliumBackgroundBlurExtension* const blur =
            ui::GetZeliumBackgroundBlurExtension(*window)) {
      blur->SetBackgroundBlurRegion(std::move(blur_region));
    }
  }
#else
  void ApplyRegions() {}
#endif

  // The window takes its colours again as it starts or stops being glass.
  void Repaint(bool theme_change) {
    if (!browser_view_) {
      return;
    }
    if (views::Widget* const widget = browser_view_->GetWidget();
        widget && theme_change) {
      widget->ThemeChanged();
    }
    browser_view_->SchedulePaint();
    if (BrowserFrameView* const frame = GetFrameView()) {
      frame->SchedulePaint();
    }
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    if (glass_) {
      ApplyRegions();
    }
  }
  void OnViewVisibilityChanged(views::View* observed_view,
                               views::View* starting_view,
                               bool visible) override {
    if (glass_) {
      ApplyRegions();
    }
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    observations_.RemoveObservation(observed_view);
    if (observed_view == observed_frame_) {
      observed_frame_ = nullptr;
    }
    if (observed_view == browser_view_) {
      observations_.RemoveAllObservations();
      pref_registrar_.RemoveAll();
      browser_view_ = nullptr;
    }
  }

 private:
  BrowserFrameView* GetFrameView() const {
    BrowserWidget* const widget =
        browser_view_ ? browser_view_->browser_widget() : nullptr;
    return widget ? widget->GetFrameView() : nullptr;
  }

  // The pages and what they are in, as the layout moves them.
  void ObservePages() {
    MultiContentsView* const contents =
        browser_view_ ? browser_view_->multi_contents_view() : nullptr;
    if (!contents || observing_pages_) {
      return;
    }
    observing_pages_ = true;
    observations_.AddObservation(contents);
    for (ContentsContainerView* const page :
         contents->contents_container_views()) {
      if (page) {
        observations_.AddObservation(page);
      }
    }
  }

  // Follows the frame view the regions are cut from. The widget makes a new
  // one when its frame type changes, and it has no size until its first
  // layout. Its bounds bring back the regions worked out while it was empty.
  void ObserveFrame(views::View& frame) {
    if (&frame == observed_frame_) {
      return;
    }
    if (observed_frame_) {
      observations_.RemoveObservation(observed_frame_);
    }
    observed_frame_ = &frame;
    observations_.AddObservation(&frame);
  }

  void OnCornerRadiusChanged() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WindowGlass::AfterCornerRadiusChanged,
                                  weak_factory_.GetWeakPtr()));
  }
  void AfterCornerRadiusChanged() {
    if (glass_) {
      ApplyRegions();
    }
  }

#if BUILDFLAG(IS_LINUX)
  ui::PlatformWindow* GetPlatformWindow() const {
    views::Widget* const widget =
        browser_view_ ? browser_view_->GetWidget() : nullptr;
    aura::Window* const window = widget ? widget->GetNativeWindow() : nullptr;
    if (!window || !window->GetHost()) {
      return nullptr;
    }
    aura::WindowTreeHostPlatform* const host =
        aura::WindowTreeHostPlatform::GetHostForWindow(window);
    return host ? host->platform_window() : nullptr;
  }
#endif

  raw_ptr<BrowserView> browser_view_;
  bool wayland_ = false;
  bool supported_ = false;
  bool fullscreen_ = false;
  float scale_ = 1.0f;
  bool showing_frame_ = false;
  bool has_host_hints_ = false;
  std::vector<gfx::Rect> host_opaque_region_;
  bool glass_ = false;
  bool observing_pages_ = false;
  raw_ptr<views::View> observed_frame_ = nullptr;
  SkRRect last_clip_;
  // The pages move while the frame stays put. Keep its rounded scanlines
  // in DIP so a scale change only affects conversion to platform pixels.
  SkRegion inside_;
  PrefChangeRegistrar pref_registrar_;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      observations_{this};
  base::WeakPtrFactory<WindowGlass> weak_factory_{this};
};

// The glass of the top bar while it slides over the page, owned by its top
// container. Its layer frosts what lies under the container's background, the
// page and the window's glass beside it alike, into one opaque backdrop, so no
// edge of the page card shows through the bar. Follows the background's shape
// and the theme.
class TopBarGlass : public views::ViewObserver {
 public:
  explicit TopBarGlass(views::View& top_container)
      : top_container_(&top_container) {
    observation_.Observe(&top_container);
    Update();
  }
  TopBarGlass(const TopBarGlass&) = delete;
  TopBarGlass& operator=(const TopBarGlass&) = delete;
  ~TopBarGlass() override {
    // No backdrop at all once it is back above the page. Not as the
    // container is deleted, which has taken its layer.
    views::View* const top_container = top_container_.get();
    if (top_container && top_container->layer()) {
      ApplyFrostedGlassToLayer(*top_container->layer(), SkPath(),
                               std::nullopt);
      ui::SetLayerBackdropOpaque(top_container->layer(), false);
    }
  }

  // Gives the container's layer the backdrop of the glass in the shape of its
  // background while the window is glass, or takes it away.
  void Update() {
    views::View* const top_container = top_container_.get();
    if (!top_container || !top_container->layer()) {
      return;
    }
    size_ = top_container->size();
    shape_ = GetShape(*top_container);
    const ui::ColorProvider* const color_provider =
        top_container->GetColorProvider();
    std::optional<GlassLook> look;
    if (color_provider && IsWindowGlass(*top_container)) {
      look = GetWindowBarGlassLook(
          *top_container, color_provider->GetColor(kColorZeliumSidebar));
    }
    ApplyFrostedGlassToLayer(*top_container->layer(), shape_, look);
    // The backdrop takes in the window's translucent glass around the page
    // card. Opaque, it lets none of the page show sharp through the blur.
    ui::SetLayerBackdropOpaque(top_container->layer(), look.has_value());
  }

  // For the paint of the background in `shape`. The layout gives the
  // background its corners after it gives the container its bounds
  // (BrowserViewLayoutImpl::ConfigureTopContainerBackground()), so a shape
  // other than the backdrop's is taken after the paint, when the layer may
  // change again.
  void FollowShape(const SkPath& shape) {
    if (shape == shape_ || update_pending_) {
      return;
    }
    update_pending_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&TopBarGlass::UpdateFromPaint,
                                  weak_factory_.GetWeakPtr()));
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    // The bar slides in as its container grows from the window's top edge,
    // a size on every frame. Nothing else repaints the container meanwhile,
    // and without its paint the part it grew by would show the blur without
    // the tint.
    if (observed_view->size() != size_) {
      Update();
      observed_view->SchedulePaint();
    }
  }
  void OnViewThemeChanged(views::View* observed_view) override { Update(); }
  void OnViewIsDeleting(views::View* observed_view) override {
    observation_.Reset();
    top_container_ = nullptr;
  }

 private:
  // The shape the background paints the glass in
  // (CustomCornersBackground::GetBackgroundPath()), or the bounds without
  // such a background.
  static SkPath GetShape(const views::View& top_container) {
    const CustomCornersBackground* const background =
        top_container.background()
            ? top_container.background()->AsA<CustomCornersBackground>()
            : nullptr;
    return background ? background->GetBackgroundPath()
                      : SkPath::Rect(gfx::RectToSkRect(
                            top_container.GetLocalBounds()));
  }

  void UpdateFromPaint() {
    update_pending_ = false;
    Update();
  }

  raw_ptr<views::View> top_container_;
  gfx::Size size_;
  // The backdrop's shape.
  SkPath shape_;
  bool update_pending_ = false;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
  base::WeakPtrFactory<TopBarGlass> weak_factory_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(WindowGlass, kWindowGlassKey)
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(TopBarGlass, kTopBarGlassKey)

}  // namespace

bool IsWindowGlass(const BrowserView* browser_view) {
  if (!browser_view) {
    return false;
  }
  const WindowGlass* const glass = browser_view->GetProperty(kWindowGlassKey);
  return glass && glass->IsAllowed() && WantsWindowGlass(*browser_view) &&
         UsesSidebarSurface(browser_view);
}

bool IsWindowGlass(const views::View& view) {
  return IsWindowGlass(FindBrowserView(view));
}

#if BUILDFLAG(IS_LINUX)
void UpdateWindowGlassHints(BrowserView& browser_view,
                            ui::PlatformWindow& window,
                            float scale,
                            bool showing_frame,
                            bool fullscreen,
                            std::vector<gfx::Rect>& opaque_region) {
  WindowGlass* glass = browser_view.GetProperty(kWindowGlassKey);
  if (!glass) {
    glass = browser_view.SetProperty(
        kWindowGlassKey, std::make_unique<WindowGlass>(browser_view));
  }
  ui::ZeliumBackgroundBlurExtension* const blur =
      ui::GetZeliumBackgroundBlurExtension(window);
  const bool supported =
      (blur && blur->SupportsBackgroundBlur()) ||
      base::CommandLine::ForCurrentProcess()->HasSwitch(
          kForceWindowGlassSwitch);
  glass->SetHostHints(blur != nullptr, supported, fullscreen, scale,
                      showing_frame, opaque_region);
  const bool changed = glass->UpdateState();
  std::optional<std::vector<gfx::Rect>> blur_region;
  glass->GetRegions(opaque_region, blur_region);
  if (blur) {
    blur->SetBackgroundBlurRegion(std::move(blur_region));
  }
  if (changed) {
    glass->Repaint(/*theme_change=*/true);
  }
}
#endif

void UpdateWindowGlass(BrowserView& browser_view, bool theme_changes) {
  WindowGlass* const glass = browser_view.GetProperty(kWindowGlassKey);
  if (!glass) {
    return;
  }
  const bool changed = glass->UpdateState();
  glass->ApplyRegions();
  if (changed) {
    glass->Repaint(/*theme_change=*/!theme_changes);
  }
}

void UpdateWindowGlassCorners(BrowserView* browser_view,
                              gfx::RoundedCornersF& corners) {
  // Rounded at the top only while restored with the client's frame, not
  // tiled.
  if (corners.upper_left() <= 0.0f || !IsWindowGlass(browser_view)) {
    return;
  }
  const float radius =
      std::max(corners.upper_left(),
               static_cast<float>(GetRadiusInWindowCorner(browser_view, 0)));
  // A corner a page reaches, as the page without its card does, keeps
  // Chromium's: the page is opaque there and squarer than the desktop's
  // corner, and the frame's edge goes around it as it always did. A card
  // concentric with the corner, or further in, leaves it to the glass.
  const gfx::RectF window(
      browser_view->ConvertRectToWidget(browser_view->GetLocalBounds()));
  bool reached[4] = {};  // Upper left, upper right, lower right, lower left.
  if (const MultiContentsView* const contents =
          browser_view->multi_contents_view();
      contents && contents->IsDrawn()) {
    for (const ContentsContainerView* const page :
         contents->contents_container_views()) {
      if (!page || !page->IsDrawn()) {
        continue;
      }
      const gfx::RectF card(page->ConvertRectToWidget(page->GetLocalBounds()));
      const float card_radius =
          static_cast<float>(std::max(0, GetPageCardRadiusOf(*page)));
      // Whether the card's corner, whose arc is centred `dx` and `dy` further
      // in than the window's, lies outside the window's arc.
      const auto outside = [&](float dx, float dy) {
        dx = std::max(0.0f, dx);
        dy = std::max(0.0f, dy);
        return std::hypot(dx, dy) + card_radius > radius + 0.5f;
      };
      const float left = window.x() + radius - (card.x() + card_radius);
      const float right = (card.right() - card_radius) - (window.right() - radius);
      const float top = window.y() + radius - (card.y() + card_radius);
      const float bottom =
          (card.bottom() - card_radius) - (window.bottom() - radius);
      reached[0] |= outside(left, top);
      reached[1] |= outside(right, top);
      reached[2] |= outside(right, bottom);
      reached[3] |= outside(left, bottom);
    }
  }
  corners = gfx::RoundedCornersF(
      reached[0] ? corners.upper_left() : radius,
      reached[1] ? corners.upper_right() : radius,
      reached[2] ? corners.lower_right() : radius,
      reached[3] ? corners.lower_left() : radius);
}

bool PaintWindowGlass(gfx::Canvas& canvas,
                      const views::View& frame,
                      const SkPath& shape) {
  const ui::ColorProvider* const color_provider = frame.GetColorProvider();
  if (!color_provider || !IsWindowGlass(frame)) {
    return false;
  }
  const SkColor surface = color_provider->GetColor(kColorZeliumSidebar);
  const std::optional<GlassLook> look = GetWindowGlassLook(frame, surface);
  if (!look) {
    return false;
  }
  // The tint alone: the frame's edge is its own, and a sheen as large as the
  // window would wash out the sidebar under it.
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetA(surface, look->tint_alpha));
  canvas.DrawPath(shape, flags);
  return true;
}

void UpdateGlassOverPage(views::View& bar, const gfx::Rect& row) {
  ui::Layer* const layer = bar.layer();
  if (!layer) {
    return;
  }
  BrowserView* const browser_view = FindBrowserView(bar);
  const ui::ColorProvider* const color_provider = bar.GetColorProvider();
  std::optional<GlassLook> look;
  SkPath shape;
  if (browser_view && color_provider && IsWindowGlass(browser_view)) {
    shape = GetPageUnder(*browser_view, bar, row);
    if (!shape.isEmpty()) {
      look = GetWindowBarGlassLook(
          bar, color_provider->GetColor(kColorZeliumSidebar));
    }
  }
  ApplyFrostedGlassToLayer(*layer, shape, look);
}

bool PaintGlassOverPage(gfx::Canvas& canvas,
                        const views::View& bar,
                        const gfx::Rect& row) {
  BrowserView* const browser_view = FindBrowserView(bar);
  const ui::ColorProvider* const color_provider = bar.GetColorProvider();
  if (!browser_view || !color_provider || !IsWindowGlass(browser_view)) {
    return false;
  }
  const SkPath shape = GetPageUnder(*browser_view, bar, row);
  const SkColor surface = color_provider->GetColor(kColorZeliumSidebar);
  const std::optional<GlassLook> look = GetWindowBarGlassLook(bar, surface);
  if (shape.isEmpty() || !look) {
    // Beside the page the window's own glass shows.
    return true;
  }
  PaintBarGlass(canvas, shape, row, surface, *look);
  return true;
}

void UpdateTopBarGlass(views::View& top_container, bool over_page) {
  if (!over_page) {
    top_container.ClearProperty(kTopBarGlassKey);
    return;
  }
  if (TopBarGlass* const glass = top_container.GetProperty(kTopBarGlassKey)) {
    glass->Update();
    return;
  }
  top_container.SetProperty(kTopBarGlassKey,
                            std::make_unique<TopBarGlass>(top_container));
}

SkPath GetPageCards(const views::View& view) {
  SkPath pages;
  BrowserView* const browser_view = FindBrowserView(view);
  const MultiContentsView* const contents =
      browser_view ? browser_view->multi_contents_view() : nullptr;
  if (!contents || !contents->IsDrawn()) {
    return pages;
  }
  SkOpBuilder builder;
  for (const ContentsContainerView* const page :
       contents->contents_container_views()) {
    if (!page || !page->IsDrawn()) {
      continue;
    }
    const gfx::RectF bounds = views::View::ConvertRectToTarget(
        page, &view, gfx::RectF(page->GetLocalBounds()));
    builder.add(views::SquircleRect(
                    bounds, static_cast<float>(
                                std::max(0, GetPageCardRadiusOf(*page))))
                    .GetPath(),
                kUnion_SkPathOp);
  }
  if (!builder.resolve(&pages)) {
    return SkPath();
  }
  return pages;
}

bool PaintTopBarGlass(gfx::Canvas& canvas,
                      const views::View& view,
                      const SkPath& shape) {
  TopBarGlass* const glass = view.GetProperty(kTopBarGlassKey);
  const ui::ColorProvider* const color_provider = view.GetColorProvider();
  if (!glass || !color_provider || !IsWindowGlass(view)) {
    return false;
  }
  const SkColor surface = color_provider->GetColor(kColorZeliumSidebar);
  const std::optional<GlassLook> look = GetWindowBarGlassLook(view, surface);
  if (!look) {
    return false;
  }
  glass->FollowShape(shape);
  PaintBarGlass(canvas, shape, view.GetLocalBounds(), surface, *look);
  return true;
}

}  // namespace zelium
