// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/workspaces/workspace_menu.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_tab_menu.h"
#include "chrome/grit/zelium_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_icons.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/client_view.h"

namespace zelium {

namespace {

enum Command {
  kChangeName = 1,
  kChangeIcon,
  kUnload,
  kUnloadOthers,
  kCreate,
  kDelete,
  // The workspaces of the list, by index.
  kWorkspaceBase = 100,
};

// Emoji for workspace icons, grouped loosely: work, places and things, nature,
// faces and symbols. The words are what the picker's search matches, its
// English name first. Chromium's ICU data has no character names.
struct IconEntry {
  const char* emoji;
  const char* words;
};

constexpr IconEntry kIcons[] = {
    {"💼", "briefcase work job business office"},
    {"🏠", "house home"},
    {"📚", "books library study school read"},
    {"🎓", "graduation cap university uni school study education"},
    {"💻", "laptop computer code dev"},
    {"🖥️", "desktop computer monitor screen"},
    {"📝", "memo note notes write"},
    {"📊", "bar chart stats data"},
    {"📈", "chart increasing growth stocks trend"},
    {"📅", "calendar date schedule"},
    {"📌", "pushpin pin"},
    {"📎", "paperclip clip attach"},
    {"🔧", "wrench tool fix"},
    {"🛠️", "hammer wrench tools build"},
    {"⚙️", "gear settings cog"},
    {"🧪", "test tube science lab experiment"},
    {"🔬", "microscope science lab research"},
    {"💡", "light bulb idea"},
    {"🧠", "brain mind think"},
    {"🎯", "target goal dart focus"},
    {"🚀", "rocket launch space startup"},
    {"🛰️", "satellite space"},
    {"✈️", "airplane plane travel flight"},
    {"🚗", "car auto drive"},
    {"🎮", "game controller gaming play"},
    {"🎧", "headphones music audio"},
    {"🎵", "music note song"},
    {"🎬", "clapper board film movie video cinema"},
    {"📷", "camera photo picture"},
    {"🎨", "palette art paint design"},
    {"✏️", "pencil draw write edit"},
    {"📖", "open book read"},
    {"🗂️", "card index dividers folders files"},
    {"🗃️", "card file box archive"},
    {"📦", "package box parcel delivery"},
    {"🛒", "shopping cart buy store"},
    {"💳", "credit card payment bank"},
    {"💰", "money bag finance cash"},
    {"🏦", "bank finance"},
    {"🏢", "office building company work"},
    {"🏭", "factory industry"},
    {"🏥", "hospital health medical"},
    {"🍔", "hamburger burger food"},
    {"🍕", "pizza food"},
    {"☕", "coffee hot beverage tea cafe"},
    {"🍷", "wine glass drink"},
    {"🍎", "red apple fruit food"},
    {"🌮", "taco food"},
    {"🌍", "globe earth world europe africa"},
    {"🌙", "crescent moon night"},
    {"☀️", "sun sunny weather"},
    {"⭐", "star favorite"},
    {"🔥", "fire flame hot"},
    {"⚡", "lightning bolt zap energy fast"},
    {"❄️", "snowflake snow cold winter"},
    {"🌊", "wave water ocean sea"},
    {"🌲", "evergreen tree forest nature"},
    {"🌸", "cherry blossom flower spring"},
    {"🍀", "four leaf clover luck"},
    {"🍁", "maple leaf autumn fall"},
    {"🐱", "cat face kitten pet"},
    {"🐶", "dog face puppy pet"},
    {"🦊", "fox"},
    {"🐼", "panda"},
    {"🐧", "penguin linux"},
    {"🦋", "butterfly"},
    {"🐙", "octopus"},
    {"🦄", "unicorn"},
    {"😀", "grinning face smile happy"},
    {"😎", "smiling face sunglasses cool"},
    {"🤓", "nerd face glasses"},
    {"🥳", "partying face party celebrate"},
    {"❤️", "red heart love"},
    {"💙", "blue heart"},
    {"💚", "green heart"},
    {"💛", "yellow heart"},
    {"💜", "purple heart"},
    {"🖤", "black heart"},
    {"✅", "check mark done"},
    {"❗", "exclamation mark important"},
    {"❓", "question mark help"},
    {"🔒", "lock locked private secure"},
    {"🔑", "key password"},
    {"🛡️", "shield security protect"},
    {"🏆", "trophy award win"},
    {"🎉", "party popper celebrate tada"},
    {"🎁", "gift present"},
    {"📣", "megaphone announce"},
    {"🔔", "bell notification"},
    {"💬", "speech balloon chat message"},
    {"📧", "email mail"},
    {"🌐", "globe meridians web internet"},
    {"🧭", "compass navigation explore"},
    {"🗺️", "world map travel"},
    {"⏰", "alarm clock time"},
    {"♾️", "infinity forever"},
};

constexpr int kIconColumns = 8;
constexpr int kIconCell = 32;
// What the picker keeps clear of its window's edges.
constexpr int kPickerWindowMargin = 4;

// The menu, alive while it shows.
class WorkspaceMenu : public ui::SimpleMenuModel::Delegate {
 public:
  WorkspaceMenu(WorkspaceModel& model,
                std::string id,
                views::View* anchor,
                bool from_header,
                base::RepeatingCallback<void(const std::string&)> rename,
                base::RepeatingClosure create)
      : model_(model.GetWeakPtr()),
        id_(std::move(id)),
        anchor_(anchor),
        rename_(std::move(rename)),
        create_(std::move(create)),
        menu_model_(this) {
    // Every item has a lucide icon, as every menu's do (docs/menus.md), and a
    // workspace its own, in the icons' column.
    menu_model_.AddItemWithStringIdAndIcon(
        kChangeName, IDS_ZELIUM_WORKSPACE_CHANGE_NAME,
        views::GetMenuIcon(views::MenuIcon::kPencil));
    menu_model_.AddItemWithStringIdAndIcon(
        kChangeIcon, IDS_ZELIUM_WORKSPACE_CHANGE_ICON,
        views::GetMenuIcon(views::MenuIcon::kSmilePlus));
    if (from_header && model.workspaces().size() > 1) {
      menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
      for (size_t i = 0; i < model.workspaces().size(); ++i) {
        const Workspace& workspace = model.workspaces()[i];
        const int command_id = kWorkspaceBase + static_cast<int>(i);
        menu_model_.AddRadioItem(command_id,
                                 base::UTF8ToUTF16(workspace.name),
                                 /*group_id=*/0);
        menu_model_.SetIcon(*menu_model_.GetIndexOfCommandId(command_id),
                            GetWorkspaceMenuIcon(workspace));
      }
    }
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_model_.AddItemWithStringIdAndIcon(
        kUnload, IDS_ZELIUM_WORKSPACE_UNLOAD,
        views::GetMenuIcon(views::MenuIcon::kMoon));
    menu_model_.AddItemWithStringIdAndIcon(
        kUnloadOthers, IDS_ZELIUM_WORKSPACE_UNLOAD_OTHERS,
        views::GetMenuIcon(views::MenuIcon::kMoonStar));
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_model_.AddItemWithStringIdAndIcon(
        kCreate, IDS_ZELIUM_WORKSPACE_CREATE,
        views::GetMenuIcon(views::MenuIcon::kLayersPlus));
    menu_model_.AddItemWithStringIdAndIcon(
        kDelete, IDS_ZELIUM_WORKSPACE_DELETE,
        views::GetMenuIcon(views::MenuIcon::kTrash));
  }

