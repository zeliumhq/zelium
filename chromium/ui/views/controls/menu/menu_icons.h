// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_CONTROLS_MENU_MENU_ICONS_H_
#define UI_VIEWS_CONTROLS_MENU_MENU_ICONS_H_

#include <optional>
#include <string>

#include "ui/base/models/image_model.h"
#include "ui/views/views_export.h"

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace views {

// zelium: the outline icons of menus, lucide's (ISC licence), the set Sonora's
// menus draw. See docs/menus.md.
enum class MenuIcon {
  kActivity,
  kAppWindow,
  kArrowDownToLine,
  kArrowDownUp,
  kArrowLeft,
  kArrowLeftToLine,
  kArrowRight,
  kArrowRightLeft,
  kArrowRightToLine,
  kArrowUpToLine,
  kAudioLines,
  kBan,
  kBookA,
  kBookmark,
  kBookmarkPlus,
  kBookMinus,
  kBookOpen,
  kBookOpenText,
  kBookPlus,
  kBuilding2,
  kCaptions,
  kCast,
  kCheck,
  kChevronRight,
  kChevronsDown,
  kChevronsUp,
  kCircleCheck,
  kCircleDot,
  kCircleSmall,
  kClipboardPaste,
  kClipboardType,
  kCodeXml,
  kColumns2,
  kCopy,
  kCopyPlus,
  kCopyX,
  kDownload,
  kEarth,
  kEraser,
  kEye,
  kEyeOff,
  kFile,
  kFileCheck,
  kFileClock,
  kFolderOpen,
  kFolderPlus,
  kGlobe,
  kGrid2x2Plus,
  kGrid2x2X,
  kGrip,
  kGroup,
  kHatGlasses,
  kHistory,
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
  kLayoutGrid,
  kLibraryBig,
  kLink,
  kListTree,
  kListX,
  kMaximize2,
  kMinimize,
  kMinimize2,
  kMinus,
  kMoon,
  kMoonStar,
  kMousePointerClick,
  kPalette,
  kPanelBottom,
  kPanelBottomClose,
  kPanelLeft,
  kPanelLeftClose,
  kPanelLeftOpen,
  kPanelRight,
  kPanelRightClose,
  kPanelTop,
  kPanelTopClose,
  kPause,
  kPencil,
  kPictureInPicture,
  kPilcrow,
  kPilcrowLeft,
  kPilcrowRight,
  kPin,
  kPinOff,
  kPlay,
  kPlus,
  kPrinter,
  kPuzzle,
  kQrCode,
  kRedo,
  kRefreshCw,
  kRepeat,
  kReplace,
  kRotateCcw,
  kRotateCcwSquare,
  kRotateCw,
  kRotateCwSquare,
  kRows2,
  kSave,
  kScanSearch,
  kScissors,
  kSearch,
  kSend,
  kSettings,
  kShield,
  kSlidersHorizontal,
  kSmile,
  kSmilePlus,
  kSpellCheck,
  kSpellCheck2,
  kSquareArrowOutUpRight,
  kSquareMousePointer,
  kSquarePlus,
  kStar,
  kTextSelect,
  kTrash,
  kUndo,
  kUngroup,
  kUnlink,
  kUserRound,
  kVolume,
  kVolumeX,
  kWrench,
  kX,
  kZoomIn,
  kZoomOut,
};

// How big a menu draws these icons, in DIP.
inline constexpr int kMenuIconSize = 14;

VIEWS_EXPORT const gfx::VectorIcon& GetMenuVectorIcon(MenuIcon icon);

// `icon` in the colour of menu icons at kMenuIconSize. A menu item recolours
// it when it is disabled or selected, as it does Chromium's own icons.
VIEWS_EXPORT ui::ImageModel GetMenuIcon(MenuIcon icon);

// The icon of the command `command_id` of a layer above views, such as
// Chrome's IDC_* commands, or none.
using MenuIconResolver = std::optional<MenuIcon> (*)(int command_id);

// Sets the resolver MenuModelAdapter asks for the icon of an item its model
// gives none, so an item has its command's icon in every menu that shows it.
// Chrome sets it once at startup (docs/menus.md).
VIEWS_EXPORT void SetMenuIconResolver(MenuIconResolver resolver);

// GetMenuIcon() of the icon the resolver gives `command_id`, or an empty image
// when there is no resolver or it gives none.
VIEWS_EXPORT ui::ImageModel GetFallbackMenuIcon(int command_id);

// `text`, an emoji such as a workspace's, drawn in the colour of menu icons at
// kMenuIconSize, to stand where an item's icon does.
VIEWS_EXPORT ui::ImageModel GetTextMenuIcon(const std::u16string& text);

}  // namespace views

#endif  // UI_VIEWS_CONTROLS_MENU_MENU_ICONS_H_
