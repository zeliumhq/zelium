// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/workspaces/pin_reset_button.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/numerics/angle_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/grit/zelium_strings.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/class_property.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/favicon_size.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/paint_info.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_squircle.h"
#include "url/gurl.h"

namespace zelium {

namespace {

// Zen's measures, in DIP (vertical-tabs.css, ".tab-reset-pin-button").
// The button's plate ends this far after the favicon.
constexpr int kPlateGap = 8;
// The title starts this much further than on other rows.
constexpr int kTitleShift = 6;
// Under the pointer the title moves up this far, and the caption comes up by
// as much to its place.
constexpr int kTitleLift = 6;
// The caption's middle at rest, below the middle of the row.
constexpr int kCaptionOffset = 8;
// Firefox's x-small.
constexpr int kCaptionFontSize = 10;
constexpr float kSlashWidth = 2.5f;
constexpr float kSlashHeight = 16.0f;
constexpr float kSlashAngle = 15.0f;
constexpr base::TimeDelta kHoverDuration = base::Milliseconds(100);
// Alphas of the text colour.
constexpr float kCaptionAlpha = 0.6f;
constexpr float kHoverAlpha = 0.1f;
constexpr float kPressedAlpha = 0.2f;
constexpr float kSlashAlpha = 0.3f;
// Zen's "−" (".tab-reset-button"): a 12 DIP line 1.5 DIP thick.
constexpr float kMinusLength = 12.0f;
constexpr float kMinusThickness = 1.5f;
constexpr int kMinusPlateRadius = 6;

// Half the width the tilted slash covers.
float SlashHalfSpan() {
  const float angle = base::DegToRad(kSlashAngle);
  return (kSlashHeight * std::sin(angle) + kSlashWidth * std::cos(angle)) / 2;
}

SkColor WithAlpha(SkColor color, float alpha) {
  return SkColorSetA(color, static_cast<U8CPU>(std::lround(
                                SkColorGetA(color) * alpha)));
}

const views::ChildLayout* FindLayout(const views::ProposedLayout& layouts,
                                     const views::View* view) {
  for (const views::ChildLayout& layout : layouts.child_layouts) {
    if (layout.child_view == view) {
      return &layout;
    }
  }
  return nullptr;
}

views::ChildLayout* FindLayout(views::ProposedLayout& layouts,
                               const views::View* view) {
  return const_cast<views::ChildLayout*>(
      FindLayout(std::as_const(layouts), view));
}

}  // namespace

// The home page's favicon, shown in place of the tab's own while the pointer
// is on the reset button. The row's layout gives it the bounds and insets of
// the TabIcon, and it draws as TabIcon::OnPaint() does, so at a fractional
// scale both favicons land on the same pixels. A favicon the button drew
// itself would land a pixel off, and its filter would wrap the bottom row of
// the image to the top.
class PinHomeIcon : public views::View {
  METADATA_HEADER(PinHomeIcon, views::View)

 public:
  PinHomeIcon() {
    SetCanProcessEventsWithinSubtree(false);
    SetVisible(false);
  }
  PinHomeIcon(const PinHomeIcon&) = delete;
  PinHomeIcon& operator=(const PinHomeIcon&) = delete;
  ~PinHomeIcon() override = default;

  const gfx::ImageSkia& icon() const { return icon_; }
  void SetIcon(const gfx::ImageSkia& icon) {
    icon_ = icon;
    SchedulePaint();
  }

  // The TabIcon's insets, which put its favicon inside its bounds.
  void SetIconInsets(const gfx::Insets& insets) {
    if (insets != insets_) {
      insets_ = insets;
      SchedulePaint();
    }
  }

  // views::View:
  views::PaintInfo::ScaleType GetPaintScaleType() const override {
    return views::PaintInfo::ScaleType::kUniformScaling;
  }

  void OnPaint(gfx::Canvas* canvas) override {
    gfx::Rect contents = GetLocalBounds();
    contents.Inset(insets_);
    if (icon_.isNull() || contents.IsEmpty()) {
      return;
    }
    const gfx::Rect bounds(
        GetMirroredXWithWidthInView(contents.x(), gfx::kFaviconSize),
        contents.y(), std::min(gfx::kFaviconSize, contents.width()),
        std::min(gfx::kFaviconSize, contents.height()));
    canvas->DrawImageInt(icon_, 0, 0, icon_.width(), icon_.height(),
                         bounds.x(), bounds.y(), bounds.width(),
                         bounds.height(), /*filter=*/true);
  }

