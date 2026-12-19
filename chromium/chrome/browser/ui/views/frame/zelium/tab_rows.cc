// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/zelium/tab_row_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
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
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/label.h"
#include "ui/views/style/typography.h"
#include "ui/views/style/typography_provider.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"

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

// Comfortable: Zen's, from its CSS and a screenshot of it. Its "New Tab"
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

// The smallest radius an expanded tile takes: the smallest squircle. Below
// it GetConcentricRadius() falls back to circles, which shrink fast: a
// floating card at a window radius of 18 gave a 5 DIP circle, and the tiles
// looked square beside the card's corner and the rows. A 6 DIP squircle
// there keeps the diagonal gap within 1 DIP of the edge gap. The same floor
// keeps docked tiles in a window with square corners from becoming
// rectangles.
constexpr int kMinTileCornerRadius =
    static_cast<int>(views::SquircleRect::kMinRadius);

// Every corner in the grid follows the outermost tile's inset, never under
// kMinTileCornerRadius. During docking, follow the same transition as the
// sidebar's card and padding.
int GetTileRadius(const BrowserView* browser_view) {
  const TabRowMetrics& metrics = GetMetrics();
  if (!UsesSidebarSurface(browser_view)) {
    return metrics.tile_corner_radius;
  }
  const int limit = metrics.tile_height / 2;
  const auto fit = [limit](int radius) {
    return std::min(limit, std::max(kMinTileCornerRadius, radius));
  };
  const int docked =
      fit(GetRadiusInWindowCorner(browser_view, kSidebarEdgeInset));
  const float look =
      IsSidebarFloating(browser_view) ? 1.0f : GetSidebarCardLook(browser_view);
  if (look <= 0.0f) {
    return docked;
  }
  const int floating = fit(base::ClampRound(GetConcentricRadius(
      GetFloatingSidebarCornerRadius(browser_view), kSidebarEdgeInset)));
  return base::ClampRound(std::lerp(docked, floating, look));
}

}  // namespace

// Owned by the browser view, so it goes before the profile does.
//
// A radius change must also repaint a docked strip with the rounded
// frame off, where neither the page nor the floating card changes.
class TabRowStyleWatcher : public views::ViewObserver {
 public:
  explicit TabRowStyleWatcher(BrowserView& browser_view)
      : browser_view_(browser_view) {
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    pref_registrar_.AddMultiple(
        {kTabRowStylePref, kTabDepthPref},
        base::BindRepeating(&TabRowStyleWatcher::Update,
                            base::Unretained(this)));
    pref_registrar_.Add(
        prefs::kZeliumWindowCornerRadius,
        base::BindRepeating(&TabRowStyleWatcher::ScheduleStripRepaint,
                            base::Unretained(this)));
    view_observation_.Observe(&browser_view);
    Update();
  }
  TabRowStyleWatcher(const TabRowStyleWatcher&) = delete;
  TabRowStyleWatcher& operator=(const TabRowStyleWatcher&) = delete;
  ~TabRowStyleWatcher() override = default;

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* observed_view) override {
    ScheduleStripRepaint();
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    weak_factory_.InvalidateWeakPtrs();
    pref_registrar_.RemoveAll();
    view_observation_.Reset();
  }

 private:
  // A task later: a view added to its widget hasn't settled yet whether it
  // has the sidebar surface, which the tiles' radius goes by
  // (UpdateSidebarSurface()).
  void ScheduleStripRepaint() {
    if (repaint_scheduled_) {
      return;
    }
    repaint_scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&TabRowStyleWatcher::RepaintStrip,
                                  weak_factory_.GetWeakPtr()));
  }

  void RepaintStrip() {
    repaint_scheduled_ = false;
    for (views::View* const child : browser_view_->children()) {
      if (views::IsViewClass<VerticalTabStripRegionView>(child)) {
        RepaintCornersInStrip(*child);
      }
    }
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
    }
  }

  const raw_ref<BrowserView> browser_view_;
  PrefChangeRegistrar pref_registrar_;
  std::optional<std::pair<TabRowStyle, bool>> laid_out_style_;
  bool repaint_scheduled_ = false;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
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

int GetVerticalTabRowCornerRadius() {
  // Leave a straight side between the two 11.2 DIP bends on a 29 DIP row.
  if (g_tab_row_style == TabRowStyle::kCompact &&
      views::SquircleRect::UsesSquircles()) {
    return 7;
  }
  return GetTabRowCornerRadius();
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
