// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"

#include <algorithm>
#include <map>
#include <cmath>
#include <optional>
#include <set>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/single_thread_task_runner.h"
#include "base/strings/utf_string_conversions.h"
#include "components/prefs/pref_member.h"
#include "components/prefs/pref_service.h"
#include "chrome/browser/profiles/profile.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/tabs/zelium/workspace_prefs.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"
#include "chrome/grit/zelium_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/view.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

// Zen's switcher (zen-workspaces.css, ZenSpaceManager.mjs), in DIP.
constexpr int kButtonSize = 30;
constexpr int kButtonMinWidth = 15;
constexpr int kButtonGap = 3;
constexpr int kButtonRadius = 8;
constexpr int kDotSize = 8;
constexpr int kEmojiSize = 12;
// The plus is as large as the strip's other buttons, kToolbarButtonHeight
// (WorkspaceCreateButton); its bars are this long.
constexpr int kPlusBar = 12;

SkColor GetTextColor(const views::View& view) {
  const ui::ColorProvider* const provider = view.GetColorProvider();
  return provider ? provider->GetColor(kColorTabForegroundInactiveFrameActive)
                  : SK_ColorGRAY;
}

// Zen's --zen-toolbar-element-bg: the text colour at 15 % on a dark strip,
// 8 % on a light one.
SkColor GetPlateColor(SkColor text) {
  return SkColorSetA(text, color_utils::IsDark(text) ? 0x14 : 0x26);
}

// The dots. A dot dragged sideways moves the workspace in the list, as a tab
// dragged in the strip moves: the dot follows the pointer, the others slide
// aside to the places they will have, and on release every dot glides to its
// place in the new order.
class WorkspaceSwitcher : public views::View, public WorkspaceModel::Observer {
  METADATA_HEADER(WorkspaceSwitcher, views::View)

 public:
  explicit WorkspaceSwitcher(TabStripModel* model) : tab_strip_model_(model) {
    // In a row of the strip's toolbar the dots narrow rather than go when
    // the row is short of room (docs/toolbar-zones.md), and narrow first:
    // the row's buttons, even forward that gives way before the others, get
    // their room before the dots get more than their least. The foot of
    // their own gives them their width itself.
    SetProperty(views::kFlexBehaviorKey,
                views::FlexSpecification(
                    views::MinimumFlexSizeRule::kScaleToMinimum,
                    views::MaximumFlexSizeRule::kPreferred)
                    .WithOrder(100));
    UpdateVisibility();
    if (WorkspaceModel* const workspaces = WorkspaceModel::ForModel(model)) {
      Attach(workspaces);
    } else {
      created_subscription_ =
          WorkspaceModel::RegisterCreatedCallback(base::BindRepeating(
              &WorkspaceSwitcher::OnModelCreated, base::Unretained(this)));
    }
    All().insert(this);
  }
  WorkspaceSwitcher(const WorkspaceSwitcher&) = delete;
  WorkspaceSwitcher& operator=(const WorkspaceSwitcher&) = delete;
  ~WorkspaceSwitcher() override {
    All().erase(this);
    if (model_) {
      model_->RemoveObserver(this);
    }
  }

  // Every switcher of every window.
  static std::set<WorkspaceSwitcher*>& All() {
    static base::NoDestructor<std::set<WorkspaceSwitcher*>> switchers;
    return *switchers;
  }

  const TabStripModel* tab_strip_model() const { return tab_strip_model_; }

  // Whether the dots show in their window.
  bool IsShown() const { return model_ && GetWidget() && IsDrawn(); }

  // During a tab drag, which holds the mouse: the dot at `point_in_screen`
  // shows as hovered, and its workspace is returned.
  std::optional<std::string> HoverInDrag(const gfx::Point& point_in_screen) {
    std::optional<int> index;
    if (IsShown() && !drag_) {
      gfx::Point point = point_in_screen;
      ConvertPointFromScreen(this, &point);
      index = GetIndexAt(point);
    }
    SetHovered(index.value_or(-1));
    if (!index) {
      return std::nullopt;
    }
    return model_->workspaces()[*index].id;
  }

  // The tab drag that hovered a dot ended.
  void EndHoverInDrag() {
    if (!drag_) {
      SetHovered(-1);
    }
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int count = GetCount();
    if (count < 2) {
      return gfx::Size();
    }
    return gfx::Size(count * kButtonSize + (count - 1) * kButtonGap,
                     kButtonSize);
  }

