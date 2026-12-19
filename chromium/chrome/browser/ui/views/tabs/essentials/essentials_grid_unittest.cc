// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/essentials/essentials_grid.h"

#include <algorithm>
#include <string>
#include <vector>

#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/views/tabs/essentials/essentials_tile.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_strip_hooks.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace zelium {
namespace {

// The widths in docs/essentials-behaviour.md are sidebar widths, with 8 DIP of
// padding on each side of the grid.
int GetInnerWidth(int sidebar_width) {
  return sidebar_width - 16;
}

// Returns how many of `count` single tiles each row of the grid holds at
// `row_width`.
std::vector<int> GetRowSizes(int count, int row_width) {
  const std::vector<int> item_slots(count, 1);
  const int columns =
      GetEssentialsColumns(item_slots, GetEssentialsMaxColumns(row_width));
  std::vector<int> row_sizes;
  for (int left = count; left > 0; left -= columns) {
    row_sizes.push_back(std::min(left, columns));
  }
  EXPECT_EQ(static_cast<int>(row_sizes.size()),
            GetEssentialsRows(item_slots, columns));
  return row_sizes;
}

// Every row of the width table, at every width it covers.
TEST(EssentialsGridTest, WidthTable) {
  struct WidthRange {
    int min_sidebar_width;
    int max_sidebar_width;
    int max_columns;
    std::vector<int> rows_of_8;
    std::vector<int> rows_of_12;
  };
  const WidthRange kTable[] = {
      {200, 228, 3, {3, 3, 2}, {3, 3, 3, 3}},
      {232, 284, 4, {4, 4}, {4, 4, 4}},
      {288, 320, 5, {4, 4}, {4, 4, 4}},
  };
  for (const WidthRange& range : kTable) {
    for (int width = range.min_sidebar_width;
         width <= range.max_sidebar_width; ++width) {
      SCOPED_TRACE(testing::Message() << "sidebar width " << width);
      const int row_width = GetInnerWidth(width);
      EXPECT_EQ(range.max_columns, GetEssentialsMaxColumns(row_width));
      EXPECT_EQ(range.rows_of_8, GetRowSizes(8, row_width));
      EXPECT_EQ(range.rows_of_12, GetRowSizes(12, row_width));
    }
  }
}

TEST(EssentialsGridTest, ColumnBreakpoints) {
  // floor((inner + 8) / 56): a fourth tile fits at 216, a fifth at 272.
  EXPECT_EQ(3, GetEssentialsMaxColumns(215));
  EXPECT_EQ(4, GetEssentialsMaxColumns(216));
  EXPECT_EQ(4, GetEssentialsMaxColumns(271));
  EXPECT_EQ(5, GetEssentialsMaxColumns(272));
  // Never more than five.
  EXPECT_EQ(5, GetEssentialsMaxColumns(1000));
  // Never fewer than three in a usable sidebar, also Helium's narrowest one
  // (160 DIP, less 2 x 6 DIP of compact padding).
  EXPECT_EQ(3, GetEssentialsMaxColumns(148));
  EXPECT_EQ(3, GetEssentialsMaxColumns(88));
}

TEST(EssentialsGridTest, SqueezedWhileAnimating) {
  // While the strip widens from icon-only, rows too narrow for three 24 DIP
  // tiles get fewer columns, but always one.
  EXPECT_EQ(2, GetEssentialsMaxColumns(60));
  EXPECT_EQ(1, GetEssentialsMaxColumns(30));
  EXPECT_EQ(1, GetEssentialsMaxColumns(0));
  EXPECT_EQ(1, GetEssentialsMaxColumns(-10));
}

TEST(EssentialsGridTest, BalancedRows) {
  // No row is left with two or more empty cells: Zen's "hack types".
  EXPECT_EQ((std::vector<int>{3, 2}), GetRowSizes(5, 216));
  EXPECT_EQ((std::vector<int>{3, 3}), GetRowSizes(6, 272));
  EXPECT_EQ((std::vector<int>{3, 3, 3}), GetRowSizes(9, 216));
  EXPECT_EQ((std::vector<int>{4, 3}), GetRowSizes(7, 272));
  EXPECT_EQ((std::vector<int>{5, 5}), GetRowSizes(10, 272));
  EXPECT_EQ((std::vector<int>{4, 4, 3}), GetRowSizes(11, 216));
  // One or two Essentials stretch across the row.
  EXPECT_EQ((std::vector<int>{1}), GetRowSizes(1, 272));
  EXPECT_EQ((std::vector<int>{2}), GetRowSizes(2, 184));
  EXPECT_EQ((std::vector<int>{}), GetRowSizes(0, 184));
}

TEST(EssentialsGridTest, Splits) {
  // A split takes two cells and never breaks across rows.
  EXPECT_EQ(3, GetEssentialsColumns(std::vector<int>{2, 1, 1, 1}, 4));
  EXPECT_EQ(2, GetEssentialsRows(std::vector<int>{2, 1, 1, 1}, 3));
  EXPECT_EQ(3, GetEssentialsColumns(std::vector<int>{1, 2, 2}, 3));
  EXPECT_EQ(2, GetEssentialsRows(std::vector<int>{1, 2, 2}, 3));
  // Three columns would need a third row, so the rows widen to four.
  EXPECT_EQ(3, GetEssentialsRows(std::vector<int>{1, 1, 2, 2}, 3));
  EXPECT_EQ(4, GetEssentialsColumns(std::vector<int>{1, 1, 2, 2}, 4));
  EXPECT_EQ(2, GetEssentialsRows(std::vector<int>{1, 1, 2, 2}, 4));
  // A split wider than the row takes a row of its own.
  EXPECT_EQ(1, GetEssentialsRows(std::vector<int>{2}, 1));
  EXPECT_EQ(2, GetEssentialsRows(std::vector<int>{2, 1}, 1));
  EXPECT_EQ(0, GetEssentialsRows(std::vector<int>{}, 3));
}

TEST(EssentialsGridTest, Height) {
  EXPECT_EQ(0, GetEssentialsGridHeight(0));
  EXPECT_EQ(44, GetEssentialsGridHeight(1));
  // 12 Essentials at three columns.
  EXPECT_EQ(4 * 44 + 3 * GetEssentialsExpandedGap(),
            GetEssentialsGridHeight(4));
}

TEST(EssentialsGridTest, Gap) {
  // As wide as the margins beside the tiles.
  EXPECT_EQ(GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding),
            GetEssentialsExpandedGap());
  EXPECT_EQ(GetEssentialsExpandedGap(),
            GetEssentialsGridGap(
                   tabs::VerticalTabStripCollapseState::kExpanded));
  EXPECT_EQ(GetEssentialsExpandedGap(), GetEssentialsGridGap(
                   tabs::VerticalTabStripCollapseState::kCollapsing));
  EXPECT_EQ(2, GetEssentialsGridGap(
                   tabs::VerticalTabStripCollapseState::kCollapsed));
}

