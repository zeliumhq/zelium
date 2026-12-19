// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_drop.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace zelium::sidebar_toolbar_internal {

void PrintTo(const DropPlace& place, std::ostream* os) {
  *os << "{row " << place.row << ", zone " << place.zone << ", index "
      << place.index << "}";
}

namespace {

// The strip's metrics with normal density: kZoneGap, the strip's padding,
// the spacing of the foot's items and of the first row's, and a button.
constexpr float kGap = 12;
constexpr float kPadding = 8;
constexpr float kFootSpacing = 2;
constexpr float kTopSpacing = 4;
constexpr float kButton = 28;
// The sidebar's usual width, and the extensions with a few of them pinned
// and the puzzle button, wider than half of it.
constexpr float kStrip = 260;
constexpr float kExtensions = 160;

enum class RowKind { kFirst, kAboveFoot, kFoot };

// The zones of a row, in the order Row has them.
constexpr size_t kNear = 0;
constexpr size_t kFar = 1;
constexpr size_t kStart = 0;
constexpr size_t kMiddle = 1;
constexpr size_t kEnd = 2;

// A zone and an index among its children but the dragged item and its slot.
using Place = std::pair<size_t, size_t>;

// A row of the strip's toolbar laid out as LayoutSidebarToolbar() lays it
// out while it has room for everything: nothing gives way. An item is
// dragged over it, and the slot that goes where ResolveDrop() says is laid
// out with the rest. Zones are lists of their items' widths. The row is laid
// out left to right and then mirrored for a right-to-left window.
class Row {
 public:
  Row(RowKind kind, std::vector<std::vector<float>> zones, float item_width)
      : kind_(kind), zones_(std::move(zones)), item_width_(item_width) {}

  Row& set_strip(float width) {
    strip_ = width;
    return *this;
  }
  Row& set_mirrored(bool mirrored) {
    mirrored_ = mirrored;
    return *this;
  }
  // The first row's end at the window's edge is on the right: the strip is
  // at the window's right.
  Row& set_near_on_right(bool on_right) {
    near_on_right_ = on_right;
    return *this;
  }
  // From the strip's side at the window's edge to where the first row's
  // zones begin: the window buttons' room when they are in the strip.
  Row& set_edge_margin(float margin) {
    edge_margin_ = margin;
    return *this;
  }
  Row& set_slot(std::optional<Place> slot) {
    slot_ = slot;
    return *this;
  }

  const std::optional<Place>& slot() const { return slot_; }
  float item_width() const { return item_width_; }

  // What ResolveDrop() is given for the row.
  DropRow Describe() const {
    const Layout layout = LayOut();
    DropRow row;
    row.left =
        ScreenLeft(layout.room_left, layout.room_right - layout.room_left);
    row.right = row.left + layout.room_right - layout.room_left;
    for (size_t zone = 0; zone < zones_.size(); ++zone) {
      const LaidZone& laid = layout.zones[zone];
      DropZone drop;
      drop.left = ScreenLeft(laid.left, laid.right - laid.left);
      drop.right = drop.left + laid.right - laid.left;
      drop.packing = laid.packing;
      if (mirrored_ && laid.packing != DropPacking::kCenter) {
        drop.packing = laid.packing == DropPacking::kLeft ? DropPacking::kRight
                                                          : DropPacking::kLeft;
      }
      drop.mirrored = mirrored_;
      drop.spacing = Spacing();
      drop.priority = Priority(zone);
      drop.needs_room_when_empty = kind_ == RowKind::kFoot && zone == kMiddle;
      drop.count = zones_[zone].size();
      size_t index = 0;
      for (size_t child = 0; child < laid.lefts.size(); ++child) {
        const bool is_slot =
            slot_ && slot_->first == zone && child == slot_->second;
        const float left = ScreenLeft(laid.lefts[child], laid.widths[child]);
        const DropItem item{is_slot ? slot_->second : index, left,
                            left + laid.widths[child]};
        if (is_slot) {
          drop.slot = item;
        } else {
          drop.items.push_back(item);
          ++index;
        }
      }
      row.zones.push_back(std::move(drop));
    }
    return row;
  }