 private:
  gfx::ImageSkia icon_;
  gfx::Insets insets_;
};

BEGIN_METADATA(PinHomeIcon)
END_METADATA

// Zen's "−" in place of the close button of a loaded tab pinned in its
// workspace. A click unloads the tab, which is what closing such a tab does
// (WorkspaceModel::InterceptClosingPins()), and another tab takes its place.
class PinUnloadButton : public views::Button {
  METADATA_HEADER(PinUnloadButton, views::Button)

 public:
  PinUnloadButton(TabView& tab_view, views::Label& title)
      : views::Button(base::BindRepeating(&PinUnloadButton::OnPressed,
                                          base::Unretained(this))),
        tab_view_(tab_view),
        title_(title) {
    SetTooltipText(l10n_util::GetStringUTF16(IDS_ZELIUM_PIN_UNLOAD_TOOLTIP));
    GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_ZELIUM_PIN_UNLOAD_TOOLTIP));
    SetFocusBehavior(FocusBehavior::NEVER);
    SetVisible(false);
  }
  PinUnloadButton(const PinUnloadButton&) = delete;
  PinUnloadButton& operator=(const PinUnloadButton&) = delete;
  ~PinUnloadButton() override = default;

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const SkColor text = title_->GetEnabledColor();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      flags.setColor(WithAlpha(
          text, GetState() == STATE_PRESSED ? kPressedAlpha : kHoverAlpha));
      views::DrawSquircleRect(*canvas, gfx::RectF(GetLocalBounds()),
                              kMinusPlateRadius, flags);
    }
    flags.setColor(text);
    const gfx::RectF bounds(GetLocalBounds());
    canvas->DrawRoundRect(
        gfx::RectF(bounds.CenterPoint().x() - kMinusLength / 2,
                   bounds.CenterPoint().y() - kMinusThickness / 2,
                   kMinusLength, kMinusThickness),
        kMinusThickness / 2, flags);
  }

 private:
  void OnPressed(const ui::Event& event) {
    const tabs::TabInterface* const tab =
        tab_view_->collection_node() ? tab_view_->GetTabInterface() : nullptr;
    WorkspaceModel* const model = WorkspaceModel::ForTab(tab);
    if (!model) {
      return;
    }
    TabStripModel* const strip = model->model();
    const int index = strip->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab) {
      strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_USER_GESTURE);
    }
  }

  const raw_ref<TabView> tab_view_;
  const raw_ref<views::Label> title_;
};

BEGIN_METADATA(PinUnloadButton)
END_METADATA

// The button over the start of a row, see pin_reset_button.h. It paints the
// plate under the pointer, and the slash otherwise. The home favicon on the
// plate is a sibling, PinHomeIcon.
// The slash stands halfway between the favicon and the title, and the button
// reaches past the plate's end to hold it, so its area hovers the button as
// Zen's does.
// The row's title moves with the hover animation, which the row's layout
// reads.
class PinResetButton : public views::Button {
  METADATA_HEADER(PinResetButton, views::Button)

