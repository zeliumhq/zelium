// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_drop.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace zelium::sidebar_toolbar_internal {

namespace {

// Two places this close to being as near to the item as each other are.
constexpr float kSameDistance = 0.001f;

// The edges of what a zone shows on screen, but the slot.
struct Span {
  float left = 0;
  float right = 0;
};

std::optional<Span> GetItemsSpan(const DropZone& zone) {
  if (zone.items.empty()) {
    return std::nullopt;
  }
  Span span{zone.items.front().left, zone.items.front().right};
  for (const DropItem& item : zone.items) {
    span.left = std::min(span.left, item.left);
    span.right = std::max(span.right, item.right);
  }
  return span;
}

// Where the left edge of an item `width` wide lands in `zone`, which the
// slot is not in and which shows `items`, from left to right on screen: at
// `gap`, before items[gap] or after them all. The item takes its room and
// the spacing beside the items it lands beside, and those move aside as the
// zone packs its items.
float GetInsertedLeft(const DropZone& zone,
                      const std::vector<DropItem>& items,
                      size_t gap,
                      float width) {
  if (items.empty()) {
    switch (zone.packing) {
      case DropPacking::kLeft:
        return zone.left;
      case DropPacking::kCenter:
        return (zone.left + zone.right - width) / 2;
      case DropPacking::kRight:
        return zone.right - width;
    }
  }
  // Where the room the item takes starts while nothing moves.
  const float at =
      gap < items.size() ? items[gap].left : items.back().right + zone.spacing;
  switch (zone.packing) {
    case DropPacking::kLeft:
      // What is right of it moves right.
      return at;
    case DropPacking::kCenter:
      // Both sides move away from it by half.
      return at - (width + zone.spacing) / 2;
    case DropPacking::kRight:
      // What is left of it moves left.
      return at - width - zone.spacing;
  }
}

}  // namespace

