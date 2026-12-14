// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_CONTROLS_MENU_MENU_ICONS_H_
#define UI_VIEWS_CONTROLS_MENU_MENU_ICONS_H_

#include "ui/base/models/image_model.h"
#include "ui/views/views_export.h"

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace views {

// zelium: the outline icons of menus, lucide's (ISC licence), the set Sonora's
// menus draw. See docs/menus.md.
enum class MenuIcon {
  kAppWindow,
  kArrowDownToLine,
  kArrowLeft,
  kArrowLeftToLine,
  kArrowRight,
  kArrowRightLeft,
  kArrowRightToLine,
  kArrowUpToLine,
  kBookMinus,
  kBookOpen,
  kBookOpenText,
  kBookPlus,
  kCaptions,
  kCast,
  kCheck,
  kChevronRight,
  kClipboardPaste,
  kClipboardType,
  kCodeXml,
  kColumns2,
  kCopy,
  kCopyPlus,
  kCopyX,
  kDownload,
  kGlobe,
  kGroup,
  kHatGlasses,
  kHouse,
  kImage,
  kInfo,
  kKeyRound,
  kKeyBackspace,
  kKeyDown,
  kKeyEnter,
  kKeyLeft,
  kKeyRight,
  kKeyShift,
  kKeySpace,
  kKeyUp,
  kLanguages,
  kLayersPlus,
  kLink,
  kListTree,
  kMinimize,
  kMoon,
  kPanelLeft,
  kPanelRight,
  kPanelTop,
  kPause,
  kPencil,
  kPictureInPicture,
  kPilcrow,
  kPin,
  kPinOff,
  kPlay,
  kPlus,
  kPrinter,
  kQrCode,
  kRedo,
  kRefreshCw,
  kRepeat,
  kRotateCcw,
  kRotateCcwSquare,
  kRotateCw,
  kRotateCwSquare,
  kSave,
  kScanSearch,
  kScissors,
  kSearch,
  kSend,
  kSettings,
  kSlidersHorizontal,
  kSmile,
  kSpellCheck,
  kSquareArrowOutUpRight,
  kSquareMousePointer,
  kTextSelect,
  kTrash,
  kUndo,
  kUngroup,
  kUnlink,
  kUserRound,
  kVolume,
  kVolumeX,
  kX,
};

// How big a menu draws these icons, in DIP.
inline constexpr int kMenuIconSize = 14;

VIEWS_EXPORT const gfx::VectorIcon& GetMenuVectorIcon(MenuIcon icon);

// `icon` in the colour of menu icons at kMenuIconSize. A menu item recolours
// it when it is disabled or selected, as it does Chromium's own icons.
VIEWS_EXPORT ui::ImageModel GetMenuIcon(MenuIcon icon);

}  // namespace views

#endif  // UI_VIEWS_CONTROLS_MENU_MENU_ICONS_H_
