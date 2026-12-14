// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_ZONES_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_ZONES_H_

#include <array>
#include <cstddef>
#include <optional>

#include "base/scoped_observation.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/rrect_f.h"
#include "ui/views/layout/layout_types.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_tracker.h"

class BrowserView;
class PinnedToolbarActionsContainer;
class ToolbarView;

namespace gfx {
class Canvas;
class Point;
class Rect;
}  // namespace gfx

namespace ui {
class MouseEvent;
}  // namespace ui

namespace views {
class FlexLayout;
class LayoutManagerBase;
}  // namespace views

// The zones of the toolbar in the strip (sidebar_toolbar.h) and the views the
// strip adds to the toolbar and to its zones, with the lookups the strip's
// other parts share: which zone, which child of the toolbar, which item.
// Only for the sidebar_toolbar*.cc files.
namespace zelium::sidebar_toolbar_internal {

// Metrics of the toolbar in the strip that its layout and the drag of its
// items share, from design/compact-layout.html; the others are in
// sidebar_metrics.h and sidebar_toolbar_layout.cc.
// The least room between the items of a row's two zones, however full the
// row: the groups stay apart, as navigation from the rest. A few times the
// spacing of a zone's items, under half a button.
inline constexpr int kZoneGap = 12;
// The row above the foot, with the workspaces' dots and plus by default. It
// takes room only while it has something to show.
inline constexpr int kAboveFootHeight = 34;

// The toolbar's buttons are in six zones of the strip: the first row has one
// at each end; the foot has one at each end and one in its middle; the row
// above the foot has one, its items in the middle. A button is in the zone
// the user dragged it to (kToolbarZonesPref), or in the one it has by
// default: the app menu and the collapse button at the first row's end at the
// window's edge, back, forward and reload at its other end, the profile at
// the foot's end, the workspaces' dots and plus above the foot, everything
// else from the foot's start. The foot's middle has nothing by default. See
// docs/toolbar-zones.md.
enum class Zone {
  // The first row's end at the window's edge. Its list in the pref goes from
  // the edge, whichever side that is.
  kTopNear,
  // The first row's other end.
  kTopFar,
  kFootStart,
  // The foot's middle, its items in the middle of the strip while they have
  // the room there, see LayoutSidebarToolbar().
  kFootCenter,
  kFootEnd,
  // The row above the foot, its items in the middle. It takes room only
  // while it has something to show.
  kAboveFoot,
};

inline constexpr std::array<Zone, 6> kZones = {
    Zone::kTopNear,    Zone::kTopFar,  Zone::kFootStart,
    Zone::kFootCenter, Zone::kFootEnd, Zone::kAboveFoot};

// Set on the toolbar children the strip asked the toolbar's flex layout to
// ignore, see PrepareSidebarToolbarLayout().
extern const ui::ClassProperty<bool>* const kIgnoredBySidebarKey;

// The browser view of the window `view` is in; null when it is in none.
BrowserView* GetBrowserViewOf(const views::View& view);

// One of the six zones. A flex layout of its own, like the toolbar's, lets
// containers with animating layouts, like the extensions, size themselves.
class SidebarZone : public views::View,
                    public views::ViewTargeterDelegate,
                    public views::ViewObserver {
  METADATA_HEADER(SidebarZone, views::View)

 public:
  SidebarZone(Zone zone, PinnedToolbarActionsContainer* actions);
  SidebarZone(const SidebarZone&) = delete;
  SidebarZone& operator=(const SidebarZone&) = delete;
  ~SidebarZone() override;

  // The pinned buttons belong to Chromium's container, which keeps them in
  // lists of its own: they go back to it rather than with a zone, when the
  // window closes with the toolbar in the strip. All of them, from every zone,
  // with the first zone to go: the container may be in this one, and its
  // buttons are not to outlive it. Every one a zone has, not only those of
  // the actions still pinned: the container's lists and a removal it may
  // have queued point to them, and one deleted with a zone was used after it
  // was freed. This happens as the toolbar starts to go, before View::~View()
  // drops its layout: the buttons of the zones keep flex rules that point
  // into that layout, and adding a button to the container lays them out.
  void RestorePinnedButtons();

  Zone zone() const { return zone_; }
  int spacing() const { return spacing_; }

  // views::View:
  void ViewHierarchyChanged(
      const views::ViewHierarchyChangedDetails& details) override;

  // views::ViewObserver:
  void OnViewHierarchyWillBeDeleted(views::View* observed_view) override;

  // Puts the layers of the zones' items back in the order of the views,
  // after one of them was drawn over the others (ZoneMotion). The zones have
  // no layers: this orders the children of the layer they paint to.
  void RestackLayers() { ReorderLayers(); }

  // The disabled button the user may drag that is at `point`, if one is.
  views::View* GetDisabledItemAt(const gfx::Point& point) const;

  const views::FlexLayout& layout() const;

  void SetMainAxisAlignment(views::LayoutAlignment alignment);

  // Whether the items are at the zone's right end (in a left-to-right
  // window).
  bool aligned_to_end() const;

  // views::ViewTargeterDelegate:
  // Only the buttons take events: the space between them drags the window.
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override;
  // A disabled view takes no events, so a forward button with nowhere to go
  // couldn't be dragged, and that is what it is most of the time. The zone
  // takes the events over such a button, and ItemDragger drags the button.
  views::View* TargetForRect(views::View* root, const gfx::Rect& rect) override;

  // views::View:
  // A press on a disabled button goes no further, as when the button itself
  // took it.
  bool OnMousePressed(const ui::MouseEvent& event) override;

 private:
  const Zone zone_;
  const int spacing_;
  // Chromium's container of the pinned buttons, see RestorePinnedButtons().
  views::ViewTracker actions_;
  // The toolbar the zone is in.
  base::ScopedObservation<views::View, views::ViewObserver>
      toolbar_observation_{this};
};

// Keeps the place among the toolbar's children of an item that is in a zone:
// the item goes back there when the toolbar leaves the strip, whatever the
// toolbar did with its other children meanwhile.
class ItemPlace : public views::View {
  METADATA_HEADER(ItemPlace, views::View)