TEST(EssentialsTileTest, UnreadCount) {
  // Zen's cases.
  EXPECT_TRUE(TitleHasUnreadCount(u"(3) Inbox"));
  EXPECT_TRUE(TitleHasUnreadCount(u"(99+) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(3 unread) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(1,234.567) Inbox"));

  // Consistent thousands separators.
  EXPECT_TRUE(TitleHasUnreadCount(u"(1,234) Inbox"));
  EXPECT_TRUE(TitleHasUnreadCount(u"(1.234.567) Inbox"));
  EXPECT_TRUE(TitleHasUnreadCount(u"(12\u00A0345+) Inbox"));
  EXPECT_TRUE(TitleHasUnreadCount(u"(1234) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(12,34) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(1234,567) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(1,234,) Inbox"));

  // A count at the very start, followed by a space.
  EXPECT_FALSE(TitleHasUnreadCount(u"(3)Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(3)"));
  EXPECT_FALSE(TitleHasUnreadCount(u"Inbox (3) "));
  EXPECT_FALSE(TitleHasUnreadCount(u" (3) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(3"));
  EXPECT_FALSE(TitleHasUnreadCount(u""));

  // Not a count.
  EXPECT_FALSE(TitleHasUnreadCount(u"() Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(+) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(0) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(3++) Inbox"));
  EXPECT_FALSE(TitleHasUnreadCount(u"(-3) Inbox"));
}

}  // namespace
}  // namespace zelium