  // Zen's buttons narrow down to half their width, see GetButtonWidth().
  gfx::Size GetMinimumSize() const override {
    const int count = GetCount();
    if (count < 2) {
      return gfx::Size();
    }
    return gfx::Size(count * kButtonMinWidth + (count - 1) * kButtonGap,
                     kButtonSize);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const int count = GetCount();
    if (count < 2) {
      return;
    }
    const SkColor text = GetTextColor(*this);
    const std::string& active = model_->active_id();
    // The dragged dot goes last, over the others.
    std::optional<int> dragged;
    for (int i = 0; i < count; ++i) {
      const Workspace& workspace = model_->workspaces()[i];
      if (drag_ && workspace.id == drag_->id) {
        dragged = i;
        continue;
      }
      PaintDot(canvas, workspace, GetPaintedX(workspace.id, i),
               workspace.id == active, i == hovered_, text);
    }
    if (dragged) {
      const Workspace& workspace = model_->workspaces()[*dragged];
      PaintDot(canvas, workspace, GetDraggedX(), /*active=*/true,
               /*hovered=*/true, text);
    }
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    pressed_ = GetIndexAt(event.location());
    if (pressed_ && event.IsOnlyLeftMouseButton()) {
      press_x_ = event.x();
      grab_offset_ = GetLogicalX(event.x()) - GetSlotX(*pressed_);
    }
    return pressed_.has_value();
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!model_ || !pressed_ || !event.IsOnlyLeftMouseButton()) {
      return false;
    }
    if (!drag_) {
      if (!ExceededDragThreshold(gfx::Vector2d(event.x() - press_x_, 0))) {
        return true;
      }
      drag_ = Drag{model_->workspaces()[*pressed_].id, *pressed_, *pressed_};
      // The others glide from where they stand.
      for (int i = 0; i < GetCount(); ++i) {
        glide_x_.try_emplace(model_->workspaces()[i].id, GetSlotX(i));
      }
      SetHovered(-1);
      SetTooltipText(std::u16string());
    }
    drag_->pointer_x = GetLogicalX(event.x());
    drag_->target = GetDropIndex();
    StartGliding();
    SchedulePaint();
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (drag_) {
      EndDrag(/*drop=*/true);
      pressed_.reset();
      return;
    }
    const std::optional<int> index = GetIndexAt(event.location());
    if (!model_ || !index || index != pressed_) {
      return;
    }
    pressed_.reset();
    const Workspace& workspace = model_->workspaces()[*index];
    if (event.IsOnlyRightMouseButton()) {
      gfx::Point point = GetCellBounds(*index).bottom_left();
      ConvertPointToScreen(this, &point);
      ShowWorkspaceMenuInStrip(tab_strip_model_, workspace.id, this, point);
      return;
    }
    if (event.IsOnlyLeftMouseButton()) {
      model_->Activate(workspace.id);
    }
  }

  // Also when the toolbar's drag takes the dots away from under the pointer
  // (docs/toolbar-zones.md): no dot stays hovered.
  void OnMouseCaptureLost() override {
    if (drag_) {
      EndDrag(/*drop=*/false);
    }
    pressed_.reset();
    SetHovered(-1);
  }

  void OnMouseMoved(const ui::MouseEvent& event) override {
    if (!drag_) {
      SetHovered(GetIndexAt(event.location()).value_or(-1));
    }
  }
  void OnMouseExited(const ui::MouseEvent& event) override { SetHovered(-1); }

  // WorkspaceModel::Observer:
  void OnWorkspacesChanged() override {
    if (drag_ && !model_->Find(drag_->id)) {
      drag_.reset();
    }
    UpdateVisibility();
    PreferredSizeChanged();
    StartGliding();
    SchedulePaint();
  }
  void OnActiveWorkspaceChanged(const std::string& from,
                                const std::string& to,
                                int direction) override {
    SchedulePaint();
  }

 private:
  struct Drag {
    std::string id;
    int from = 0;
    // Where the dot would land, an index into the list without it.
    int target = 0;
    // The pointer, left to right whatever the text direction.
    int pointer_x = 0;
  };

  void OnModelCreated(WorkspaceModel* workspaces) {
    if (workspaces->model() == tab_strip_model_) {
      Attach(workspaces);
      created_subscription_ = {};
    }
  }

  void Attach(WorkspaceModel* workspaces) {
    model_ = workspaces->GetWeakPtr();
    workspaces->AddObserver(this);
    UpdateVisibility();
    PreferredSizeChanged();
    SchedulePaint();
  }

  // With one workspace there are no dots, and no room is kept for them: a
  // row has no gap where they would be.
  void UpdateVisibility() { SetVisible(GetCount() >= 2); }

  int GetCount() const {
    return model_ ? static_cast<int>(model_->workspaces().size()) : 0;
  }

  // Zen's buttons narrow when they don't fit, down to half their width.
  int GetButtonWidth() const {
    const int count = std::max(1, GetCount());
    return std::clamp((width() - kButtonGap * (count - 1)) / count,
                      kButtonMinWidth, kButtonSize);
  }

  // Where the dot at `slot` starts along x, left to right.
  int GetSlotX(int slot) const {
    const int count = GetCount();
    const int button = GetButtonWidth();
    const int total = count * button + (count - 1) * kButtonGap;
    return (width() - total) / 2 + slot * (button + kButtonGap);
  }

  // `x` of an event, left to right whatever the text direction.
  int GetLogicalX(int x) const { return GetMirroredXInView(x); }

  // The slot the dot at list `index` goes to: during a drag the others close
  // the dragged dot's place and open one at the target.
  int GetTargetSlot(int index) const {
    if (!drag_) {
      return index;
    }
    int slot = index > drag_->from ? index - 1 : index;
    if (slot >= drag_->target) {
      ++slot;
    }
    return slot;
  }

  int GetDraggedX() const {
    const int max_x = GetSlotX(GetCount() - 1);
    return std::clamp(drag_->pointer_x - grab_offset_, GetSlotX(0), max_x);
  }

  int GetDropIndex() const {
    const int pitch = GetButtonWidth() + kButtonGap;
    const int index = static_cast<int>(
        std::lround(static_cast<float>(GetDraggedX() - GetSlotX(0)) / pitch));
    return std::clamp(index, 0, GetCount() - 1);
  }

  float GetPaintedX(const std::string& id, int index) const {
    auto it = glide_x_.find(id);
    return it == glide_x_.end() ? GetSlotX(GetTargetSlot(index)) : it->second;
  }

  // Moves every dot a step towards its slot on each frame, and the dropped
  // one from where the pointer left it.
  void StartGliding() {
    if (!glide_timer_.IsRunning()) {
      last_glide_ = base::TimeTicks::Now();
      glide_timer_.Start(FROM_HERE, base::Hertz(60), this,
                         &WorkspaceSwitcher::Glide);
    }
  }

  void Glide() {
    const base::TimeTicks now = base::TimeTicks::Now();
    // Tab rows slide by on a spring of about this time constant.
    const float step =
        1.0f - std::exp(-static_cast<float>((now - last_glide_).InSecondsF()) /
                        0.045f);
    last_glide_ = now;
    bool moving = false;
    for (int i = 0; i < GetCount(); ++i) {
      const std::string& id = model_->workspaces()[i].id;
      if (drag_ && id == drag_->id) {
        glide_x_[id] = GetDraggedX();
        continue;
      }
      const float target = GetSlotX(GetTargetSlot(i));
      auto [it, inserted] = glide_x_.try_emplace(id, target);
      it->second += (target - it->second) * step;
      if (std::abs(target - it->second) < 0.5f) {
        it->second = target;
      } else {
        moving = true;
      }
    }
    SchedulePaint();
    if (!moving && !drag_) {
      glide_timer_.Stop();
      glide_x_.clear();
    }
  }

  void EndDrag(bool drop) {
    const Drag drag = *drag_;
    drag_.reset();
    // The dot glides on from where it was dropped.
    glide_x_[drag.id] = std::clamp(drag.pointer_x - grab_offset_, GetSlotX(0),
                                   GetSlotX(GetCount() - 1));
    if (drop && drag.target != drag.from && model_) {
      MoveWorkspace(*tab_strip_model_->profile()->GetPrefs(), drag.id,
                    drag.target);
    }
    StartGliding();
    SchedulePaint();
  }

  void PaintDot(gfx::Canvas* canvas,
                const Workspace& workspace,
                float x,
                bool active,
                bool hovered,
                SkColor text) {
    const int button = GetButtonWidth();
    const gfx::RectF cell(
        GetMirroredXWithWidthInView(static_cast<int>(std::lround(x)), button),
        (height() - kButtonSize) / 2, button, kButtonSize);
    if (active || hovered) {
      cc::PaintFlags plate;
      plate.setAntiAlias(true);
      plate.setColor(GetPlateColor(text));
      views::DrawSquircleRect(*canvas, cell, kButtonRadius, plate);
    }
    // Zen shows the others at 70 %, the one shown and the hovered whole.
    const float opacity = active || hovered ? 1.0f : 0.7f;
    if (workspace.icon.empty()) {
      cc::PaintFlags dot;
      dot.setAntiAlias(true);
      dot.setColor(SkColorSetA(text, static_cast<U8CPU>(0x66 * opacity)));
      canvas->DrawCircle(cell.CenterPoint(), kDotSize / 2.0f, dot);
      return;
    }
    canvas->SaveLayerAlpha(static_cast<uint8_t>(255 * opacity));
    canvas->DrawStringRectWithFlags(
        base::UTF8ToUTF16(workspace.icon), GetEmojiFont(), text,
        gfx::ToEnclosingRect(cell), gfx::Canvas::TEXT_ALIGN_CENTER);
    canvas->Restore();
  }

  gfx::Rect GetCellBounds(int index) const {
    return GetMirroredRect(gfx::Rect(GetSlotX(index),
                                     (height() - kButtonSize) / 2,
                                     GetButtonWidth(), kButtonSize));
  }

  std::optional<int> GetIndexAt(const gfx::Point& point) const {
    for (int i = 0; i < GetCount(); ++i) {
      if (GetCellBounds(i).Contains(point)) {
        return i;
      }
    }
    return std::nullopt;
  }

  void SetHovered(int index) {
    if (index != hovered_) {
      hovered_ = index;
      // The hovered workspace's name is the tooltip.
      SetTooltipText(model_ && index >= 0 && index < GetCount()
                         ? base::UTF8ToUTF16(model_->workspaces()[index].name)
                         : std::u16string());
      SchedulePaint();
    }
  }

  static gfx::FontList GetEmojiFont() {
    const gfx::FontList base;
    return base.DeriveWithSizeDelta(kEmojiSize - base.GetFontSize());
  }

  const raw_ptr<TabStripModel> tab_strip_model_;
  base::WeakPtr<WorkspaceModel> model_;
  base::CallbackListSubscription created_subscription_;
  int hovered_ = -1;
  std::optional<int> pressed_;
  int press_x_ = 0;
  // From the dragged dot's start to the pointer, left to right.
  int grab_offset_ = 0;
  std::optional<Drag> drag_;
  // Where dots that haven't reached their slot are, left to right.
  std::map<std::string, float> glide_x_;
  base::RepeatingTimer glide_timer_;
  base::TimeTicks last_glide_;
};

