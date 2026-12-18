// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "base/numerics/safe_conversions.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_outline.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/frame/zelium/window_corners.h"
#include "chrome/browser/ui/views/frame/zelium/window_glass.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_view_hooks.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "third_party/skia/include/core/SkClipOp.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/class_property.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/rrect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/cascading_property.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kSidebarSurfaceKey, false)
// On MultiContentsView: see UpdatePageInsetsBesideStrip().
DEFINE_UI_CLASS_PROPERTY_KEY(int, kLeadingStripRoomKey, 0)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kTrailingStripRoomKey, 0)
// On BrowserView: see UpdatePageKeepsStripRoom().
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kPageKeepsStripRoomKey, false)
// On ContentsContainerView: see UpdatePageCardRadius().
DEFINE_UI_CLASS_PROPERTY_KEY(int, kPageCardRadiusKey, -1)

// Zen's title colour of a tab that isn't the active one: the text colour
// at 85% over the row, measured on a screenshot of Zen. See
// docs/tab-rows.md.
constexpr SkAlpha kInactiveTextAlpha = 0xD9;

// The fills with the depth effect: the card of the base colour shows through
// a row under the pointer and a selected one, and the active row is the card,
// with a highlight along the top of a dark one and a hairline and a shadow
// around a light one.
constexpr SkAlpha kDepthHoverAlphaDark = 0x55;
constexpr SkAlpha kDepthHoverAlphaLight = 0x80;
constexpr SkAlpha kDepthSelectedAlphaDark = 0xA6;
constexpr SkAlpha kDepthSelectedAlphaLight = 0xB3;
constexpr SkColor kDepthEdgeDark = SkColorSetA(SK_ColorWHITE, 0x1A);
constexpr SkColor kDepthEdgeLight = SkColorSetA(SK_ColorBLACK, 0x12);
constexpr SkColor kDepthShadowLight = SkColorSetA(SK_ColorBLACK, 0x1F);
constexpr float kHairlineWidth = 1.0f;

SkColor WithAlpha(SkColor color, double alpha) {
  return SkColorSetA(color, base::ClampRound<uint8_t>(
                                SkColorGetA(color) *
                                std::clamp(alpha, 0.0, 1.0)));
}

// The fill of a row over the surface; transparent when there is none. A
// selected row that isn't the active one has the fill of one under the
// pointer.
SkColor GetRowFillColor(const ui::ColorProvider& color_provider,
                        SidebarRowState state,
                        double hover) {
  if (!UsesFlatTabRows()) {
    const SkColor card = color_provider.GetColor(kColorZeliumSidebarCard);
    const bool dark = color_utils::IsDark(card);
    switch (state) {
      case SidebarRowState::kActive:
        return card;
      case SidebarRowState::kSelected:
        return SkColorSetA(card, dark ? kDepthSelectedAlphaDark
                                      : kDepthSelectedAlphaLight);
      case SidebarRowState::kInactive:
        return WithAlpha(SkColorSetA(card, dark ? kDepthHoverAlphaDark
                                                : kDepthHoverAlphaLight),
                         hover);
    }
  }
  switch (state) {
    case SidebarRowState::kActive:
      return color_provider.GetColor(kColorZeliumSidebarSelected);
    case SidebarRowState::kSelected:
      return color_provider.GetColor(kColorZeliumSidebarHover);
    case SidebarRowState::kInactive:
      return WithAlpha(color_provider.GetColor(kColorZeliumSidebarHover),
                       hover);
  }
}

// How much white a dark card takes over glass, where the vivid page under
// it would otherwise make it look darker than the glass around it.
constexpr SkAlpha kGlassDepthCardLiftDark = 0x1A;