 public:
  PinResetButton(TabView& tab_view, views::Label& title)
      : views::Button(base::BindRepeating(&PinResetButton::OnPressed,
                                          base::Unretained(this))),
        tab_view_(tab_view),
        title_(title) {
    reveal_animation_.SetSlideDuration(kHoverDuration);
    reveal_animation_.SetTweenType(gfx::Tween::EASE_IN_OUT);
    SetTooltipText(l10n_util::GetStringUTF16(IDS_ZELIUM_PIN_RESET_TOOLTIP));
    GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_ZELIUM_PIN_RESET_TOOLTIP));
    // The row takes the keyboard; the menu has Reset Pinned Tab.
    SetFocusBehavior(FocusBehavior::NEVER);
    SetVisible(false);
  }
  PinResetButton(const PinResetButton&) = delete;
  PinResetButton& operator=(const PinResetButton&) = delete;
  ~PinResetButton() override = default;

  // "Back to pinned URL" under the title, a sibling in the row.
  views::Label* caption() const { return caption_; }
  void set_caption(views::Label* caption) { caption_ = caption; }
  // The "−" that stands in for the close button, a sibling in the row.
  PinUnloadButton* unload_button() const { return unload_button_; }
  void set_unload_button(PinUnloadButton* button) { unload_button_ = button; }
  // The home favicon over the plate, a sibling in the row.
  PinHomeIcon* home_icon() const { return home_icon_; }
  void set_home_icon(PinHomeIcon* home_icon) { home_icon_ = home_icon; }

  // Whether the tab is pinned in its workspace and loaded: its close button
  // is the "−".
  bool unloads() const { return unloads_; }

  // Whether the tab is pinned in its workspace and left its home.
  bool shown() const { return shown_; }
  // How far the hover animation is, from 0 to 1.
  double hover_value() const { return reveal_animation_.GetCurrentValue(); }
  // Where the plate ends and where the slash's middle lies, in the button's
  // coordinates. The row's layout sets them.
  void SetSlashGeometry(int plate_width, float slash_center) {
    if (plate_width == plate_width_ && slash_center == slash_center_) {
      return;
    }
    plate_width_ = plate_width;
    slash_center_ = slash_center;
    SchedulePaint();
  }

  // Whether the home favicon shows in place of the page's.
  bool shows_home_icon() const {
    return GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  }

  void Update() {
    tabs::TabInterface* const tab = GetTab();
    const WorkspaceModel* const model = WorkspaceModel::ForTab(tab);
    const bool shown = model && model->IsPinned(tab);
    const bool away = shown && model->IsAwayFromHome(tab);
    if (shown) {
      UpdateHomeIcon(*tab, model->GetHomeUrl(tab), away);
    }
    content::WebContents* const contents = shown ? tab->GetContents() : nullptr;
    const bool unloads = contents && !contents->WasDiscarded() &&
                         !contents->GetController().NeedsReload();
    if (unloads != unloads_) {
      unloads_ = unloads;
      tab_view_->InvalidateLayout();
    }
    if (away == shown_) {
      return;
    }
    shown_ = away;
    if (!shown_) {
      reveal_animation_.Reset(0);
      UpdateCaptionColor();
    }
    tab_view_->InvalidateLayout();
    tab_view_->SchedulePaint();
  }

  // views::Button:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    if (shows_home_icon()) {
      reveal_animation_.Show();
    } else {
      reveal_animation_.Hide();
    }
    tab_view_->InvalidateLayout();
    SchedulePaint();
  }

  void OnMouseMoved(const ui::MouseEvent& event) override {
    views::Button::OnMouseMoved(event);
    SetSeparates(event.IsControlDown());
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::Button::OnMouseEntered(event);
    SetSeparates(event.IsControlDown());
  }

  // A change of the tab row style comes with a theme change and may change
  // the title's font.
  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    if (caption_) {
      caption_->SetFontList(title_->font_list().DeriveWithSizeDelta(
          kCaptionFontSize - title_->font_list().GetFontSize()));
    }
    UpdateCaptionColor();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const SkColor text = title_->GetEnabledColor();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const int plate_width = plate_width_;
    if (shows_home_icon()) {
      // A plate with the row's corners at its start, in the corner style's
      // shape, and square ones at its end.
      const float radius = GetTabRowCornerRadius();
      flags.setColor(WithAlpha(
          text, GetState() == STATE_PRESSED ? kPressedAlpha : kHoverAlpha));
      views::SquircleRect(gfx::RectF(0, 0, plate_width, height()),
                          gfx::RoundedCornersF(radius, 0, 0, radius))
          .Draw(*canvas, flags);
      return;
    }
    // The slash between the favicon and the title, tilted as Zen's.
    canvas->Save();
    canvas->sk_canvas()->translate(slash_center_, height() / 2.0f);
    canvas->sk_canvas()->rotate(kSlashAngle);
    flags.setColor(WithAlpha(text, kSlashAlpha));
    canvas->DrawRoundRect(gfx::RectF(-kSlashWidth / 2, -kSlashHeight / 2,
                                     kSlashWidth, kSlashHeight),
                          kSlashWidth / 2, flags);
    canvas->Restore();
  }

  void AnimationProgressed(const gfx::Animation* animation) override {
    if (animation != &reveal_animation_) {
      views::Button::AnimationProgressed(animation);
      return;
    }
    UpdateCaptionColor();
    tab_view_->InvalidateLayout();
  }

 private:
  tabs::TabInterface* GetTab() const {
    return tab_view_->collection_node()
               ? const_cast<tabs::TabInterface*>(tab_view_->GetTabInterface())
               : nullptr;
  }

  // The caption says what a click with Ctrl does while Ctrl is held, as Zen's.
  void SetSeparates(bool separates) {
    if (!caption_ || separates == separates_) {
      return;
    }
    separates_ = separates;
    caption_->SetText(l10n_util::GetStringUTF16(
        separates_ ? IDS_ZELIUM_PIN_RESET_SEPARATE : IDS_ZELIUM_PIN_RESET_HOME));
  }

  void UpdateCaptionColor() {
    if (caption_) {
      caption_->SetEnabledColor(WithAlpha(
          title_->GetEnabledColor(),
          kCaptionAlpha * static_cast<float>(hover_value())));
    }
  }

  // Keeps the favicon of the home page: the tab's own while it is at home,
  // else the one history has for the home URL.
  void UpdateHomeIcon(tabs::TabInterface& tab, const GURL& home, bool away) {
    if (!home_icon_) {
      return;
    }
    if (home != home_url_) {
      home_url_ = home;
      home_icon_->SetIcon(gfx::ImageSkia());
      tracker_.TryCancelAll();
    }
    if (!away) {
      // Only a page's own favicon, not the default one.
      const ui::ImageModel& favicon = tab_view_->data().favicon;
      if (favicon.IsImage() && !favicon.GetImage().IsEmpty()) {
        home_icon_->SetIcon(favicon.GetImage().AsImageSkia());
      }
      return;
    }
    if (!home_icon_->icon().isNull() || tracker_.HasTrackedTasks()) {
      return;
    }
    BrowserWindowInterface* const browser = tab.GetBrowserWindowInterface();
    favicon::FaviconService* const service =
        browser ? FaviconServiceFactory::GetForProfile(
                      browser->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS)
                : nullptr;
    if (!service) {
      return;
    }
    service->GetFaviconImageForPageURL(
        home,
        base::BindOnce(&PinResetButton::OnHomeIcon, base::Unretained(this),
                       home),
        &tracker_);
  }

  void OnHomeIcon(const GURL& home,
                  const favicon_base::FaviconImageResult& result) {
    if (home != home_url_ || result.image.IsEmpty() || !home_icon_) {
      return;
    }
    home_icon_->SetIcon(result.image.AsImageSkia());
  }

  void OnPressed(const ui::Event& event) {
    tabs::TabInterface* const tab = GetTab();
    WorkspaceModel* const model = WorkspaceModel::ForTab(tab);
    if (!model) {
      return;
    }
    TabStripModel* const strip = model->model();
    BrowserWindowInterface* const browser =
        strip->delegate()->GetBrowserWindowInterface();
    // With Ctrl the page goes on in a duplicate, as in Zen.
    if (event.IsControlDown() && browser &&
        chrome::CanDuplicateTabAt(browser, strip->GetIndexOfTab(tab))) {
      chrome::DuplicateTabAt(browser, strip->GetIndexOfTab(tab));
    }
    model->ResetToHome(tab);
    strip->ActivateTabAt(strip->GetIndexOfTab(tab),
                         TabStripUserGestureDetails(
                             TabStripUserGestureDetails::GestureType::kMouse));
  }

  const raw_ref<TabView> tab_view_;
  const raw_ref<views::Label> title_;
  raw_ptr<views::Label> caption_ = nullptr;
  raw_ptr<PinUnloadButton> unload_button_ = nullptr;
  raw_ptr<PinHomeIcon> home_icon_ = nullptr;
  bool unloads_ = false;
  gfx::SlideAnimation reveal_animation_{this};
  bool shown_ = false;
  bool separates_ = false;
  int plate_width_ = 0;
  float slash_center_ = 0;
  GURL home_url_;
  base::CancelableTaskTracker tracker_;
};

