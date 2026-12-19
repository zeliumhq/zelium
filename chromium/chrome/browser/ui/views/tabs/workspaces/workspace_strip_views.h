// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_VIEWS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_VIEWS_H_

#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_new_tab_button.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/mojom/menu_source_type.mojom-forward.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"

class BrowserWindowInterface;
class PrefService;
class TabStripModel;

namespace gfx {
class Animation;
class Canvas;
class Point;
class Rect;
}  // namespace gfx

namespace ui {
class KeyEvent;
class MouseEvent;
}  // namespace ui

namespace views {
class Label;
class LabelButton;
class MdTextButton;
class MenuRunner;
}  // namespace views

namespace zelium {

class WorkspaceStrip;
struct Workspace;

}  // namespace zelium

// The views the workspace strip keeps in the unpinned tabs' container for a
// workspace's page, and the fields that rename a workspace or a tab in place.
// Internal to the workspace strip, see workspace_strip_internal.h.
namespace zelium::workspace_strip_internal {

class NewTabRowMenuModel;
class WorkspaceActionsButton;

// Text in the unpinned container is drawn on its layer, which isn't opaque,
// so it can't use subpixel rendering. Labels of buttons are found as
// children.
void DisableSubpixelText(views::View* view);

// Gives the focus to the page of the active tab of the strip `model`.
void FocusPage(TabStripModel* model);

// A field in the strip that keeps the focus it was given. Right after a field
// there takes the focus, the browser hands it back to the page (the strip
// isn't where Chromium expects text input), so a blur within half a second
// of the focus takes it back instead of counting.
class StripTextfield : public views::Textfield {
  METADATA_HEADER(StripTextfield, views::Textfield)

 public:
  // Chromium's fields darken on hover with an ink drop that starts where the
  // text does. The strip's fields sit on plates of their own.
  StripTextfield();
  ~StripTextfield() override;

  // views::Textfield:
  void OnFocus() override;
  void OnBlur() override;

 protected:
  // The field lost the focus for good.
  virtual void OnLostFocus() {}

 private:
  void Refocus();

  base::TimeTicks focused_at_;
  int refocus_count_ = 0;
  base::WeakPtrFactory<StripTextfield> weak_factory_{this};
};

// Zen's name editor: Enter keeps the name, Escape and losing the focus drop
// it, and an empty name keeps the old one.
class NameField : public StripTextfield, public views::TextfieldController {
  METADATA_HEADER(NameField, StripTextfield)

 public:
  using DoneCallback = base::OnceCallback<void(std::optional<std::u16string>)>;

  // With `empty_clears`, Enter on an empty field gives an empty name rather
  // than keeping the old one.
  explicit NameField(DoneCallback done, bool empty_clears = false);
  ~NameField() override;

  void Finish(std::optional<std::u16string> name);

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override;

  // StripTextfield:
  void OnLostFocus() override;