BEGIN_METADATA(WorkspaceSwitcher)
END_METADATA

// The plus beside the dots: two bars, Zen's "+" button.
class WorkspaceCreateButton : public views::View {
  METADATA_HEADER(WorkspaceCreateButton, views::View)

 public:
  explicit WorkspaceCreateButton(TabStripModel* model)
      : tab_strip_model_(model) {
    SetTooltipText(l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_CREATE));
    // The user hides it with the Create Space switch of the side panel's
    // toolbar list.
    if (model && model->profile()) {
      shown_.Init(kShowWorkspaceCreatePref, model->profile()->GetPrefs(),
                  base::BindRepeating(&WorkspaceCreateButton::UpdateVisibility,
                                      base::Unretained(this)));
    }
    UpdateVisibility();
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    // As large as the toolbar's buttons it sits among in the foot, which
    // are larger with spacious density.
    const int size = GetLayoutConstant(LayoutConstant::kToolbarButtonHeight);
    return gfx::Size(size, size);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const SkColor text = GetTextColor(*this);
    const gfx::RectF bounds(GetLocalBounds());
    if (IsMouseHovered()) {
      cc::PaintFlags plate;
      plate.setAntiAlias(true);
      plate.setColor(GetPlateColor(text));
      views::DrawSquircleRect(*canvas, bounds, kButtonRadius, plate);
    }
    cc::PaintFlags bar;
    bar.setAntiAlias(true);
    bar.setColor(SkColorSetA(text, 0xCC));
    const gfx::PointF center = bounds.CenterPoint();
    constexpr float kThickness = 1.5f;
    canvas->DrawRoundRect(
        gfx::RectF(center.x() - kPlusBar / 2.0f, center.y() - kThickness / 2,
                   kPlusBar, kThickness),
        1, bar);
    canvas->DrawRoundRect(
        gfx::RectF(center.x() - kThickness / 2, center.y() - kPlusBar / 2.0f,
                   kThickness, kPlusBar),
        1, bar);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    return event.IsOnlyLeftMouseButton();
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (event.IsOnlyLeftMouseButton() && HitTestPoint(event.location())) {
      CreateWorkspaceInStrip(tab_strip_model_);
    }
  }
  void OnMouseEntered(const ui::MouseEvent& event) override { SchedulePaint(); }
  void OnMouseExited(const ui::MouseEvent& event) override { SchedulePaint(); }

 private:
  // On until the pref is there.
  void UpdateVisibility() { SetVisible(!shown_.prefs() || shown_.GetValue()); }

  const raw_ptr<TabStripModel> tab_strip_model_;
  BooleanPrefMember shown_;
};

