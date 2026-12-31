// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_views.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/tabs/zelium/workspace_prefs.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/shared/new_tab_button_menu_model.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_menu.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_internal.h"
#include "chrome/common/pref_names.h"
#include "chrome/grit/zelium_strings.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/ui_base_types.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_palette.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_icons.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/menu/menu_types.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"

namespace zelium::workspace_strip_internal {

namespace {

// Zen's sizes (zen-workspaces.css, vertical-tabs.css), in DIP.
constexpr int kHeaderPlateInset = 4;
constexpr int kHeaderIconSize = 16;
constexpr int kHeaderIconGap = 9;
constexpr int kHeaderFontSize = 13;
// Zen's "..." button in the header: its plate, which keeps the same distance
// to the top, the bottom and the end of the header's plate, and the dots on
// it.
constexpr int kActionsSize = 24;
constexpr int kActionsInset =
    (kHeaderHeight - 2 * kHeaderPlateInset - kActionsSize) / 2;
constexpr float kActionsDotGap = 5.0f;
constexpr float kActionsDotRadius = 1.4f;
// Between the name and the "...".
constexpr int kActionsGap = 4;
// Zen moves the header's name and turns its chevron over 100 ms.
constexpr base::TimeDelta kChevronDuration = base::Milliseconds(100);
constexpr int kLineInset = 4;

SkColor GetTextColor(const views::View& view) {
  const ui::ColorProvider* const provider = view.GetColorProvider();
  return provider ? provider->GetColor(kColorTabForegroundInactiveFrameActive)
                  : gfx::kPlaceholderColor;
}

gfx::FontList GetFont(int size, gfx::Font::Weight weight) {
  const gfx::FontList base;
  return base.DeriveWithSizeDelta(size - base.GetFontSize())
      .DeriveWithWeight(weight);
}

}  // namespace

void DisableSubpixelText(views::View* view) {
  if (auto* const label = views::AsViewClass<views::Label>(view)) {
    label->SetSubpixelRenderingEnabled(false);
  }
  for (views::View* const child : view->children()) {
    DisableSubpixelText(child);
  }
}

void FocusPage(TabStripModel* model) {
  if (content::WebContents* const contents =
          model ? model->GetActiveWebContents() : nullptr) {
    contents->Focus();
  }
}

// StripTextfield.

StripTextfield::StripTextfield() {
  RemoveHoverEffect();
}

StripTextfield::~StripTextfield() = default;

void StripTextfield::OnFocus() {
  views::Textfield::OnFocus();
  focused_at_ = base::TimeTicks::Now();
}

void StripTextfield::OnBlur() {
  views::Textfield::OnBlur();
  if (base::TimeTicks::Now() - focused_at_ < base::Milliseconds(500) &&
      refocus_count_ < 3) {
    ++refocus_count_;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&StripTextfield::Refocus,
                                  weak_factory_.GetWeakPtr()));
    return;
  }
  refocus_count_ = 0;
  OnLostFocus();
}

void StripTextfield::Refocus() {
  // A quick Tab or Shift+Tab can move focus to another control in the form.
  const auto* focused =
      GetFocusManager() ? GetFocusManager()->GetFocusedView() : nullptr;
  if (focused && parent() && views::IsViewClass<WorkspaceCreationForm>(parent()) &&
      parent()->Contains(focused)) {
    return;
  }
  if (GetWidget() && IsDrawn()) {
    RequestFocus();
  }
}

BEGIN_METADATA(StripTextfield)
END_METADATA

// NameField.

NameField::NameField(DoneCallback done, bool empty_clears)
    : done_(std::move(done)), empty_clears_(empty_clears) {
  set_controller(this);
  SetBorder(nullptr);
  SetBackgroundEnabled(false);
}

NameField::~NameField() = default;

void NameField::Finish(std::optional<std::u16string> name) {
  if (done_) {
    // The callback deletes this view.
    std::move(done_).Run(std::move(name));
  }
}