// The active card of the depth effect over frosted glass: a pane of glass
// itself, the card's colour translucent over the glass with a sheen, a rim of
// light and a hairline, so the blurred page shows through it. A dark card
// lets more through than a light one, whose white would otherwise wash out.
GlassLook GetGlassDepthCardLook(bool dark) {
  GlassLook look;
  look.tint_alpha = dark ? 0x99 : 0xB3;
  look.sheen_alpha = dark ? 0.06f : 0.22f;
  look.rim_alpha = dark ? 0.20f : 0.60f;
  look.hairline_alpha = dark ? 0.22f : 0.06f;
  return look;
}

// The active card of the depth effect: its fill with a shadow on a light card,
// then the highlight or the hairline, all with the card's squircle corners.
// Over glass it is glass too (GetGlassDepthCardLook()), and its shadow lies
// only around it, so the shadow does not darken the glass seen through it.
void PaintDepthCard(gfx::Canvas* canvas,
                    const views::SquircleRect& shape,
                    SkColor fill,
                    bool on_glass) {
  const bool dark = color_utils::IsDark(fill);
  if (on_glass) {
    if (!dark) {
      gfx::ScopedCanvas scoped_canvas(canvas);
      canvas->ClipPath(shape.GetPath(), true, SkClipOp::kDifference);
      cc::PaintFlags shadow_flags;
      shadow_flags.setAntiAlias(true);
      shadow_flags.setColor(SK_ColorTRANSPARENT);
      shadow_flags.setLooper(gfx::CreateShadowDrawLooper(
          {gfx::ShadowValue(gfx::Vector2d(0, 1), 2, kDepthShadowLight)}));
      shape.Draw(*canvas, shadow_flags);
    }
    const SkColor tint =
        dark ? color_utils::AlphaBlend(SK_ColorWHITE, fill,
                                       kGlassDepthCardLiftDark)
             : fill;
    PaintFrostedSurface(*canvas, shape, tint, GetGlassDepthCardLook(dark));
    return;
  }
  cc::PaintFlags fill_flags;
  fill_flags.setAntiAlias(true);
  fill_flags.setColor(fill);
  if (!dark) {
    fill_flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 1), 2, kDepthShadowLight)}));
  }
  shape.Draw(*canvas, fill_flags);

  cc::PaintFlags edge_flags;
  edge_flags.setAntiAlias(true);
  edge_flags.setColor(dark ? kDepthEdgeDark : kDepthEdgeLight);
  if (dark) {
    // A highlight along the top edge: the card minus itself moved down.
    gfx::ScopedCanvas scoped_canvas(canvas);
    const SkPath path = shape.GetPath();
    views::SquircleRect below = shape;
    below.Offset(0, kHairlineWidth);
    canvas->ClipPath(below.GetPath(), true, SkClipOp::kDifference);
    canvas->DrawPath(path, edge_flags);
    return;
  }
  edge_flags.setStyle(cc::PaintFlags::kStroke_Style);
  edge_flags.setStrokeWidth(kHairlineWidth);
  views::SquircleRect edge = shape;
  edge.Inset(kHairlineWidth / 2);
  edge.Draw(*canvas, edge_flags);
}

bool ShouldUseSurface(BrowserView& browser_view) {
  return browser_view.GetIsNormalType() &&
         browser_view.ShouldDrawVerticalTabStrip() &&
         !browser_view.ShouldDrawToolbarTabStrip();
}

BrowserView* GetBrowserViewOf(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  return widget ? BrowserView::GetBrowserViewForNativeWindow(
                      widget->GetNativeWindow())
                : nullptr;
}