  // The slot's middle on screen.
  float SlotCenter() const {
    const Layout layout = LayOut();
    const LaidZone& laid = layout.zones[slot_->first];
    return ScreenLeft(laid.lefts[slot_->second], item_width_) + item_width_ / 2;
  }

 private:
  struct LaidZone {
    // The zone's edges, its items' packing, and its children's left edges and
    // widths, the slot's among them, left to right before mirroring.
    float left = 0;
    float right = 0;
    DropPacking packing = DropPacking::kLeft;
    std::vector<float> lefts;
    std::vector<float> widths;
  };
  struct Layout {
    float room_left = 0;
    float room_right = 0;
    std::vector<LaidZone> zones;
  };

  float Spacing() const {
    return kind_ == RowKind::kFirst ? kTopSpacing : kFootSpacing;
  }

  // As GetDropPriority() in sidebar_toolbar_drag.cc has them.
  int Priority(size_t zone) const {
    switch (kind_) {
      case RowKind::kFirst:
        return zone == kNear ? 1 : 0;
      case RowKind::kAboveFoot:
        return 0;
      case RowKind::kFoot:
        return zone == kEnd ? 2 : zone == kMiddle ? 1 : 0;
    }
  }

  float ScreenLeft(float left, float width) const {
    return mirrored_ ? strip_ - left - width : left;
  }

  std::vector<float> WidthsOf(size_t zone) const {
    std::vector<float> widths = zones_[zone];
    if (slot_ && slot_->first == zone) {
      widths.insert(widths.begin() + slot_->second, item_width_);
    }
    return widths;
  }

  float ContentOf(size_t zone) const {
    const std::vector<float> widths = WidthsOf(zone);
    float content = 0;
    for (float width : widths) {
      content += width;
    }
    return widths.empty() ? 0 : content + Spacing() * (widths.size() - 1);
  }

  // Places the zone at `left`..`right`, its items packed as `packing` says.
  LaidZone PlaceZone(size_t zone,
                     float left,
                     float right,
                     DropPacking packing) const {
    LaidZone laid{left, right, packing, {}, WidthsOf(zone)};
    const float content = ContentOf(zone);
    float x = packing == DropPacking::kLeft    ? left
              : packing == DropPacking::kRight ? right - content
                                               : (left + right - content) / 2;
    for (float width : laid.widths) {
      laid.lefts.push_back(x);
      x += width + Spacing();
    }
    return laid;
  }

