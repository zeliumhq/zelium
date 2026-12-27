// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/window_controls.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/rtl.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_native_widget.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/custom_corners.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/layout/browser_view_layout_params.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/zelium/browser_overlays.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/browser/ui/views/frame/zelium/top_bar_over_page.h"
#include "chrome/browser/ui/views/frame/zelium/top_edge_reveal_policy.h"
#include "chrome/browser/ui/views/frame/zelium/window_glass.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/strings/grit/components_strings.h"
#include "ui/base/class_property.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_observer.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/event_monitor.h"
#include "ui/views/vector_icons.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_tracker.h"
#include "ui/views/views_delegate.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/window/frame_buttons.h"
#include "ui/views/window/vector_icons/vector_icons.h"
#include "ui/views/window/window_button_order_provider.h"

namespace zelium {

namespace {

// A button takes the bar's height and this width, so the last one reaches
// into the window's corner.
constexpr int kButtonWidth = 40;
// In the strip's first row the buttons are as wide as the toolbar's there,
// and everywhere their highlight is as large as those buttons are.
constexpr int kStripButtonWidth = kSidebarButtonSize;
constexpr int kButtonHighlightSize = kSidebarButtonSize;
constexpr int kButtonIconSize = 16;
// The minimize icon's line is this far below its middle; the button moves
// the icon up, so the line is level with the other icons.
constexpr int kMinimizeIconDrop = 5;
// A pointer that comes into the window over its top edge right above the
// buttons opens the bar within one button's width of them.
static_assert(TopEdgeRevealPolicy::kArrivalReach == kButtonWidth);
constexpr base::TimeDelta kSlideDuration = base::Milliseconds(180);

#if BUILDFLAG(IS_MAC)

// The room between AppKit's last button and the toolbar's first one.
constexpr int kNativeButtonsGap = 6;

// AppKit's close, minimize and zoom buttons in the window's title bar, which
// lies over all views.
struct NativeButtons {
  // The side they are on in the layout's coordinates.
  bool on_right = false;
  // From the window's edge to where the toolbar's buttons may begin, or 0 for
  // a window without them. A page's own fullscreen has none.
  int width = 0;
};

NativeButtons GetNativeButtons(const BrowserView& browser_view) {
  const BrowserWidget* const widget = browser_view.browser_widget();
  const BrowserFrameView* const frame =
      widget ? widget->GetFrameView() : nullptr;
  if (!frame) {
    return {};
  }
  const bool on_right = !frame->CaptionButtonsOnLeadingEdge();
  const BrowserLayoutParams params = frame->GetBrowserLayoutParams();
  const BrowserLayoutExclusionArea& buttons =
      on_right ? params.trailing_exclusion : params.leading_exclusion;
  return {.on_right = on_right,
          .width = buttons.content.IsEmpty()
                       ? 0
                       : base::ClampCeil(buttons.content.width()) +
                             kNativeButtonsGap};
}

NativeButtons GetNativeButtonsOf(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  const BrowserView* const browser_view =
      widget ? BrowserView::GetBrowserViewForNativeWindow(
                   widget->GetNativeWindow())
             : nullptr;
  return browser_view ? GetNativeButtons(*browser_view) : NativeButtons();
}

// The bar draws none. It leaves AppKit's their room and paints the row under
// them.
std::vector<views::FrameButton> GetWindowButtons() {
  return {};
}

// Whether the buttons of the window of `view` are on the right in the
// layout's coordinates, which are mirrored in a right-to-left window.
bool AreButtonsOnRightInLayout(const views::View& view) {
  return GetNativeButtonsOf(view).on_right;
}

// The same on the screen.
bool AreButtonsOnLeft(const views::View& view) {
  return AreButtonsOnRightInLayout(view) == base::i18n::IsRTL();
}

// Whether the strip and the top bar leave the buttons their room. AppKit's
// are in the toolbar in fullscreen too, see ShowsFrameButtonsInFullscreen().
bool HasButtonsInToolbar(const BrowserView& browser_view) {
  return GetNativeButtons(browser_view).width > 0;
}

// Whether the bar over the page may open for the buttons. In fullscreen AppKit
// brings them with the menu bar.
bool FrameDrawsTitleBar(const BrowserView& browser_view) {
  const BrowserWidget* const widget = browser_view.browser_widget();
  return widget && !widget->IsFullscreen() && !widget->IsMinimized() &&
         HasButtonsInToolbar(browser_view);
}

#else

// Minimize, maximize and close in the order the desktop asks for; empty on
// desktops that show no window buttons (tiling window managers).
std::vector<views::FrameButton> GetWindowButtons() {
  const auto* const order = views::WindowButtonOrderProvider::GetInstance();
  std::vector<views::FrameButton> buttons = order->leading_buttons();
  buttons.insert(buttons.end(), order->trailing_buttons().begin(),
                 order->trailing_buttons().end());
  return buttons;
}

bool HasWindowButtons() {
  const auto* const order = views::WindowButtonOrderProvider::GetInstance();
  return !order->leading_buttons().empty() ||
         !order->trailing_buttons().empty();
}

// The buttons go to the side the desktop puts the close button on, the same in
// every window.
bool AreButtonsOnLeft(const views::View&) {
  const auto* const order = views::WindowButtonOrderProvider::GetInstance();
  if (std::ranges::contains(order->trailing_buttons(),
                            views::FrameButton::kClose)) {
    return false;
  }
  return std::ranges::contains(order->leading_buttons(),
                               views::FrameButton::kClose) ||
         order->trailing_buttons().empty();
}

// Whether the buttons are on the right in the layout's coordinates, which are
// mirrored in a right-to-left window; AreButtonsOnLeft() is the screen's side.
bool AreButtonsOnRightInLayout(const views::View& view) {
  return AreButtonsOnLeft(view) == base::i18n::IsRTL();
}

// Whether the frame draws its own title bar, that is, has window buttons to
// show. Mirrors OpaqueBrowserFrameView::GetShowWindowTitleBar(), which this
// file can't reach: no buttons with the system title bar, in fullscreen, or
// when the window manager draws a title bar of its own.
bool FrameDrawsTitleBar(const BrowserView& browser_view) {
  const BrowserWidget* const widget = browser_view.browser_widget();
  if (!widget || !widget->browser_native_widget() ||
      !widget->browser_native_widget()->UseCustomFrame() ||
      widget->IsFullscreen() || widget->IsMinimized()) {
    return false;
  }
  return !views::ViewsDelegate::GetInstance()->WindowManagerProvidesTitleBar(
             widget->IsMaximized()) &&
         HasWindowButtons();
}

// Whether the strip and the top bar have the buttons and leave them their
// room: as the frame has them.
bool HasButtonsInToolbar(const BrowserView& browser_view) {
  return FrameDrawsTitleBar(browser_view);
}

#endif  // BUILDFLAG(IS_MAC)

// The bar: the surface's colour above the page, and minimize, maximize and
// close in the order the desktop asks for. It opens for the pointer and
// slides down over the page; over a page card it keeps the card's room under
// its row and paints the top of the card below that, rounded, with its
// outline and its shadow, so the page looks as it does under a toolbar, and
// only the row takes the pointer. In the strip it is the buttons alone, over
// the end of the strip's first row, and on the top bar that slides over the
// page the buttons alone, in the room the toolbar leaves them, as high as the
// toolbar.
//
// It has a layer, which nothing clips to the browser view: a docked strip
// that slides out of the window took the buttons in its first row out over
// the window's edge, into the frame's shadow around it, and the top bar's
// buttons over the top of its top container. Its layer is cut to what shows
// of it in the browser view.
class WindowControlsBar : public views::View,
                          public views::ViewTargeterDelegate {
  METADATA_HEADER(WindowControlsBar, views::View)

 public:
  // `before_minimize` runs before the bar minimizes the window, and
  // `find_page_cards` finds the cards the open bar lies over.
  WindowControlsBar(
      const std::vector<views::FrameButton>& buttons,
      base::RepeatingClosure before_minimize,
      base::RepeatingCallback<std::optional<PageCards>()> find_page_cards)
      : before_minimize_(std::move(before_minimize)),
        find_page_cards_(std::move(find_page_cards)) {
    // The strip it may be over has a layer.
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetClipLayerToVisibleBounds(true);
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    for (const views::FrameButton type : buttons) {
      auto button = views::CreateVectorImageButton(
          base::BindRepeating(&WindowControlsBar::ButtonPressed,
                              base::Unretained(this), type));
      button->SetBorder(nullptr);
      button->SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
      button->SetImageHorizontalAlignment(views::ImageButton::ALIGN_CENTER);
      button->SetImageVerticalAlignment(views::ImageButton::ALIGN_MIDDLE);
      views::ImageButton* const added = AddChildView(std::move(button));
      switch (type) {
        case views::FrameButton::kMinimize:
          minimize_button_ = added;
          SetIcon(added, views::kChromeMinimizeIcon, IDS_ACCNAME_MINIMIZE);
          break;
        case views::FrameButton::kMaximize:
          maximize_button_ = added;
          SetIcon(added, views::kChromeMaximizeIcon, IDS_ACCNAME_MAXIMIZE);
          break;
        case views::FrameButton::kClose:
          SetIcon(added, views::kCloseIcon, IDS_ACCNAME_CLOSE);
          break;
      }
    }
    UpdateButtonInsets();
  }
  WindowControlsBar(const WindowControlsBar&) = delete;
  WindowControlsBar& operator=(const WindowControlsBar&) = delete;
  ~WindowControlsBar() override = default;

  // In the strip the buttons are close together and nothing is painted
  // behind them. The strip's content is `edge_room` from the window's edge;
  // the button at the edge is that much wider, so it reaches the window's
  // corner while its icon is in line with what is below it.
  void SetInStrip(bool in_strip, int edge_room) {
    edge_room = in_strip ? edge_room : 0;
    if (in_strip_ == in_strip && strip_edge_room_ == edge_room) {
      return;
    }
    in_strip_ = in_strip;
    strip_edge_room_ = edge_room;
    UpdateButtonInsets();
    UpdateGlassOverPage(*this, GetGlassRow());
    InvalidateLayout();
    SchedulePaint();
  }

  // Brings the room the button at the window's edge has beside its icon in
  // line with the window and the page under the bar, see GetEdgeRoomFor():
  // they change with no call to this view, as the window is maximized or
  // restored, the rounded frame is turned on or off, or the bookmarks bar
  // comes or goes. Returns whether it changed. Not to be called during a
  // layout.
  bool UpdateEdgeRoom() {
    if (GetWantedEdgeRoom() == edge_room_ && row_height() == row_height_) {
      return false;
    }
    UpdateButtonInsets();
    InvalidateLayout();
    SchedulePaint();
    return true;
  }

  int GetWidthInStrip() const {
#if BUILDFLAG(IS_MAC)
    return GetNativeButtonsOf(*this).width;
#else
    return kStripButtonWidth * static_cast<int>(children().size()) +
           edge_room_;
#endif
  }

  // How wide the buttons are together, the room at the window's edge
  // included.
  int GetButtonsWidth() const {
#if BUILDFLAG(IS_MAC)
    return GetNativeButtonsOf(*this).width;
#else
    return button_width() * static_cast<int>(children().size()) + edge_room_;
#endif
  }

  // On the top bar that slides over the page, a child of its top container:
  // the view is the room the toolbar leaves at its end, the buttons as high
  // as that and as wide as it gives them, up to their usual width, at the
  // window's edge. Its background is the toolbar's, else the page under the
  // bar would show around the buttons while the bar slides. See
  // top_bar_over_page.h.
  void SetOnTopBar(bool on_top_bar, BrowserView& browser_view) {
    if (on_top_bar_ == on_top_bar) {
      return;
    }
    on_top_bar_ = on_top_bar;
    if (on_top_bar) {
      auto background = std::make_unique<CustomCornersBackground>(
          *this, browser_view,
          /*primary_color=*/CustomCornersBackground::ToolbarTheme(),
          /*corner_color=*/CustomCornersBackground::FrameTheme());
      top_bar_background_ = background.get();
      SetBackground(std::move(background));
      UpdateTopBarCorners();
    } else {
      top_bar_background_ = nullptr;
      SetBackground(nullptr);
    }
    UpdateButtonInsets();
    UpdateGlassOverPage(*this, GetGlassRow());
    InvalidateLayout();
    SchedulePaint();
  }

  // The bar's corner at the window's edge is the window's, as the top
  // container's is where it reaches the window's top
  // (BrowserViewTabbedLayoutImpl::ConfigureTopContainerBackground()), so a
  // window with rounded corners keeps that one rounded under the bar. Not
  // where the top bar stops at a side panel, short of the window's edge.
  void UpdateTopBarCorners() {
    if (!top_bar_background_) {
      return;
    }
    CustomCornersBackground::Corners corners;
    const views::View* const top_container = parent();
    const views::View* const browser_view =
        top_container ? top_container->parent() : nullptr;
    if (browser_view && browser_view->y() == 0 &&
        ReachesWindowEdge(*top_container)) {
      // The corners are the bar's own, which mirror in a right-to-left
      // window; the buttons' side is the desktop's.
      corners[AreButtonsOnRightInLayout(*this)
                  ? CornerOrientation::kTopTrailing
                  : CornerOrientation::kTopLeading] =
          top_bar_background_->GetWindowCorner(/*upper=*/true);
    }
    top_bar_background_->SetCorners(corners);
  }

  // How tall the bar over the page is when it is open: the row, a bar as tall
  // as the toolbar on top and the strip's first row (GetBarHeight()), and
  // over a page card at the top the card's rounded top below it, with the
  // card's shadow around that.
  int GetOverlayHeight() const {
    const std::optional<PageCards> cards = GetCardsUnder();
    return GetBarHeight() +
           (cards ? cards->GetRadius() + kPageShadowReach : 0);
  }

  // How far down the bar over the page, `height` tall now, reaches as a bar
  // that moved the page would: its row, which slides in from above the
  // window's top edge, less the room a page card under it keeps from the
  // window's edge, which is part of the row. What floats under the bar goes
  // that room below this, level with the top of the card the bar rounds.
  int GetOverlayReach(int height) const {
    const int row_bottom =
        std::max(0, height - (GetOverlayHeight() - GetBarHeight()));
    return std::max(0, row_bottom - (GetCardsUnder() ? kPageCardInset : 0));
  }

  // Shows restore instead of maximize while the window is maximized.
  void UpdateMaximized(bool maximized) {
    if (!maximize_button_ || maximized_ == maximized) {
      return;
    }
    maximized_ = maximized;
    SetIcon(maximize_button_,
            maximized ? views::kChromeRestoreIcon : views::kChromeMaximizeIcon,
            maximized ? IDS_ACCNAME_RESTORE : IDS_ACCNAME_MAXIMIZE);
  }

  // The part that takes the pointer: over the page the row, without the
  // card's rounded top; in the strip and on the top bar all of it.
  gfx::Rect GetPaintedBounds() const {
    gfx::Rect painted = GetLocalBounds();
    if (IsOverPage()) {
      painted.set_height(
          std::clamp(GetBarHeight() + GetSlide(), 0, painted.height()));
    }
    return painted;
  }

  // `point` is in this view's coordinates.
  bool IsOverButton(const gfx::Point& point) const {
    return std::ranges::any_of(children(), [&](const views::View* child) {
      return child->GetVisible() && child->GetMirroredBounds().Contains(point);
    });
  }

  // views::ViewTargeterDelegate:
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    // What is under the card's top that the bar paints below its row, the
    // top of the strip or of an infobar, keeps the pointer.
    return rect.Intersects(GetPaintedBounds());
  }