// Whether the page keeps the room beside a docked strip itself: it does as a
// card, in a rounded frame or a split, where MultiContentsView insets it by
// GetPageInsetsBesideStrip(), and is right at the strip's edge otherwise.
// The strip's room on that side goes by it (GetStripRoomAtPageSide()), so
// the strip lays out again when it changes: as the rounded frame is turned
// on or off, a split starts or ends, or the window goes fullscreen.
void UpdatePageKeepsStripRoom(const MultiContentsView& contents) {
  BrowserView* const browser_view = GetBrowserViewOf(contents);
  if (!browser_view) {
    return;
  }
  const bool keeps =
      contents.IsInSplitView() || contents.ShouldUseRoundedFrame();
  if (browser_view->GetProperty(kPageKeepsStripRoomKey) == keeps) {
    return;
  }
  browser_view->SetProperty(kPageKeepsStripRoomKey, keeps);
  for (views::View* const child : browser_view->children()) {
    if (views::IsViewClass<VerticalTabStripRegionView>(child)) {
      // Called from the browser view's layout, which lays the strip out
      // after it places it.
      child->InvalidateLayout(/*avoid_propagate_during_layout=*/true);
    }
  }
}

}  // namespace

bool UsesSidebarSurface(const BrowserView* browser_view) {
  return browser_view && browser_view->GetProperty(kSidebarSurfaceKey);
}

bool UsesSidebarSurface(const views::View& view) {
  return UsesSidebarSurface(GetBrowserViewOf(view));
}

int GetPageCardInset() {
  return kPageCardInset;
}

gfx::Insets GetPageCardInsets(const BrowserView* browser_view,
                              const gfx::Insets& insets) {
  if (!UsesSidebarSurface(browser_view)) {
    return insets;
  }
  const auto scale = [](int inset) {
    return (inset * kPageCardInset +
            MultiContentsView::kSplitViewContentInset / 2) /
           MultiContentsView::kSplitViewContentInset;
  };
  return gfx::Insets::TLBR(scale(insets.top()), scale(insets.left()),
                           scale(insets.bottom()), scale(insets.right()));
}

gfx::Insets GetSplitPaneInsets(const BrowserView* browser_view,
                               const gfx::Insets& insets,
                               bool top_chrome_attached) {
  gfx::Insets split_insets = insets;
  if (!top_chrome_attached && split_insets.top() == 0) {
    split_insets.set_top(MultiContentsView::kSplitViewContentInset);
  }
  return GetPageCardInsets(browser_view, split_insets);
}

void RepaintPageShadowsForLayout(const BrowserView* browser_view,
                                 const MultiContentsView& contents,
                                 views::View* background,
                                 const views::ProposedLayout& layout) {
  if (!background || !UsesSidebarSurface(browser_view)) {
    return;
  }
  for (const auto& page : contents.contents_container_views()) {
    const views::ChildLayout* const child = layout.GetLayoutFor(page.get());
    if (child && child->bounds != page->bounds()) {
      background->SchedulePaint();
      return;
    }
  }
}

int GetPageCardRadius(const BrowserView* browser_view) {
  return GetRadiusInWindowCorner(browser_view, kPageCardInset);
}

bool UpdatePageCardRadius(views::View& page,
                          const BrowserView* browser_view,
                          bool rounded) {
  const int radius = rounded && UsesSidebarSurface(browser_view)
                         ? GetPageCardRadius(browser_view)
                         : -1;
  if (page.GetProperty(kPageCardRadiusKey) == radius) {
    return false;
  }
  page.SetProperty(kPageCardRadiusKey, radius);
  // The Essentials tiles' radius follows this one, and they work out their
  // shape as they paint.
  if (browser_view) {
    for (views::View* const child : browser_view->children()) {
      if (views::IsViewClass<VerticalTabStripRegionView>(child)) {
        RepaintCornersInStrip(*child);
      }
    }
  }
  return true;
}

int GetPageCardRadiusOf(const views::View& page) {
  return page.GetProperty(kPageCardRadiusKey);
}

int GetFloatingSidebarCornerRadius(const BrowserView* browser_view) {
  return GetPageCardRadius(browser_view);
}