bool NameField::HandleKeyEvent(views::Textfield* sender,
                               const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  if (event.key_code() == ui::VKEY_RETURN) {
    std::u16string name = base::CollapseWhitespace(GetText(), false);
    base::TrimWhitespace(name, base::TRIM_ALL, &name);
    Finish(name.empty() && !empty_clears_ ? std::nullopt
                                          : std::make_optional(name));
    return true;
  }
  if (event.key_code() == ui::VKEY_ESCAPE) {
    Finish(std::nullopt);
    return true;
  }
  return false;
}

void NameField::OnLostFocus() {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&NameField::Finish,
                                weak_factory_.GetWeakPtr(), std::nullopt));
}

BEGIN_METADATA(NameField)
END_METADATA

// Zen's "..." at the end of a workspace's header, which shows while the
// pointer is on the header. A press opens the workspace's menu under it.
class WorkspaceActionsButton : public views::View {
  METADATA_HEADER(WorkspaceActionsButton, views::View)

 public:
  explicit WorkspaceActionsButton(base::RepeatingClosure pressed)
      : pressed_(std::move(pressed)) {}

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const SkColor text = GetTextColor(*this);
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (IsMouseHovered()) {
      // Concentric with the header's plate, in the corner style's shape.
      flags.setColor(SkColorSetA(text, 0x1A));
      const int plate_radius = GetTabRowCornerRadius();
      (plate_radius - kActionsInset >= 4
           ? views::SquircleRect::Concentric(bounds, plate_radius,
                                             kActionsInset)
           : views::SquircleRect(bounds, 4))
          .Draw(*canvas, flags);
    }
    flags.setColor(SkColorSetA(text, 0xCC));
    const gfx::PointF center = bounds.CenterPoint();
    for (int i = -1; i <= 1; ++i) {
      canvas->DrawCircle(
          gfx::PointF(center.x() + i * kActionsDotGap, center.y()),
          kActionsDotRadius, flags);
    }
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!event.IsOnlyLeftMouseButton()) {
      return false;
    }
    pressed_.Run();
    return true;
  }

  void OnMouseEntered(const ui::MouseEvent& event) override { SchedulePaint(); }
  void OnMouseExited(const ui::MouseEvent& event) override { SchedulePaint(); }

 private:
  base::RepeatingClosure pressed_;
};

BEGIN_METADATA(WorkspaceActionsButton)
END_METADATA

// WorkspaceHeader.

WorkspaceHeader::WorkspaceHeader(WorkspaceStrip* strip, std::string id)
    : AnimationDelegateViews(this), strip_(strip), id_(std::move(id)) {
  set_context_menu_controller(this);
  icon_ = AddChildView(std::make_unique<views::Label>());
  icon_->SetFontList(GetFont(kHeaderIconSize, gfx::Font::Weight::NORMAL));
  icon_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  // An emoji is wider than the font's size says; it must not elide.
  icon_->SetElideBehavior(gfx::NO_ELIDE);
  icon_->SetCanProcessEventsWithinSubtree(false);
  // The container's layer isn't opaque.
  icon_->SetSubpixelRenderingEnabled(false);
  name_ = AddChildView(std::make_unique<views::Label>());
  name_->SetFontList(GetFont(kHeaderFontSize, gfx::Font::Weight::SEMIBOLD));
  name_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  name_->SetElideBehavior(gfx::ELIDE_TAIL);
  name_->SetAutoColorReadabilityEnabled(false);
  name_->SetCanProcessEventsWithinSubtree(false);
  name_->SetSubpixelRenderingEnabled(false);
  actions_ = AddChildView(std::make_unique<WorkspaceActionsButton>(
      base::BindRepeating(&WorkspaceHeader::ShowActionsMenu,
                          base::Unretained(this))));
  actions_->SetVisible(false);
  SetNotifyEnterExitOnChild(true);
  for (gfx::SlideAnimation* animation : {&reveal_, &turn_}) {
    animation->SetSlideDuration(
        gfx::Animation::RichAnimationDuration(kChevronDuration));
    animation->SetTweenType(gfx::Tween::EASE_OUT);
  }
  // The name is less dim over glass, which the sidebar card may start or
  // stop being without a change of theme (docs/glass.md).
  zelium::SetOnGlassChanged(
      *this, base::BindRepeating(&WorkspaceHeader::UpdateColors,
                                 base::Unretained(this)));
}