  // views::View:
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    // The row moves as the bar slides over the page.
    UpdateGlassOverPage(*this, GetGlassRow());
    if (!on_top_bar_) {
      return;
    }
    // The highlights are as large as the buttons on the top bar allow.
    if (previous_bounds.size() != size()) {
      UpdateButtonInsets();
    }
    UpdateTopBarCorners();
  }

  // The layer's clip follows the bar's visible bounds when they change
  // (SetClipLayerToVisibleBounds()), which are empty while it is hidden and
  // not looked at again as it shows or moves to another parent with its
  // bounds as they were: a bar shown at the place it was laid out at while
  // hidden stayed cut away. Both look at them now.
  void AddedToWidget() override { RenewLayerClip(); }
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    // The window may have started or stopped being glass.
    UpdateGlassOverPage(*this, GetGlassRow());
    SchedulePaint();
  }
  void VisibilityChanged(views::View* starting_from, bool is_visible) override {
    if (is_visible) {
      RenewLayerClip();
    }
  }

  void Layout(PassKey) override {
    const int buttons_width = GetButtonsWidth();
    // The desktop's side and order are those on the screen, also in a
    // right-to-left window, where bounds are mirrored: `x` is the screen's.
    int x = AreButtonsOnLeft(*this) ? 0 : width() - buttons_width;
    // Over the page the buttons slide in with the bar.
    const int y = IsOverPage() ? GetSlide() : 0;
    for (views::View* const child : children()) {
      const int child_width = button_width() + GetEdgeRoomFor(child).width();
      child->SetBounds(GetMirroredXWithWidthInView(x, child_width), y,
                       child_width, row_height());
      x += child_width;
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (on_top_bar_) {
      views::View::OnPaint(canvas);
      return;
    }
    if (in_strip_) {
      return;
    }
    // In a window of glass the row frosts the page under it, and the window's
    // own glass shows beside it; the cards' tops stay under the row
    // (window_glass.h).
    if (PaintGlassOverPage(*canvas, *this, GetGlassRow())) {
      return;
    }
    const SkColor color = GetColorProvider()->GetColor(
        UsesSidebarSurface(*this) ? kColorZeliumSidebar : kColorToolbar);
    gfx::ScopedCanvas scoped_canvas(canvas);
    const int slide = GetSlide();
    canvas->Translate(gfx::Vector2d(0, slide));
    const int row = GetBarHeight();
    canvas->FillRect(gfx::Rect(0, 0, width(), row), color);
    std::optional<PageCards> cards = GetCardsUnder();
    if (!cards) {
      return;
    }
    // Below the row the cards' tops are as under a toolbar: rounded, with
    // their outline and their shadow. Not where the row is still above a
    // card's own top, early in the slide: that shows as it is.
    std::erase_if(cards->cards, [slide, row](const PageCardTop& card) {
      return card.top - slide >= row;
    });
    for (PageCardTop& card : cards->cards) {
      card.top = row;
    }
    gfx::RectF area(cards->area);
    area.Offset(0, -slide);
    PaintPageCardTops(*canvas, cards->cards, area, *GetColorProvider());
  }

 private:
  static void SetIcon(views::ImageButton* button,
                      const gfx::VectorIcon& icon,
                      int name_id) {
    views::SetImageFromVectorIconWithColor(
        button, icon, kButtonIconSize,
        views::IconColors(kColorToolbarButtonIcon,
                          kColorToolbarButtonIconInactive,
                          kColorToolbarButtonIconHovered));
    // After the icon, which sets the ink drop to its own colour.
    views::InkDrop::Get(button)->SetBaseColor(kColorToolbarInkDrop);
    const std::u16string name = l10n_util::GetStringUTF16(name_id);
    button->SetTooltipText(name);
    button->GetViewAccessibility().SetName(name);
  }

  void RenewLayerClip() {
    if (!IsDrawn()) {
      return;
    }
    SetClipLayerToVisibleBounds(false);
    SetClipLayerToVisibleBounds(true);
  }

  int button_width() const {
    if (on_top_bar_) {
      return std::clamp(width() / std::max<int>(1, children().size()), 0,
                        kButtonWidth);
    }
    return in_strip_ ? kStripButtonWidth : kButtonWidth;
  }

  // The buttons' height: the bar's on the top bar, and else a bar's,
  // GetBarHeight(), the height of the strip's first row beside them in the
  // strip and of the toolbar on top over the page alike.
  int row_height() const { return on_top_bar_ ? height() : GetBarHeight(); }

  // The page cards the bar over the page lies over, in this view's
  // coordinates, whose top is right under the bar's top, in the room a card
  // keeps from the window's edge: nothing is between the two. None with
  // Helium's rounded frame off, nor under a bookmarks bar or an infobar
  // above the page.
  std::optional<PageCards> GetCardsUnder() const {
    // The top bar slides over the cards, which keep their own tops
    // (top_bar_over_page.h).
    const views::View* const browser_view = on_top_bar_ ? nullptr : parent();
    std::optional<PageCards> cards =
        browser_view ? find_page_cards_.Run() : std::nullopt;
    if (!cards) {
      return std::nullopt;
    }
    std::erase_if(cards->cards, [this](const PageCardTop& card) {
      return card.top > y() + kPageCardInset;
    });
    if (cards->cards.empty()) {
      return std::nullopt;
    }
    for (PageCardTop& card : cards->cards) {
      const gfx::RectF bounds = views::View::ConvertRectToTarget(
          browser_view, this,
          gfx::RectF(card.left, card.top, card.right - card.left, 0));
      card.left = bounds.x();
      card.right = bounds.right();
      card.top = bounds.y();
    }
    cards->area = views::View::ConvertRectToTarget(browser_view, this,
                                                   cards->area);
    return cards;
  }

  // Over the page and not in the strip nor on the top bar, where the view is
  // only the row.
  bool IsOverPage() const { return !in_strip_ && !on_top_bar_; }

  // The row over the page, where it is as the bar slides, in this view's
  // coordinates; empty elsewhere. In a window of glass it frosts the page
  // under it (UpdateGlassOverPage()).
  gfx::Rect GetGlassRow() const {
    return IsOverPage() ? gfx::Rect(0, GetSlide(), width(), GetBarHeight())
                        : gfx::Rect();
  }

  // How far the bar over the page is above where it is when open, while it
  // slides in; 0 or less.
  int GetSlide() const {
    return IsOverPage() ? std::min(0, height() - GetOverlayHeight()) : 0;
  }

  // What the button at the window's edge should be wider by: in the strip the
  // distance of the strip's content from that edge, and over the page that of
  // the page card. The last icon was as far from the edge as from the next
  // icon's middle, 20 DIP, and stood in the window's rounded corner, further
  // out than the rest of the row, the close button far to the right of the
  // others (seen 2026-12-13). The button still reaches the corner.
  // Over the page only where there is such a card and such a corner: not in
  // a maximized window, whose corners are square, nor without a card at the
  // window's top, with the rounded frame off or the bookmarks bar above the
  // page, where the page's own edge is the window's. Nor beside a side panel,
  // where the bar stops short of the window's edge: the card reaches the side
  // panel, and the button is in line with the card's side as it is.
  int GetWantedEdgeRoom() const {
    if (in_strip_) {
      return strip_edge_room_;
    }
    if (!IsOverPage()) {
      return 0;
    }
    const views::Widget* const widget = GetWidget();
    return widget && !widget->IsMaximized() && ReachesWindowEdge(*this) &&
                   GetCardsUnder().has_value()
               ? kPageCardInset
               : 0;
  }

  // Whether `view`, the bar over the page or the top container of the top
  // bar, a child of the browser view, reaches the window's edge on the
  // buttons' side: not when it stops at a side panel there. In the layout's
  // coordinates, as AreButtonsOnRightInLayout().
  static bool ReachesWindowEdge(const views::View& view) {
    const views::View* const browser_view = view.parent();
    if (!browser_view) {
      return false;
    }
    return AreButtonsOnRightInLayout(view)
               ? view.bounds().right() >= browser_view->width()
               : view.x() <= 0;
  }

  // What `button` is wider by on the side of the window's edge, as the
  // insets of its border and highlight. The edge's side is the screen's
  // (Layout()), but an ImageButton paints its image on a canvas mirrored in a
  // right-to-left window (View::SetFlipCanvasOnPaintForRTLUI()) and its
  // highlight path is mirrored with it (views::GetHighlightPath()), so their
  // left inset is the button's leading side: on the right of the screen
  // there. The room on the screen's left went to the right of the button in
  // a right-to-left window, between it and the next one, and put the close
  // icon out in the window's corner.
  gfx::Insets GetEdgeRoomFor(const views::View* button) const {
    const bool on_left = AreButtonsOnLeft(*this);
    if (edge_room_ == 0 || children().empty() ||
        button != (on_left ? children().front() : children().back())) {
      return gfx::Insets();
    }
    const bool pad_leading = on_left != base::i18n::IsRTL();
    return gfx::Insets::TLBR(0, pad_leading ? edge_room_ : 0, 0,
                             pad_leading ? 0 : edge_room_);
  }

  // Takes the room at the window's edge as it should be now, and keeps the
  // icons and the highlights in the middle of the buttons' own width,
  // whatever a button has beside it. In the strip's first row the buttons sit
  // kSidebarEdgeInset (8 DIP) from the top and kSidebarInnerGap (4 DIP) above
  // the address field, sharing the vertical midline of the toolbar zones
  // beside them; over the page and on the top bar they stay vertically
  // centered in the bar.
  void UpdateButtonInsets() {
    edge_room_ = GetWantedEdgeRoom();
    row_height_ = row_height();
    const int top_shift = in_strip_ ? kSidebarEdgeInset - kSidebarInnerGap : 0;
    const int v_slack =
        std::max(0, row_height_ - top_shift - kButtonHighlightSize);
    const int h_inset =
        std::max(0, (button_width() - kButtonHighlightSize) / 2);
    const gfx::Insets highlight_insets = gfx::Insets::TLBR(
        top_shift + v_slack / 2, h_inset, v_slack - v_slack / 2, h_inset);
    for (views::View* const child : children()) {
      const gfx::Insets edge_room = GetEdgeRoomFor(child);
      child->SetBorder(views::CreateEmptyBorder(
          edge_room +
          gfx::Insets::TLBR(
              top_shift, 0,
              child == minimize_button_ ? 2 * kMinimizeIconDrop : 0, 0)));
      views::InstallCircleHighlightPathGenerator(child,
                                                 highlight_insets + edge_room);
    }
  }

  void ButtonPressed(views::FrameButton type) {
    views::Widget* const widget = GetWidget();
    if (!widget) {
      return;
    }
    switch (type) {
      case views::FrameButton::kMinimize:
        before_minimize_.Run();
        widget->Minimize();
        break;
      case views::FrameButton::kMaximize:
        if (widget->IsMaximized()) {
          widget->Restore();
        } else {
          widget->Maximize();
        }
        break;
      case views::FrameButton::kClose:
        widget->CloseWithReason(
            views::Widget::ClosedReason::kCloseButtonClicked);
        break;
    }
  }

  const base::RepeatingClosure before_minimize_;
  const base::RepeatingCallback<std::optional<PageCards>()> find_page_cards_;
  raw_ptr<views::ImageButton> minimize_button_ = nullptr;
  raw_ptr<views::ImageButton> maximize_button_ = nullptr;
  std::optional<bool> maximized_;
  bool in_strip_ = false;
  bool on_top_bar_ = false;
  raw_ptr<CustomCornersBackground> top_bar_background_ = nullptr;
  // The strip's content's distance from the window's edge, in the strip.
  int strip_edge_room_ = 0;
  // What the button at the window's edge is wider by, and the bar height last
  // used to compute the button insets (UpdateButtonInsets()).
  int edge_room_ = 0;
  int row_height_ = 0;
};