  Layout LayOut() const {
    Layout layout;
    switch (kind_) {
      case RowKind::kFirst: {
        const float row_start = near_on_right_ ? kPadding : edge_margin_;
        const float row_end =
            strip_ - (near_on_right_ ? edge_margin_ : kPadding);
        layout.room_left = row_start;
        layout.room_right = row_end;
        const float far = ContentOf(kFar);
        const float far_room = far > 0 ? far + kGap : 0;
        EXPECT_LE(ContentOf(kNear) + far_room, row_end - row_start)
            << "a row too full for Row";
        layout.zones.resize(2);
        if (near_on_right_) {
          layout.zones[kFar] =
              PlaceZone(kFar, row_start, row_start + far, DropPacking::kLeft);
          layout.zones[kNear] = PlaceZone(kNear, row_start + far_room, row_end,
                                          DropPacking::kRight);
        } else {
          layout.zones[kFar] =
              PlaceZone(kFar, row_end - far, row_end, DropPacking::kRight);
          layout.zones[kNear] = PlaceZone(kNear, row_start, row_end - far_room,
                                          DropPacking::kLeft);
        }
        break;
      }
      case RowKind::kAboveFoot: {
        layout.room_left = kPadding;
        layout.room_right = strip_ - kPadding;
        const float content = ContentOf(0);
        EXPECT_LE(content, layout.room_right - layout.room_left);
        layout.zones.push_back(PlaceZone(0, (strip_ - content) / 2,
                                         (strip_ + content) / 2,
                                         DropPacking::kCenter));
        break;
      }
      case RowKind::kFoot: {
        const float foot_left = kPadding;
        const float foot_right = strip_ - kPadding;
        layout.room_left = foot_left;
        layout.room_right = foot_right;
        const float end = ContentOf(kEnd);
        const float end_room = end > 0 ? end + kGap : 0;
        float start_right = foot_right - end_room;
        const float start = ContentOf(kStart);
        const float start_gap = start > 0 ? kGap : 0;
        const float room = start_right - foot_left - start_gap;
        const float middle = ContentOf(kMiddle);
        EXPECT_LE(start + middle, room) << "a row too full for Row";
        const float middle_x =
            std::clamp((strip_ - middle) / 2, foot_left + start + start_gap,
                       foot_left + start_gap + room - middle);
        if (middle > 0) {
          start_right = middle_x - start_gap;
        }
        layout.zones.resize(3);
        layout.zones[kStart] =
            PlaceZone(kStart, foot_left, start_right, DropPacking::kLeft);
        layout.zones[kMiddle] = PlaceZone(kMiddle, middle_x, middle_x + middle,
                                          DropPacking::kCenter);
        layout.zones[kEnd] =
            PlaceZone(kEnd, foot_right - end, foot_right, DropPacking::kRight);
        break;
      }
    }
    return layout;
  }

  const RowKind kind_;
  const std::vector<std::vector<float>> zones_;
  const float item_width_;
  float strip_ = kStrip;
  bool mirrored_ = false;
  bool near_on_right_ = false;
  float edge_margin_ = kPadding;
  std::optional<Place> slot_;
};

std::string Describe(const std::vector<Place>& places) {
  std::string text;
  for (const Place& place : places) {
    text += "(" + std::to_string(place.first) + "," +
            std::to_string(place.second) + ") ";
  }
  return text;
}

// Drags the item over `row` from x `from` to `to` by half a DIP, the slot
// going where ResolveDrop() says and the row laid out again with it there.
// Returns the places the slot went to, in turn. Every move has to put the
// slot where GetDropLandings() said the item's middle would be: what the
// policy works out is what the layout does, or the slot would move again
// with the pointer still.
std::vector<Place> Sweep(Row& row, float from, float to) {
  std::vector<Place> places;
  const float step = from < to ? 0.5f : -0.5f;
  for (float x = from; step > 0 ? x <= to : x >= to; x += step) {
    const DropRow drop = row.Describe();
    const std::optional<DropPlace> place =
        ResolveDrop({drop}, kGap, row.item_width(), x, 0);
    if (!place) {
      ADD_FAILURE() << "nowhere to land at " << x;
      return places;
    }
    const Place to_place{place->zone, place->index};
    if (row.slot() == to_place) {
      continue;
    }
    std::optional<float> predicted;
    for (const DropLanding& landing :
         GetDropLandings(drop, kGap, row.item_width())) {
      if (landing.zone == place->zone && landing.index == place->index) {
        predicted = landing.center;
      }
    }
    row.set_slot(to_place);
    EXPECT_TRUE(predicted);
    EXPECT_NEAR(predicted.value_or(0), row.SlotCenter(), 0.01)
        << "slot at (" << to_place.first << "," << to_place.second << ") for x "
        << x;
    places.push_back(to_place);
  }
  return places;
}

// Where the slot goes as the item comes into `row` at each x from `from` to
// `to`, by half a DIP, from another row: the distinct places in turn. The
// row stays as it is, so it may be one too full for Row's layout.
std::vector<Place> PlacesOnEntry(const DropRow& drop,
                                 float width,
                                 float from,
                                 float to) {
  std::vector<Place> places;
  for (float x = from; x <= to; x += 0.5f) {
    const std::optional<DropPlace> place =
        ResolveDrop({drop}, kGap, width, x, 0);
    if (!place) {
      ADD_FAILURE() << "nowhere to land at " << x;
      return places;
    }
    const Place at{place->zone, place->index};
    if (places.empty() || places.back() != at) {
      places.push_back(at);
    }
  }
  return places;
}

std::vector<Place> Reversed(std::vector<Place> places) {
  std::ranges::reverse(places);
  return places;
}

// Every test runs left to right and, mirrored, right to left.
class SidebarToolbarDropTest : public testing::TestWithParam<bool> {
 protected:
  bool mirrored() const { return GetParam(); }