WorkspaceHeader::~WorkspaceHeader() = default;

void WorkspaceHeader::Update(const Workspace& workspace, bool has_pins) {
  icon_->SetText(base::UTF8ToUTF16(workspace.icon));
  icon_->SetVisible(!workspace.icon.empty());
  name_->SetText(base::UTF8ToUTF16(workspace.name));
  SetTooltipText(base::UTF8ToUTF16(workspace.name));
  has_pins_ = has_pins;
  const bool collapsed = has_pins && workspace.pins_collapsed;
  if (collapsed != collapsed_ || !updated_) {
    collapsed_ = collapsed;
    Animate(turn_, collapsed);
  }
  UpdateReveal();
  updated_ = true;
  InvalidateLayout();
}

void WorkspaceHeader::StartRename() {
  if (field_) {
    return;
  }
  field_ = AddChildView(std::make_unique<NameField>(base::BindOnce(
      &WorkspaceHeader::OnRenamed, weak_factory_.GetWeakPtr())));
  field_->SetFontList(name_->font_list());
  field_->SetText(name_->GetText());
  field_->SetColor(GetTextColor(*this));
  name_->SetVisible(false);
  UpdateReveal();
  DeprecatedLayoutImmediately();
  field_->RequestFocus();
  field_->SelectAll(false);
}

void WorkspaceHeader::set_menu_open(bool open) {
  menu_open_ = open;
  if (!open) {
    // The menu held the mouse, so no exit came if the pointer left, and the
    // cursor position the views see is stale. The next enter brings the
    // hover back.
    hovered_ = false;
  }
  UpdateReveal();
  SchedulePaint();
}

void WorkspaceHeader::Layout(PassKey) {
  const int x = GetTabRowContentsInsets().left();
  int name_x = x;
  if (icon_->GetVisible()) {
    icon_->SetBoundsRect(GetIconBounds());
    name_x = x + kHeaderIconSize + kHeaderIconGap;
  } else {
    // Without an icon the name moves aside for the chevron.
    name_x = x + static_cast<int>(std::lround(
                     reveal_.GetCurrentValue() *
                     (kHeaderIconSize + kHeaderIconGap)));
  }
  int name_end = width() - x;
  if (actions_->GetVisible()) {
    actions_->SetBounds(width() - kActionsInset - kActionsSize,
                        (height() - kActionsSize) / 2, kActionsSize,
                        kActionsSize);
    name_end = std::min(name_end, actions_->x() - kActionsGap);
  }
  const gfx::Rect name_bounds(name_x, 0, std::max(0, name_end - name_x),
                              height());
  name_->SetBoundsRect(name_bounds);
  if (field_) {
    field_->SetBoundsRect(name_bounds);
  }
}

void WorkspaceHeader::OnThemeChanged() {
  views::View::OnThemeChanged();
  UpdateColors();
}

void WorkspaceHeader::OnPaint(gfx::Canvas* canvas) {
  if (hovered_ || menu_open_) {
    gfx::RectF plate(GetLocalBounds());
    plate.Inset(gfx::InsetsF::VH(kHeaderPlateInset, 0));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(GetTextColor(*this), 0x12));
    views::DrawSquircleRect(*canvas, plate, GetTabRowCornerRadius(), flags);
  }
  PaintChevron(canvas);
}

void WorkspaceHeader::OnMouseEntered(const ui::MouseEvent& event) {
  hovered_ = true;
  UpdateReveal();
  SchedulePaint();
}

void WorkspaceHeader::OnMouseExited(const ui::MouseEvent& event) {
  hovered_ = false;
  UpdateReveal();
  SchedulePaint();
}

bool WorkspaceHeader::OnMousePressed(const ui::MouseEvent& event) {
  if (!event.IsOnlyLeftMouseButton() || field_) {
    return false;
  }
  // Zen renames on a double click only when a click doesn't collapse.
  rename_on_release_ = !has_pins_ && event.GetClickCount() == 2;
  return true;
}

