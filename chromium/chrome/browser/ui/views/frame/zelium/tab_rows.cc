// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/zelium/tab_row_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/window_corners.h"
#include "chrome/browser/ui/views/tabs/tab/tab_title.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_new_tab_button.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_view_hooks.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/label.h"
#include "ui/views/style/typography.h"
#include "ui/views/style/typography_provider.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace zelium {

class TabRowStyleWatcher;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::TabRowStyleWatcher*)

namespace zelium {

namespace {

// What a style measures, in DIP. See docs/tab-rows.md.
struct TabRowMetrics {
  int view_height;
  // How much shorter the fill is than the row's view.
  int fill_inset_top;
  int fill_inset_bottom;
  int corner_radius;
  int icon_leading_inset;
  int close_trailing_inset;
  int icon_gap;
  // 0 keeps Chromium's label font.
  int title_font_size;
  bool close_button_on_active_row;
  int new_tab_vertical_inset;
  int new_tab_icon_gap;
  // Zen fades the row, Helium gives it the dim icon colour.
  int tile_height;
  int tile_corner_radius;
};

// Comfortable: Zen's, from its CSS and the user's screenshot. Its "New Tab"
// text starts 2 px of the screenshot before the titles.
constexpr TabRowMetrics kComfortableMetrics = {
    .view_height = 38,
    .fill_inset_top = 1,
    .fill_inset_bottom = 1,
    .corner_radius = 11,
    .icon_leading_inset = 9,
    .close_trailing_inset = 10,
    .icon_gap = 10,
    .title_font_size = 13,
    .close_button_on_active_row = false,
    .new_tab_vertical_inset = 0,
    .new_tab_icon_gap = 8,
    .tile_height = 46,
    .tile_corner_radius = 11,
};

// Compact: zelium's before it took Zen's measures. Helium's rows of the
// normal density, the fill leaving the last line free as it did for the
// card's shadow, and the Lumen tiles' size.
constexpr TabRowMetrics kCompactMetrics = {
    .view_height = 30,
    .fill_inset_top = 0,
    .fill_inset_bottom = 1,
    .corner_radius = 8,
    .icon_leading_inset = 7,
    .close_trailing_inset = 7,
    .icon_gap = 7,
    .title_font_size = 0,
    .close_button_on_active_row = true,
    .new_tab_vertical_inset = 4,
    .new_tab_icon_gap = 7,
    .tile_height = 44,
    .tile_corner_radius = 12,
};

constexpr float kNewTabOpacity = 0.6f;

// The style in force. GetLayoutConstant() has no profile to ask.
TabRowStyle g_tab_row_style = TabRowStyle::kComfortable;
// The depth effect in force, kTabDepthPref.
bool g_tab_depth = false;

const TabRowMetrics& GetMetrics() {
  return g_tab_row_style == TabRowStyle::kCompact ? kCompactMetrics
                                                  : kComfortableMetrics;
}

TabRowStyle ReadStyle(const PrefService& prefs) {
  return prefs.GetInteger(kTabRowStylePref) ==
                 static_cast<int>(TabRowStyle::kCompact)
             ? TabRowStyle::kCompact
             : TabRowStyle::kComfortable;
}

gfx::FontList GetFontList(int context, int size) {
  const gfx::FontList font = views::TypographyProvider::Get().GetFont(
      context, views::style::STYLE_PRIMARY);
  return size ? font.DeriveWithSizeDelta(size - font.GetFontSize()) : font;
}

void RestyleTree(views::View& view) {
  for (views::View* const child : view.children()) {
    RestyleTree(*child);
  }
  if (auto* const new_tab = views::AsViewClass<VerticalNewTabButton>(&view)) {
    StyleNewTabRow(*new_tab);
  } else if (auto* const title = views::AsViewClass<TabTitle>(&view)) {
    StyleTabRowTitle(*title);
  }
  view.InvalidateLayout();
}

// The radius of an expanded tile in the window of `browser_view`, see
// GetEssentialTileExpandedCornerRadius(const views::View&): exact Euclidean
// concentricity (card - kSidebarEdgeInset) once the card is round enough to
// reach the style's own tile radius (card >= tile_corner_radius + inset);
// below that, scaled proportionally down to 0 so a rounded card (e.g. 8 or
// 12 DIP at 16 or 20 px) never collapses tiles to 0 or 4 DIP rectangles while
// staying strictly less than the card's radius (no non-concentric corner
// wedge). No more than half the tile's height: a larger card's corner has no
// room on a tile, which is a pill then, and every path of the tile (its fill,
// its clip, its focus ring, the drop slot) comes out the same without Skia
// scaling the radii down.
int GetTileRadius(const BrowserView* browser_view) {
  const TabRowMetrics& metrics = GetMetrics();
  int radius = metrics.tile_corner_radius;
  if (UsesSidebarSurface(browser_view)) {
    const int card = GetFloatingSidebarCornerRadius(browser_view);
    // Exact Euclidean concentricity (card - 8) from card == 18 (tile 10) up;
    // proportional 5/9 scaling below 18 so 8 -> 4, 12 -> 7, 16 -> 9, 0 -> 0.
    constexpr int kConcentricKnee = 18;
    constexpr int kKneeTileRadius = kConcentricKnee - kSidebarEdgeInset;
    if (card <= 0) {
      radius = 0;
    } else if (card >= kConcentricKnee) {
      radius = card - kSidebarEdgeInset;
    } else {
      radius = (card * kKneeTileRadius + kConcentricKnee / 2) / kConcentricKnee;
    }
  }
  return std::min(radius, metrics.tile_height / 2);
}

}  // namespace

// Owned by the browser view, so it goes before the profile does.
//
// Also repaints the Essentials tiles whenever their radius
// (GetEssentialTileExpandedCornerRadius(const views::View&)) changes with the
// Corner Radius setting. The tiles work their shape out as they paint, and
// nothing else repaints them for a docked strip beside a page with square
// corners (Helium's rounded frame off, compact mode with the toolbar in the
// strip): the page card's radius doesn't change there, nor the floating
// card's (UpdatePageCardRadius(), VerticalTabStripRegionView::
// SetFloatingStyleForLayout()). And the tiles in the window's corners, whose
// shape goes by those (GetCornersKey()).
class TabRowStyleWatcher : public views::ViewObserver {
 public:
  explicit TabRowStyleWatcher(BrowserView& browser_view)
      : browser_view_(browser_view) {
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    pref_registrar_.AddMultiple(
        {kTabRowStylePref, kTabDepthPref},
        base::BindRepeating(&TabRowStyleWatcher::Update,
                            base::Unretained(this)));
    // A tile in a corner of the window follows the pref even when the
    // tiles' own radius doesn't change with it, capped (GetCornersInStrip()).
    pref_registrar_.Add(
        prefs::kZeliumWindowCornerRadius,
        base::BindRepeating(&TabRowStyleWatcher::ScheduleCornersRepaint,
                            base::Unretained(this)));
    view_observation_.Observe(&browser_view);
    if (views::View* const region = FindRegion()) {
      region_observation_.Observe(region);
    }
    Update();
    // With the style in force, which Update() took.
    tile_radius_ = GetTileRadius(&browser_view);
  }
  TabRowStyleWatcher(const TabRowStyleWatcher&) = delete;
  TabRowStyleWatcher& operator=(const TabRowStyleWatcher&) = delete;
  ~TabRowStyleWatcher() override = default;

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* observed_view) override {
    ScheduleTileRadiusCheck();
  }
  void OnChildViewAdded(views::View* observed_view,
                        views::View* child) override {
    if (observed_view == &*browser_view_ &&
        views::IsViewClass<VerticalTabStripRegionView>(child) &&
        !region_observation_.IsObserving()) {
      region_observation_.Observe(child);
    }
  }
  // The browser view's size changes as the window maximizes, restores or
  // goes fullscreen, and the strip's place as it moves or changes sides.
  void OnViewBoundsChanged(views::View* observed_view) override {
    const std::array<int, 5> corners = GetCornersKey();
    if (corners != corners_key_) {
      corners_key_ = corners;
      RepaintStrip();
    }
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    if (observed_view != &*browser_view_) {
      region_observation_.Reset();
      return;
    }
    weak_factory_.InvalidateWeakPtrs();
    pref_registrar_.RemoveAll();
    region_observation_.Reset();
    view_observation_.Reset();
  }

