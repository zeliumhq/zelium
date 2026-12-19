// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/zelium/command_menu_icons.h"

#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "ui/menus/simple_menu_model.h"

namespace zelium {

namespace {

using views::MenuIcon;

// chrome_command_ids.h names the first spelling suggestion and the first
// language of the spell checker; the others take the ids after them, up to
// the next id it names.
constexpr int kLastSpellingSuggestion = IDC_SPELLCHECK_LANGUAGES_FIRST - 1;
constexpr int kLastSpellcheckLanguage = IDC_CHECK_SPELLING_WHILE_TYPING - 1;

}  // namespace

std::optional<MenuIcon> GetCommandMenuIcon(int command_id) {
  if (command_id >= IDC_SPELLCHECK_SUGGESTION_0 &&
      command_id <= kLastSpellingSuggestion) {
    return MenuIcon::kReplace;
  }
  if (command_id >= IDC_SPELLCHECK_LANGUAGES_FIRST &&
      command_id <= kLastSpellcheckLanguage) {
    return MenuIcon::kBookA;
  }
  switch (command_id) {
    // Navigation and the page.
    case IDC_BACK:
      return MenuIcon::kArrowLeft;
    case IDC_FORWARD:
      return MenuIcon::kArrowRight;
    case IDC_RELOAD:
    case IDC_CONTENT_CONTEXT_RELOADFRAME:
    case IDC_CONTENT_CONTEXT_RELOAD_PACKAGED_APP:
    case IDC_CONTENT_CONTEXT_RESTART_PACKAGED_APP:
      return MenuIcon::kRotateCw;
    case IDC_RELOAD_BYPASSING_CACHE:
      return MenuIcon::kRefreshCw;
    case IDC_RELOAD_CLEARING_CACHE:
      return MenuIcon::kEraser;
    case IDC_SAVE_PAGE:
      return MenuIcon::kSave;
    case IDC_PRINT:
      return MenuIcon::kPrinter;
    case IDC_FIND:
      return MenuIcon::kSearch;
    case IDC_ROUTE_MEDIA:
    case IDC_MEDIA_TOOLBAR_CONTEXT_SHOW_OTHER_SESSIONS:
      return MenuIcon::kCast;
    case IDC_SEND_TAB_TO_SELF:
      return MenuIcon::kSend;
    case IDC_CONTENT_CONTEXT_GENERATE_QR_CODE:
      return MenuIcon::kQrCode;
    case IDC_CONTENT_CONTEXT_TRANSLATE:
    case IDC_CONTENT_CONTEXT_PARTIAL_TRANSLATE:
    case IDC_CONTENT_CONTEXT_SYSTEM_TRANSLATE:
      return MenuIcon::kLanguages;
    case IDC_VIEW_SOURCE:
    case IDC_CONTENT_CONTEXT_VIEWFRAMESOURCE:
      return MenuIcon::kCodeXml;
    case IDC_CONTENT_CONTEXT_INSPECTELEMENT:
    case IDC_CONTENT_CONTEXT_INSPECTELEMENT_WITH_DEVTOOLS:
    case IDC_CONTENT_CONTEXT_INSPECTBACKGROUNDPAGE:
      return MenuIcon::kSquareMousePointer;
    case IDC_CONTENT_CONTEXT_EXIT_FULLSCREEN:
      return MenuIcon::kMinimize;
    case IDC_CONTENT_CONTEXT_OPEN_IN_READING_MODE:
      return MenuIcon::kBookOpenText;
    case IDC_CONTENT_CONTEXT_LISTEN_TO_THIS_PAGE:
      return MenuIcon::kAudioLines;

    // Links, images and media.
    case IDC_CONTENT_CONTEXT_OPENLINKNEWTAB:
    case IDC_CONTENT_CONTEXT_OPENIMAGENEWTAB:
    case IDC_CONTENT_CONTEXT_OPEN_ORIGINAL_IMAGE_NEW_TAB:
    case IDC_CONTENT_CONTEXT_OPENAVNEWTAB:
    case IDC_BOOKMARK_BAR_OPEN_ALL:
      return MenuIcon::kSquareArrowOutUpRight;
    case IDC_CONTENT_CONTEXT_OPENLINKNEWWINDOW:
    case IDC_CONTENT_CONTEXT_OPENLINKWITH:
    case IDC_CONTENT_CONTEXT_OPENLINKBOOKMARKAPP:
    case IDC_BOOKMARK_BAR_OPEN_ALL_NEW_WINDOW:
      return MenuIcon::kAppWindow;
    case IDC_CONTENT_CONTEXT_OPENLINKOFFTHERECORD:
    case IDC_CONTENT_CONTEXT_OPENLINK_ISOLATED:
    case IDC_BOOKMARK_BAR_OPEN_INCOGNITO:
    case IDC_BOOKMARK_BAR_OPEN_ALL_INCOGNITO:
    case IDC_BOOKMARK_BAR_OPEN_ALL_ISOLATED:
      return MenuIcon::kHatGlasses;
    case IDC_CONTENT_CONTEXT_OPENLINKSPLITVIEW:
    case IDC_BOOKMARK_BAR_OPEN_SPLIT_VIEW:
    case IDC_NEW_SPLIT_TAB:
      return MenuIcon::kColumns2;
    case IDC_CONTENT_CONTEXT_OPENLINKINPROFILE:
      return MenuIcon::kUserRound;
    case IDC_CONTENT_CONTEXT_SAVELINKAS:
    case IDC_CONTENT_CONTEXT_SAVEIMAGEAS:
    case IDC_CONTENT_CONTEXT_SAVEAVAS:
    case IDC_CONTENT_CONTEXT_SAVEVIDEOFRAMEAS:
    case IDC_CONTENT_CONTEXT_SAVEPLUGINAS:
      return MenuIcon::kDownload;
    case IDC_CONTENT_CONTEXT_COPYLINKLOCATION:
    case IDC_CONTENT_CONTEXT_COPYLINKTOTEXT:
    case IDC_CONTENT_CONTEXT_RESHARELINKTOTEXT:
    case IDC_CONTENT_CONTEXT_COPYIMAGELOCATION:
    case IDC_CONTENT_CONTEXT_COPYAVLOCATION:
      return MenuIcon::kLink;
    case IDC_CONTENT_CONTEXT_COPYLINKTEXT:
    case IDC_CONTENT_CONTEXT_COPYIMAGE:
    case IDC_CONTENT_CONTEXT_COPYVIDEOFRAME:
    case IDC_CONTENT_CONTEXT_COPY:
      return MenuIcon::kCopy;
    case IDC_CONTENT_CONTEXT_ADD_LINK_TO_READING_LIST:
      return MenuIcon::kBookOpen;
    case IDC_CONTENT_CONTEXT_REMOVELINKTOTEXT:
      return MenuIcon::kUnlink;
    case IDC_CONTENT_CONTEXT_LOAD_IMAGE:
    case IDC_CONTENT_CONTEXT_VIDEO_FRAME:
      return MenuIcon::kImage;
    case IDC_CONTENT_CONTEXT_SEARCHWEBFORIMAGE:
    case IDC_CONTENT_CONTEXT_SEARCHLENSFORIMAGE:
    case IDC_CONTENT_CONTEXT_LENS_REGION_SEARCH:
    case IDC_CONTENT_CONTEXT_WEB_REGION_SEARCH:
    case IDC_CONTENT_CONTEXT_SEARCHWEBFORVIDEOFRAME:
    case IDC_CONTENT_CONTEXT_SEARCHLENSFORVIDEOFRAME:
      return MenuIcon::kScanSearch;
    case IDC_CONTENT_CONTEXT_LOOP:
      return MenuIcon::kRepeat;
    case IDC_CONTENT_CONTEXT_CONTROLS:
      return MenuIcon::kSlidersHorizontal;
    case IDC_CONTENT_CONTEXT_PICTUREINPICTURE:
      return MenuIcon::kPictureInPicture;
    case IDC_CONTENT_CONTEXT_ROTATECW:
      return MenuIcon::kRotateCwSquare;
    case IDC_CONTENT_CONTEXT_ROTATECCW:
      return MenuIcon::kRotateCcwSquare;
    case IDC_LIVE_CAPTION:
    case IDC_CONTENT_CONTEXT_ACCESSIBILITY_LABELS:
    case IDC_CONTENT_CONTEXT_ACCESSIBILITY_LABELS_TOGGLE:
    case IDC_CONTENT_CONTEXT_ACCESSIBILITY_LABELS_TOGGLE_ONCE:
      return MenuIcon::kCaptions;

    // Editing.
    case IDC_CONTENT_CONTEXT_UNDO:
    case IDC_BOOKMARK_BAR_UNDO:
      return MenuIcon::kUndo;
    case IDC_CONTENT_CONTEXT_REDO:
    case IDC_BOOKMARK_BAR_REDO:
      return MenuIcon::kRedo;
    case IDC_CONTENT_CONTEXT_CUT:
    case IDC_CUT:
      return MenuIcon::kScissors;
    case IDC_COPY:
      return MenuIcon::kCopy;
    case IDC_CONTENT_CONTEXT_PASTE:
    case IDC_CONTENT_CONTEXT_FORCE_PASTE:
    case IDC_PASTE:
      return MenuIcon::kClipboardPaste;
    case IDC_CONTENT_CONTEXT_PASTE_AND_MATCH_STYLE:
      return MenuIcon::kClipboardType;
    case IDC_CONTENT_CONTEXT_DELETE:
      return MenuIcon::kTrash;
    case IDC_CONTENT_CONTEXT_SELECTALL:
      return MenuIcon::kTextSelect;
    case IDC_CONTENT_CONTEXT_EMOJI:
      return MenuIcon::kSmile;
    case IDC_CONTENT_CONTEXT_SEARCHWEBFOR:
    case IDC_CONTENT_CONTEXT_SEARCHWEBFORNEWTAB:
    case IDC_CONTENT_CONTEXT_LOOK_UP:
      return MenuIcon::kSearch;
    case IDC_CONTENT_CONTEXT_GOTOURL:
      return MenuIcon::kGlobe;
    case IDC_CONTENT_CONTEXT_GENERATEPASSWORD:
    case IDC_CONTENT_CONTEXT_SHOWALLSAVEDPASSWORDS:
    case IDC_CONTENT_CONTEXT_USE_PASSKEY_FROM_ANOTHER_DEVICE:
    case IDC_CONTENT_CONTEXT_AUTOFILL_FALLBACK_PASSWORDS_SELECT_PASSWORD:
    case IDC_CONTENT_CONTEXT_AUTOFILL_FALLBACK_PASSWORDS_SUGGEST_PASSWORD:
    case IDC_CONTENT_CONTEXT_AUTOFILL_FALLBACK_PASSWORDS_USE_PASSKEY_FROM_ANOTHER_DEVICE:
      return MenuIcon::kKeyRound;
    case IDC_CONTENT_CONTEXT_LANGUAGE_SETTINGS:
    case IDC_CONTENT_CONTEXT_PROTOCOL_HANDLER_SETTINGS:
      return MenuIcon::kSettings;

    // Spelling and the writing direction.
    case IDC_CONTENT_CONTEXT_SPELLING_SUGGESTION:
    case IDC_CONTENT_CONTEXT_NO_SPELLING_SUGGESTIONS:
      return MenuIcon::kReplace;
    case IDC_SPELLCHECK_ADD_TO_DICTIONARY:
      return MenuIcon::kBookPlus;
    case IDC_SPELLCHECK_REMOVE_FROM_DICTIONARY:
      return MenuIcon::kBookMinus;
    case IDC_SPELLCHECK_MENU:
    case IDC_CHECK_SPELLING_WHILE_TYPING:
      return MenuIcon::kSpellCheck;
    case IDC_CONTENT_CONTEXT_SPELLING_TOGGLE:
      return MenuIcon::kSpellCheck2;
    case IDC_SPELLCHECK_MULTI_LINGUAL:
      return MenuIcon::kLanguages;
    case IDC_WRITING_DIRECTION_MENU:
    case IDC_WRITING_DIRECTION_DEFAULT:
      return MenuIcon::kPilcrow;
    case IDC_WRITING_DIRECTION_LTR:
      return MenuIcon::kPilcrowRight;
    case IDC_WRITING_DIRECTION_RTL:
      return MenuIcon::kPilcrowLeft;

    // The window's menu, of a browser or of an app.
    case IDC_MINIMIZE_WINDOW:
      return MenuIcon::kMinus;
    case IDC_MAXIMIZE_WINDOW:
      return MenuIcon::kMaximize2;
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)
    case IDC_RESTORE_WINDOW:
      return MenuIcon::kMinimize2;
#endif
    case IDC_NEW_TAB:
      return MenuIcon::kPlus;
    case IDC_RESTORE_TAB:
      return MenuIcon::kRotateCcw;
    case IDC_BOOKMARK_ALL_TABS:
      return MenuIcon::kBookmarkPlus;
    case IDC_NAME_WINDOW:
      return MenuIcon::kPencil;
    case IDC_BROWSER_LAYOUT_VERTICAL_RIGHT:
      return MenuIcon::kArrowRightLeft;
    case IDC_SHOW_CUSTOMIZE_CHROME_SIDE_PANEL:
      return MenuIcon::kPalette;
    case IDC_SHOW_CUSTOMIZE_CHROME_TOOLBAR:
      return MenuIcon::kPencil;
    case IDC_OPTIONS:
      return MenuIcon::kSettings;
    case IDC_TASK_MANAGER:
    case IDC_TASK_MANAGER_CONTEXT_MENU:
      return MenuIcon::kActivity;
#if BUILDFLAG(IS_LINUX)
    case IDC_USE_SYSTEM_TITLE_BAR:
      return MenuIcon::kPanelTop;
#endif
    case IDC_CLOSE_WINDOW:
      return MenuIcon::kX;
    case IDC_SHOW_AS_TAB:
      return MenuIcon::kSquareArrowOutUpRight;
    case IDC_ZOOM_MENU:
    case IDC_ZOOM_PLUS:
      return MenuIcon::kZoomIn;
    case IDC_ZOOM_NORMAL:
      return MenuIcon::kSearch;
    case IDC_ZOOM_MINUS:
      return MenuIcon::kZoomOut;

    // The New Tab button's menu and the vertical tab strip's.
    case IDC_ADD_NEW_TAB_RECENT_GROUP:
      return MenuIcon::kSquarePlus;
    case IDC_CREATE_NEW_TAB_GROUP:
    case IDC_BOOKMARK_BAR_OPEN_ALL_NEW_TAB_GROUP:
    case IDC_BOOKMARK_BAR_TOGGLE_SHOW_TAB_GROUPS:
      return MenuIcon::kGroup;
    case IDC_TOGGLE_VERTICAL_TABS_EXPAND_ON_HOVER:
      return MenuIcon::kPanelLeftOpen;

    // Bookmarks, in the bookmarks bar and the side panel.
    case IDC_BOOKMARK_BAR_EDIT:
    case IDC_BOOKMARK_BAR_RENAME_FOLDER:
      return MenuIcon::kPencil;
    case IDC_BOOKMARK_BAR_REMOVE:
      return MenuIcon::kTrash;
    case IDC_BOOKMARK_BAR_ADD_NEW_BOOKMARK:
      return MenuIcon::kBookmarkPlus;
    case IDC_BOOKMARK_BAR_NEW_FOLDER:
      return MenuIcon::kFolderPlus;
    case IDC_BOOKMARK_MANAGER:
      return MenuIcon::kLibraryBig;
    case IDC_BOOKMARK_BAR_SUBMENU:
    case IDC_BOOKMARK_BAR_ALWAYS_SHOW:
      return MenuIcon::kBookmark;
    case IDC_BOOKMARK_BAR_SUBMENU_ALWAYS_SHOW:
      return MenuIcon::kEye;
    case IDC_BOOKMARK_BAR_SUBMENU_ALWAYS_HIDE:
      return MenuIcon::kEyeOff;
    case IDC_BOOKMARK_BAR_SUBMENU_ONLY_ON_NTP:
      return MenuIcon::kLayoutGrid;
    case IDC_BOOKMARK_BAR_SHOW_APPS_SHORTCUT:
      return MenuIcon::kGrip;
    case IDC_BOOKMARK_BAR_SHOW_MANAGED_BOOKMARKS:
      return MenuIcon::kBuilding2;

    default:
      return std::nullopt;
  }
}

void RegisterCommandMenuIcons() {
  views::SetMenuIconResolver(&GetCommandMenuIcon);
}

void SetCommandMenuIcons(ui::SimpleMenuModel& model) {
  for (size_t index = 0; index < model.GetItemCount(); ++index) {
    if (const std::optional<MenuIcon> icon =
            GetCommandMenuIcon(model.GetCommandIdAt(index))) {
      model.SetIcon(index, views::GetMenuIcon(*icon));
    }
  }
}

}  // namespace zelium