float GetConcentricRadius(float outer_radius, float gap) {
  using views::SquircleRect;
  if (!SquircleRect::UsesSquircles() ||
      outer_radius < SquircleRect::kMinRadius) {
    return std::max(0.0f, outer_radius - gap);
  }
  // How far along each edge a corner crosses the diagonal, as a share of its
  // reach, counted from where the corner starts: 1 - 0.5^(1/e) for the
  // superellipse |x|^e + |y|^e = 1, 1 - sqrt(1/2) for a circle.
  const float exponent = std::exp2(SquircleRect::kSuperellipseParameter);
  const float squircle_share = 1.0f - std::pow(0.5f, 1.0f / exponent);
  const float circle_share = 1.0f - std::sqrt(0.5f);
  // The inner corner crosses the diagonal `gap` further in than the outer
  // one, `gap / sqrt(2)` along each edge, measured from its own start `gap`
  // in. A squircle whose reach is just the outer one's less the gap crosses
  // it 1.12 times as far in, which widens the gap around the corner.
  const float crossing =
      outer_radius * SquircleRect::kRadiusScale * squircle_share +
      gap * std::sqrt(0.5f) - gap;
  const float radius = crossing / squircle_share / SquircleRect::kRadiusScale;
  if (radius >= SquircleRect::kMinRadius) {
    return radius;
  }
  return std::clamp(crossing / circle_share, 0.0f,
                    SquircleRect::kMinRadius - 1);
}

gfx::RoundedCornersF GetCornersInStrip(const views::View& view,
                                       const gfx::RectF& bounds,
                                       float radius) {
  const BrowserView* const browser_view = GetBrowserViewOf(view);
  const float largest = std::min(bounds.width(), bounds.height()) / 2;
  // A corner `dx` and `dy` from the edges of a container rounded by
  // `container_radius` is in the container's corner while the corner
  // concentric with the container's has any radius left. The window's corner,
  // which the desktop rounds, is a circle, and the floating card's is drawn
  // in the corner style (GetConcentricRadius()). It is never squarer than the
  // view's own, which for an expanded Essentials tile is already concentric
  // with the floating card (GetEssentialTileExpandedCornerRadius()): one
  // corner squarer than the other three looks chipped.
  const auto in_corner = [&](float container_radius, bool styled, float dx,
                             float dy) {
    const float inset = std::max(dx, dy);
    const float concentric = styled
                                 ? GetConcentricRadius(container_radius, inset)
                                 : container_radius - inset;
    if (std::min(dx, dy) < 0 || concentric <= 0) {
      return radius;
    }
    return std::clamp(concentric, std::min(radius, largest), largest);
  };
  // The corners of `bounds` in a container at `container`, in `view`'s
  // coordinates; the rounder of those and `corners`.
  const auto round_in = [&](gfx::RoundedCornersF corners,
                            const gfx::RectF& container,
                            float container_radius, bool styled) {
    if (container_radius <= 0) {
      return corners;
    }
    const float left = bounds.x() - container.x();
    const float top = bounds.y() - container.y();
    const float right = container.right() - bounds.right();
    const float bottom = container.bottom() - bounds.bottom();
    corners.set_upper_left(
        std::max(corners.upper_left(),
                 in_corner(container_radius, styled, left, top)));
    corners.set_upper_right(
        std::max(corners.upper_right(),
                 in_corner(container_radius, styled, right, top)));
    corners.set_lower_right(
        std::max(corners.lower_right(),
                 in_corner(container_radius, styled, right, bottom)));
    corners.set_lower_left(
        std::max(corners.lower_left(),
                 in_corner(container_radius, styled, left, bottom)));
    return corners;
  };
  gfx::RoundedCornersF corners(radius);
  if (!browser_view) {
    return corners;
  }

  // A docked sidebar has the window's corners: a tile right in one is
  // concentric with the window's corner, which is far rounder than the
  // floating card's the tiles' own radius goes by. Concentric with that
  // card, the tile came out nearly square in the window's corner (the user,
  // 2026-12-17, with a radius of 22: "здесь неправильные корнер-радиусы").
  // The browser view's corners are the window's (GetWindowCornerRadius()).
  gfx::RectF window(browser_view->GetLocalBounds());
  views::View::ConvertRectToTarget(browser_view, &view, &window);
  corners = round_in(corners, window, GetWindowCornerRadius(browser_view),
                     /*styled=*/false);

  // A sidebar put back from its card is a card until it is docked.
  const float look =
      IsSidebarFloating(browser_view) ? 1.0f : GetSidebarCardLook(browser_view);
  if (look <= 0.0f) {
    return corners;
  }
  const views::View* region = view.parent();
  while (region && !views::IsViewClass<VerticalTabStripRegionView>(region)) {
    region = region->parent();
  }
  if (!region) {
    return corners;
  }
  // The card is the region's bounds, see
  // VerticalTabStripRegionView::SetFloatingStyleForLayout().
  gfx::RectF card(region->GetLocalBounds());
  views::View::ConvertRectToTarget(region, &view, &card);
  // As the layout rounds the card as it docks.
  const float card_radius = static_cast<float>(
      base::ClampRound(GetFloatingSidebarCornerRadius(browser_view) * look));
  return round_in(corners, card, card_radius, /*styled=*/true);
}