 private:
  // A task later: a view added to its widget hasn't settled yet whether it
  // has the sidebar surface, which the tiles' radius goes by
  // (UpdateSidebarSurface()).
  void ScheduleTileRadiusCheck() {
    if (tile_radius_check_scheduled_) {
      return;
    }
    tile_radius_check_scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&TabRowStyleWatcher::CheckTileRadius,
                                  weak_factory_.GetWeakPtr()));
  }

  void ScheduleCornersRepaint() {
    repaint_corners_ = true;
    ScheduleTileRadiusCheck();
  }

  void CheckTileRadius() {
    tile_radius_check_scheduled_ = false;
    const int radius = GetTileRadius(&*browser_view_);
    const bool repaint = radius != tile_radius_ || repaint_corners_;
    repaint_corners_ = false;
    corners_key_ = GetCornersKey();
    if (!repaint) {
      return;
    }
    tile_radius_ = radius;
    RepaintStrip();
  }

  views::View* FindRegion() const {
    for (views::View* const child : browser_view_->children()) {
      if (views::IsViewClass<VerticalTabStripRegionView>(child)) {
        return child;
      }
    }
    return nullptr;
  }

  void RepaintStrip() {
    if (views::View* const region = FindRegion()) {
      RepaintCornersInStrip(*region);
    }
  }

  // Where the strip is against the window's rounded corners, which the
  // tiles in them go by (GetCornersInStrip()): the corners' radius, 0 in a
  // maximized or fullscreen window or under the system title bar
  // (GetWindowCornerRadius()), and the strip's distance from each of the
  // window's edges, from -1, out over it, to that radius, beyond which it is
  // out of the corners. A strip that slides out or in changes it in its
  // first or last frames, not in every one.
  std::array<int, 5> GetCornersKey() const {
    const int radius = GetWindowCornerRadius(&*browser_view_);
    const views::View* const region = FindRegion();
    if (!region || radius <= 0) {
      return {radius, 0, 0, 0, 0};
    }
    const auto clamp = [radius](int distance) {
      return std::clamp(distance, -1, radius);
    };
    const gfx::Rect& bounds = region->bounds();
    return {radius, clamp(bounds.x()), clamp(bounds.y()),
            clamp(browser_view_->width() - bounds.right()),
            clamp(browser_view_->height() - bounds.bottom())};
  }

  void Update() {
    g_tab_row_style = ReadStyle(*pref_registrar_.prefs());
    g_tab_depth = pref_registrar_.prefs()->GetBoolean(kTabDepthPref);
    // Every window of the profile is told, and the first one has already
    // set the style in force: what counts is this window's own layout.
    const std::pair<TabRowStyle, bool> style = {g_tab_row_style, g_tab_depth};
    if (laid_out_style_ == style) {
      return;
    }
    const bool first = !laid_out_style_.has_value();
    laid_out_style_ = style;
    // Before the tab strip is made there is nothing to restyle. Afterwards
    // rows, their containers and the "New Tab" row take the style when they
    // are laid out, and cache what they took.
    if (!first) {
      RestyleTree(*browser_view_);
      // The fills and the titles' colours are worked out when the theme is
      // applied, and a change of depth alone moves nothing that would
      // repaint them.
      if (views::Widget* const widget = browser_view_->GetWidget()) {
        widget->ThemeChanged();
      }
      browser_view_->SchedulePaint();
      // The style's tiles have another height, and outside the sidebar
      // surface another radius, which the restyle above paints.
      tile_radius_ = GetTileRadius(&*browser_view_);
    }
  }

  const raw_ref<BrowserView> browser_view_;
  PrefChangeRegistrar pref_registrar_;
  std::optional<std::pair<TabRowStyle, bool>> laid_out_style_;
  // What the tiles were last painted with, see CheckTileRadius().
  int tile_radius_ = 0;
  // The window's corners the tiles were last painted in, see
  // GetCornersKey().
  std::array<int, 5> corners_key_ = {};
  bool tile_radius_check_scheduled_ = false;
  // The pref changed: repaint whatever the tiles' own radius is now.
  bool repaint_corners_ = false;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
  // The vertical tab strip's region, a child of the browser view.
  base::ScopedObservation<views::View, views::ViewObserver>
      region_observation_{this};
  base::WeakPtrFactory<TabRowStyleWatcher> weak_factory_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(TabRowStyleWatcher, kTabRowStyleWatcherKey)