std::vector<DropLanding> GetDropLandings(const DropRow& row,
                                         float zone_gap,
                                         float width) {
  // The zones from left to right on screen.
  std::vector<size_t> order(row.zones.size());
  std::iota(order.begin(), order.end(), size_t{0});
  std::ranges::stable_sort(order, {}, [&](size_t zone) {
    return row.zones[zone].left + row.zones[zone].right;
  });

  std::vector<DropLanding> landings;
  for (size_t position = 0; position < order.size(); ++position) {
    const size_t zone_index = order[position];
    const DropZone& zone = row.zones[zone_index];
    std::vector<DropItem> items = zone.items;
    std::ranges::sort(items, {}, &DropItem::left);
    const size_t shown = items.size();

    // The index of the place before items[gap] on screen, or after them
    // all: just before the item that follows it in the zone's order, after
    // any hidden ones before that, or after all of the zone's children.
    const auto index_at = [&](size_t gap) {
      if (zone.mirrored) {
        return gap > 0 ? items[gap - 1].index : zone.count;
      }
      return gap < shown ? items[gap].index : zone.count;
    };

    if (zone.slot) {
      // The slot changes places with the items between where it is and
      // where it goes, which take its room. A place among hidden items next
      // to the slot is where the slot is.
      const size_t before = static_cast<size_t>(std::ranges::count_if(
          items,
          [&](const DropItem& item) { return item.index < zone.slot->index; }));
      const size_t slot_gap = zone.mirrored ? shown - before : before;
      for (size_t gap = 0; gap <= shown; ++gap) {
        float left = zone.slot->left;
        if (gap < slot_gap) {
          left = items[gap].left;
        } else if (gap > slot_gap) {
          left = items[gap - 1].right - width;
        }
        const bool current = gap == slot_gap;
        landings.push_back({zone_index,
                            current ? zone.slot->index : index_at(gap),
                            left + width / 2, current});
      }
      continue;
    }

    // The room the row leaves the zone for the item: up to what the zones
    // beside it show that keep their room from it, `zone_gap` from that,
    // and within the row. An empty zone that needs room keeps away from
    // whatever the others show.
    const bool needs_room = zone.needs_room_when_empty && items.empty();
    float least = row.left;
    float most = row.right;
    for (size_t other = 0; other < order.size(); ++other) {
      const DropZone& neighbour = row.zones[order[other]];
      const std::optional<Span> span = GetItemsSpan(neighbour);
      if (other == position || !span ||
          (!needs_room && neighbour.priority <= zone.priority)) {
        continue;
      }
      if (other < position) {
        least = std::max(least, span->right + zone_gap);
      } else {
        most = std::min(most, span->left - zone_gap);
      }
    }

    if (needs_room) {
      if (most - least < width) {
        continue;
      }
      const float left =
          std::clamp((row.left + row.right - width) / 2, least, most - width);
      landings.push_back({zone_index, zone.count, left + width / 2, false});
      continue;
    }

    for (size_t gap = 0; gap <= shown; ++gap) {
      float left = GetInsertedLeft(zone, items, gap, width);
      if (most - least >= width) {
        left = std::clamp(left, least, most - width);
      } else if (zone.packing == DropPacking::kLeft) {
        // Too narrow for the item: the zone's items run past its room on the
        // side away from the end they are packed to.
        left = std::max(left, least);
      } else if (zone.packing == DropPacking::kRight) {
        left = std::min(left + width, most) - width;
      }
      landings.push_back({zone_index, index_at(gap), left + width / 2, false});
    }
  }

  // The places never go back, as a row too full for the item would have
  // them do: each is taken halfway between the farthest right of those up to
  // it and the farthest left of those from it on. Places in order stay where
  // they are, and a row is the same mirrored.
  const size_t count = landings.size();
  std::vector<float> rightmost(count);
  std::vector<float> leftmost(count);
  for (size_t i = 0; i < count; ++i) {
    rightmost[i] = i > 0 ? std::max(rightmost[i - 1], landings[i].center)
                         : landings[i].center;
  }
  for (size_t i = count; i-- > 0;) {
    leftmost[i] = i + 1 < count ? std::min(leftmost[i + 1], landings[i].center)
                                : landings[i].center;
  }
  for (size_t i = 0; i < count; ++i) {
    landings[i].center = (rightmost[i] + leftmost[i]) / 2;
  }
  return landings;
}

std::optional<DropPlace> ResolveDrop(const std::vector<DropRow>& rows,
                                     float zone_gap,
                                     float width,
                                     float x,
                                     float y) {
  std::optional<size_t> nearest_row;
  float row_distance = 0;
  for (size_t row = 0; row < rows.size(); ++row) {
    if (rows[row].zones.empty()) {
      continue;
    }
    const float distance =
        std::abs(y - rows[row].center_y) + rows[row].extra_distance;
    if (!nearest_row || distance < row_distance) {
      nearest_row = row;
      row_distance = distance;
    }
  }
  if (!nearest_row) {
    return std::nullopt;
  }

  const std::vector<DropLanding> landings =
      GetDropLandings(rows[*nearest_row], zone_gap, width);
  const DropLanding* nearest = nullptr;
  float distance = 0;
  for (const DropLanding& landing : landings) {
    const float landing_distance = std::abs(x - landing.center) -
                                   (landing.current ? kDropStickiness : 0.0f);
    // The landings go from left to right: of two as near, the later one is
    // right of the other, and the nearer only when they are at one spot and
    // the item is right of it.
    if (!nearest || landing_distance < distance - kSameDistance ||
        (landing_distance <= distance + kSameDistance && x > landing.center)) {
      nearest = &landing;
      distance = landing_distance;
    }
  }
  if (!nearest) {
    return std::nullopt;
  }
  return DropPlace{*nearest_row, nearest->zone, nearest->index};
}

}  // namespace zelium::sidebar_toolbar_internal
