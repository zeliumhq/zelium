// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>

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
#include "ui/views/controls/separator.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

struct SideChromeBesidePage;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::SideChromeBesidePage*)

namespace zelium {

// What UpdatePageInsetsBesideStrip() was last given, for
// GetPageWidthGainedWithout().
struct SideChromeBesidePage {
  double strip_leading = 0.0;
  double strip_trailing = 0.0;
  bool side_panel_leading = false;
  double side_panel_reveal = 0.0;
};

namespace {

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kSidebarSurfaceKey, false)
// On MultiContentsView: see UpdatePageInsetsBesideStrip().
DEFINE_UI_CLASS_PROPERTY_KEY(int, kLeadingStripRoomKey, 0)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kTrailingStripRoomKey, 0)
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SideChromeBesidePage,
                                   kSideChromeBesidePageKey)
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
                    bool on_glass,
                    const views::SquircleRect* outer) {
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
    PaintFrostedSurface(*canvas, shape, tint, GetGlassDepthCardLook(dark),
                        outer);
    return;
  }
  cc::PaintFlags fill_flags;
  fill_flags.setAntiAlias(true);
  fill_flags.setColor(fill);
  if (!dark) {
    fill_flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 1), 2, kDepthShadowLight)}));
  }
  const auto& paint_shape = outer ? *outer : shape;
  paint_shape.Draw(*canvas, fill_flags);

  cc::PaintFlags edge_flags;
  edge_flags.setAntiAlias(true);
  edge_flags.setColor(dark ? kDepthEdgeDark : kDepthEdgeLight);
  if (dark) {
    // A highlight along the top edge: the card minus itself moved down.
    gfx::ScopedCanvas scoped_canvas(canvas);
    const SkPath path = paint_shape.GetPath();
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

// The room the page keeps from the strip on each side, as
// UpdatePageInsetsBesideStrip() says, for `chrome` beside it.
gfx::Insets GetStripRooms(const MultiContentsView& contents,
                          const SideChromeBesidePage& chrome) {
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
                                ? (1.0 - chrome.side_panel_reveal) * strip_room
                                : strip_room);
  };
  return gfx::Insets::TLBR(
      0, room_on(chrome.strip_leading, chrome.side_panel_leading), 0,
      room_on(chrome.strip_trailing, !chrome.side_panel_leading));
}

// The width MultiContentsView takes from a single page, or from the panes of
// a split together, beside `chrome`: the room from the strip, and the page
// card's distance from where no side chrome is attached, or for a page
// without a card the separators beside it. Not the room a split keeps around
// its panes, which the browser's layout gives it
// (MultiContentsView::SetSplitViewInsets()).
int GetPageSideInsets(const MultiContentsView& contents,
                      const SideChromeBesidePage& chrome) {
  const bool split = contents.IsInSplitView();
  const bool rounded = contents.ShouldUseRoundedFrame();
  // As MultiContentsView::CalculateProposedLayout() has it: the browser's
  // layout attaches what takes room on a side.
  const bool panel = chrome.side_panel_reveal > 0.0;
  const bool leading =
      chrome.strip_leading > 0.0 || (panel && chrome.side_panel_leading);
  const bool trailing =
      chrome.strip_trailing > 0.0 || (panel && !chrome.side_panel_leading);
  if (!split && !rounded) {
    // A page without a card has Chromium's separator on each side with
    // chrome attached (MultiContentsView::CalculateSeparatorLayouts()).
    constexpr int kSeparator = views::Separator::kThickness;
    return (leading ? kSeparator : 0) + (trailing ? kSeparator : 0);
  }
  int width = GetStripRooms(contents, chrome).width();
  if (!split) {
    constexpr int kInset = MultiContentsView::kSplitViewContentInset;
    width += GetPageCardInsets(GetBrowserViewOf(contents),
                               gfx::Insets::TLBR(0, leading ? 0 : kInset, 0,
                                                 trailing ? 0 : kInset))
                 .width();
  }
  return width;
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
  SideChromeBesidePage* chrome = contents.GetProperty(kSideChromeBesidePageKey);
  if (!chrome) {
    chrome = contents.SetProperty(kSideChromeBesidePageKey,
                                  std::make_unique<SideChromeBesidePage>());
  }
  *chrome = {strip_leading, strip_trailing, side_panel_leading,
             side_panel_reveal};
  const gfx::Insets rooms = GetStripRooms(contents, *chrome);
  if (contents.GetProperty(kLeadingStripRoomKey) == rooms.left() &&
      contents.GetProperty(kTrailingStripRoomKey) == rooms.right()) {
    return;
  }
  contents.SetProperty(kLeadingStripRoomKey, rooms.left());
  contents.SetProperty(kTrailingStripRoomKey, rooms.right());
  // Called from the browser view's layout: no way up from here.
  contents.InvalidateLayout(/*avoid_propagate_during_layout=*/true);
}

gfx::Insets GetPageInsetsBesideStrip(const MultiContentsView& contents) {
  return gfx::Insets::TLBR(0, contents.GetProperty(kLeadingStripRoomKey), 0,
                           contents.GetProperty(kTrailingStripRoomKey));
}

int GetPageWidthGainedWithout(const MultiContentsView& contents,
                              bool strip,
                              bool side_panel) {
  const SideChromeBesidePage* const now =
      contents.GetProperty(kSideChromeBesidePageKey);
  if (!now) {
    return 0;
  }
  SideChromeBesidePage without = *now;
  if (strip) {
    without.strip_leading = 0.0;
    without.strip_trailing = 0.0;
  }
  if (side_panel) {
    without.side_panel_reveal = 0.0;
  }
  return GetPageSideInsets(contents, *now) -
         GetPageSideInsets(contents, without);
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

namespace {

void PaintCard(gfx::Canvas* canvas,
               const gfx::RRectF& shape,
               const ui::ColorProvider& color_provider,
               SidebarRowState state,
               double hover,
               bool on_glass,
               const views::SquircleRect* outer) {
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
    PaintDepthCard(canvas, squircle, fill, on_glass, outer);
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(fill);
  (outer ? *outer : squircle).Draw(*canvas, flags);
}

}  // namespace

void PaintSidebarRow(gfx::Canvas* canvas,
                     const gfx::RectF& bounds,
                     float radius,
                     const ui::ColorProvider& color_provider,
                     SidebarRowState state,
                     double hover,
                     bool on_glass) {
  const gfx::RectF fill = GetTabRowFillBounds(bounds);
  // Compact's upper corners coincide with TabView's antialiased mask.
  // Painting them again dims the rim where it leaves the straight edge.
  // The bottom of the fill stops a DIP above the mask and needs its curve.
  std::optional<views::SquircleRect> outer;
  if (fill.y() == bounds.y() && views::SquircleRect::UsesSquircles() &&
      radius == GetVerticalTabRowCornerRadius()) {
    outer.emplace(fill, gfx::RoundedCornersF(0, 0, radius, radius));
  }
  PaintCard(canvas, gfx::RRectF(fill, radius), color_provider, state, hover,
            on_glass, outer ? &*outer : nullptr);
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
  PaintCard(canvas, shape, color_provider, state, hover, on_glass, nullptr);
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
