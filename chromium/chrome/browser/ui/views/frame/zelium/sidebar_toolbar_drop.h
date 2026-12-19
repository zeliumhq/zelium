// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_DROP_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_DROP_H_

#include <cstddef>
#include <optional>
#include <vector>

// Where an item of the toolbar in the strip that is dragged
// (sidebar_toolbar_drag.h) lands, worked out from what the zones
// (sidebar_toolbar_zones.h) show and nothing else: plain numbers in the
// toolbar's coordinates as on screen, mirrored in a right-to-left window, so
// it is tested without views. See docs/toolbar-zones.md, "The drag".
//
// The item lands where it would be nearest to where it is drawn. Every place
// it may land in the row nearer to it, before, between or after the items of
// each of the row's zones, is a landing: where the item's middle would be
// once it is there, the items beside it having moved aside as the layout
// moves them. The slot goes to the landing whose middle is nearest to the
// dragged item's. A wide item, as the extensions with a few of them pinned,
// is drawn within the strip and its middle never gets near the strip's ends:
// measured against the middles of the items it would land beside, it never
// reached the foot's start or a place beside the profile button. Measured
// against where it would land, every place is the nearest one somewhere.
//
// Only for the sidebar_toolbar*.cc files.
namespace zelium::sidebar_toolbar_internal {

// How much nearer than the slot's own place another place has to be before
// the slot moves there: a pointer resting on the line between two places
// doesn't flick the slot between them, nor does a place that is a pixel or
// two off where the layout would put the item (a button's margin of its own,
// as the profile button has).
inline constexpr float kDropStickiness = 4.0f;

// A child of a zone that shows, but the dragged item and its slot.
struct DropItem {
  // Its index among the zone's children but the dragged item and its slot.
  size_t index = 0;
  // Its edges on screen.
  float left = 0;
  float right = 0;
};

// Which way a zone's items are packed, on screen: towards its left end, its
// middle or its right end. A zone at the strip's left packs its items to the
// left, as the foot's start does in a left-to-right window.
enum class DropPacking { kLeft, kCenter, kRight };

struct DropZone {
  // The zone's edges on screen. An empty zone has its items' end, or their
  // middle, there.
  float left = 0;
  float right = 0;
  DropPacking packing = DropPacking::kLeft;
  // Whether the zone's children run from right to left on screen.
  bool mirrored = false;
  // The space between two of its items.
  float spacing = 0;
  // In a row too full for everything, a zone gives way to the zones beside
  // it that have a higher priority, and keeps its room from those that have
  // a lower one: LayoutSidebarToolbar() gives the first row's zone at the
  // window's edge its room first, and in the foot the end, then the middle.
  int priority = 0;
  // While it shows nothing, a place to land only where the room between
  // what the zones beside it show holds the item with the zone gap on either
  // side, nothing giving way for it: the foot's middle. Its item is then in
  // the middle of the row, or as near to it as that room allows.
  bool needs_room_when_empty = false;
  // How many children it has but the dragged item and its slot.
  size_t count = 0;
  // Those of them that show, in any order.
  std::vector<DropItem> items;
  // The slot, while it is in this zone: its index, as an item's would be,
  // and its edges.
  std::optional<DropItem> slot;
};

struct DropRow {
  // The row's middle, from top to bottom.
  float center_y = 0;
  // How much farther from the dragged item than it is the row counts: the
  // row above the foot while it shows nothing opens only for an item taken
  // well into it.
  float extra_distance = 0;
  // The room the row's items have on screen: the strip's but its padding,
  // and in the first row the window buttons'.
  float left = 0;
  float right = 0;
  // Its zones that show, in any order.
  std::vector<DropZone> zones;
};

// A place to land: the zone `zone` of the row `row`, both indices into what
// ResolveDrop() was given, at `index` among the zone's children but the
// dragged item and its slot.
struct DropPlace {
  size_t row = 0;
  size_t zone = 0;
  size_t index = 0;

  friend bool operator==(const DropPlace&, const DropPlace&) = default;
};

// One place in a row and where the middle of the item would be once it
// lands there.
struct DropLanding {
  // The zone, an index into the row's, and the index among its children but
  // the dragged item and its slot.
  size_t zone = 0;
  size_t index = 0;
  float center = 0;
  // Whether this is where the slot is.
  bool current = false;
};

// The places an item `width` wide may land in `row`, from left to right on
// screen: the zones from left to right, and the places in a zone before,
// between and after what it shows. Two zones beside each other keep
// `zone_gap` between their items. Where the item would be is worked out from
// where the zones' items are:
// - In the zone the slot is in, the slot changes places with the items
//   between where it is and where it goes, which take its room; the others
//   stay. That is where the layout puts them, exactly.
// - In another zone, the slot takes its own room and the space between items
//   beside the items it lands beside, and those move aside as the zone packs
//   its items: away from its end in a zone packed to one, both ways by half
//   in one packed to its middle. The item doesn't leave the room the row
//   leaves the zone: it stops at what a zone beside it with a higher
//   priority shows, `zone_gap` from it, and at the row's ends.
// Places that would come out of order, in a row too full for the item, are
// evened out so that they never go back from right to left.
std::vector<DropLanding> GetDropLandings(const DropRow& row,
                                         float zone_gap,
                                         float width);

// Where an item `width` wide whose middle is at `x`, `y` lands among `rows`:
// in the row whose middle is nearest to `y`, the place of GetDropLandings()
// whose middle is nearest to `x`. The slot's own place counts
// kDropStickiness nearer. Of two places as near as each other, the one on
// the left, unless both are at the same spot and `x` is right of it. Null
// without a row to land in.
std::optional<DropPlace> ResolveDrop(const std::vector<DropRow>& rows,
                                     float zone_gap,
                                     float width,
                                     float x,
                                     float y);

}  // namespace zelium::sidebar_toolbar_internal

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_DROP_H_