  void Run(const gfx::Point& point, ui::mojom::MenuSourceType source_type) {
    runner_ = std::make_unique<views::MenuRunner>(
        &menu_model_,
        views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU,
        base::BindRepeating(&WorkspaceMenu::OnClosed, base::Unretained(this)));
    runner_->RunMenuAt(anchor_->GetWidget(), nullptr,
                       gfx::Rect(point, gfx::Size()),
                       views::MenuAnchorPosition::kTopLeft, source_type);
  }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdChecked(int command_id) const override {
    if (!model_ || command_id < kWorkspaceBase) {
      return false;
    }
    return command_id - kWorkspaceBase == model_->active_index();
  }

  bool IsCommandIdEnabled(int command_id) const override {
    if (!model_) {
      return false;
    }
    switch (command_id) {
      case kChangeName:
        // Renaming is in the header of the column shown, as in Zen.
        return id_ == model_->active_id();
      case kDelete:
        return model_->workspaces().size() > 1;
      case kUnloadOthers:
        return model_->workspaces().size() > 1;
      default:
        return true;
    }
  }

  void ExecuteCommand(int command_id, int event_flags) override {
    if (!model_) {
      return;
    }
    switch (command_id) {
      case kChangeName:
        rename_.Run(id_);
        return;
      case kChangeIcon:
        ShowWorkspaceIconPicker(*model_, id_, anchor_);
        return;
      case kUnload:
        model_->Unload(id_);
        return;
      case kUnloadOthers:
        for (const Workspace& workspace : model_->workspaces()) {
          if (workspace.id != id_) {
            model_->Unload(workspace.id);
          }
        }
        return;
      case kCreate:
        create_.Run();
        return;
      case kDelete:
        ConfirmDeleteWorkspace(*model_, id_);
        return;
      default:
        model_->ActivateAt(command_id - kWorkspaceBase);
        return;
    }
  }