BEGIN_METADATA(WindowControlsBar)
END_METADATA

}  // namespace

// Watches the pointer in a browser window and opens and closes the bar, a
// child of the browser view that its layout places; or keeps the bar in the
// strip's first row when the strip is on the side of the window buttons.
//
// When the pointer opens the bar over the page and when the bar may close
// again is TopEdgeRevealPolicy's to say (top_edge_reveal_policy.h); this
// tells it of the pointer and of the window, and runs the slide and the
// timer that closes the bar TopEdgeRevealPolicy::kHideDelay after the pointer
// left its row.
class WindowControls : public ui::EventObserver,
                       public views::ViewObserver,
                       public views::WidgetObserver {
 public:
  explicit WindowControls(BrowserView& browser_view)
      : browser_view_(browser_view),
        slide_delegate_(browser_view,
                        base::BindRepeating(&WindowControls::OnSlideStep,
                                            base::Unretained(this))) {
    animation_.SetSlideDuration(kSlideDuration);
    animation_.SetTweenType(gfx::Tween::EASE_OUT);
    views::Widget* const browser_widget = browser_view.GetWidget();
    monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, browser_widget->GetNativeWindow(),
        {ui::EventType::kMouseMoved, ui::EventType::kMouseEntered,
         ui::EventType::kMouseExited});
    browser_view_observation_.Observe(&browser_view);
    browser_widget_observation_.Observe(browser_widget);

    auto bar = std::make_unique<WindowControlsBar>(
        GetWindowButtons(),
        base::BindRepeating(&WindowControls::HideNow, base::Unretained(this)),
        base::BindRepeating(
            [](BrowserView* view) { return FindPageCards(*view); },
            base::Unretained(&browser_view)));
    bar->SetVisible(false);
    // Last, so the browser view's children it remembers the indices of stay
    // where they are; Sync() gives the bar its role among the overlays,
    // which puts it in its place (PlaceBar()).
    bar_tracker_.SetView(browser_view.AddChildView(std::move(bar)));
    Sync();
  }
  WindowControls(const WindowControls&) = delete;
  WindowControls& operator=(const WindowControls&) = delete;
  ~WindowControls() override { TearDown(); }

  // Brings the bar in line with the side of the tab strip and with whether
  // the frame has window buttons at all. Not to be called during a layout.
  void Sync() {
    WindowControlsBar* const bar = this->bar();
    if (!bar) {
      return;
    }
    const StripState state = GetStripState();
    const bool changed = state != strip_state_;
    if (state.shown) {
      bar->UpdateMaximized(browser_view_->GetWidget()->IsMaximized());
    }
    if (state.in_strip != strip_state_.in_strip ||
        state.on_top_bar != strip_state_.on_top_bar) {
      // Between these there is no slide.
      hide_timer_.Stop();
      revealed_ = false;
      animation_.Reset(0);
    }
    strip_state_ = state;
    bar->SetInStrip(state.in_strip, state.edge_room);
    PlaceBar();
    bar->SetOnTopBar(state.on_top_bar, *browser_view_);
    // A maximized window has square corners, and its frame no border.
    bar->UpdateTopBarCorners();
    const bool edge_room_changed = bar->UpdateEdgeRoom();
    if (changed) {
      // The toolbar's first row leaves the buttons their room.
      if (ToolbarView* const toolbar = browser_view_->toolbar()) {
        toolbar->InvalidateLayout();
      }
    }
    if (changed || edge_room_changed) {
      browser_view_->InvalidateLayout();
    }
  }

  // `page_area` is the page's column, beside the tab strip and a side panel,
  // and `strip_bounds` the strip's place, empty without one.
  std::optional<WindowControlsBarLayout> GetBarLayout(
      const gfx::Rect& page_area,
      const gfx::Rect& strip_bounds) {
    WindowControlsBar* const bar = this->bar();
    if (!bar) {
      return std::nullopt;
    }
    area_ = page_area;
    // Off the window while it is hidden.
    floating_strip_ = IsStripFloating() ? strip_bounds : gfx::Rect();
    // Something Sync() wasn't told about changed, such as the side the
    // desktop puts its buttons on. A layout can't change the bar, so the
    // next turn does.
    if (GetStripState() != strip_state_ && !sync_factory_.HasWeakPtrs()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&WindowControls::Sync,
                                    sync_factory_.GetWeakPtr()));
    }
    // On the top bar the top container's layout places it, see
    // GetTopBarLayout().
    if (strip_state_.on_top_bar) {
      return std::nullopt;
    }
    if (strip_state_.in_strip) {
      // The strip's end at the window's edge, in the layout's coordinates.
      const int width = std::min(bar->GetWidthInStrip(), strip_bounds.width());
      return WindowControlsBarLayout{
          .view = bar,
          .bounds = gfx::Rect(
              browser_view_->IsVerticalTabStripRightAligned()
                  ? strip_bounds.right() - width
                  : strip_bounds.x(),
              strip_bounds.y(), width,
              std::min(GetBarHeight(), strip_bounds.height())),
          .visible = strip_state_.shown && !strip_bounds.IsEmpty(),
          .height = 0};
    }
    // Over the page, which stays where it is.
    const int height = GetOpenHeight();
    gfx::Rect bounds = page_area;
    bounds.set_height(std::min(bounds.height(), height));
    // How tall the bar is over a page card, and how much room its button at
    // the window's edge has, come from where the card was last laid out. One
    // that came, went or moved under the open bar, with the bookmarks bar or
    // the rounded frame, is where it goes once this layout is done; the next
    // one fits the bar to it.
    if (height > 0 && !layout_check_factory_.HasWeakPtrs()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&WindowControls::CheckAfterLayout,
                                    layout_check_factory_.GetWeakPtr()));
    }
    return WindowControlsBarLayout{
        .view = bar,
        .bounds = bounds,
        .visible = height > 0,
        .height = 0,
        .overlay_height = bar->GetOverlayReach(height)};
  }

  // `toolbar` is the toolbar's place in `top_container`, the top container
  // of the top bar that slides over the page, and `area` the part of the top
  // container the toolbar is laid out in; both in the top container's layout
  // coordinates.
  std::optional<WindowControlsBarLayout> GetTopBarLayout(
      const views::View& top_container,
      const gfx::Rect& area,
      const gfx::Rect& toolbar) {
    WindowControlsBar* const bar = this->bar();
    if (!bar || !strip_state_.on_top_bar || bar->parent() != &top_container) {
      return std::nullopt;
    }
    // The room the toolbar leaves on the buttons' side, which is the frame's
    // for its own buttons. The side is the one on the screen, and the
    // layout's coordinates are mirrored in a right-to-left window.
    const gfx::Rect room =
        AreButtonsOnRightInLayout(*browser_view_)
            ? gfx::Rect(toolbar.right(), toolbar.y(),
                        std::max(0, area.right() - toolbar.right()),
                        toolbar.height())
            : gfx::Rect(area.x(), toolbar.y(),
                        std::max(0, toolbar.x() - area.x()), toolbar.height());
    // Whether the top container reaches the window's edge or stops at a side
    // panel is worked out after this, and the bar's place in it may stay as
    // it was: a side panel on the buttons' side at the window's left moves
    // the top container alone. The bar's corner there follows once the
    // layout is done.
    if (!corners_check_factory_.HasWeakPtrs()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&WindowControls::UpdateTopBarCorners,
                                    corners_check_factory_.GetWeakPtr()));
    }
    return WindowControlsBarLayout{
        .view = bar,
        .bounds = room,
        .visible = strip_state_.shown && !room.IsEmpty() &&
                   room.bottom() > 0};
  }

  int GetWidthInStrip() const {
    const WindowControlsBar* const bar = this->bar();
    return bar && strip_state_.shown ? bar->GetWidthInStrip() : 0;
  }

