// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_context_menu.h"

#include <memory>
#include <optional>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/tabs/zelium/tree_tabs_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/browser/ui/views/frame/zelium/zen_mode_reveal.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"
#include "chrome/browser/ui/zelium_menu_labels.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/grit/zelium_strings.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/class_property.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/menu/menu_icons.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace zelium {

namespace {

using views::MenuIcon;

// The menu's own command ids. Those that run a browser command say which in
// GetBrowserCommand(), for its shortcut and whether it is enabled.
enum Command {
  kNewTab = 1,
  kRestoreTab,
  kNewSplitView,
  kCreateSpace,
  kHideSidebar,
  kSidebarOnRight,
  kToolbarOnTop,
  kTreeTabs,
  kCustomizeToolbar,
  kSidebarSettings,
  kSettings,
};

std::optional<int> GetBrowserCommand(int command_id) {
  switch (command_id) {
    case kNewTab:
      // The powerbar, see powerbar.h.
      return IDC_NEW_TAB;
    case kRestoreTab:
      return IDC_RESTORE_TAB;
    case kNewSplitView:
      return IDC_NEW_SPLIT_TAB;
    case kHideSidebar:
      // Hides the sidebar or puts it back, see sidebar_hide.h.
      return IDC_TOGGLE_VERTICAL_TABS_COLLAPSE;
    case kSidebarOnRight:
      return IDC_BROWSER_LAYOUT_VERTICAL_RIGHT;
    case kCustomizeToolbar:
      return IDC_SHOW_CUSTOMIZE_CHROME_TOOLBAR;
    case kSettings:
      // The browser's settings, as the app menu's Settings item, with its
      // Ctrl+, shortcut.
      return IDC_OPTIONS;
    default:
      return std::nullopt;
  }
}

class SidebarContextMenu : public views::ContextMenuController,
                           public ui::SimpleMenuModel::Delegate {
 public:
  SidebarContextMenu(TabStripRegionView& region, BrowserView& browser_view)
      : region_(region), browser_view_(browser_view) {
    region.set_context_menu_controller(this);
  }
  SidebarContextMenu(const SidebarContextMenu&) = delete;
  SidebarContextMenu& operator=(const SidebarContextMenu&) = delete;
  // Goes with the region, after the region's own destructor: the menu's
  // runner closes a menu still open before the model it shows goes, and the
  // locks let the strip go (members in reverse order). The closed callback
  // finds no `this` then.
  ~SidebarContextMenu() override = default;

  // Shows the menu at `point`, in screen coordinates, unless it is on one of
  // the toolbar's views in the strip: one that takes no right click shows no
  // menu. The empty room of the toolbar's rows moves the window and has this
  // menu, as the room below the tabs does. Returns whether it did.
  bool ShowAt(const gfx::Point& point, ui::mojom::MenuSourceType source_type) {
    gfx::Point in_region = point;
    views::View::ConvertPointFromScreen(&*region_, &in_region);
    if (const std::optional<bool> toolbar_caption =
            IsSidebarToolbarCaption(*region_, in_region);
        toolbar_caption.has_value() && !*toolbar_caption) {
      return false;
    }
    // The last menu's runner goes before its model, and tells this nothing
    // more: what it held goes with it.
    weak_factory_.InvalidateWeakPtrs();
    menu_runner_.reset();
    OnMenuClosed();
    menu_model_ = BuildModel();
    // As a tab's menu does: an expanded strip stays so while the menu is
    // open. A strip that floats, hidden or in zen mode, stays in sight, with
    // the pointer on the menu beside it or out of the window.
    expand_on_hover_lock_ =
        region_->GetExpandOnHoverLock(ExpandOnHoverLockType::kKeepCurrentState);
    reveal_hold_ = IsSidebarFloating(&*browser_view_)
                       ? HoldZenModeSideChromeReveal(*browser_view_)
                       : base::ScopedClosureRunner();
    menu_runner_ = std::make_unique<views::MenuRunner>(
        menu_model_.get(),
        views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU,
        base::BindRepeating(&SidebarContextMenu::OnMenuClosed,
                            weak_factory_.GetWeakPtr()));
    menu_runner_->RunMenuAt(region_->GetWidget(), nullptr,
                            gfx::Rect(point, gfx::Size()),
                            views::MenuAnchorPosition::kTopLeft, source_type);
    return true;
  }

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    ShowAt(point, source_type);
  }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdChecked(int command_id) const override {
    const PrefService* const prefs = browser_view_->GetProfile()->GetPrefs();
    switch (command_id) {
      case kSidebarOnRight:
        return browser_view_->IsVerticalTabStripRightAligned();
      case kToolbarOnTop:
        return prefs->GetBoolean(kToolbarOnTopPref);
      case kTreeTabs:
        return prefs->GetBoolean(kTreeTabsPref);
      default:
        return false;
    }
  }