 private:
  void OnClosed() {
    // The runner calls this from its own code; it goes after the call.
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                               this);
  }

  base::WeakPtr<WorkspaceModel> model_;
  const std::string id_;
  raw_ptr<views::View> anchor_;
  base::RepeatingCallback<void(const std::string&)> rename_;
  base::RepeatingClosure create_;
  ui::SimpleMenuModel menu_model_;
  std::unique_ptr<views::MenuRunner> runner_;
};

// An emoji of the picker: a button with a larger label.
class EmojiButton : public views::LabelButton {
  METADATA_HEADER(EmojiButton, views::LabelButton)

 public:
  EmojiButton(PressedCallback callback, const std::u16string& text)
      : views::LabelButton(std::move(callback), text) {
    const gfx::FontList base;
    label()->SetFontList(base.DeriveWithSizeDelta(18 - base.GetFontSize()));
    SetHorizontalAlignment(gfx::ALIGN_CENTER);
    SetBorder(nullptr);
    SetPreferredSize(gfx::Size(kIconCell, kIconCell));
  }
};

BEGIN_METADATA(EmojiButton)
END_METADATA

// The open picker: its delegate and its widget, until it closes.
struct PickerBubble {
  std::unique_ptr<views::BubbleDialogDelegate> delegate;
  std::unique_ptr<views::Widget> widget;
};

PickerBubble*& CurrentPicker() {
  static PickerBubble* picker = nullptr;
  return picker;
}

// Whether every word of `query` starts a word of `entry`'s words, ignoring
// case. An empty query matches every entry.
bool MatchesQuery(const IconEntry& entry, const std::u16string& query) {
  const std::vector<std::u16string> words =
      base::SplitString(base::UTF8ToUTF16(entry.words), u" ",
                        base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  for (const std::u16string& term :
       base::SplitString(base::ToLowerASCII(query), base::kWhitespaceUTF16,
                         base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (std::ranges::none_of(words, [&term](const std::u16string& word) {
          return word.starts_with(term);
        })) {
      return false;
    }
  }
  return true;
}

// The picker's emoji, row by row. It is as large as the whole list, so the
// bubble keeps its size while a search shows fewer, and says so when none
// matches.
class EmojiGrid : public views::View {
  METADATA_HEADER(EmojiGrid, views::View)

 public:
  EmojiGrid() {
    no_results_ = AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_ICON_NO_RESULTS)));
    no_results_->SetEnabled(false);
    no_results_->SetVisible(false);
  }

  // Replaces the emoji with `buttons`.
  void SetButtons(std::vector<std::unique_ptr<views::View>> buttons) {
    for (views::View* const button : buttons_) {
      RemoveChildViewT(button);
    }
    buttons_.clear();
    for (std::unique_ptr<views::View>& button : buttons) {
      buttons_.push_back(AddChildView(std::move(button)));
    }
    no_results_->SetVisible(buttons_.empty());
    InvalidateLayout();
  }