void WorkspaceHeader::OnMouseReleased(const ui::MouseEvent& event) {
  const bool rename = std::exchange(rename_on_release_, false);
  if (!event.IsLeftMouseButton() || !HitTestPoint(event.location())) {
    return;
  }
  if (has_pins_) {
    strip_->TogglePins(id_);
    return;
  }
  if (rename) {
    // After the release, which would otherwise take the focus from the field.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WorkspaceHeader::StartRename,
                                  weak_factory_.GetWeakPtr()));
  }
}

void WorkspaceHeader::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  set_menu_open(true);
  strip_->ShowMenu(id_, this, point, source_type, /*from_header=*/true);
  set_menu_open(false);
}

void WorkspaceHeader::AnimationProgressed(const gfx::Animation* animation) {
  if (animation == &reveal_) {
    UpdateColors();
    // The chevron fades over the icon in its existing slot. Only a header
    // without an icon moves the name to make room for it.
    if (!icon_->GetVisible()) {
      InvalidateLayout();
    }
  }
  SchedulePaint();
}

gfx::Rect WorkspaceHeader::GetIconBounds() const {
  const int x = GetTabRowContentsInsets().left();
  return gfx::Rect(x - 4, (height() - kHeaderIconSize - 8) / 2 + 1,
                   kHeaderIconSize + 8, kHeaderIconSize + 8);
}

void WorkspaceHeader::Animate(gfx::SlideAnimation& animation, bool shown) {
  if (!updated_ || !gfx::Animation::ShouldRenderRichAnimation()) {
    animation.Reset(shown ? 1 : 0);
    AnimationProgressed(&animation);
  } else if (shown) {
    animation.Show();
  } else {
    animation.Hide();
  }
}

void WorkspaceHeader::UpdateReveal() {
  const bool hovered = hovered_ || menu_open_;
  Animate(reveal_, has_pins_ && !field_ && (hovered || collapsed_));
  const bool actions = hovered && !field_;
  if (actions != actions_->GetVisible()) {
    actions_->SetVisible(actions);
    InvalidateLayout();
  }
}

void WorkspaceHeader::UpdateColors() {
  const SkColor text = GetTextColor(*this);
  // Zen dims the name to 70 %, less over glass (docs/glass.md). The chevron
  // takes the icon's place.
  name_->SetEnabledColor(SkColorSetA(
      text, base::ClampRound<U8CPU>(
                zelium::GetMutedOpacity(*this, 0.7f) * SK_AlphaOPAQUE)));
  icon_->SetEnabledColor(SkColorSetA(
      text, static_cast<U8CPU>(0xCC * (1.0 - reveal_.GetCurrentValue()))));
}

void WorkspaceHeader::PaintChevron(gfx::Canvas* canvas) {
  const double reveal = reveal_.GetCurrentValue();
  if (reveal <= 0) {
    return;
  }
  const gfx::RectF bounds(GetMirroredRect(GetIconBounds()));
  const gfx::PointF center = bounds.CenterPoint();
  const float side = base::i18n::IsRTL() ? -1.0f : 1.0f;
  cc::PaintCanvas* const paint_canvas = canvas->sk_canvas();
  paint_canvas->save();
  paint_canvas->translate(center.x(), center.y());
  paint_canvas->rotate(side * 90.0f *
                       static_cast<float>(1.0 - turn_.GetCurrentValue()));
  SkPathBuilder path;
  path.moveTo(side * -1.75f, -3.5f);
  path.lineTo(side * 1.75f, 0);
  path.lineTo(side * -1.75f, 3.5f);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetA(GetTextColor(*this),
                             static_cast<U8CPU>(0xCC * reveal)));
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1.5f);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
  paint_canvas->drawPath(path.detach(), flags);
  paint_canvas->restore();
}

void WorkspaceHeader::ShowActionsMenu() {
  gfx::Point point = actions_->GetLocalBounds().bottom_left();
  views::View::ConvertPointToScreen(actions_, &point);
  set_menu_open(true);
  strip_->ShowMenu(id_, this, point, ui::mojom::MenuSourceType::kMouse,
                   /*from_header=*/true);
  set_menu_open(false);
}