  // The places in their order on screen, given left to right as in a
  // left-to-right window.
  std::vector<Place> OnScreen(std::vector<Place> places) const {
    return mirrored() ? Reversed(std::move(places)) : places;
  }

  // The drawn middle of an item `width` wide within the strip, from its
  // leftmost to its rightmost.
  static float LeftmostMiddle(float width) { return width / 2; }
  static float RightmostMiddle(float width, float strip = kStrip) {
    return strip - width / 2;
  }
};

INSTANTIATE_TEST_SUITE_P(All,
                         SidebarToolbarDropTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return std::string(info.param ? "RightToLeft"
                                                         : "LeftToRight");
                         });

// The extensions with a few of them pinned, dragged over a foot with nothing
// at its start or in its middle and the profile button at its end, reach
// every place there while drawn within the strip: the foot's start, its
// middle, and before and after the profile button. Measured against the
// items' middles, as before, the start and both places beside the profile
// were out of reach: the dragged middle stays between 80 and 180.
TEST_P(SidebarToolbarDropTest, WideItemReachesEveryPlaceInTheFoot) {
  Row row(RowKind::kFoot, {{}, {}, {kButton}}, kExtensions);
  row.set_mirrored(mirrored());
  const float leftmost = LeftmostMiddle(kExtensions);
  const float rightmost = RightmostMiddle(kExtensions);

  const std::vector<Place> left_to_right =
      OnScreen({{kStart, 0}, {kMiddle, 0}, {kEnd, 0}, {kEnd, 1}});
  row.set_slot(left_to_right.front());
  EXPECT_EQ(std::vector<Place>(left_to_right.begin() + 1, left_to_right.end()),
            Sweep(row, leftmost, rightmost));
  EXPECT_EQ(Reversed(std::vector<Place>(left_to_right.begin(),
                                        left_to_right.end() - 1)),
            Sweep(row, rightmost, leftmost));

  // Coming down from the first row, the item lands where it is.
  Row entry(RowKind::kFoot, {{}, {}, {kButton}}, kExtensions);
  entry.set_mirrored(mirrored());
  EXPECT_EQ(left_to_right,
            PlacesOnEntry(entry.Describe(), kExtensions, leftmost, rightmost));
}

// The landings of that foot, left to right: the start's first place at the
// strip's padding, the middle where the layout puts the item, in the middle
// of the strip or as near to it as the profile button lets it, and the places
// beside the profile button, with the button moved aside or not.
TEST(SidebarToolbarDropLandingsTest, WideItemInTheFoot) {
  // The profile button at 224..252.
  const DropRow foot =
      Row(RowKind::kFoot, {{}, {}, {kButton}}, kExtensions).Describe();
  std::vector<DropLanding> landings = GetDropLandings(foot, kGap, kExtensions);
  ASSERT_EQ(4u, landings.size());
  EXPECT_EQ(kStart, landings[0].zone);
  EXPECT_FLOAT_EQ(kPadding + kExtensions / 2, landings[0].center);
  EXPECT_EQ(kMiddle, landings[1].zone);
  EXPECT_FLOAT_EQ(kStrip / 2, landings[1].center);
  EXPECT_EQ(kEnd, landings[2].zone);
  EXPECT_EQ(0u, landings[2].index);
  EXPECT_FLOAT_EQ(224 - kFootSpacing - kExtensions / 2, landings[2].center);
  EXPECT_EQ(kEnd, landings[3].zone);
  EXPECT_EQ(1u, landings[3].index);
  EXPECT_FLOAT_EQ(kStrip - kPadding - kExtensions / 2, landings[3].center);

  // With the profile's name shown, the button at 192..252: the middle ends
  // kZoneGap before it.
  const DropRow named =
      Row(RowKind::kFoot, {{}, {}, {60}}, kExtensions).Describe();
  landings = GetDropLandings(named, kGap, kExtensions);
  ASSERT_EQ(4u, landings.size());
  EXPECT_EQ(kMiddle, landings[1].zone);
  EXPECT_FLOAT_EQ(192 - kGap - kExtensions / 2, landings[1].center);
}

