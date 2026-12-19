// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_ITEMS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_ITEMS_H_

#include <cstddef>
#include <memory>
#include <string>

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_zones.h"
#include "ui/base/class_property.h"

class PinnedActionToolbarButton;
class PinnedToolbarActionsContainer;
class ToolbarView;

namespace views {
class FlexSpecification;
class View;
}  // namespace views

// Which of the toolbar's items is in which zone of the strip
// (sidebar_toolbar_zones.h): their names, the zones they have by default, and
// the places kToolbarZonesPref keeps for them. Only for the
// sidebar_toolbar*.cc files.
namespace zelium::sidebar_toolbar_internal {

// Set on a button of the toolbar while it has the strip's flex rule: back,
// forward, reload and the collapse button (SetStripFlexRules()), and the
// pinned buttons in their zones (GetPinnedButtonFlex()). The rule it has in
// the top toolbar, when it has one of its own, is kept meanwhile
// (kTopToolbarFlexKey). ReleaseFromStrip() gives a pinned button its rule
// back.
extern const ui::ClassProperty<bool>* const kStripFlexKey;
extern const ui::ClassProperty<views::FlexSpecification*>* const
    kTopToolbarFlexKey;

// The name of the toolbar's `item` in the lists of kToolbarZonesPref.
std::string GetItemId(ToolbarView& toolbar, const views::View* item);

// Writes the zones' lists with the item `id` at `index` of `zone`, counted
// without that item. Every window of the profile rearranges its zones from
// the pref, this one too (ToolbarPlaceWatcher).
void MoveItem(ToolbarView& toolbar,
              const std::string& id,
              Zone zone,
              size_t index);

// Moves the toolbar's buttons into the zones they have by default, each
// leaving an ItemPlace where it was. As it makes the zones, as the toolbar
// moves into the strip, it takes the pinned buttons out of Chromium's
// container too, into the container's zone, before it, in one go. Returns
// whether there were any, or whether a pinned button joined a zone since the
// last call (AddPinnedButton(), PinPoppedOutButton()): the toolbar may get a
// button while it is in the strip, and the user may pin one. ArrangeZones()
// then puts them where the user has them.
bool AdoptItems(ToolbarView& toolbar);

// The two ways a pinned button joins the zones while the toolbar is in the
// strip, the zones of a toolbar that has them; Chromium's container `actions`
// calls them through the hooks of sidebar_toolbar.h. Each puts the button
// where kToolbarZonesPref has it; one the pref has no place for goes to the
// end of the foot's start when the container is in the first row, and the
// pref keeps it there as if the user had dropped it there: the first row is
// full with the navigation buttons in a strip of usual width, and a new
// button there gave way at once (GetPinnedButtonFlex()), pinned but nowhere
// to see. Otherwise it goes before the container, as ArrangeZones() places a
// pinned button the pref doesn't list. The next layout arranges the zones,
// with the button in the container's list by then.
//
// AddPinnedButton() adds `button`, which the container made for an action the
// user pinned, straight to its zone: the container's animating layout never
// has it. Returns the button, for the container's list. Into the container,
// as in the top toolbar, when it is in no zone.
PinnedActionToolbarButton* AddPinnedButton(
    ToolbarView& toolbar,
    PinnedToolbarActionsContainer& actions,
    std::unique_ptr<PinnedActionToolbarButton> button);
// PinPoppedOutButton() moves `button`, which shows for a while in the
// container (popped out, as that of an open side panel) and whose action the
// user pinned, out of the container into its zone. The container's layout is
// at rest before the button goes and after, as AdoptItems() leaves it.
void PinPoppedOutButton(ToolbarView& toolbar,
                        PinnedToolbarActionsContainer& actions,
                        PinnedActionToolbarButton& button);

// Puts every item into the zone and the place kToolbarZonesPref has for it.
// An item the pref doesn't list is in its zone by default, after the items
// of that zone that the toolbar has before it; the app menu and the collapse
// button the pref doesn't list are at the window's edge, the app menu
// outermost; a pinned button the pref doesn't list is before Chromium's
// container, wherever that is.
void ArrangeZones(ToolbarView& toolbar);

// Whether ArrangeZones() last arranged the zones for a strip on the other
// side than the one the toolbar is in now: the near zone's order turns round
// when the strip changes sides.
bool IsArrangedForOtherSide(const ToolbarView& toolbar);

}  // namespace zelium::sidebar_toolbar_internal

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_ITEMS_H_