#if BUILDFLAG(IS_MAC)
  // See GetFrameButtonsOpacity().
  float GetNativeButtonsOpacity() const {
    if (strip_state_.on_top_bar) {
      return browser_view_->zen_mode().GetTopChromeRevealRatio();
    }
    if (strip_state_.in_strip) {
      float strip = 1.0f;
      float page = 1.0f;
      GetSidebarDockMotion(&browser_view_.get(), strip, page);
      return strip;
    }
    return static_cast<float>(animation_.GetCurrentValue());
  }
#endif

  // `point` is in the browser view's coordinates.
  bool IsOverButtonsInStrip(const gfx::Point& point) const {
    const WindowControlsBar* const bar = this->bar();
    if (!bar || (!strip_state_.in_strip && !strip_state_.on_top_bar) ||
        !bar->GetVisible()) {
      return false;
    }
    gfx::Point in_bar = point;
    views::View::ConvertPointToTarget(&browser_view_.get(), bar, &in_bar);
    return bar->IsOverButton(in_bar);
  }

  // `point` is in the browser view's coordinates, and on the open bar or
  // not; null when it is not.
  std::optional<gfx::Point> GetPointInBar(const gfx::Point& point) const {
    const WindowControlsBar* const bar = this->bar();
    if (!bar || strip_state_.in_strip || strip_state_.on_top_bar ||
        !bar->GetVisible()) {
      return std::nullopt;
    }
    gfx::Point in_bar = point;
    views::View::ConvertPointToTarget(&browser_view_.get(), bar, &in_bar);
    // Not the card's top below the row: what comes to lie under it, an
    // infobar that shows while the bar is open, keeps its clicks.
    return bar->GetPaintedBounds().Contains(in_bar) ? std::optional(in_bar)
                                                    : std::nullopt;
  }

  bool IsOverBar(const gfx::Point& point) const {
    return GetPointInBar(point).has_value();
  }

  bool IsCaption(const gfx::Point& point) const {
    const std::optional<gfx::Point> in_bar = GetPointInBar(point);
    return in_bar && !bar()->IsOverButton(*in_bar);
  }

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override {
    if (!event.IsMouseEvent()) {
      return;
    }
    // A pressed button is a drag (a text selection, a scrollbar) that only
    // passes by; it doesn't open the bar but may keep it.
    const bool pressed =
        (event.flags() &
         (ui::EF_LEFT_MOUSE_BUTTON | ui::EF_MIDDLE_MOUSE_BUTTON |
          ui::EF_RIGHT_MOUSE_BUTTON)) != 0;
    // The pointer left the window, or went into a child window of it, the
    // page's, and an entered event and a move follow in this same turn: the
    // monitor sees the events of the window's children too. Which of the two
    // is told after this event, see CheckPointerLeft(). A pointer that went
    // down from the band into the page was taken to have left over the top
    // edge, and opened the bar.
    if (event.type() == ui::EventType::kMouseExited) {
      if (!reveal_policy_.pointer_left() &&
          !leave_check_factory_.HasWeakPtrs()) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&WindowControls::CheckPointerLeft,
                                      leave_check_factory_.GetWeakPtr(),
                                      pressed, base::TimeTicks::Now()));
      }
      return;
    }
    // In the window: a leave before this one was into a child window.
    leave_check_factory_.InvalidateWeakPtrs();
    ApplyVerdict(reveal_policy_.OnPointerMove(
        GetCursor(), base::TimeTicks::Now(), pressed, GetRevealWindow()));
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    // The window was resized, maximized or restored, maybe from the bar.
    Refresh();
  }
  void OnViewIsDeleting(views::View* observed_view) override { TearDown(); }

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override { TearDown(); }
  void OnWidgetShowStateChanged(views::Widget* widget) override {
    // Fullscreen or a minimize by the window manager may keep the bounds.
    Refresh();
  }

 private:
  // Steps the bar's slide on the frames of the compositor of the browser
  // window, as views' own animations do, not on a timer of its own at 60 Hz
  // that knows nothing of the display. A member, not a base: the browser
  // view's observer that AnimationDelegateViews is can't be this one's too.
  class SlideAnimationDelegate : public views::AnimationDelegateViews {
   public:
    SlideAnimationDelegate(views::View& view, base::RepeatingClosure on_step)
        : views::AnimationDelegateViews(&view), on_step_(std::move(on_step)) {}
    SlideAnimationDelegate(const SlideAnimationDelegate&) = delete;
    SlideAnimationDelegate& operator=(const SlideAnimationDelegate&) = delete;
    ~SlideAnimationDelegate() override = default;

    // gfx::AnimationDelegate:
    void AnimationProgressed(const gfx::Animation* animation) override {
      on_step_.Run();
    }
    void AnimationEnded(const gfx::Animation* animation) override {
      on_step_.Run();
    }
    void AnimationCanceled(const gfx::Animation* animation) override {
      on_step_.Run();
    }

   private:
    const base::RepeatingClosure on_step_;
  };

  WindowControlsBar* bar() {
    return static_cast<WindowControlsBar*>(bar_tracker_.view());
  }
  const WindowControlsBar* bar() const {
    return static_cast<const WindowControlsBar*>(bar_tracker_.view());
  }

  void OnSlideStep() { browser_view_->InvalidateLayout(); }

  // See GetBarLayout().
  void CheckAfterLayout() {
    WindowControlsBar* const bar = this->bar();
    if (!bar || !bar->GetVisible() || strip_state_.in_strip ||
        strip_state_.on_top_bar) {
      return;
    }
    const bool edge_room_changed = bar->UpdateEdgeRoom();
    if (edge_room_changed ||
        bar->height() != std::min(area_.height(), GetOpenHeight())) {
      browser_view_->InvalidateLayout();
    }
  }

  // See GetTopBarLayout().
  void UpdateTopBarCorners() {
    WindowControlsBar* const bar = this->bar();
    if (bar && strip_state_.on_top_bar) {
      bar->UpdateTopBarCorners();
    }
  }

  // How tall the bar over the page is right now, all of it.
  int GetOpenHeight() const {
    const WindowControlsBar* const bar = this->bar();
    if (!bar) {
      return 0;
    }
    return base::ClampRound(animation_.GetCurrentValue() *
                            bar->GetOverlayHeight());
  }

  // Whether the bar is in the strip, and what decides how it looks there.
  // Over the page otherwise, opening for the pointer: compact mode's "Always
  // show the top bar", which kept it open above the page, is gone with zen
  // mode (docs/frameless.md).
  struct StripState {
    bool in_strip = false;
    // The frame has window buttons to show there.
    bool shown = false;
    // How far the strip's content is from the window's edge.
    int edge_room = 0;
    // On the top bar that slides over the page, see top_bar_over_page.h.
    bool on_top_bar = false;

    bool operator==(const StripState&) const = default;
  };

  // A hidden sidebar and the unpinned one of compact mode are over the
  // page, see docs/sidebar-hide.md and docs/frameless.md.
  bool IsStripFloating() const {
    return IsSidebarFloating(&browser_view_.get());
  }

  StripState GetStripState() const {
    StripState state;
    if (IsTopBarOverPage(&browser_view_.get())) {
      state.on_top_bar = true;
      state.shown = HasButtonsInToolbar(*browser_view_);
      return state;
    }
    // The strip's side is the layout's, whose coordinates are mirrored in a
    // right-to-left window; the buttons' is the one on the screen.
    // A strip that floats over the page isn't the window's corner: the
    // buttons stay in the bar.
    state.in_strip =
        !IsStripFloating() && browser_view_->IsVerticalTabStripRightAligned() ==
                                  AreButtonsOnRightInLayout(*browser_view_);
    if (state.in_strip) {
      state.shown = HasButtonsInToolbar(*browser_view_);
      state.edge_room =
          GetStripRoomAtWindowEdge(browser_view_.get()) +
          GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding);
    }
    return state;
  }

  // Puts the bar into the top container of the top bar that slides over the
  // page, or among the browser view's children, and there in its place among
  // what lies over the page (browser_overlays.h): in the strip over the
  // strip, whose first row it is on; over the page right under the strip. A
  // sidebar brought out over the page while the bar is open hangs under the
  // bar's row, on the top of the page card that the bar paints, and in the
  // window's corner its rounded corner is on the card's: under the bar, the
  // card's outline went over the sidebar's light one along its top, and a
  // clip round the sidebar left its corner looking bitten (seen 2026-12-13),
  // with two soft edges in one place. Over the bar
  // the sidebar is on the card's top as it is on the card. Both have layers,
  // which stack in the order of the children. Restacked every time: what is
  // around it moves too, such as the top container as the top bar starts or
  // stops hiding.
  void PlaceBar() {
    WindowControlsBar* const bar = this->bar();
    if (!bar || !bar->parent()) {
      return;
    }
    views::View* const parent =
        strip_state_.on_top_bar
            ? static_cast<views::View*>(browser_view_->top_container())
            : &browser_view_.get();
    if (!parent) {
      return;
    }
    SetBrowserOverlayRole(*bar,
                          strip_state_.on_top_bar ? BrowserOverlayRole::kNone
                          : strip_state_.in_strip
                              ? BrowserOverlayRole::kWindowControlsInStrip
                              : BrowserOverlayRole::kWindowControlsOverPage);
    if (bar->parent() != parent) {
      parent->AddChildView(bar->parent()->RemoveChildViewT(bar));
    }
    if (bar->parent() == &browser_view_.get()) {
      RestackBrowserOverlays(*browser_view_);
    }
  }

  // Brings the bar in line with the window's size and state.
  void Refresh() {
    Sync();
    if (strip_state_.in_strip || strip_state_.on_top_bar) {
      return;
    }
    if (!revealed_ && !animation_.is_animating()) {
      return;
    }
    if (!FrameDrawsTitleBar(*browser_view_)) {
      Close();
      return;
    }
    if (WindowControlsBar* const bar = this->bar()) {
      bar->UpdateMaximized(browser_view_->GetWidget()->IsMaximized());
    }
    // The bar moved away from under the pointer, which may not move soon.
    if (monitor_) {
      ApplyVerdict(reveal_policy_.Update(GetCursor(), /*pressed=*/false,
                                         GetRevealWindow()));
    }
  }

  // Lets go of the browser's window and of the bar. Nothing happens after.
  void TearDown() {
    browser_view_observation_.Reset();
    browser_widget_observation_.Reset();
    monitor_.reset();
    sync_factory_.InvalidateWeakPtrs();
    layout_check_factory_.InvalidateWeakPtrs();
    corners_check_factory_.InvalidateWeakPtrs();
    leave_check_factory_.InvalidateWeakPtrs();
    hide_timer_.Stop();
    // Stopping the animation mustn't reach the browser view.
    animation_.set_delegate(nullptr);
    animation_.Stop();
    revealed_ = false;
    if (views::View* const bar = bar_tracker_.view()) {
      bar_tracker_.SetView(nullptr);
      if (bar->parent()) {
        bar->parent()->RemoveChildViewT(bar);
      }
    }
  }

  // Where the pointer last was in the browser view, in the layout's
  // coordinates, which are mirrored in a right-to-left window.
  gfx::Point GetCursor() const {
    gfx::Point cursor = monitor_->GetLastMouseLocation();
    views::View::ConvertPointFromScreen(&browser_view_.get(), &cursor);
    cursor.set_x(browser_view_->GetMirroredXWithWidthInView(cursor.x(), 1));
    return cursor;
  }

  // After a mouse-exited event and what came with it: on Wayland the pointer
  // is taken off the window once the leave is dispatched
  // (WaylandEventSource::OnPointerFocusChanged()), as BrowserViewParts finds.
  // Not when the pointer went into the page's window, which events in this
  // window since then cancelled; `pressed` and `exited_at` are the leave's.
  void CheckPointerLeft(bool pressed, base::TimeTicks exited_at) {
    const views::Widget* const widget = browser_view_->GetWidget();
    if (!monitor_ || !widget) {
      return;
    }
    // Over a bubble or a menu of the window, or still over the window: not
    // out, but off the bar's row, and this window may not hear of the
    // pointer again until it is back. The bar closes in its time unless it
    // comes back onto the row.
    if (IsPointerOverWidgetOrOwned(*widget)) {
#if BUILDFLAG(IS_MAC)
      // AppKit sends a leave for every part of the window that tracks the
      // pointer, its window buttons among them, and the pointer may rest on
      // the bar's row after it.
      ApplyVerdict(reveal_policy_.Update(GetCursor(), pressed,
                                         GetRevealWindow()));
#else
      StartHideTimer();
#endif
      return;
    }
    // Over the top edge near the buttons, on its way to one most likely: the
    // bar is there when the pointer comes back. From now the pointer's last
    // position is stale, see TopEdgeRevealPolicy::pointer_left().
    if (reveal_policy_.OnPointerLeft(exited_at, pressed, GetRevealWindow())) {
      hide_timer_.Stop();
      SetRevealed(true);
    }
    // From now, also when the bar was closing already: the pointer went from
    // the bar to the page and on out of the window.
    hide_timer_.Stop();
    StartHideTimer();
  }

  // The window as TopEdgeRevealPolicy sees it now.
  TopEdgeRevealPolicy::Window GetRevealWindow() const {
    const WindowControlsBar* const bar = this->bar();
    const bool buttons_on_right = AreButtonsOnRightInLayout(*browser_view_);
    const bool strip_on_buttons_side =
        browser_view_->IsVerticalTabStripRightAligned() == buttons_on_right;
    gfx::Rect floating_strip = floating_strip_;
#if BUILDFLAG(IS_MAC)
    // The sidebar is on the buttons' side by default, and its card would keep
    // the bar with them from opening right above where they are.
    if (strip_on_buttons_side) {
      floating_strip = gfx::Rect();
    }
#endif
    return {
        .bounds = browser_view_->GetLocalBounds(),
        .area = area_,
        .floating_strip = floating_strip,
        .buttons_on_right = buttons_on_right,
        .buttons_width = bar ? bar->GetButtonsWidth() : 0,
        .strip_on_buttons_side = strip_on_buttons_side,
        .bar_height = GetBarHeight(),
        .can_open = !strip_state_.in_strip && !strip_state_.on_top_bar &&
                    FrameDrawsTitleBar(*browser_view_),
        .bar_open = revealed_,
    };
  }

  // Opens the bar or lets it close, as TopEdgeRevealPolicy says.
  void ApplyVerdict(TopEdgeRevealPolicy::Verdict verdict) {
    switch (verdict) {
      case TopEdgeRevealPolicy::Verdict::kNone:
        return;
      case TopEdgeRevealPolicy::Verdict::kReveal:
        hide_timer_.Stop();
        SetRevealed(true);
        return;
      case TopEdgeRevealPolicy::Verdict::kHide:
        StartHideTimer();
        return;
      case TopEdgeRevealPolicy::Verdict::kHideNow:
        // Without the slide as well, whose buttons would pass under the
        // pointer, the window's close button for a second click.
        Close();
        return;
    }
  }

  void StartHideTimer() {
    if (revealed_ && !hide_timer_.IsRunning()) {
      hide_timer_.Start(FROM_HERE, TopEdgeRevealPolicy::kHideDelay,
                        base::BindOnce(&WindowControls::SetRevealed,
                                       base::Unretained(this), false));
    }
  }

  void SetRevealed(bool revealed) {
    WindowControlsBar* const bar = this->bar();
    if (!bar || revealed_ == revealed) {
      return;
    }
    // The window may have gone fullscreen while the pointer rested.
    if (revealed &&
        (strip_state_.in_strip || strip_state_.on_top_bar ||
         !FrameDrawsTitleBar(*browser_view_))) {
      return;
    }
    if (revealed) {
      bar->UpdateMaximized(browser_view_->GetWidget()->IsMaximized());
      // The window's corner and the page under the bar as they are now,
      // which may have changed while the bar was closed.
      bar->UpdateEdgeRoom();
    }
    revealed_ = revealed;
    if (revealed) {
      animation_.Show();
    } else {
      animation_.Hide();
    }
  }

  // Before the bar minimizes the window, which comes back without the
  // pointer on the bar.
  void HideNow() { Close(); }

  // Without the slide: the window lost its title bar, or the bar's row came
  // under a pointer that rests, see ApplyVerdict().
  void Close() {
    hide_timer_.Stop();
    revealed_ = false;
    animation_.Reset(0);
    browser_view_->InvalidateLayout();
  }

  const raw_ref<BrowserView> browser_view_;
  std::unique_ptr<views::EventMonitor> monitor_;
  views::ViewTracker bar_tracker_;
  // The page's column, beside the tab strip and a side panel, as last laid
  // out. The bar opens at its top.
  gfx::Rect area_;
  // The strip's place as last laid out, while compact mode floats it.
  gfx::Rect floating_strip_;
  StripState strip_state_;
  bool revealed_ = false;
  // Before the animation, which it is the delegate of.
  SlideAnimationDelegate slide_delegate_;
  gfx::SlideAnimation animation_{&slide_delegate_};
  // Where the pointer was last over the window, in the layout's coordinates,
  // and what that says about the bar.
  TopEdgeRevealPolicy reveal_policy_;
  base::OneShotTimer hide_timer_;
  base::ScopedObservation<views::View, views::ViewObserver>
      browser_view_observation_{this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      browser_widget_observation_{this};
  // For a Sync() that a layout asked for.
  base::WeakPtrFactory<WindowControls> sync_factory_{this};
  // For a CheckAfterLayout() after a layout.
  base::WeakPtrFactory<WindowControls> layout_check_factory_{this};
  // For an UpdateTopBarCorners() after a layout of the top bar.
  base::WeakPtrFactory<WindowControls> corners_check_factory_{this};
  // For a CheckPointerLeft() after a mouse-exited event.
  base::WeakPtrFactory<WindowControls> leave_check_factory_{this};
};

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::WindowControls*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(WindowControls, kWindowControlsKey)

}  // namespace

