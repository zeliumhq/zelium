// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/essentials/essentials_menu.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/ui/essentials/essentials_constants.h"
#include "chrome/browser/ui/essentials/essentials_util.h"
#include "chrome/browser/ui/tabs/helium_pins_tab_controller.h"
#include "chrome/browser/ui/tabs/helium_pins_util.h"
#include "chrome/browser/ui/tabs/split_tab_mute_menu_model.h"
#include "chrome/browser/ui/tabs/tab_menu_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/grit/zelium_strings.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/url_formatter/url_fixer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/dialog_model.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

namespace zelium {

DEFINE_ELEMENT_IDENTIFIER_VALUE(kRemoveFromEssentialsMenuItem);

namespace {

// "Add to Essentials" shows how many tiles the grid has from this many on,
// e.g. "10 / 12".
constexpr size_t kShowCountFrom = 10;

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kEssentialHomeUrlField);

// Returns the tabs that the menu of context_tab of tab_strip acts on: the
// selection if context_tab is selected, with whole splits.
std::vector<tabs::TabInterface*> GetTabsForCommand(
    const TabStripModel& tab_strip,
    tabs::TabInterface* context_tab) {
  std::vector<tabs::TabInterface*> tabs;
  if (!context_tab ||
      tab_strip.GetIndexOfTab(context_tab) == TabStripModel::kNoTab) {
    return tabs;
  }

  for (tabs::TabHandle handle :
       tab_strip.GetTabsForCommand(context_tab->GetHandle())) {
    if (tabs::TabInterface* const tab = handle.Get()) {
      tabs.push_back(tab);
    }
  }

  return tabs;
}

// Returns whether tabs are context_tab and the other tabs of its split, which
// share one tile.
bool IsSingleTile(const std::vector<tabs::TabInterface*>& tabs,
                  tabs::TabInterface* context_tab) {
  return std::ranges::all_of(tabs, [context_tab](tabs::TabInterface* tab) {
    return tab == context_tab ||
           (tab->GetSplit() && tab->GetSplit() == context_tab->GetSplit());
  });
}

// Edits the home URL of an Essential. Accepting keeps the dialog open while
// its text isn't a valid home URL.
class EditEssentialHomeDialogDelegate : public ui::DialogModelDelegate {
 public:
  explicit EditEssentialHomeDialogDelegate(tabs::TabHandle tab) : tab_(tab) {}
  EditEssentialHomeDialogDelegate(const EditEssentialHomeDialogDelegate&) =
      delete;
  EditEssentialHomeDialogDelegate& operator=(
      const EditEssentialHomeDialogDelegate&) = delete;
  ~EditEssentialHomeDialogDelegate() override = default;

  // Returns whether the dialog closes.
  bool OnAccept() {
    tabs::TabInterface* const tab = tab_.Get();
    if (!IsEssential(tab)) {
      return true;
    }

    const std::u16string& text =
        dialog_model()->GetTextfieldByUniqueId(kEssentialHomeUrlField)->text();
    return SetEssentialHomeUrl(
        *tab, url_formatter::FixupURL(base::UTF16ToUTF8(text), std::string()));
  }

 private:
  const tabs::TabHandle tab_;
};

void ShowEditEssentialHomeDialog(tabs::TabInterface& tab) {
  const helium_pins::HeliumPinsTabController* const controller =
      helium_pins::GetPersistentPinController(&tab);
  if (!controller) {
    return;
  }

  auto delegate =
      std::make_unique<EditEssentialHomeDialogDelegate>(tab.GetHandle());
  EditEssentialHomeDialogDelegate* const delegate_ptr = delegate.get();
  std::unique_ptr<ui::DialogModel> dialog_model =
      ui::DialogModel::Builder(std::move(delegate))
          .SetInternalName("ZeliumEditEssentialHomeDialog")
          .SetTitle(
              l10n_util::GetStringUTF16(IDS_ZELIUM_EDIT_ESSENTIAL_HOME_TITLE))
          .AddTextfield(
              kEssentialHomeUrlField,
              l10n_util::GetStringUTF16(IDS_ZELIUM_EDIT_ESSENTIAL_HOME_LABEL),
              base::UTF8ToUTF16(controller->pinned_url().spec()))
          .SetInitiallyFocusedField(kEssentialHomeUrlField)
          .AddOkButton(
              base::BindRepeating(&EditEssentialHomeDialogDelegate::OnAccept,
                                  base::Unretained(delegate_ptr)),
              ui::DialogModel::Button::Params().SetLabel(
                  l10n_util::GetStringUTF16(
                      IDS_ZELIUM_EDIT_ESSENTIAL_HOME_SAVE)))
          .AddCancelButton(base::DoNothing())
          .Build();
  chrome::ShowBrowserModal(tab.GetBrowserWindowInterface(),
                           std::move(dialog_model));
}

}  // namespace

