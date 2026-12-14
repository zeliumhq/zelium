// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/location_bar/zelium_address_icons_layout.h"

#include <algorithm>

#include "chrome/browser/ui/views/essentials/essential_home_icon_view.h"
#include "chrome/browser/ui/views/frame/zelium/address_icons.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/location_bar/location_icon_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/views/page_action/page_action_container_view.h"
#include "components/omnibox/browser/location_bar_model.h"
#include "components/security_state/core/security_state.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/view.h"

namespace zelium {

namespace {

// Puts a centered address in the middle of `field` rather than of the room the
// icons beside it leave, as far as `text_bounds` allows. The omnibox centers
// its text in its own bounds, so they keep as much room on either side of it.
void CenterAddressText(const OmniboxViewViews& omnibox_view,
                       const gfx::Rect& field,
                       gfx::Rect& text_bounds) {
  if (omnibox_view.GetHorizontalAlignment() != gfx::ALIGN_CENTER) {
    return;
  }
  // Unelided: the text is elided to the bounds of the last layout, which this
  // narrowed, and a longer address would stay cut to them.
  const int text_width =
      std::min(omnibox_view.GetUnelidedTextWidth(), text_bounds.width());
  const int text_x =
      std::clamp(field.CenterPoint().x() - text_width / 2, text_bounds.x(),
                 text_bounds.right() - text_width);
  const int side = std::min(text_x - text_bounds.x(),
                            text_bounds.right() - text_x - text_width);
  text_bounds.set_x(text_x - side);
  text_bounds.set_width(text_width + 2 * side);
}

}  // namespace

void LayoutAddressIcons(LocationBarView& location_bar,
                        bool keep_shown,
                        const gfx::Rect& field,
                        gfx::Rect& text_bounds) {
  LocationIconView& site_icon = *location_bar.location_icon_view();
  page_actions::PageActionContainerView& page_actions =
      *location_bar.page_action_container();
  views::View* const home_icon = EssentialHomeIconView::Get(location_bar);
  const AddressIcons address_icons = GetAddressIcons(location_bar);
  if (address_icons == AddressIcons::kAsInChromium) {
    ResetAddressIcon(site_icon);
    ResetAddressIcon(page_actions);
    if (home_icon) {
      ResetAddressIcon(*home_icon);
    }
    CenterAddressText(*location_bar.omnibox_view(), field, text_bounds);
    return;
  }

  // What says something the user is to see stays: a warning about the site,
  // a chip, what the page was let or kept from doing.
  const security_state::SecurityLevel security_level =
      location_bar.IsEditingOrEmpty()
          ? security_state::NONE
          : location_bar.GetLocationBarModel()->GetSecurityLevel();
  const bool site_warning = site_icon.GetVisible() &&
                            (security_level == security_state::WARNING ||
                             security_level == security_state::DANGEROUS);
  bool shown = address_icons == AddressIcons::kShown ||
               page_actions.IsFirstVisibleViewChip() || keep_shown;
  // A field without width, as a collapsed strip has it, shows nothing, and at
  // once: the icons have layers, which the field's bounds don't clip.
  const bool has_room = location_bar.width() > 0;
  shown &= has_room;
  // The site's icon is hidden while the field is edited or empty
  // (LocationBarView::Layout()), and fades in when it comes back.
  SetAddressIconShown(site_icon,
                      has_room && site_icon.GetVisible() &&
                          (shown || site_warning),
                      has_room);
  SetAddressIconShown(page_actions, shown, has_room);
  if (home_icon) {
    SetAddressIconShown(*home_icon, shown, has_room);
  }

  // The text has the room of what is out of sight.
  if (!shown) {
    text_bounds.SetHorizontalBounds(
        text_bounds.x(),
        std::max(text_bounds.right(),
                 site_warning && site_icon.x() > text_bounds.x()
                     ? site_icon.x()
                     : field.right()));
  }
  CenterAddressText(*location_bar.omnibox_view(), field, text_bounds);
  OnAddressLaidOut(location_bar);
}

}  // namespace zelium