void RepaintCornersInStrip(views::View& region) {
  region.SchedulePaint();
  for (views::View* const child : region.children()) {
    RepaintCornersInStrip(*child);
  }
}

int GetStripRoomAtWindowEdge(const views::View& view) {
  if (!UsesSidebarSurface(GetBrowserViewOf(view))) {
    return 0;
  }
  return std::max(
      0, kSidebarEdgeInset -
             GetLayoutConstant(
                 LayoutConstant::kVerticalTabStripHorizontalPadding));
}

int GetStripRoomAtPageSide(const views::View& view) {
  const BrowserView* const browser_view = GetBrowserViewOf(view);
  const int room = GetStripRoomAtWindowEdge(view);
  // A page right at the strip's edge leaves the room to the strip, as the
  // window's edge does; so does a strip that floats over the page.
  if (!browser_view || IsSidebarFloating(browser_view) ||
      !browser_view->GetProperty(kPageKeepsStripRoomKey)) {
    return room;
  }
  // Docked beside a page card, the page keeps that room from the strip
  // itself, and its shadow falls into it (UpdatePageInsetsBesideStrip()). A
  // sidebar put back from its card gives it to the page as it docks.
  return base::ClampRound(room * GetSidebarCardLook(browser_view));
}

void UpdatePageInsetsBesideStrip(MultiContentsView& contents,
                                 double strip_leading,
                                 double strip_trailing,
                                 bool side_panel_leading,
                                 double side_panel_reveal) {
  UpdatePageKeepsStripRoom(contents);
  // Without the surface there is no room to go from.
  const bool surface = UsesSidebarSurface(contents);
  // With the strip's own padding, the page card's inset.
  const int room =
      surface ? std::max(0, kPageCardInset -
                                GetLayoutConstant(
                                    LayoutConstant::
                                        kVerticalTabStripHorizontalPadding))
              : 0;
  // Where no strip is attached MultiContentsView keeps the page card's inset
  // itself (GetPageCardInsets() of kSplitViewContentInset).
  const int unattached = surface ? kPageCardInset : 0;
  // Without a side panel the reveal is 0 and its side doesn't matter.
  const auto room_on = [&](double strip_on_side, bool side_panel_on_side) {
    if (strip_on_side <= 0.0) {
      return 0;
    }
    const double attached = std::min(strip_on_side, 1.0);
    const double strip_room = unattached + (room - unattached) * attached;
    return base::ClampRound(side_panel_on_side
                                ? (1.0 - side_panel_reveal) * strip_room
                                : strip_room);
  };
  const int leading = room_on(strip_leading, side_panel_leading);
  const int trailing = room_on(strip_trailing, !side_panel_leading);
  if (contents.GetProperty(kLeadingStripRoomKey) == leading &&
      contents.GetProperty(kTrailingStripRoomKey) == trailing) {
    return;
  }
  contents.SetProperty(kLeadingStripRoomKey, leading);
  contents.SetProperty(kTrailingStripRoomKey, trailing);
  // Called from the browser view's layout: no way up from here.
  contents.InvalidateLayout(/*avoid_propagate_during_layout=*/true);
}