bool BuildEssentialsMenu(
    ui::SimpleMenuModel& model,
    TabStripModel& tab_strip,
    tabs::TabHandle context_tab,
    std::unique_ptr<ui::SimpleMenuModel>& split_mute_submenu) {
  tabs::TabInterface* const context_tab_ptr = context_tab.Get();
  const std::vector<tabs::TabInterface*> tabs =
      GetTabsForCommand(tab_strip, context_tab_ptr);
  if (tabs.empty() || !IsEssential(context_tab_ptr) ||
      !std::ranges::all_of(tabs, &IsEssential)) {
    return false;
  }

  const int num_tabs = static_cast<int>(tabs.size());
  model.AddItem(kOpenEssentialInNewTabCommandId,
                l10n_util::GetPluralStringFUTF16(
                    IDS_ZELIUM_ESSENTIAL_OPEN_IN_NEW_TAB, num_tabs));

  // The home URL items act on one tile.
  model.AddSeparator(ui::NORMAL_SEPARATOR);
  model.AddItemWithStringId(TabStripModel::CommandReturnToPinnedUrl,
                            IDS_TAB_CXMENU_RETURN_TO_PINNED_URL);
  model.AddItemWithStringId(TabStripModel::CommandUseCurrentUrlAsPinnedUrl,
                            IDS_TAB_CXMENU_USE_CURRENT_URL_AS_PINNED_URL);
  if (!IsSingleTile(tabs, context_tab_ptr)) {
    model.SetEnabledAt(model.GetItemCount() - 2, false);
    model.SetEnabledAt(model.GetItemCount() - 1, false);
  }
  model.AddItemWithStringId(kEditEssentialHomeCommandId,
                            IDS_ZELIUM_ESSENTIAL_EDIT_HOME);

  model.AddSeparator(ui::NORMAL_SEPARATOR);
  model.AddItemWithStringId(TabStripModel::CommandReload,
                            IDS_TAB_CXMENU_RELOAD);
  model.AddItemWithStringId(TabStripModel::CommandDuplicate,
                            IDS_TAB_CXMENU_DUPLICATE);
  model.SetElementIdentifierAt(model.GetItemCount() - 1,
                               TabMenuModel::kDuplicateMenuItem);

  // "Mute site" as in the menu of normal tabs, which has a submenu for the
  // sides of a split.
  const std::optional<split_tabs::SplitTabId> split =
      context_tab_ptr->GetSplit();
  const bool is_single_split =
      split.has_value() &&
      std::ranges::all_of(tabs, [&split](tabs::TabInterface* tab) {
        return tab->GetSplit() == split;
      });
  const int num_mute_tabs =
      is_single_split
          ? static_cast<int>(tab_strip.GetSplitData(*split)->ListTabs().size())
          : num_tabs;
  const bool will_mute = tab_strip.WillContextMenuMuteSites(context_tab);
  const std::u16string mute_label = l10n_util::GetPluralStringFUTF16(
      will_mute ? IDS_TAB_CXMENU_SOUND_MUTE_SITE
                : IDS_TAB_CXMENU_SOUND_UNMUTE_SITE,
      num_mute_tabs);
  if (is_single_split) {
    split_mute_submenu = std::make_unique<SplitTabMuteMenuModel>(
        &tab_strip, context_tab, *split);
    model.AddSubMenu(TabStripModel::CommandToggleSiteMuted, mute_label,
                     split_mute_submenu.get());
  } else {
    model.AddItem(TabStripModel::CommandToggleSiteMuted, mute_label);
  }

  // Closing an Essential unloads it, see helium_pins::HandleUserClosingTabs().
  if (helium_pins::IsHibernated(context_tab_ptr->GetContents())) {
    model.AddItemWithStringId(kLoadEssentialInBackgroundCommandId,
                              IDS_ZELIUM_ESSENTIAL_LOAD_IN_BACKGROUND);
  } else {
    model.AddItemWithStringId(TabStripModel::CommandCloseTab,
                              IDS_ZELIUM_ESSENTIAL_UNLOAD);
  }

  model.AddSeparator(ui::NORMAL_SEPARATOR);
  model.AddItemWithStringId(TabStripModel::CommandTogglePinned,
                            IDS_ZELIUM_REMOVE_FROM_ESSENTIALS);
  model.SetElementIdentifierAt(model.GetItemCount() - 1,
                               kRemoveFromEssentialsMenuItem);

  return true;
}