bool AreWindowControlsShown(const BrowserView* browser_view) {
  // A popup's or an app's window has no other way to close: it keeps the
  // frame's buttons.
  if (!browser_view || !browser_view->browser() ||
      browser_view->browser()->GetType() !=
          BrowserWindowInterface::TYPE_NORMAL ||
      !browser_view->GetProfile()) {
    return true;
  }
  return browser_view->GetProfile()->GetPrefs()->GetBoolean(
      kWindowControlsPref);
}

void UpdateWindowControls(BrowserView& browser_view, bool enabled) {
  if (!enabled || !AreWindowControlsShown(&browser_view) ||
      !browser_view.GetWidget() ||
      !browser_view.GetWidget()->GetNativeWindow()) {
    browser_view.ClearProperty(kWindowControlsKey);
    return;
  }
  if (WindowControls* const controls =
          browser_view.GetProperty(kWindowControlsKey)) {
    controls->Sync();
  } else {
    browser_view.SetProperty(kWindowControlsKey,
                             std::make_unique<WindowControls>(browser_view));
  }
}

std::optional<WindowControlsBarLayout> GetWindowControlsBarLayout(
    const views::View& browser_view,
    const gfx::Rect& page_area,
    const gfx::Rect& strip_bounds) {
  WindowControls* const controls = browser_view.GetProperty(kWindowControlsKey);
  return controls ? controls->GetBarLayout(page_area, strip_bounds)
                  : std::nullopt;
}