void WorkspaceHeader::OnRenamed(std::optional<std::u16string> name) {
  // The field may be in its own key handler: it goes after this task.
  if (field_) {
    // Hiding the focused field would hand the focus to the next button.
    if (field_->HasFocus()) {
      FocusPage(strip_->tab_strip_model());
    }
    field_->SetVisible(false);
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<WorkspaceHeader> header,
                          views::View* field) {
                         if (header && field->parent() == header.get()) {
                           header->RemoveChildViewT(field);
                         }
                       },
                       weak_factory_.GetWeakPtr(), field_.get()));
    field_ = nullptr;
  }
  name_->SetVisible(true);
  UpdateReveal();
  if (name && strip_->model()) {
    if (PrefService* const prefs =
            strip_->tab_strip_model()->profile()->GetPrefs()) {
      RenameWorkspace(*prefs, id_, base::UTF16ToUTF8(*name));
    }
  }
  InvalidateLayout();
}

BEGIN_METADATA(WorkspaceHeader)
END_METADATA

// The "New Tab" row's menu: Chromium's, then where the row is, over the tabs
// or under them, and Hide, which the New tab switch of the side panel's
// toolbar list undoes (docs/workspaces.md).
class NewTabRowMenuModel : public NewTabButtonMenuModel {
 public:
  NewTabRowMenuModel(BrowserWindowInterface* browser, PrefService* prefs)
      : NewTabButtonMenuModel(browser), prefs_(prefs) {
    AddSeparator(ui::NORMAL_SEPARATOR);
    AddRadioItemWithStringId(kAtTop, IDS_ZELIUM_NEW_TAB_AT_TOP, kPlaceGroup);
    AddRadioItemWithStringId(kAtBottom, IDS_ZELIUM_NEW_TAB_AT_BOTTOM,
                             kPlaceGroup);
    AddItemWithStringIdAndIcon(kHide, IDS_ZELIUM_NEW_TAB_HIDE,
                               views::GetMenuIcon(views::MenuIcon::kEyeOff));
    // Lucide icons, as every menu's items have; the items above take their
    // commands' (docs/menus.md).
    SetIcon(*GetIndexOfCommandId(kAtTop),
            views::GetMenuIcon(views::MenuIcon::kArrowUpToLine));
    SetIcon(*GetIndexOfCommandId(kAtBottom),
            views::GetMenuIcon(views::MenuIcon::kArrowDownToLine));
  }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdChecked(int command_id) const override {
    const bool at_bottom = prefs_->GetBoolean(kNewTabAtBottomPref);
    return command_id == (at_bottom ? kAtBottom : kAtTop);
  }
  void ExecuteCommand(int command_id, int event_flags) override {
    switch (command_id) {
      case kAtTop:
      case kAtBottom:
        prefs_->SetBoolean(kNewTabAtBottomPref, command_id == kAtBottom);
        return;
      case kHide:
        prefs_->SetBoolean(prefs::kShowDynamicNewTabButton, false);
        return;
      default:
        NewTabButtonMenuModel::ExecuteCommand(command_id, event_flags);
    }
  }

 private:
  // Far from Chromium's command ids, which the menu's other items have.
  static constexpr int kAtTop = 1;
  static constexpr int kAtBottom = 2;
  static constexpr int kHide = 3;
  static constexpr int kPlaceGroup = 0;

  const raw_ptr<PrefService> prefs_;
};

// WorkspaceNewTabRow.

WorkspaceNewTabRow::WorkspaceNewTabRow(BrowserWindowInterface* browser,
                                       PrefService* prefs)
    : VerticalNewTabButton(browser), browser_(browser), prefs_(prefs) {}

WorkspaceNewTabRow::~WorkspaceNewTabRow() = default;

void WorkspaceNewTabRow::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  // The last menu's runner goes before the model it was made with.
  menu_runner_.reset();
  menu_model_ = std::make_unique<NewTabRowMenuModel>(browser_, prefs_);
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_model_.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  menu_runner_->RunMenuAt(source->GetWidget(), nullptr,
                          gfx::Rect(point, gfx::Size()),
                          views::MenuAnchorPosition::kTopLeft, source_type);
}