 private:
  DoneCallback done_;
  const bool empty_clears_;
  base::WeakPtrFactory<NameField> weak_factory_{this};
};

// The header of a workspace's column: its icon and its name, Zen's
// "workspace indicator", with a "..." for the workspace's menu while the
// pointer is on it. When the workspace has pinned tabs, a click collapses or
// opens them, and the name moves aside for a chevron that says which (Zen's
// "collapsible pins"); in a workspace with an icon the chevron takes the
// icon's place. Without pinned tabs a double click renames the workspace in
// place. The context menu has the workspace's commands.
class WorkspaceHeader : public views::View,
                        public views::ContextMenuController,
                        public views::AnimationDelegateViews {
  METADATA_HEADER(WorkspaceHeader, views::View)

 public:
  WorkspaceHeader(WorkspaceStrip* strip, std::string id);
  ~WorkspaceHeader() override;

  const std::string& id() const { return id_; }

  // `has_pins`: the workspace has pinned tabs, which the header collapses and
  // opens.
  void Update(const Workspace& workspace, bool has_pins);

  // Puts a field over the name, with the name selected.
  void StartRename();

  void set_menu_open(bool open);

  // views::View:
  void Layout(PassKey) override;
  void OnThemeChanged() override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  bool OnMousePressed(const ui::MouseEvent& event) override;
  void OnMouseReleased(const ui::MouseEvent& event) override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override;

 private:
  // Where the icon goes, and the chevron in its place.
  gfx::Rect GetIconBounds() const;

  // Runs `animation` towards `shown`, at once on the first update and without
  // rich animations.
  void Animate(gfx::SlideAnimation& animation, bool shown);

  // The chevron shows while the pointer is on the header and while the pinned
  // tabs are collapsed, the "..." while the pointer is on the header. Neither
  // shows over the name's field.
  void UpdateReveal();

  void UpdateColors();

  // Zen's arrow: it points down while the pinned tabs show and turns to point
  // along the text when they are collapsed.
  void PaintChevron(gfx::Canvas* canvas);

  void ShowActionsMenu();
  void OnRenamed(std::optional<std::u16string> name);

  raw_ptr<WorkspaceStrip> strip_;
  const std::string id_;
  raw_ptr<views::Label> icon_ = nullptr;
  raw_ptr<views::Label> name_ = nullptr;
  raw_ptr<NameField> field_ = nullptr;
  raw_ptr<WorkspaceActionsButton> actions_ = nullptr;
  // Whether the pointer is on the header, from the enter and exit events.
  // IsMouseHovered() asks where the cursor is at paint time, and a repaint
  // while a drag holds the mouse over the header would leave a plate that no
  // exit event takes away.
  bool hovered_ = false;
  bool menu_open_ = false;
  bool rename_on_release_ = false;
  bool has_pins_ = false;
  bool collapsed_ = false;
  // Whether Update() ran: the first one shows the state without animating.
  bool updated_ = false;
  // 1 while the chevron shows, which moves the name aside.
  gfx::SlideAnimation reveal_{this};
  // 0 while the chevron points down, 1 once it points along the text.
  gfx::SlideAnimation turn_{this};
  base::WeakPtrFactory<WorkspaceHeader> weak_factory_{this};
};

// A workspace's "New Tab" row: Chromium's vertical New Tab button, styled as
// a row, with its menu (NewTabRowMenuModel).
class WorkspaceNewTabRow : public VerticalNewTabButton {
  METADATA_HEADER(WorkspaceNewTabRow, VerticalNewTabButton)

 public:
  WorkspaceNewTabRow(BrowserWindowInterface* browser, PrefService* prefs);
  ~WorkspaceNewTabRow() override;

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

 private:
  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<PrefService> prefs_;
  std::unique_ptr<NewTabRowMenuModel> menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
};

// The line under a workspace's pinned tabs.
class WorkspaceLine : public views::View {
  METADATA_HEADER(WorkspaceLine, views::View)

 public:
  // views::View:
  void OnPaint(gfx::Canvas* canvas) override;
};

// Zen's form for a new workspace, in the new workspace's column: a heading,
// a line under it, the name with the icon before it, and Create Space and
// Cancel at the foot. Create Space waits for a name; Enter creates, Escape
// cancels. Zen's Profile row and Theme button are left out: zelium has
// neither for workspaces.
class WorkspaceCreationForm : public views::View,
                              public views::TextfieldController {
  METADATA_HEADER(WorkspaceCreationForm, views::View)

 public:
  WorkspaceCreationForm(WorkspaceStrip* strip, std::string id);
  ~WorkspaceCreationForm() override;

  void UpdateIcon(const std::string& icon);

  // Puts the focus into the name, once the form is laid out and shows.
  void Focus();

  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;

  // views::View:
  void OnThemeChanged() override;

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;

  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override;

 private:
  std::u16string GetName() const;

  void OnCreate();
  void OnCancel();
  void OnIcon();

  raw_ptr<WorkspaceStrip> strip_;
  const std::string id_;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> subtitle_ = nullptr;
  raw_ptr<views::View> name_row_ = nullptr;
  raw_ptr<views::LabelButton> icon_ = nullptr;
  raw_ptr<views::Textfield> name_ = nullptr;
  raw_ptr<views::MdTextButton> create_ = nullptr;
  bool focus_pending_ = false;
  base::WeakPtrFactory<WorkspaceCreationForm> weak_factory_{this};
};

}  // namespace zelium::workspace_strip_internal

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_VIEWS_H_