std::optional<WindowControlsBarLayout> GetWindowControlsOnTopBarLayout(
    const views::View& top_container,
    const gfx::Rect& area,
    const gfx::Rect& toolbar) {
  const views::View* const browser_view = top_container.parent();
  WindowControls* const controls =
      browser_view ? browser_view->GetProperty(kWindowControlsKey) : nullptr;
  return controls ? controls->GetTopBarLayout(top_container, area, toolbar)
                  : std::nullopt;
}

void PutStripUnderWindowControlsBar(const WindowControlsBarLayout& controls,
                                    int padding,
                                    gfx::Rect& strip_bounds) {
  // `padding` below the bar, as it is from the window's edges, which is where
  // the top of a page card under the bar shows: the bar over the page rounds
  // the card's top there.
  const int bar_bottom = std::max(controls.height, controls.overlay_height);
  const int floating_top = controls.bounds.y() + bar_bottom + padding;
  if (bar_bottom > 0 && strip_bounds.y() < floating_top) {
    strip_bounds.set_height(std::max(0, strip_bounds.bottom() - floating_top));
    strip_bounds.set_y(floating_top);
  }
}

void MoveBelowWindowControlsBar(const WindowControlsBarLayout& controls,
                                BrowserLayoutParams& params,
                                BrowserLayoutParams& top_container_params,
                                gfx::Rect& contents_region) {
  // No bar stays open above the page any more, see StripState: the one over
  // the page moves nothing.
  if (controls.height <= 0) {
    return;
  }
  params.SetTop(params.visual_client_area.y() + controls.height);
  top_container_params.SetTop(top_container_params.visual_client_area.y() +
                              controls.height);
  contents_region.Inset(gfx::Insets::TLBR(controls.height, 0, 0, 0));
}