// Among small items, as History and Downloads pinned at the foot's start, the
// extensions land before, between and after them, in the middle where it has
// the room, and beside the profile button.
TEST_P(SidebarToolbarDropTest, WideItemAmongSmallItems) {
  // A strip wide enough for all of it at once.
  Row row(RowKind::kFoot, {{kButton, kButton}, {}, {kButton}}, kExtensions);
  row.set_strip(320).set_mirrored(mirrored());
  const std::vector<Place> left_to_right = OnScreen({{kStart, 0},
                                                     {kStart, 1},
                                                     {kStart, 2},
                                                     {kMiddle, 0},
                                                     {kEnd, 0},
                                                     {kEnd, 1}});
  row.set_slot(left_to_right.front());
  const float leftmost = LeftmostMiddle(kExtensions);
  const float rightmost = RightmostMiddle(kExtensions, 320);
  EXPECT_EQ(std::vector<Place>(left_to_right.begin() + 1, left_to_right.end()),
            Sweep(row, leftmost, rightmost));
  EXPECT_EQ(Reversed(std::vector<Place>(left_to_right.begin(),
                                        left_to_right.end() - 1)),
            Sweep(row, rightmost, leftmost));
}

// In the usual sidebar the same foot has no room in its middle for the
// extensions, and the start's items give way to them: every place but the
// middle is still in reach, from left to right.
TEST_P(SidebarToolbarDropTest, WideItemAmongSmallItemsInANarrowStrip) {
  Row row(RowKind::kFoot, {{kButton, kButton}, {}, {kButton}}, kExtensions);
  row.set_mirrored(mirrored());
  EXPECT_EQ(
      OnScreen({{kStart, 0}, {kStart, 1}, {kStart, 2}, {kEnd, 0}, {kEnd, 1}}),
      PlacesOnEntry(row.Describe(), kExtensions, LeftmostMiddle(kExtensions),
                    RightmostMiddle(kExtensions)));
}

// In the first row, with the app menu and the toggle at the window's edge and
// back, forward and reload at the other end, the extensions land before,
// between and after each of them.
TEST_P(SidebarToolbarDropTest, WideItemInTheFirstRow) {
  for (const bool near_on_right : {false, true}) {
    SCOPED_TRACE(near_on_right ? "strip on the right" : "strip on the left");
    Row row(RowKind::kFirst, {{kButton, kButton}, {kButton, kButton, kButton}},
            kExtensions);
    row.set_strip(420)
        .set_mirrored(mirrored())
        .set_near_on_right(near_on_right);
    // The near zone is at the window's edge.
    std::vector<Place> left_to_right = {{kNear, 0}, {kNear, 1}, {kNear, 2},
                                        {kFar, 0},  {kFar, 1},  {kFar, 2},
                                        {kFar, 3}};
    if (near_on_right) {
      left_to_right = {{kFar, 0},  {kFar, 1},  {kFar, 2}, {kFar, 3},
                       {kNear, 0}, {kNear, 1}, {kNear, 2}};
    }
    left_to_right = OnScreen(left_to_right);
    row.set_slot(left_to_right.front());
    const float leftmost = LeftmostMiddle(kExtensions);
    const float rightmost = RightmostMiddle(kExtensions, 420);
    EXPECT_EQ(
        std::vector<Place>(left_to_right.begin() + 1, left_to_right.end()),
        Sweep(row, leftmost, rightmost));
    EXPECT_EQ(Reversed(std::vector<Place>(left_to_right.begin(),
                                          left_to_right.end() - 1)),
              Sweep(row, rightmost, leftmost));
  }
}