  // The first emoji shown, which Enter in the search picks.
  views::LabelButton* first() {
    return buttons_.empty()
               ? nullptr
               : views::AsViewClass<views::LabelButton>(buttons_[0]);
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int count = static_cast<int>(std::size(kIcons));
    return gfx::Size(kIconColumns * kIconCell,
                     (count + kIconColumns - 1) / kIconColumns * kIconCell);
  }

  void Layout(PassKey) override {
    for (size_t i = 0; i < buttons_.size(); ++i) {
      const int index = static_cast<int>(i);
      buttons_[i]->SetBounds(index % kIconColumns * kIconCell,
                             index / kIconColumns * kIconCell, kIconCell,
                             kIconCell);
    }
    no_results_->SetBoundsRect(GetLocalBounds());
  }

 private:
  std::vector<raw_ptr<views::View>> buttons_;
  raw_ptr<views::Label> no_results_ = nullptr;
};

BEGIN_METADATA(EmojiGrid)
END_METADATA

// Zen's icon picker, as the contents of a bubble: a search field, the emoji
// that match it in a grid, and "No icon" below them when the workspace has
// one. Enter in the search picks the first emoji shown. A pick closes the
// bubble.
class IconPicker : public views::View, public views::TextfieldController {
  METADATA_HEADER(IconPicker, views::View)

 public:
  IconPicker(WorkspaceModel& model, std::string id)
      : model_(model.GetWeakPtr()), id_(std::move(id)) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 6));

    search_ = AddChildView(std::make_unique<views::Textfield>());
    search_->set_controller(this);
    search_->SetPlaceholderText(
        l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_ICON_SEARCH));
    search_->GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_ICON_SEARCH));
    grid_ = AddChildView(std::make_unique<EmojiGrid>());
    const Workspace* const workspace = model.Find(id_);
    if (workspace && !workspace->icon.empty()) {
      AddChildView(std::make_unique<views::LabelButton>(
          base::BindRepeating(&IconPicker::Pick, base::Unretained(this),
                              std::string()),
          l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_ICON_NONE)));
    }
    Filter(std::u16string());
  }

  views::View* search() { return search_; }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override {
    Filter(new_contents);
  }

  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() != ui::EventType::kKeyPressed ||
        event.key_code() != ui::VKEY_RETURN) {
      return false;
    }
    if (views::LabelButton* const first = grid_->first()) {
      // After this handler: the pick closes the bubble.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&IconPicker::Pick,
                                    weak_factory_.GetWeakPtr(),
                                    base::UTF16ToUTF8(first->GetText())));
    }
    return true;
  }

 private:
  void Filter(const std::u16string& query) {
    std::vector<std::unique_ptr<views::View>> buttons;
    for (const IconEntry& entry : kIcons) {
      if (MatchesQuery(entry, query)) {
        buttons.push_back(std::make_unique<EmojiButton>(
            base::BindRepeating(&IconPicker::Pick, base::Unretained(this),
                                std::string(entry.emoji)),
            base::UTF8ToUTF16(entry.emoji)));
      }
    }
    grid_->SetButtons(std::move(buttons));
  }

  void Pick(const std::string& icon) {
    if (model_) {
      model_->SetIcon(id_, icon);
    }
    if (views::Widget* const widget = GetWidget()) {
      widget->Close();
    }
  }

  base::WeakPtr<WorkspaceModel> model_;
  const std::string id_;
  raw_ptr<views::Textfield> search_ = nullptr;
  raw_ptr<EmojiGrid> grid_ = nullptr;
  base::WeakPtrFactory<IconPicker> weak_factory_{this};
};

BEGIN_METADATA(IconPicker)
END_METADATA