BEGIN_METADATA(WorkspaceCreateButton)
END_METADATA

// The strip's foot while the toolbar is on top of the window and so has no
// foot of its own in the strip: the dots in the middle and the plus at the
// end, where the sidebar toolbar's foot had them. It hides while the region
// holds the toolbar. A bar as tall as the toolbar's foot, GetBarHeight(),
// which the region's layout puts where that foot would be
// (LayOutStripAroundToolbar()): its buttons are as far from the strip's bottom
// edge and sides as the toolbar's.
// Until 2026-12-13 it was the last child of the region's content area, which
// keeps the strip's bottom padding below it, 6 DIP or 12 in the spacious
// density: its plus was 14 or 20 DIP from the strip's bottom edge against 8
// at its side, and the foot took the room the tabs left up to them, which
// then didn't move the window.
class WorkspaceFoot : public views::View,
                      public views::ViewTargeterDelegate,
                      public views::ViewObserver {
  METADATA_HEADER(WorkspaceFoot, views::View)

 public:
  WorkspaceFoot(views::View* region, TabStripModel* model) {
    switcher_ = AddChildView(CreateWorkspaceSwitcher(model));
    plus_ = AddChildView(CreateWorkspaceCreateButton(model));
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    region_observation_.Observe(region);
    UpdateVisibility(region);
  }
  WorkspaceFoot(const WorkspaceFoot&) = delete;
  WorkspaceFoot& operator=(const WorkspaceFoot&) = delete;
  ~WorkspaceFoot() override = default;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, GetBarHeight());
  }

  // The plus at the end and the dots in the middle share the same vertical
  // midline as the sidebar toolbar's foot: kSidebarEdgeInset (8 DIP) from the
  // bottom edge and kSidebarInnerGap (4 DIP) below the tabs, matching the top
  // row's 8/4 split while keeping the 30 DIP dots unclipped.
  void Layout(PassKey) override {
    const int padding =
        GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding);
    const int content_height =
        height() - (kSidebarEdgeInset - kSidebarInnerGap);
    const gfx::Size plus = plus_->GetPreferredSize();
    const int right = std::max(padding, width() - padding);
    plus_->SetBounds(right - plus.width(), (content_height - plus.height()) / 2,
                     plus.width(), plus.height());
    const int dots_end =
        plus_->GetVisible() ? plus_->x() - kSidebarFootItemSpacing : right;
    const gfx::Size dots = switcher_->GetPreferredSize();
    const int dots_width =
        std::min(dots.width(), std::max(0, dots_end - padding));
    switcher_->SetBounds(std::clamp((width() - dots_width) / 2, padding,
                                    std::max(padding, dots_end - dots_width)),
                         (content_height - dots.height()) / 2, dots_width,
                         dots.height());
  }

  // The dots hide with one workspace, and either hides when the user hides
  // it. The dots have the plus's room without it.
  void ChildVisibilityChanged(views::View* child) override {
    InvalidateLayout();
    if (region_observation_.IsObserving()) {
      UpdateVisibility(region_observation_.GetSource());
    }
  }

  // views::ViewTargeterDelegate:
  // Only the dots and the plus take events: the room around them moves the
  // window, as that of the toolbar's foot does.
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    return std::ranges::any_of(children(), [&](const views::View* child) {
      return child->GetVisible() && child->GetMirroredBounds().Intersects(rect);
    });
  }

  // views::ViewObserver:
  // The toolbar is in the strip as it is added to the region, and out of it
  // as it is taken away (sidebar_toolbar.cc): the foot follows at once, so
  // the two feet never show together.
  void OnChildViewAdded(views::View* observed_view,
                        views::View* child) override {
    UpdateVisibility(observed_view);
    PostUpdateVisibility(observed_view);
  }
  void OnChildViewRemoved(views::View* observed_view,
                          views::View* child) override {
    UpdateVisibility(observed_view);
    PostUpdateVisibility(observed_view);
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    region_observation_.Reset();
  }

 private:
  // And once more after the toolbar's move is over, in case a move told the
  // toolbar where it is only after it got there.
  void PostUpdateVisibility(views::View* region) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<WorkspaceFoot> foot) {
                         if (foot && foot->region_observation_.IsObserving()) {
                           foot->UpdateVisibility(
                               foot->region_observation_.GetSource());
                         }
                       },
                       weak_factory_.GetWeakPtr()));
  }

  // Hidden also while neither the dots nor the plus shows: an empty foot
  // would keep its room.
  void UpdateVisibility(views::View* region) {
    SetVisible(!FindSidebarToolbar(*region) &&
               (switcher_->GetVisible() || plus_->GetVisible()));
  }

  raw_ptr<views::View> switcher_ = nullptr;
  raw_ptr<views::View> plus_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver>
      region_observation_{this};
  base::WeakPtrFactory<WorkspaceFoot> weak_factory_{this};
};