BEGIN_METADATA(WorkspaceNewTabRow)
END_METADATA

// WorkspaceLine.

void WorkspaceLine::OnPaint(gfx::Canvas* canvas) {
  canvas->FillRect(gfx::Rect(kLineInset, height() / 2,
                             std::max(0, width() - kLineInset), 1),
                   SkColorSetA(GetTextColor(*this), 0x1A));
}

BEGIN_METADATA(WorkspaceLine)
END_METADATA

// WorkspaceCreationForm.

WorkspaceCreationForm::WorkspaceCreationForm(WorkspaceStrip* strip,
                                             std::string id)
    : strip_(strip), id_(std::move(id)) {
  title_ = AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_CREATE_TITLE)));
  title_->SetFontList(GetFont(16, gfx::Font::Weight::SEMIBOLD));
  title_->SetHorizontalAlignment(gfx::ALIGN_TO_HEAD);
  title_->SetMultiLine(true);
  title_->SetAllowCharacterBreak(true);
  title_->SetAutoColorReadabilityEnabled(false);

  icon_ = AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(&WorkspaceCreationForm::OnIcon,
                          base::Unretained(this)),
      u"+"));
  icon_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  icon_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_CHANGE_ICON));
  icon_->SetBackground(views::CreateSquircleBackground(
      ui::kColorButtonBackgroundTonal, 8));
  icon_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
  icon_->SetEnabledTextColors(ui::kColorButtonForegroundTonal);
  icon_->SetInstallFocusRingOnFocus(true);

  name_ = AddChildView(std::make_unique<StripTextfield>());
  name_->set_controller(this);
  // Keep the textfield's own border and focus ring, even on a narrow strip.
  name_->SetMinimumWidthInChars(0);
  const auto placeholder =
      l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_NAME_PLACEHOLDER);
  name_->SetPlaceholderText(placeholder);
  name_->GetViewAccessibility().SetName(placeholder);

  cancel_ = AddChildView(std::make_unique<views::MdTextButton>(
      base::BindRepeating(&WorkspaceCreationForm::OnCancel,
                          base::Unretained(this)),
      l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_CANCEL)));
  cancel_->SetStyle(ui::ButtonStyle::kText);
  cancel_->SetBgColorOverride(SK_ColorTRANSPARENT);
  cancel_->SetCornerRadius(GetTabRowCornerRadius());
  cancel_->SetMinSize(gfx::Size());
  cancel_->SetCustomPadding(gfx::Insets::VH(4, 8));

  create_ = AddChildView(std::make_unique<views::MdTextButton>(
      base::BindRepeating(&WorkspaceCreationForm::OnCreate,
                          base::Unretained(this)),
      l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_CREATE_BUTTON)));
  create_->SetEnabled(false);
  create_->SetStyle(ui::ButtonStyle::kProminent);
  create_->SetCornerRadius(GetTabRowCornerRadius());
  DisableSubpixelText(this);
}

WorkspaceCreationForm::~WorkspaceCreationForm() = default;

void WorkspaceCreationForm::UpdateIcon(const std::string& icon) {
  icon_->SetText(icon.empty() ? u"+" : base::UTF8ToUTF16(icon));
  icon_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_CHANGE_ICON));
}

void WorkspaceCreationForm::Focus() {
  if (!IsDrawn() || name_->bounds().IsEmpty()) {
    focus_pending_ = true;
    return;
  }
  focus_pending_ = false;
  name_->RequestFocus();
}

void WorkspaceCreationForm::FocusIfPending() {
  if (focus_pending_) {
    Focus();
  }
}

void WorkspaceCreationForm::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  if (focus_pending_) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WorkspaceCreationForm::FocusIfPending,
                                  weak_factory_.GetWeakPtr()));
  }
}

struct WorkspaceCreationForm::CardLayout {
  gfx::Rect title;
  gfx::Rect icon;
  gfx::Rect name;
  gfx::Rect create;
  gfx::Rect cancel;
  int height;
};