int GetWindowControlsWidthInStrip(const BrowserView& browser_view) {
  const WindowControls* const controls =
      browser_view.GetProperty(kWindowControlsKey);
  return controls ? controls->GetWidthInStrip() : 0;
}

bool IsOverWindowControlsInStrip(const BrowserView& browser_view,
                                 const gfx::Point& point) {
  const WindowControls* const controls =
      browser_view.GetProperty(kWindowControlsKey);
  return controls && controls->IsOverButtonsInStrip(point);
}

bool IsOverWindowControlsBar(const BrowserView& browser_view,
                             const gfx::Point& point) {
  const WindowControls* const controls =
      browser_view.GetProperty(kWindowControlsKey);
  return controls && controls->IsOverBar(point);
}

bool IsWindowControlsBarCaption(const BrowserView& browser_view,
                                const gfx::Point& point) {
  const WindowControls* const controls =
      browser_view.GetProperty(kWindowControlsKey);
  return controls && controls->IsCaption(point);
}

#if BUILDFLAG(IS_MAC)
bool FrameButtonsTakeRoom(const BrowserView& browser_view) {
  return !IsToolbarInSidebar(&browser_view) &&
         AreWindowControlsShown(&browser_view);
}

int GetTitleBarHeightInStrip(const BrowserView& browser_view) {
  return IsToolbarInSidebar(&browser_view)
             ? 2 * kSidebarEdgeInset +
                   GetLayoutConstant(LayoutConstant::kToolbarButtonHeight)
             : 0;
}

float GetFrameButtonsOpacity(const BrowserView& browser_view) {
  if (!AreWindowControlsShown(&browser_view)) {
    return 0.0f;
  }
  const WindowControls* const controls =
      browser_view.GetProperty(kWindowControlsKey);
  return controls ? controls->GetNativeButtonsOpacity() : 1.0f;
}

bool ShowsFrameButtonsInFullscreen(const BrowserView& browser_view) {
  return AreWindowControlsShown(&browser_view) &&
         (!IsToolbarInSidebar(&browser_view) ||
          GetWindowControlsWidthInStrip(browser_view) > 0);
}
#endif  // BUILDFLAG(IS_MAC)

}  // namespace zelium