  bool IsCommandIdEnabled(int command_id) const override {
    BrowserWindowInterface* const browser = browser_view_->browser();
    TabStripModel* const tab_strip = browser->GetTabStripModel();
    switch (command_id) {
      case kNewSplitView: {
        // The command does nothing for a tab already in a split view.
        const tabs::TabInterface* const active_tab = tab_strip->GetActiveTab();
        if (!active_tab || active_tab->IsSplit()) {
          return false;
        }
        break;
      }
      case kCreateSpace:
        return WorkspaceModel::ForModel(tab_strip) != nullptr;
      default:
        break;
    }
    const std::optional<int> browser_command = GetBrowserCommand(command_id);
    return !browser_command ||
           chrome::IsCommandEnabled(browser, *browser_command);
  }

  bool GetAcceleratorForCommandId(int command_id,
                                  ui::Accelerator* accelerator) const override {
    const std::optional<int> browser_command = GetBrowserCommand(command_id);
    if (!browser_command) {
      return false;
    }
    if (browser_view_->GetAcceleratorForCommandId(*browser_command,
                                                  accelerator)) {
      return true;
    }
    // Ctrl+S runs a command of its own, which hides the sidebar while
    // "Use Ctrl+S to hide and show the sidebar" is on and saves the page
    // otherwise.
    return command_id == kHideSidebar &&
           browser_view_->GetProfile()->GetPrefs()->GetBoolean(
               prefs::kVerticalCollapseShortcut) &&
           browser_view_->GetAcceleratorForCommandId(IDC_CTRL_S_SHORTCUT,
                                                     accelerator);
  }

  void ExecuteCommand(int command_id, int event_flags) override {
    // The strip is the pointer's again before the command: hiding the
    // sidebar, putting it back or on the other side would otherwise find it
    // held.
    reveal_hold_.RunAndReset();
    BrowserWindowInterface* const browser = browser_view_->browser();
    if (const std::optional<int> browser_command =
            GetBrowserCommand(command_id)) {
      chrome::ExecuteCommand(browser, *browser_command);
      return;
    }
    PrefService* const prefs = browser_view_->GetProfile()->GetPrefs();
    switch (command_id) {
      case kCreateSpace:
        CreateWorkspaceInStrip(browser->GetTabStripModel());
        return;
      case kToolbarOnTop:
        prefs->SetBoolean(kToolbarOnTopPref,
                          !prefs->GetBoolean(kToolbarOnTopPref));
        return;
      case kTreeTabs:
        prefs->SetBoolean(kTreeTabsPref, !prefs->GetBoolean(kTreeTabsPref));
        return;
      case kSidebarSettings:
        chrome::ShowSettingsSubPage(browser, chrome::kAppearanceSubPage);
        return;
      default:
        NOTREACHED();
    }
  }