gfx::Insets GetPageInsetsBesideStrip(const MultiContentsView& contents) {
  return gfx::Insets::TLBR(0, contents.GetProperty(kLeadingStripRoomKey), 0,
                           contents.GetProperty(kTrailingStripRoomKey));
}

bool UpdateSidebarSurface(BrowserView& browser_view) {
  const bool surface = ShouldUseSurface(browser_view);
  if (browser_view.GetProperty(kSidebarSurfaceKey) == surface) {
    return false;
  }
  browser_view.SetProperty(kSidebarSurfaceKey, surface);

  // What the toolbar's controls take for the colour under them.
  if (ToolbarView* const toolbar = browser_view.toolbar()) {
    views::SetCascadingColorProviderColor(
        toolbar, views::kCascadingBackgroundColor,
        surface ? kColorZeliumSidebar : kColorToolbar);
  }
  // Only a window with the surface is glass itself (window_glass.h).
  UpdateWindowGlass(browser_view, /*theme_changes=*/true);
  // The backgrounds, tabs, tiles and the address field pick their colours
  // when they paint or when the theme changes; this is as rare.
  if (views::Widget* const widget = browser_view.GetWidget()) {
    widget->ThemeChanged();
  }
  if (MultiContentsView* const contents = browser_view.multi_contents_view()) {
    contents->MaybeUpdateContentsBorderAndOverlay();
    contents->InvalidateLayout();
  }
  browser_view.InvalidateLayout();
  browser_view.SchedulePaint();
  return true;
}

SkColor GetSidebarRowBackgroundColor(const ui::ColorProvider& color_provider,
                                     SidebarRowState state,
                                     double hover) {
  return color_utils::GetResultingPaintColor(
      GetRowFillColor(color_provider, state, hover),
      color_provider.GetColor(kColorZeliumSidebar));
}

void PaintSidebarRow(gfx::Canvas* canvas,
                     const gfx::RectF& bounds,
                     float radius,
                     const ui::ColorProvider& color_provider,
                     SidebarRowState state,
                     double hover,
                     bool on_glass) {
  PaintSidebarCard(canvas, GetTabRowFillBounds(bounds), radius,
                   color_provider, state, hover, on_glass);
}

void PaintSidebarCard(gfx::Canvas* canvas,
                      const gfx::RectF& bounds,
                      float radius,
                      const ui::ColorProvider& color_provider,
                      SidebarRowState state,
                      double hover,
                      bool on_glass) {
  PaintSidebarCard(canvas, gfx::RRectF(bounds, radius), color_provider, state,
                   hover, on_glass);
}