// Where the picker of `delegate` may go: inside the window of its anchor. On
// Wayland a bubble is drawn in its window, and what leaves the window isn't
// seen, as a picker below the switcher at the window's foot would.
gfx::Rect GetPickerAvailableBounds(views::BubbleDialogDelegate* delegate,
                                   const gfx::Rect& anchor_rect) {
  const views::View* const anchor = delegate->GetAnchorView();
  const views::Widget* const widget = anchor ? anchor->GetWidget() : nullptr;
  if (!widget || !widget->client_view()) {
    return gfx::Rect();
  }
  gfx::Rect bounds = widget->client_view()->GetBoundsInScreen();
  bounds.Inset(kPickerWindowMargin);
  return bounds;
}

}  // namespace

void ShowWorkspaceMenu(WorkspaceModel& model,
                       const std::string& id,
                       views::View* anchor,
                       const gfx::Point& point,
                       ui::mojom::MenuSourceType source_type,
                       bool from_header,
                       base::RepeatingCallback<void(const std::string&)> rename,
                       base::RepeatingClosure create) {
  if (!anchor || !anchor->GetWidget()) {
    return;
  }
  // Deletes itself when the menu closes.
  auto* const menu = new WorkspaceMenu(model, id, anchor, from_header,
                                       std::move(rename), std::move(create));
  menu->Run(point, source_type);
}

void ShowWorkspaceIconPicker(WorkspaceModel& model,
                             const std::string& id,
                             views::View* anchor) {
  if (!anchor || !anchor->GetWidget()) {
    return;
  }
  if (PickerBubble* const open = CurrentPicker()) {
    open->widget->CloseNow();
  }
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_LEFT,
      views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
  delegate->SetShowTitle(false);
  delegate->SetShowCloseButton(false);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_margins(gfx::Insets(8));
  // Linux leaves bubbles where they are put. The picker turns to the other
  // side of its anchor when it doesn't fit, and moves into the window.
  delegate->set_adjust_if_offscreen(true);
  delegate->set_available_screen_bounds_callback(base::BindRepeating(
      &GetPickerAvailableBounds, base::Unretained(delegate.get())));
  auto contents = std::make_unique<IconPicker>(model, id);
  delegate->SetInitiallyFocusedView(contents->search());
  delegate->SetContentsView(std::move(contents));
  auto* const picker = new PickerBubble();
  picker->delegate = std::move(delegate);
  CurrentPicker() = picker;
  picker->widget = views::BubbleDialogDelegate::CreateBubble(
      picker->delegate.get(),
      base::BindOnce(
          [](PickerBubble* picker, views::Widget::ClosedReason) {
            if (CurrentPicker() == picker) {
              CurrentPicker() = nullptr;
            }
            // The widget is closing from its own code.
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, picker);
          },
          picker));
  picker->widget->Show();
}

void ConfirmDeleteWorkspace(WorkspaceModel& model, const std::string& id) {
  const Workspace* const workspace = model.Find(id);
  BrowserWindowInterface* const browser =
      model.model() ? model.model()->delegate()->GetBrowserWindowInterface()
                    : nullptr;
  if (!workspace || !browser || model.workspaces().size() < 2) {
    return;
  }
  std::unique_ptr<ui::DialogModel> dialog =
      ui::DialogModel::Builder()
          .SetInternalName("ZeliumDeleteWorkspaceDialog")
          .SetTitle(l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_DELETE_TITLE))
          .AddParagraph(ui::DialogModelLabel(l10n_util::GetStringFUTF16(
              IDS_ZELIUM_WORKSPACE_DELETE_MESSAGE,
              base::UTF8ToUTF16(workspace->name))))
          .AddOkButton(
              base::BindOnce(
                  [](base::WeakPtr<WorkspaceModel> model, std::string id) {
                    if (model) {
                      model->DeleteWorkspace(id);
                    }
                  },
                  model.GetWeakPtr(), id),
              ui::DialogModel::Button::Params().SetLabel(
                  l10n_util::GetStringUTF16(
                      IDS_ZELIUM_WORKSPACE_DELETE_CONFIRM)))
          .AddCancelButton(base::DoNothing())
          .Build();
  chrome::ShowBrowserModal(browser, std::move(dialog));
}

}  // namespace zelium