WorkspaceCreationForm::CardLayout WorkspaceCreationForm::MeasureCard(
    int width) const {
  constexpr int kGap = 8;
  constexpr int kSectionGap = 14;
  const int inset = width < 180 ? 8 : 12;
  const int inner = std::max(0, width - 2 * inset);
  const int field = std::max(34, name_->GetPreferredSize().height());
  const gfx::Size create = create_->GetPreferredSize();
  const gfx::Size cancel = cancel_->GetPreferredSize();
  const int button = std::max(create.height(), cancel.height());
  const bool stack = create.width() + kGap + cancel.width() > inner;

  CardLayout card;
  card.title = gfx::Rect(inset, inset, inner, title_->GetHeightForWidth(inner));
  int y = card.title.bottom() + kSectionGap;
  card.icon = gfx::Rect(inset, y, field, field);
  card.name = gfx::Rect(card.icon.right() + kGap, y,
                        std::max(0, inner - field - kGap), field);
  y = card.name.bottom() + kSectionGap;
  if (stack) {
    card.cancel = gfx::Rect(inset, y, inner, button);
    card.create = gfx::Rect(inset, card.cancel.bottom() + kGap, inner, button);
  } else {
    card.cancel = gfx::Rect(inset, y, cancel.width(), button);
    card.create = gfx::Rect(card.cancel.right() + kGap, y,
                            inner - cancel.width() - kGap, button);
  }
  card.height = card.create.bottom() + inset;
  return card;
}

int WorkspaceCreationForm::CardHeight(int width) const {
  return MeasureCard(width).height;
}

void WorkspaceCreationForm::Layout(PassKey) {
  const CardLayout card = MeasureCard(width());
  title_->SetBoundsRect(card.title);
  icon_->SetBoundsRect(card.icon);
  name_->SetBoundsRect(card.name);
  create_->SetBoundsRect(card.create);
  cancel_->SetBoundsRect(card.cancel);
}

void WorkspaceCreationForm::OnThemeChanged() {
  views::View::OnThemeChanged();
  constexpr int kCardRadius = 14;
  const auto* colors = GetColorProvider();
  SetBackground(views::CreateSquircleBackground(
      SkColorSetA(colors->GetColor(ui::kColorMenuBackground), SK_AlphaOPAQUE),
      kCardRadius));
  SetBorder(views::CreateSquircleBorder(1, kCardRadius, ui::kColorMenuBorder));
  title_->SetEnabledColor(ui::kColorMenuItemForeground);
}

void WorkspaceCreationForm::ContentsChanged(
    views::Textfield* sender,
    const std::u16string& new_contents) {
  create_->SetEnabled(!GetName().empty());
}

bool WorkspaceCreationForm::HandleKeyEvent(views::Textfield* sender,
                                           const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  if (event.key_code() == ui::VKEY_RETURN) {
    if (create_->GetEnabled()) {
      // After this handler: the form goes away with the creation.
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&WorkspaceCreationForm::OnCreate,
                                    weak_factory_.GetWeakPtr()));
    }
    return true;
  }
  return OnKeyPressed(event);
}

bool WorkspaceCreationForm::OnKeyPressed(const ui::KeyEvent& event) {
  // Escape works from both the text field and the buttons.
  if (event.key_code() == ui::VKEY_ESCAPE) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WorkspaceCreationForm::OnCancel,
                                  weak_factory_.GetWeakPtr()));
    return true;
  }
  return views::View::OnKeyPressed(event);
}

std::u16string WorkspaceCreationForm::GetName() const {
  std::u16string name = base::CollapseWhitespace(name_->GetText(), false);
  base::TrimWhitespace(name, base::TRIM_ALL, &name);
  return name;
}

void WorkspaceCreationForm::OnCreate() {
  const std::u16string name = GetName();
  if (!name.empty()) {
    strip_->FinishCreation(name);
  }
}

void WorkspaceCreationForm::OnCancel() {
  strip_->CancelCreation(/*switch_back=*/true);
}

void WorkspaceCreationForm::OnIcon() {
  if (strip_->model()) {
    ShowWorkspaceIconPicker(*strip_->model(), id_, icon_);
  }
}

BEGIN_METADATA(WorkspaceCreationForm)
END_METADATA

}  // namespace zelium::workspace_strip_internal