 public:
  ItemPlace(views::View* item, Zone home_zone);
  ItemPlace(const ItemPlace&) = delete;
  ItemPlace& operator=(const ItemPlace&) = delete;
  ~ItemPlace() override;

  // Null once the item is gone.
  views::View* item() { return item_.view(); }
  const views::View* item() const { return item_.view(); }
  // The zone the item is in unless the user moved it.
  Zone home_zone() const { return home_zone_; }

 private:
  views::ViewTracker item_;
  const Zone home_zone_;
};

// The room a dragged item lands in, among the items of a zone, while the
// item itself follows the pointer. The zone makes room for it as for the
// item, and the items beside it move aside (ZoneMotion). It shows the plate
// the item has under the pointer, where the item will be: in a row with room
// to spare nothing else moves to tell.
class ItemSlot : public views::View {
  METADATA_HEADER(ItemSlot, views::View)

 public:
  explicit ItemSlot(const views::View& item);
  ItemSlot(const ItemSlot&) = delete;
  ItemSlot& operator=(const ItemSlot&) = delete;
  ~ItemSlot() override;

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  // In the item's coordinates, which are the slot's.
  const gfx::RRectF plate_;
};

// What a child of the toolbar is to the strip.
enum class Slot {
  // Hidden: the strip has no overflow.
  kOverflow,
  kAddress,
  // On their way into the zones: the app menu and the collapse button, what
  // the toolbar has before the address field, what it has after it, and the
  // profile.
  kAppMenu,
  kCollapse,
  kTopItem,
  kFootItem,
  kAvatar,
  // The workspaces' dots and plus, which the strip adds to the toolbar on
  // their way into the zones.
  kSpaces,
  // What the strip added to the toolbar: the zones and the places of their
  // items.
  kOwn,
};

// The address field, or what keeps its place while the field is in the
// powerbar (powerbar.h).
const views::View* GetAddressView(ToolbarView& toolbar);

// What `child`, the toolbar's child at `child_index`, is to the strip.
// `address_index` is the index of GetAddressView() among the toolbar's
// children.
Slot GetSlot(ToolbarView& toolbar,
             const views::View* child,
             size_t child_index,
             std::optional<size_t> address_index);

// The toolbar's own flex layout.
const views::LayoutManagerBase& GetToolbarLayout(const ToolbarView& toolbar);

SidebarZone* FindZone(const ToolbarView& toolbar, Zone zone);

// Whether the layout of the parent of `view` lets it show. A view may hide
// itself, and a layout may hide it for lack of room; a view that hid itself
// stays hidden wherever it goes. For the views of a zone, of the toolbar and
// of Chromium's container of the pinned buttons, whose layouts all keep that
// apart.
bool CanBeVisibleInParent(const views::View& view);

// Chromium's container of the pinned buttons, among the toolbar's children or
// in a zone.
PinnedToolbarActionsContainer* FindActionsContainer(const ToolbarView& toolbar);

// Whether a zone lays `child` out where it shows: not a hidden one, nor the
// dragged item or an empty container of pinned buttons, which it ignores.
bool IsLaidOut(const views::View& child);

// Whether the row above the foot has something to show, and so its room: an
// item with a width, or the slot of one dragged there. The workspaces' dots
// hide with a single workspace.
bool IsAboveFootShown(const ToolbarView& toolbar);

}  // namespace zelium::sidebar_toolbar_internal

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_ZONES_H_