// In the usual sidebar the first row has no room for the extensions beside
// back, forward and reload, which give way to them: wherever among those the
// extensions land, they are at one spot, after the room the app menu and the
// toggle keep. The places at the window's edge are all in reach, and the
// far end; the places never go back from right to left.
TEST_P(SidebarToolbarDropTest, WideItemInAFullFirstRow) {
  Row row(RowKind::kFirst, {{kButton, kButton}, {kButton, kButton, kButton}},
          kExtensions);
  row.set_mirrored(mirrored());
  const std::vector<Place> places =
      PlacesOnEntry(row.Describe(), kExtensions, LeftmostMiddle(kExtensions),
                    RightmostMiddle(kExtensions));
  std::vector<Place> order = OnScreen({{kNear, 0},
                                       {kNear, 1},
                                       {kNear, 2},
                                       {kFar, 0},
                                       {kFar, 1},
                                       {kFar, 2},
                                       {kFar, 3}});
  for (const Place& place : OnScreen({{kNear, 0}, {kNear, 1}, {kNear, 2}})) {
    EXPECT_NE(places.end(), std::ranges::find(places, place))
        << Describe(places);
  }
  EXPECT_NE(places.end(), std::ranges::find(places, Place{kFar, 3}))
      << Describe(places);
  // In order.
  size_t at = 0;
  for (const Place& place : places) {
    const auto it = std::ranges::find(order.begin() + at, order.end(), place);
    ASSERT_NE(order.end(), it) << Describe(places);
    at = static_cast<size_t>(it - order.begin());
  }
}

// With the window buttons in the first row, the extensions are wider than
// the row's room: they are drawn within the strip at one place, and pushed
// past the strip's side they still reach every place, in turn.
TEST_P(SidebarToolbarDropTest, WideItemWiderThanTheFirstRow) {
  Row row(RowKind::kFirst, {{kButton, kButton}, {}}, kExtensions);
  row.set_edge_margin(100).set_mirrored(mirrored());
  EXPECT_EQ(OnScreen({{kNear, 0}, {kNear, 1}, {kNear, 2}, {kFar, 0}}),
            PlacesOnEntry(row.Describe(), kExtensions, -200, kStrip + 200));
}

// An item about as wide as the strip lands at the foot's start or beside the
// profile button, and not in the middle, which has no room for it, wherever
// it is drawn; nothing breaks.
TEST_P(SidebarToolbarDropTest, ItemNearlyAsWideAsTheStrip) {
  constexpr float kWidth = 240;
  Row row(RowKind::kFoot, {{}, {}, {kButton}}, kWidth);
  row.set_mirrored(mirrored());
  const DropRow foot = row.Describe();
  EXPECT_EQ(OnScreen({{kStart, 0}, {kEnd, 0}, {kEnd, 1}}),
            PlacesOnEntry(foot, kWidth, LeftmostMiddle(kWidth),
                          RightmostMiddle(kWidth)));
  EXPECT_EQ(OnScreen({{kStart, 0}, {kEnd, 0}, {kEnd, 1}}),
            PlacesOnEntry(foot, kWidth, -200, kStrip + 200));

  // Wider than the strip: still everywhere, in turn.
  EXPECT_EQ(OnScreen({{kStart, 0}, {kEnd, 0}, {kEnd, 1}}),
            PlacesOnEntry(foot, 300, -200, kStrip + 200));
}