// Fades the flat "New Tab" row as Zen does, less over glass.
void FadeNewTabRow(VerticalNewTabButton& button) {
  const float opacity =
      UsesFlatTabRows() ? GetMutedOpacity(button, kNewTabOpacity) : 1.0f;
  button.SetIconOpacity(opacity);
  for (views::View* const child : button.children()) {
    if (auto* const label = views::AsViewClass<views::Label>(child)) {
      if (ui::Layer* const label_layer = label->layer()) {
        label_layer->SetOpacity(opacity);
      }
    }
  }
}

}  // namespace

int GetTabRowViewHeight() {
  return GetMetrics().view_height;
}

int GetTabRowFillInsetTop() {
  return GetMetrics().fill_inset_top;
}

gfx::RectF GetTabRowFillBounds(const gfx::RectF& bounds) {
  gfx::RectF fill = bounds;
  fill.Inset(gfx::InsetsF::TLBR(GetMetrics().fill_inset_top, 0,
                                GetMetrics().fill_inset_bottom, 0));
  return fill;
}

int GetTabRowCornerRadius() {
  return GetMetrics().corner_radius;
}

gfx::Insets GetTabRowContentsInsets() {
  return gfx::Insets::TLBR(0, GetMetrics().icon_leading_inset, 0,
                           GetMetrics().close_trailing_inset);
}