void UpdateEssentialsPinItem(ui::SimpleMenuModel& model,
                             TabStripModel& tab_strip,
                             tabs::TabHandle context_tab) {
  const std::optional<size_t> index =
      model.GetIndexOfCommandId(TabStripModel::CommandTogglePinned);
  if (!index || !helium_pins::HasPersistentPins(
                    tab_strip.delegate()->GetBrowserWindowInterface())) {
    return;
  }

  if (!tab_strip.WillContextMenuPin(context_tab)) {
    model.SetLabel(*index, l10n_util::GetStringUTF16(
                               IDS_ZELIUM_REMOVE_FROM_ESSENTIALS));
    return;
  }

  model.SetLabel(*index,
                 l10n_util::GetStringUTF16(IDS_ZELIUM_ADD_TO_ESSENTIALS));
  const helium_pins::PinList* const pins = GetEssentials(tab_strip.profile());
  if (!pins) {
    return;
  }

  std::vector<tabs::TabInterface*> to_pin =
      GetTabsForCommand(tab_strip, context_tab.Get());
  std::erase_if(to_pin,
                [](tabs::TabInterface* tab) { return tab->IsPinned(); });

  SetAddToEssentialsItemState(model, *index, CountEssentialTiles(*pins),
                              CountNewEssentialTiles(*pins, tab_strip, to_pin));
}

void SetAddToEssentialsItemState(ui::SimpleMenuModel& model,
                                 size_t index,
                                 size_t tiles,
                                 size_t new_tiles) {
  if (tiles >= kShowCountFrom) {
    model.SetMinorText(index, l10n_util::GetStringFUTF16(
                                  IDS_ZELIUM_ESSENTIALS_COUNT,
                                  base::NumberToString16(tiles),
                                  base::NumberToString16(kMaxEssentials)));
  }

  model.SetEnabledAt(index, CanAddEssentialTiles(tiles, new_tiles));
}

std::optional<bool> IsEssentialsCommandEnabled(
    int command_id,
    TabStripModel& tab_strip,
    tabs::TabInterface* context_tab) {
  switch (command_id) {
    case kOpenEssentialInNewTabCommandId:
      return IsEssential(context_tab);

    case kEditEssentialHomeCommandId:
      return IsEssential(context_tab) &&
             IsSingleTile(GetTabsForCommand(tab_strip, context_tab),
                          context_tab);

    case kLoadEssentialInBackgroundCommandId:
      return std::ranges::any_of(GetTabsForCommand(tab_strip, context_tab),
                                 [](tabs::TabInterface* tab) {
                                   return IsEssential(tab) &&
                                          helium_pins::IsHibernated(
                                              tab->GetContents());
                                 });

    default:
      return std::nullopt;
  }
}

bool ExecuteEssentialsCommand(int command_id,
                              TabStripModel& tab_strip,
                              tabs::TabInterface* context_tab) {
  switch (command_id) {
    case kOpenEssentialInNewTabCommandId:
      OpenEssentialsInNewTabs(tab_strip,
                              GetTabsForCommand(tab_strip, context_tab));
      return true;

    case kEditEssentialHomeCommandId:
      if (IsEssential(context_tab)) {
        ShowEditEssentialHomeDialog(*context_tab);
      }
      return true;

    case kLoadEssentialInBackgroundCommandId:
      for (tabs::TabInterface* tab :
           GetTabsForCommand(tab_strip, context_tab)) {
        LoadEssentialInBackground(*tab);
      }
      return true;

    default:
      return false;
  }
}

std::optional<ui::ColorId> GetEssentialsMenuItemColor(
    const ui::SimpleMenuModel& model,
    size_t index) {
  if (model.GetElementIdentifierAt(index) == kRemoveFromEssentialsMenuItem) {
    return ui::kColorSysError;
  }

  return std::nullopt;
}

}  // namespace zelium