// A button dragged over the foot reaches every place in it, in turn, and
// back.
TEST_P(SidebarToolbarDropTest, ButtonReachesEveryPlaceInTheFoot) {
  Row row(RowKind::kFoot, {{kButton, kButton, kButton}, {}, {kButton}},
          kButton);
  row.set_mirrored(mirrored());
  const std::vector<Place> left_to_right = OnScreen({{kStart, 0},
                                                     {kStart, 1},
                                                     {kStart, 2},
                                                     {kStart, 3},
                                                     {kMiddle, 0},
                                                     {kEnd, 0},
                                                     {kEnd, 1}});
  row.set_slot(left_to_right.front());
  EXPECT_EQ(std::vector<Place>(left_to_right.begin() + 1, left_to_right.end()),
            Sweep(row, 0, kStrip));
  EXPECT_EQ(Reversed(std::vector<Place>(left_to_right.begin(),
                                        left_to_right.end() - 1)),
            Sweep(row, kStrip, 0));
}

// A button changes places with its neighbour once it is nearer to where it
// would be there than to its slot, by kDropStickiness: halfway, and a bit.
// Back the other way the same.
TEST(SidebarToolbarDropButtonTest, ChangesPlacesHalfwayAndABit) {
  // A at 8..36, the slot at 38..66, B at 68..96, C at 98..126.
  Row row(RowKind::kFoot, {{kButton, kButton, kButton}, {}, {}}, kButton);
  row.set_slot(Place{kStart, 1});
  const float slot = 52;
  const float after_b = 82;
  const float halfway = (slot + after_b) / 2;
  const auto resolve = [&](float x) {
    const std::optional<DropPlace> place =
        ResolveDrop({row.Describe()}, kGap, kButton, x, 0);
    return place ? Place{place->zone, place->index} : Place{9, 9};
  };
  EXPECT_EQ(Place(kStart, 1), resolve(halfway));
  EXPECT_EQ(Place(kStart, 1), resolve(halfway + kDropStickiness / 2 - 0.1f));
  EXPECT_EQ(Place(kStart, 2), resolve(halfway + kDropStickiness / 2 + 0.1f));

  row.set_slot(Place{kStart, 2});
  EXPECT_FLOAT_EQ(after_b, row.SlotCenter());
  EXPECT_EQ(Place(kStart, 2), resolve(halfway));
  EXPECT_EQ(Place(kStart, 2), resolve(halfway - kDropStickiness / 2 + 0.1f));
  EXPECT_EQ(Place(kStart, 1), resolve(halfway - kDropStickiness / 2 - 0.1f));
}

// Of two places as near as each other, the left one; of two at one spot, the
// left one for an item left of it and the right one for an item right of it.
TEST(SidebarToolbarDropTieTest, LeftUnlessRightOfOneSpot) {
  // A button at the foot's start, nothing else: its places at 22 and 52.
  const DropRow foot =
      Row(RowKind::kFoot, {{kButton}, {}, {}}, kButton).Describe();
  const auto resolve = [&](const DropRow& row, float width, float x) {
    const std::optional<DropPlace> place =
        ResolveDrop({row}, kGap, width, x, 0);
    return place ? Place{place->zone, place->index} : Place{9, 9};
  };
  EXPECT_EQ(Place(kStart, 0), resolve(foot, kButton, 37));
  EXPECT_EQ(Place(kStart, 1), resolve(foot, kButton, 37.01f));

  // An item about as wide as the strip lands at the start or before the
  // profile button at one spot.
  const DropRow full = Row(RowKind::kFoot, {{}, {}, {kButton}}, 240).Describe();
  const std::vector<DropLanding> landings = GetDropLandings(full, kGap, 240);
  ASSERT_EQ(3u, landings.size());
  EXPECT_FLOAT_EQ(landings[0].center, landings[1].center);
  EXPECT_EQ(Place(kStart, 0), resolve(full, 240, landings[0].center - 0.5f));
  EXPECT_EQ(Place(kStart, 0), resolve(full, 240, landings[0].center));
  EXPECT_EQ(Place(kEnd, 0), resolve(full, 240, landings[0].center + 0.5f));
}