BEGIN_METADATA(WorkspaceFoot)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateWorkspaceFoot(views::View* region,
                                                 TabStripModel* model) {
  return std::make_unique<WorkspaceFoot>(region, model);
}

views::View* FindWorkspaceFoot(const views::View& region) {
  for (views::View* const child : region.children()) {
    if (views::IsViewClass<WorkspaceFoot>(child)) {
      return child;
    }
  }
  return nullptr;
}

std::optional<int> GetWorkspaceFootTop(const views::View& region) {
  // As LayOutStripAroundToolbar() lays it out, which counts it only without
  // the toolbar in the strip. Not its bounds, which are from the last layout.
  const views::View* const foot = FindWorkspaceFoot(region);
  if (!foot || !foot->GetVisible() || FindSidebarToolbar(region)) {
    return std::nullopt;
  }
  return region.height() - GetBarHeight();
}

std::unique_ptr<views::View> CreateWorkspaceSwitcher(TabStripModel* model) {
  return std::make_unique<WorkspaceSwitcher>(model);
}

std::unique_ptr<views::View> CreateWorkspaceCreateButton(TabStripModel* model) {
  return std::make_unique<WorkspaceCreateButton>(model);
}

std::optional<std::string> HoverWorkspaceDotInDrag(
    const TabStripModel* model,
    const gfx::Point& point_in_screen) {
  std::optional<std::string> id;
  for (WorkspaceSwitcher* const switcher : WorkspaceSwitcher::All()) {
    if (switcher->tab_strip_model() != model) {
      continue;
    }
    if (std::optional<std::string> dot = switcher->HoverInDrag(point_in_screen);
        dot && !id) {
      id = std::move(dot);
    }
  }
  return id;
}

void ClearWorkspaceDotHoverInDrag(const TabStripModel* model) {
  for (WorkspaceSwitcher* const switcher : WorkspaceSwitcher::All()) {
    if (switcher->tab_strip_model() == model) {
      switcher->EndHoverInDrag();
    }
  }
}

bool IsInWorkspaceSwitcherArea(const TabStripModel* model,
                               const gfx::Rect& strip_bounds,
                               const gfx::Point& point_in_screen) {
  for (const WorkspaceSwitcher* const switcher : WorkspaceSwitcher::All()) {
    if (switcher->tab_strip_model() == model && switcher->IsShown() &&
        gfx::UnionRects(strip_bounds, switcher->GetBoundsInScreen())
            .Contains(point_in_screen)) {
      return true;
    }
  }
  return false;
}

bool IsWorkspaceCreateButton(const views::View* view) {
  return views::IsViewClass<WorkspaceCreateButton>(view);
}

bool IsWorkspaceSwitcherPart(const views::View* view) {
  return views::IsViewClass<WorkspaceSwitcher>(view) ||
         views::IsViewClass<WorkspaceCreateButton>(view);
}

}  // namespace zelium