BEGIN_METADATA(PinResetButton)
END_METADATA

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::PinResetButton*)

namespace zelium {

namespace {

DEFINE_UI_CLASS_PROPERTY_KEY(PinResetButton*, kPinResetButtonKey, nullptr)

}  // namespace

void InstallPinResetButton(TabView& tab_view, views::Label& title) {
  auto caption = std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_ZELIUM_PIN_RESET_HOME));
  caption->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  caption->SetAutoColorReadabilityEnabled(false);
  caption->SetSubpixelRenderingEnabled(false);
  caption->SetCanProcessEventsWithinSubtree(false);
  caption->SetFontList(title.font_list().DeriveWithSizeDelta(
      kCaptionFontSize - title.font_list().GetFontSize()));
  caption->SetVisible(false);
  views::Label* const caption_view = tab_view.AddChildView(std::move(caption));

  PinResetButton* const button = tab_view.AddChildView(
      std::make_unique<PinResetButton>(tab_view, title));
  button->set_caption(caption_view);
  button->set_unload_button(tab_view.AddChildView(
      std::make_unique<PinUnloadButton>(tab_view, title)));
  // Added after the button, so it paints over the plate.
  button->set_home_icon(
      tab_view.AddChildView(std::make_unique<PinHomeIcon>()));
  tab_view.SetProperty(kPinResetButtonKey, button);
}