 private:
  std::unique_ptr<ui::SimpleMenuModel> BuildModel() {
    auto model = std::make_unique<ui::SimpleMenuModel>(this);
    const auto add = [&model](int command_id, int message_id, MenuIcon icon) {
      model->AddItemWithStringId(command_id, message_id);
      model->SetIcon(*model->GetIndexOfCommandId(command_id),
                     views::GetMenuIcon(icon));
    };
    const auto add_check = [&model](int command_id, int message_id,
                                    MenuIcon icon) {
      model->AddCheckItemWithStringId(command_id, message_id);
      model->SetIcon(*model->GetIndexOfCommandId(command_id),
                     views::GetMenuIcon(icon));
    };
    const bool right_aligned = browser_view_->IsVerticalTabStripRightAligned();

    add(kNewTab, IDS_NEW_TAB, MenuIcon::kPlus);
    add(kRestoreTab, IDS_RESTORE_TAB, MenuIcon::kRotateCcw);
    // "New split view with current tab", which says what the menu of a tab
    // needs to and this one doesn't, where UsesShortMenuLabels().
    add(kNewSplitView, IDS_TAB_CXMENU_NEW_SPLIT_WITH_CURRENT,
        MenuIcon::kColumns2);
    SetShortMenuLabel(*model, kNewSplitView,
                      IDS_ZELIUM_SIDEBAR_MENU_NEW_SPLIT_VIEW);
    model->AddSeparator(ui::NORMAL_SEPARATOR);

    add(kCreateSpace, IDS_ZELIUM_SIDEBAR_MENU_CREATE_SPACE,
        MenuIcon::kLayersPlus);
    model->AddSeparator(ui::NORMAL_SEPARATOR);

    // The sidebar's icon on its side of the window. The other side is the
    // swap of sides, so that no two items have the same icon. Hide/Show is an
    // action item rather than a check so its shortcut aligns flush-right with
    // the tab shortcuts above. It turns compact mode on and off, and is here
    // while that hides the sidebar.
    if (CompactModeHidesSidebar(&*browser_view_)) {
      add(kHideSidebar,
          IsSidebarHidden(&*browser_view_)
              ? IDS_ZELIUM_SIDEBAR_MENU_SHOW_SIDEBAR
              : IDS_ZELIUM_SIDEBAR_MENU_HIDE_SIDEBAR,
          right_aligned ? MenuIcon::kPanelRight : MenuIcon::kPanelLeft);
    }
    add_check(kSidebarOnRight, IDS_SETTINGS_ZELIUM_SIDEBAR_ON_RIGHT,
              MenuIcon::kArrowRightLeft);
    add_check(kToolbarOnTop, IDS_ZELIUM_SIDEBAR_MENU_TOOLBAR_ON_TOP,
              MenuIcon::kPanelTop);
    add_check(kTreeTabs, IDS_SETTINGS_ZELIUM_TREE_TABS, MenuIcon::kListTree);
    model->AddSeparator(ui::NORMAL_SEPARATOR);

    // The icons of the app menu's Customize Chrome and Settings, the pencil
    // and the gear. The sliders tune the sidebar, so that its settings and the
    // browser's differ at a glance.
    add(kCustomizeToolbar, IDS_SHOW_CUSTOMIZE_CHROME_TOOLBAR,
        MenuIcon::kPencil);
    add(kSidebarSettings, IDS_ZELIUM_SIDEBAR_MENU_SETTINGS,
        MenuIcon::kSlidersHorizontal);
    add(kSettings, IDS_SETTINGS, MenuIcon::kSettings);
    return model;
  }

  void OnMenuClosed() {
    // After the command, if one was chosen. The runner and the model stay
    // until the next menu: this is called from within the runner.
    expand_on_hover_lock_.reset();
    reveal_hold_.RunAndReset();
  }

  const raw_ref<TabStripRegionView> region_;
  const raw_ref<BrowserView> browser_view_;
  std::unique_ptr<ui::SimpleMenuModel> menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  std::unique_ptr<ExpandOnHoverLock> expand_on_hover_lock_;
  base::ScopedClosureRunner reveal_hold_;
  base::WeakPtrFactory<SidebarContextMenu> weak_factory_{this};
};

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::SidebarContextMenu*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SidebarContextMenu, kSidebarContextMenuKey)

}  // namespace

void InstallSidebarContextMenu(TabStripRegionView& region,
                               BrowserView& browser_view) {
  if (browser_view.browser()->GetType() !=
      BrowserWindowInterface::TYPE_NORMAL) {
    return;
  }
  region.SetProperty(
      kSidebarContextMenuKey,
      std::make_unique<SidebarContextMenu>(region, browser_view));
}

bool ShowSidebarContextMenuAt(BrowserView& browser_view,
                              const gfx::Point& point_in_screen,
                              ui::mojom::MenuSourceType source_type) {
  if (source_type == ui::mojom::MenuSourceType::kKeyboard) {
    return false;
  }
  TabStripRegionView* const region = browser_view.tab_strip_view();
  SidebarContextMenu* const menu =
      region ? region->GetProperty(kSidebarContextMenuKey) : nullptr;
  if (!menu || !region->IsDrawn() || !region->GetWidget()) {
    return false;
  }
  // Only where the window has the strip under the point: not where the bar
  // with the window buttons, open over a floating strip, is.
  views::View* const root = region->GetWidget()->GetRootView();
  gfx::Point in_root = point_in_screen;
  views::View::ConvertPointFromScreen(root, &in_root);
  const views::View* const target = root->GetEventHandlerForPoint(in_root);
  if (!target || !region->Contains(target)) {
    return false;
  }
  return menu->ShowAt(point_in_screen, source_type);
}

}  // namespace zelium