void PaintSidebarCard(gfx::Canvas* canvas,
                      const gfx::RRectF& shape,
                      const ui::ColorProvider& color_provider,
                      SidebarRowState state,
                      double hover,
                      bool on_glass) {
  SkColor fill = GetRowFillColor(color_provider, state, hover);
  if (SkColorGetA(fill) == SK_AlphaTRANSPARENT) {
    return;
  }
  // Opaque, the wash over the surface, so that a row dragged over another
  // hides it. Over glass the wash stays translucent: made opaque over the
  // surface's colour it would cover the glass with that colour.
  if (!on_glass) {
    fill = color_utils::GetResultingPaintColor(
        fill, color_provider.GetColor(kColorZeliumSidebar));
  }
  // The corners as the corner style draws them (docs/squircles.md), as the
  // tab's clip path (VerticalTabStyleViews::GetPath()) has them.
  const views::SquircleRect squircle(shape);
  if (!UsesFlatTabRows() && state == SidebarRowState::kActive) {
    PaintDepthCard(canvas, squircle, fill, on_glass);
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(fill);
  squircle.Draw(*canvas, flags);
}

SkColor GetSidebarRowTextColor(const ui::ColorProvider& color_provider,
                               SidebarRowState state,
                               SkColor background) {
  // The depth effect keeps the tab colours as Chromium has them.
  if (!UsesFlatTabRows()) {
    return color_provider.GetColor(state == SidebarRowState::kActive
                                       ? kColorTabForegroundActiveFrameActive
                                       : kColorTabForegroundInactiveFrameActive);
  }
  const SkColor text =
      color_provider.GetColor(kColorTabForegroundActiveFrameActive);
  return state == SidebarRowState::kActive
             ? text
             : color_utils::AlphaBlend(text, background, kInactiveTextAlpha);
}

void PaintPageShadow(gfx::Canvas* canvas,
                     const gfx::RectF& page,
                     float radius,
                     const ui::ColorProvider& color_provider) {
  // In the corner style, as the card's page is masked and
  // ContentsContainerOutline strokes it (docs/squircles.md).
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  // The page covers the shape; only its shadow shows.
  flags.setColor(color_provider.GetColor(kColorZeliumSidebar));
  flags.setLooper(gfx::CreateShadowDrawLooper(
      {gfx::ShadowValue(gfx::Vector2d(0, 2), 10,
                        color_provider.GetColor(kColorZeliumPageShadow))}));
  views::SquircleRect(page, radius).Draw(*canvas, flags);
}

void PaintPageShadows(gfx::Canvas& canvas,
                      const views::View& background,
                      const BrowserView* browser_view) {
  if (!UsesSidebarSurface(browser_view)) {
    return;
  }
  const ui::ColorProvider* const color_provider = background.GetColorProvider();
  const auto* const contents =
      views::AsViewClass<MultiContentsView>(background.parent());
  if (!contents ||
      (!contents->IsInSplitView() && !contents->ShouldUseRoundedFrame())) {
    return;
  }
  // In a window of glass the shadow lies around the card alone: what it
  // paints under the card would show through where the page doesn't cover
  // it, in its corners (window_glass.h).
  const bool glass = IsWindowGlass(browser_view);
  for (const ContentsContainerView* const page :
       {contents->GetActiveContentsContainerView(),
        contents->GetInactiveContentsContainerView()}) {
    // No shadow for a page that fills the area: it has no frame. Nor for one
    // that is not a card yet.
    const int radius = GetPageCardRadiusOf(*page);
    if (page->GetVisible() && page->bounds() != background.bounds() &&
        radius >= 0) {
      const gfx::RectF card(page->GetMirroredBounds());
      gfx::ScopedCanvas scoped_canvas(&canvas);
      if (glass) {
        canvas.ClipPath(views::SquircleRect(card, radius).GetPath(),
                        /*do_anti_alias=*/true, SkClipOp::kDifference);
      }
      PaintPageShadow(&canvas, card, radius, *color_provider);
    }
  }
}

void PaintPageCardTops(gfx::Canvas& canvas,
                       base::span<const PageCardTop> cards,
                       const gfx::RectF& area,
                       const ui::ColorProvider& color_provider) {
  if (cards.empty()) {
    return;
  }
  // A card from the bar down, past what is painted of it.
  const auto get_card = [](const PageCardTop& card) {
    return gfx::RectF(card.left, card.top, card.right - card.left,
                      card.radius + 3 * kPageShadowReach);
  };
  // In the corner style, as the page's mask and the card's outline are.
  const auto get_shape = [](const gfx::RectF& rect, float radius) {
    return views::SquircleRect(rect, radius).GetPath();
  };
  SkPathBuilder around;
  SkPathBuilder pages;
  SkPathBuilder shapes;
  for (const PageCardTop& card : cards) {
    const gfx::RectF shape = get_card(card);
    gfx::RectF room(shape.x() - kPageShadowReach, shape.y() - kPageShadowReach,
                    shape.width() + 2 * kPageShadowReach,
                    card.radius + 2 * kPageShadowReach);
    room.Intersect(area);
    around.addRect(gfx::RectFToSkRect(room));
    gfx::RectF page = shape;
    page.Inset(card.page_inset);
    pages.addPath(get_shape(page, card.page_radius));
    shapes.addPath(get_shape(shape, card.radius));
  }
  gfx::ScopedCanvas scoped_canvas(&canvas);
  canvas.sk_canvas()->clipPath(around.detach(), SkClipOp::kIntersect, true);
  canvas.sk_canvas()->clipPath(pages.detach(), SkClipOp::kDifference, true);
  // The surface, over what the bar left of the cards' shadows and outlines,
  // which go up to it in a straight line.
  canvas.DrawColor(color_provider.GetColor(kColorZeliumSidebar));
  {
    // Every shadow, and then every outline, as the cards' own are painted:
    // one card's shadow may fall in the room beside the other.
    gfx::ScopedCanvas outside_cards(&canvas);
    canvas.sk_canvas()->clipPath(shapes.detach(), SkClipOp::kDifference,
                                 true);
    for (const PageCardTop& card : cards) {
      PaintPageShadow(&canvas, get_card(card), card.radius, color_provider);
    }
  }
  // As ContentsContainerOutline paints it, in the room the card keeps
  // around its page.
  constexpr float kOutline = ContentsContainerOutline::kThickness;
  for (const PageCardTop& card : cards) {
    cc::PaintFlags flags;
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(kOutline);
    flags.setAntiAlias(true);
    flags.setColor(color_provider.GetColor(card.outline_color));
    views::SquircleRect outline(get_card(card), card.radius);
    outline.Inset(kOutline / 2);
    outline.Draw(canvas, flags);
  }
}

int PageCards::GetRadius() const {
  return base::ClampRound(
      std::ranges::max(cards, {}, &PageCardTop::radius).radius);
}

std::optional<PageCards> FindPageCards(BrowserView& browser_view) {
  const MultiContentsView* const contents = browser_view.multi_contents_view();
  if (!contents || !UsesSidebarSurface(&browser_view) ||
      (!contents->IsInSplitView() && !contents->ShouldUseRoundedFrame())) {
    return std::nullopt;
  }
  const bool split = contents->IsInSplitView();
  PageCards cards;
  for (const ContentsContainerView* const page :
       {contents->GetActiveContentsContainerView(),
        contents->GetInactiveContentsContainerView()}) {
    const int radius = page ? GetPageCardRadiusOf(*page) : -1;
    if (!page || !page->GetVisible() || radius < 0) {
      continue;
    }
    const gfx::Rect bounds = views::View::ConvertRectToTarget(
        page, &browser_view, page->GetLocalBounds());
    const int inset = page->GetInsets().top();
    const int page_room =
        split ? inset - ContentsContainerOutline::kThickness : inset;
    const bool active = page == contents->GetActiveContentsContainerView();
    cards.cards.push_back(PageCardTop{
        .left = static_cast<float>(bounds.x()),
        .right = static_cast<float>(bounds.right()),
        .top = static_cast<float>(bounds.y()),
        .radius = static_cast<float>(radius),
        .page_inset = static_cast<float>(inset),
        .page_radius = static_cast<float>(std::max(0, radius - page_room)),
        .outline_color = split && active
                             ? kColorMultiContentsViewInactiveContentOutline
                             : kColorZeliumPageOutline});
  }
  if (cards.cards.empty()) {
    return std::nullopt;
  }
  cards.area = views::View::ConvertRectToTarget(contents, &browser_view,
                                                contents->GetLocalBounds());
  return cards;
}

}  // namespace zelium