void UpdatePinResetButton(TabView& tab_view) {
  if (PinResetButton* const button = tab_view.GetProperty(kPinResetButtonKey)) {
    button->Update();
  }
}

void UpdatePinResetButtons(views::View& root) {
  if (TabView* const tab_view = views::AsViewClass<TabView>(&root)) {
    UpdatePinResetButton(*tab_view);
    return;
  }
  for (views::View* const child : root.children()) {
    UpdatePinResetButtons(*child);
  }
}

void LayOutPinResetButton(const TabView& tab_view,
                          const views::View* icon,
                          const views::View* title,
                          const views::View* close_button,
                          views::ProposedLayout& layouts) {
  PinResetButton* const button = tab_view.GetProperty(kPinResetButtonKey);
  if (!button) {
    return;
  }
  // The "−" takes the close button's place and shows when it would.
  if (PinUnloadButton* const unload = button->unload_button()) {
    views::ChildLayout* const close_layout = FindLayout(layouts, close_button);
    const bool unloads =
        button->unloads() && close_layout && close_layout->visible;
    layouts.child_layouts.emplace_back(
        unload, unloads, unloads ? close_layout->bounds : gfx::Rect());
    if (unloads) {
      close_layout->visible = false;
    }
  }
  views::Label* const caption = button->caption();
  views::ChildLayout* const icon_layout = FindLayout(layouts, icon);
  views::ChildLayout* const title_layout = FindLayout(layouts, title);
  const bool shown = button->shown() && icon_layout && icon_layout->visible &&
                     title_layout && title_layout->visible &&
                     !icon_layout->bounds.IsEmpty();
  PinHomeIcon* const home_icon = button->home_icon();
  if (!shown) {
    layouts.child_layouts.emplace_back(button, false, gfx::Rect());
    if (home_icon) {
      layouts.child_layouts.emplace_back(home_icon, false, gfx::Rect());
    }
    if (caption) {
      layouts.child_layouts.emplace_back(caption, false, gfx::Rect());
    }
    return;
  }

  const gfx::Rect fill = gfx::ToEnclosedRect(
      GetTabRowFillBounds(gfx::RectF(gfx::Rect(layouts.host_size))));
  const gfx::Rect favicon(icon_layout->bounds.x() +
                              (icon_layout->bounds.width() -
                               gfx::kFaviconSize) / 2,
                          icon_layout->bounds.y(), gfx::kFaviconSize,
                          icon_layout->bounds.height());
  gfx::Rect& title_bounds = title_layout->bounds;
  title_bounds.set_x(title_bounds.x() + kTitleShift);
  title_bounds.set_width(std::max(0, title_bounds.width() - kTitleShift));

  const int plate_width = favicon.right() + kPlateGap - fill.x();
  const float slash_center =
      (favicon.right() + title_bounds.x()) / 2.0f - fill.x();
  button->SetSlashGeometry(plate_width, slash_center);
  layouts.child_layouts.emplace_back(
      button, true,
      gfx::Rect(fill.x(), fill.y(),
                std::max(plate_width, static_cast<int>(std::ceil(
                                          slash_center + SlashHalfSpan()))),
                fill.height()));

  // The home favicon takes the TabIcon's bounds and insets, see PinHomeIcon.
  const bool home = button->shows_home_icon();
  if (home_icon) {
    home_icon->SetIconInsets(icon->GetInsets());
    layouts.child_layouts.emplace_back(home_icon, home, icon_layout->bounds);
  }
  if (home) {
    icon_layout->visible = false;
  }

  const double lift = button->hover_value();
  title_bounds.Offset(0, -static_cast<int>(std::lround(kTitleLift * lift)));

  if (caption) {
    const int height = caption->GetPreferredSize().height();
    const int center =
        fill.CenterPoint().y() + kCaptionOffset +
        static_cast<int>(std::lround(kTitleLift * (1.0 - lift)));
    layouts.child_layouts.emplace_back(
        caption, lift > 0,
        gfx::Rect(title_bounds.x(), center - height / 2, title_bounds.width(),
                  height));
  }
}

}  // namespace zelium