int GetTabRowIconGap() {
  return GetMetrics().icon_gap;
}

bool UsesFlatTabRows() {
  return !g_tab_depth;
}

bool ShowsCloseButtonOnActiveRow() {
  return GetMetrics().close_button_on_active_row;
}

int GetEssentialTileExpandedHeight() {
  return GetMetrics().tile_height;
}

int GetEssentialTileExpandedCornerRadius() {
  return GetMetrics().tile_corner_radius;
}

int GetEssentialTileExpandedCornerRadius(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  return GetTileRadius(widget ? BrowserView::GetBrowserViewForNativeWindow(
                                    widget->GetNativeWindow())
                              : nullptr);
}

int GetEssentialTileExpandedGap() {
  return kSidebarEdgeInset;
}

void StyleTabRowTitle(views::Label& title) {
  title.SetFontList(
      GetFontList(views::style::CONTEXT_LABEL, GetMetrics().title_font_size));
}

void StyleNewTabRow(VerticalNewTabButton& button) {
  const TabRowMetrics& metrics = GetMetrics();
  button.SetCornerRadius(metrics.corner_radius);
  const gfx::Insets insets = gfx::Insets::VH(metrics.new_tab_vertical_inset,
                                             metrics.icon_leading_inset);
  button.SetLabelInsets(insets, insets);
  button.SetImageLabelSpacing(metrics.new_tab_icon_gap);
  button.SetPreferredSize(gfx::Size(-1, metrics.view_height));
  // Flat, as Zen's row: the title's colour and font, faded as a whole. With
  // depth, Helium's dim icon colour.
  button.SetForegroundColorId(UsesFlatTabRows()
                                  ? kColorTabForegroundActiveFrameActive
                                  : kColorToolbarButtonIconDisabled);
  // LabelButton keeps its label to itself.
  for (views::View* const child : button.children()) {
    if (auto* const label = views::AsViewClass<views::Label>(child)) {
      label->SetFontList(
          GetFontList(views::style::CONTEXT_BUTTON, metrics.title_font_size));
    }
  }
  FadeNewTabRow(button);
  // Less faded over glass, which the card may start or stop being without
  // a change of theme (docs/glass.md).
  SetOnGlassChanged(button, base::BindRepeating(
                                [](VerticalNewTabButton* button) {
                                  FadeNewTabRow(*button);
                                },
                                base::Unretained(&button)));
}

void WatchTabRowStyle(BrowserView& browser_view) {
  if (!browser_view.GetProperty(kTabRowStyleWatcherKey)) {
    browser_view.SetProperty(
        kTabRowStyleWatcherKey,
        std::make_unique<TabRowStyleWatcher>(browser_view));
  }
}

}  // namespace zelium