// The row above the foot, its items in the middle: a wide item lands before,
// between and after the workspaces' dots and plus, and in the empty row in
// its middle.
TEST_P(SidebarToolbarDropTest, WideItemAboveTheFoot) {
  Row row(RowKind::kAboveFoot, {{40, kButton}}, kExtensions);
  row.set_mirrored(mirrored());
  const std::vector<Place> left_to_right = OnScreen({{0, 0}, {0, 1}, {0, 2}});
  row.set_slot(left_to_right.front());
  EXPECT_EQ(std::vector<Place>(left_to_right.begin() + 1, left_to_right.end()),
            Sweep(row, 0, kStrip));
  EXPECT_EQ(Reversed(std::vector<Place>(left_to_right.begin(),
                                        left_to_right.end() - 1)),
            Sweep(row, kStrip, 0));

  const DropRow empty = Row(RowKind::kAboveFoot, {{}}, kExtensions).Describe();
  const std::vector<DropLanding> landings =
      GetDropLandings(empty, kGap, kExtensions);
  ASSERT_EQ(1u, landings.size());
  EXPECT_FLOAT_EQ(kStrip / 2, landings[0].center);
}

// A zone's hidden children keep their indices: a place between two items
// that show is just before the second, after the hidden ones before it, and
// the slot among hidden ones stays where it is.
TEST(SidebarToolbarDropIndexTest, HiddenChildrenKeepTheirIndices) {
  DropRow row;
  row.left = kPadding;
  row.right = kStrip - kPadding;
  DropZone zone;
  zone.left = kPadding;
  zone.right = 200;
  zone.spacing = kFootSpacing;
  // A at 0, hidden at 1, B at 2, hidden at 3.
  zone.count = 4;
  zone.items = {{0, 8, 36}, {2, 38, 66}};
  row.zones.push_back(zone);
  std::vector<DropLanding> landings = GetDropLandings(row, kGap, kButton);
  ASSERT_EQ(3u, landings.size());
  EXPECT_EQ(0u, landings[0].index);
  EXPECT_EQ(2u, landings[1].index);
  EXPECT_EQ(4u, landings[2].index);

  // The slot between A and the hidden child after it.
  row.zones[0].items = {{0, 8, 36}, {2, 68, 96}};
  row.zones[0].slot = DropItem{1, 38, 66};
  landings = GetDropLandings(row, kGap, kButton);
  ASSERT_EQ(3u, landings.size());
  EXPECT_EQ(0u, landings[0].index);
  EXPECT_EQ(1u, landings[1].index);
  EXPECT_TRUE(landings[1].current);
  EXPECT_FLOAT_EQ(52, landings[1].center);
  EXPECT_EQ(4u, landings[2].index);
  EXPECT_FLOAT_EQ(96 - kButton / 2, landings[2].center);
}

// The row nearer to the item's middle; the empty row above the foot a
// quarter of its height farther, as the caller has it.
TEST(SidebarToolbarDropRowTest, NearerRow) {
  DropRow above = Row(RowKind::kAboveFoot, {{}}, kButton).Describe();
  above.center_y = 100;
  above.extra_distance = 34 / 4.0f;
  DropRow foot = Row(RowKind::kFoot, {{}, {}, {kButton}}, kButton).Describe();
  foot.center_y = 134;
  const std::vector<DropRow> rows = {above, foot};
  EXPECT_EQ(1u, ResolveDrop(rows, kGap, kButton, 130, 125)->row);
  EXPECT_EQ(1u, ResolveDrop(rows, kGap, kButton, 130, 113)->row);
  EXPECT_EQ(0u, ResolveDrop(rows, kGap, kButton, 130, 112)->row);

  EXPECT_FALSE(ResolveDrop({}, kGap, kButton, 0, 0));
}

}  // namespace

}  // namespace zelium::sidebar_toolbar_internal
