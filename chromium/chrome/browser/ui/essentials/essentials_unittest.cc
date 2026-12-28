// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/test/mock_browser_window_interface.h"
#include "chrome/browser/ui/essentials/essentials_constants.h"
#include "chrome/browser/ui/essentials/essentials_menu.h"
#include "chrome/browser/ui/essentials/essentials_util.h"
#include "chrome/browser/ui/tabs/helium_pins_list.h"
#include "chrome/browser/ui/tabs/helium_pins_tab_controller.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/test_tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/workspaces/empty_tab.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/test/base/testing_profile.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_renderer_host.h"
#include "content/public/test/web_contents_tester.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/color/color_id.h"
#include "ui/gfx/range/range.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

namespace zelium {

namespace {

// Returns the URL of the pin id that the tests use.
GURL GetPinUrl(const std::string& id) {
  return GURL("https://" + id + ".test/");
}

// Returns a pin list of count pins with the ids "0", "1", ...
helium_pins::PinList MakePins(size_t count) {
  helium_pins::PinList pins;
  for (size_t i = 0; i < count; ++i) {
    helium_pins::Pin pin;
    pin.id = base::NumberToString(i);
    pin.url = GetPinUrl(pin.id);
    pins.insert(pins.end(), std::move(pin));
  }
  return pins;
}

// The limit itself, on pin lists.

TEST(EssentialsLimitTest, SplitTakesOneTile) {
  helium_pins::PinList pins = MakePins(4);
  pins[1].split = pins[1].id;
  pins[2].split = pins[1].id;
  EXPECT_EQ(3u, CountEssentialTiles(pins));
}

TEST(EssentialsLimitTest, RefusesTilesBeyondTheLimit) {
  EXPECT_TRUE(CanAddEssentialTiles(kMaxEssentials - 1, 1));
  EXPECT_FALSE(CanAddEssentialTiles(kMaxEssentials - 1, 2));
  EXPECT_FALSE(CanAddEssentialTiles(kMaxEssentials, 1));
}

TEST(EssentialsLimitTest, KeepsGridsOverTheLimit) {
  // E.g. after session restore: nothing is dropped and the grid can be
  // reordered, but nothing more fits.
  EXPECT_TRUE(CanAddEssentialTiles(kMaxEssentials, 0));
  EXPECT_TRUE(CanAddEssentialTiles(kMaxEssentials + 2, 0));
  EXPECT_FALSE(CanAddEssentialTiles(kMaxEssentials + 2, 1));
}

TEST(EssentialsMenuTest, AddToEssentialsShowsCountFromTen) {
  ui::SimpleMenuModel menu(nullptr);
  menu.AddItem(0, u"Add to Essentials");

  SetAddToEssentialsItemState(menu, 0, /*tiles=*/9, /*new_tiles=*/1);
  EXPECT_TRUE(menu.GetMinorTextAt(0).empty());
  EXPECT_TRUE(menu.IsEnabledAt(0));

  SetAddToEssentialsItemState(menu, 0, /*tiles=*/10, /*new_tiles=*/1);
  EXPECT_EQ(u"10 / 12", menu.GetMinorTextAt(0));
  EXPECT_TRUE(menu.IsEnabledAt(0));
}

TEST(EssentialsMenuTest, AddToEssentialsIsDisabledWhenTabsDontFit) {
  ui::SimpleMenuModel menu(nullptr);
  menu.AddItem(0, u"Add to Essentials");

  SetAddToEssentialsItemState(menu, 0, /*tiles=*/12, /*new_tiles=*/1);
  EXPECT_EQ(u"12 / 12", menu.GetMinorTextAt(0));
  EXPECT_FALSE(menu.IsEnabledAt(0));

  // Two separate tabs don't fit into the last free tile.
  SetAddToEssentialsItemState(menu, 0, /*tiles=*/11, /*new_tiles=*/2);
  EXPECT_FALSE(menu.IsEnabledAt(0));
}

TEST(EssentialsHomeUrlTest, FragmentChangesStayHome) {
  const GURL home("https://mail.example.com/inbox");
  EXPECT_TRUE(IsHomeUrl(home, home));
  EXPECT_TRUE(IsHomeUrl(GURL("https://mail.example.com/inbox#label/work"),
                        home));
  EXPECT_FALSE(IsHomeUrl(GURL("https://mail.example.com/sent"), home));
  EXPECT_FALSE(IsHomeUrl(GURL("https://mail.example.com/inbox?q=a"), home));
}

TEST(EssentialsHomeUrlTest, HomeWithFragmentMatchesExactly) {
  // Apps that route by fragment have their page in it.
  const GURL home("https://app.example.com/#/board");
  EXPECT_TRUE(IsHomeUrl(home, home));
  EXPECT_FALSE(IsHomeUrl(GURL("https://app.example.com/#/settings"), home));
  EXPECT_FALSE(IsHomeUrl(GURL("https://app.example.com/"), home));
}

TEST(EssentialsHomeUrlTest, RefusesScriptHomeUrls) {
  EXPECT_TRUE(IsValidHomeUrl(GURL("https://example.com/")));
  EXPECT_FALSE(IsValidHomeUrl(GURL("javascript:alert(1)")));
  EXPECT_FALSE(IsValidHomeUrl(GURL()));
}

// Tests with Essentials in a tab strip. The window keeps persistent pins, and
// each tab has the pin controller that TabFeatures would give it.
class EssentialsTabStripTest : public testing::Test {
 public:
  EssentialsTabStripTest() : profile_(std::make_unique<TestingProfile>()) {
    ON_CALL(bwi_, GetType())
        .WillByDefault(testing::Return(BrowserWindowInterface::TYPE_NORMAL));
    ON_CALL(bwi_, GetProfile()).WillByDefault(testing::Return(profile_.get()));
    delegate_.SetBrowserWindowInterface(&bwi_);
    model_ = std::make_unique<TabStripModel>(&delegate_, profile_.get());
    ON_CALL(bwi_, GetTabStripModel())
        .WillByDefault(testing::Return(model_.get()));
  }

  ~EssentialsTabStripTest() override {
    // The controllers observe their tabs.
    controllers_.clear();
    model_->CloseAllTabs();
  }

  TabStripModel& model() { return *model_; }
  tabs::TabInterface* tab(int index) { return model_->GetTabAtIndex(index); }

  std::unique_ptr<content::WebContents> CreateWebContents() {
    return content::WebContentsTester::CreateTestWebContents(profile_.get(),
                                                             nullptr);
  }

  // Appends count active tabs.
  void AddTabs(int count) {
    for (int i = 0; i < count; ++i) {
      model_->AppendWebContents(CreateWebContents(), /*foreground=*/true);
      controllers_.push_back(
          std::make_unique<helium_pins::HeliumPinsTabController>(
              *tab(model_->count() - 1)));
    }
  }

  // Pins the tab at index, which must stay there, and links it to the pin id.
  void MakeEssential(int index, const std::string& id) {
    ASSERT_EQ(index, model_->SetTabPinned(index, true));
    helium_pins::HeliumPinsTabController::From(tab(index))
        ->SetPin(id, GetPinUrl(id));
    ASSERT_TRUE(IsEssential(tab(index)));
  }

  void Hibernate(int index) {
    tab(index)->GetContents()->SetWasDiscarded(true);
  }

  // Splits the tab at index with the next one, activating it.
  split_tabs::SplitTabId Split(int index) {
    model_->ActivateTabAt(index);
    return model_->AddToNewSplit(
        {index + 1}, split_tabs::SplitTabVisualData(),
        split_tabs::SplitTabCreatedSource::kToolbarButton);
  }

 private:
  content::BrowserTaskEnvironment task_environment_;
  content::RenderViewHostTestEnabler rvh_test_enabler_;
  const std::unique_ptr<TestingProfile> profile_;
  const tabs::TabModel::PreventFeatureInitializationForTesting prevent_;
  testing::NiceMock<MockBrowserWindowInterface> bwi_;
  TestTabStripModelDelegate delegate_;
  std::unique_ptr<TabStripModel> model_;
  std::vector<std::unique_ptr<helium_pins::HeliumPinsTabController>>
      controllers_;
};

TEST_F(EssentialsTabStripTest, CountsNewTilesOfTabs) {
  AddTabs(5);
  MakeEssential(0, "0");
  Split(1);
  const helium_pins::PinList pins = MakePins(1);

  EXPECT_EQ(0u, CountNewEssentialTiles(pins, model(), {tab(0)}));
  EXPECT_EQ(1u, CountNewEssentialTiles(pins, model(), {tab(1)}));
  EXPECT_EQ(1u, CountNewEssentialTiles(pins, model(), {tab(1), tab(2)}));
  EXPECT_EQ(2u, CountNewEssentialTiles(pins, model(), {tab(3), tab(4)}));
  EXPECT_EQ(2u, CountNewEssentialTiles(pins, model(),
                                       {tab(0), tab(1), tab(2), tab(3)}));
}

TEST_F(EssentialsTabStripTest, SplitPartnerOfAnEssentialAddsNoTile) {
  // The service adds the pins of a split one by one: the second one joins the
  // tile of the first.
  AddTabs(3);
  MakeEssential(0, "0");
  ASSERT_EQ(1, model().SetTabPinned(1, true));
  Split(0);

  EXPECT_EQ(0u, CountNewEssentialTiles(MakePins(1), model(), {tab(1)}));
  EXPECT_TRUE(CanAddEssential(MakePins(kMaxEssentials), model(), *tab(1)));
}

TEST_F(EssentialsTabStripTest, RefusesNewEssentialsWhenFull) {
  AddTabs(2);
  EXPECT_TRUE(CanAddEssential(MakePins(kMaxEssentials - 1), model(), *tab(1)));
  EXPECT_FALSE(CanAddEssential(MakePins(kMaxEssentials), model(), *tab(1)));

  // An Essential that is already in the list, e.g. one that is dragged around,
  // still fits into a full grid.
  MakeEssential(0, "0");
  EXPECT_TRUE(CanAddEssential(MakePins(kMaxEssentials), model(), *tab(0)));
}

TEST_F(EssentialsTabStripTest, NextTabSkipsHibernatedEssentials) {
  AddTabs(4);
  MakeEssential(0, "0");
  MakeEssential(1, "1");
  Hibernate(0);
  model().ActivateTabAt(3);

  model().SelectNextTab();
  EXPECT_EQ(1, model().active_index());

  model().SelectPreviousTab();
  EXPECT_EQ(3, model().active_index());
}

TEST_F(EssentialsTabStripTest, OnlyHibernatedEssentialsAreSkipped) {
  AddTabs(4);
  MakeEssential(0, "0");
  ASSERT_EQ(1, model().SetTabPinned(1, true));
  Hibernate(1);
  Hibernate(2);

  // A loaded Essential, a pinned tab that isn't an Essential and a normal tab.
  EXPECT_FALSE(SkipsInTabCycle(model(), 0));
  EXPECT_FALSE(SkipsInTabCycle(model(), 1));
  EXPECT_FALSE(SkipsInTabCycle(model(), 2));

  Hibernate(0);
  EXPECT_TRUE(SkipsInTabCycle(model(), 0));
}

TEST_F(EssentialsTabStripTest, MruCycleKeepsTheActiveTab) {
  AddTabs(3);
  MakeEssential(0, "0");
  MakeEssential(1, "1");
  model().ActivateTabAt(0);
  Hibernate(0);
  Hibernate(1);

  std::vector<int> indices = {0, 1, 2};
  EraseSkippedTabs(model(), indices);
  EXPECT_EQ((std::vector<int>{0, 2}), indices);
}

TEST_F(EssentialsTabStripTest, EmptyTabMarkerFollowsContentsLifetime) {
  AddTabs(1);
  EXPECT_FALSE(IsEmptyTab(tab(0)));
  ASSERT_TRUE(ShowEmptyTab(model()));
  ASSERT_EQ(2, model().count());
  EXPECT_TRUE(IsEmptyTab(tab(1)));
  auto detached = model().DetachWebContentsAtForInsertion(1);
  EXPECT_TRUE(IsEmptyTab(detached.get()));

  // Two empty tabs can coexist. Destroying one must leave the other hidden.
  ASSERT_TRUE(ShowEmptyTab(model()));
  ASSERT_EQ(2, model().count());
  detached.reset();
  EXPECT_TRUE(IsEmptyTab(tab(1)));
  EXPECT_FALSE(IsEmptyTab(tab(0)));
  model().DetachAndDeleteWebContentsAt(1);
  // With the last marker gone, layout skips even the WebContents lookup.
  tabs::MockTabInterface ordinary;
  EXPECT_CALL(ordinary, GetContents()).Times(0);
  EXPECT_FALSE(IsEmptyTab(&ordinary));
  ASSERT_TRUE(ShowEmptyTab(model()));
  EXPECT_TRUE(IsEmptyTab(model().GetActiveTab()));
}

TEST_F(EssentialsTabStripTest, WorkspaceFollowsSplitAttachment) {
  AddTabs(4);
  WorkspaceModel workspaces(&model());
  const auto split = Split(1);
  auto* const first = tab(1);
  auto* const second = tab(2);
  EXPECT_EQ(&workspaces, WorkspaceModel::ForTab(first));
  EXPECT_EQ(&workspaces, WorkspaceModel::ForTab(second));

  auto detached = model().DetachSplitTabForInsertion(split);
  EXPECT_EQ(nullptr, WorkspaceModel::ForTab(first));
  EXPECT_EQ(nullptr, WorkspaceModel::ForTab(second));
  model().InsertDetachedSplitTabAt(std::move(detached), 1, /*pinned=*/false);
  EXPECT_EQ(&workspaces, WorkspaceModel::ForTab(first));
  EXPECT_EQ(&workspaces, WorkspaceModel::ForTab(second));
}

TEST_F(EssentialsTabStripTest, WorkspaceSessionClearsHomeOnUnpin) {
  AddTabs(2);
  WorkspaceModel workspaces(&model());
  auto* const pinned = tab(0);
  auto* const contents = pinned->GetContents();
  content::WebContentsTester::For(contents)->NavigateAndCommit(GetPinUrl("0"));
  workspaces.SetCustomTitle(pinned, u"\u2605 Home");
  workspaces.SetPinned(pinned, true);
  auto data = WorkspaceModel::GetSessionExtraData(contents);
  EXPECT_EQ(workspaces.active_id(), data.at("zelium.workspace"));
  EXPECT_EQ("1", data.at("zelium.workspace_pinned"));
  EXPECT_EQ(GetPinUrl("0").spec(), data.at("zelium.workspace_home"));
  EXPECT_EQ("\xe2\x98\x85 Home", data.at("zelium.workspace_title"));

  workspaces.SetPinned(pinned, false);
  data = WorkspaceModel::GetSessionExtraData(contents);
  EXPECT_TRUE(data.at("zelium.workspace_pinned").empty());
  EXPECT_TRUE(data.at("zelium.workspace_home").empty());
  EXPECT_EQ("\xe2\x98\x85 Home", data.at("zelium.workspace_title"));
}

TEST_F(EssentialsTabStripTest, DuplicatesEssentialsAsNormalTabs) {
  AddTabs(3);
  MakeEssential(0, "0");
  ASSERT_EQ(1, model().SetTabPinned(1, true));

  EXPECT_FALSE(ShouldDuplicateAsPinned(model(), 0));
  EXPECT_TRUE(ShouldDuplicateAsPinned(model(), 1));
  EXPECT_FALSE(ShouldDuplicateAsPinned(model(), 2));
}

TEST_F(EssentialsTabStripTest, DuplicatesEssentialSplitsAsNormalSplits) {
  AddTabs(3);
  MakeEssential(0, "0");
  MakeEssential(1, "1");
  const split_tabs::SplitTabId split = Split(0);

  // Duplicates like chrome::DuplicateTabAt(), which inserts the normal
  // duplicate of a pinned tab after the pinned tabs.
  std::vector<int> duplicated_indices;
  std::vector<content::WebContents*> duplicates(2, nullptr);
  EXPECT_TRUE(DuplicateEssentialSplit(model(), split, [&](int index) {
    duplicated_indices.push_back(index);
    std::unique_ptr<content::WebContents> contents = CreateWebContents();
    duplicates[index] = contents.get();
    model().InsertWebContentsAt(index + 1, std::move(contents),
                                AddTabTypes::ADD_ACTIVE);
    return duplicates[index];
  }));

  EXPECT_EQ((std::vector<int>{1, 0}), duplicated_indices);
  ASSERT_EQ(5, model().count());
  EXPECT_EQ(duplicates[0], model().GetWebContentsAt(2));
  EXPECT_EQ(duplicates[1], model().GetWebContentsAt(3));

  // The duplicates are a normal split that shows the duplicate of the tab that
  // was active in the Essentials' split.
  const std::optional<split_tabs::SplitTabId> duplicate_split =
      tab(2)->GetSplit();
  ASSERT_TRUE(duplicate_split.has_value());
  EXPECT_NE(split, *duplicate_split);
  EXPECT_EQ(duplicate_split, tab(3)->GetSplit());
  EXPECT_FALSE(model().IsTabPinned(2));
  EXPECT_FALSE(model().IsTabPinned(3));
  EXPECT_EQ(2, model().active_index());

  // The Essentials keep their split.
  EXPECT_EQ(split, tab(0)->GetSplit());
  EXPECT_TRUE(IsEssential(tab(0)));
  EXPECT_TRUE(IsEssential(tab(1)));
}

TEST_F(EssentialsTabStripTest, LeavesOtherSplitsToChromium) {
  AddTabs(2);
  const split_tabs::SplitTabId split = Split(0);
  EXPECT_FALSE(DuplicateEssentialSplit(
      model(), split, [](int index) -> content::WebContents* {
        ADD_FAILURE() << "Duplicated tab " << index;
        return nullptr;
      }));
}

TEST_F(EssentialsTabStripTest, BuildsTheEssentialsMenu) {
  AddTabs(2);
  MakeEssential(0, "0");

  ui::SimpleMenuModel menu(nullptr);
  std::unique_ptr<ui::SimpleMenuModel> submenu;
  ASSERT_TRUE(BuildEssentialsMenu(menu, model(), tab(0)->GetHandle(), submenu));
  EXPECT_TRUE(
      menu.GetIndexOfCommandId(kOpenEssentialInNewTabCommandId).has_value());
  EXPECT_TRUE(
      menu.GetIndexOfCommandId(kEditEssentialHomeCommandId).has_value());

  // A loaded Essential can be unloaded, but not closed.
  EXPECT_TRUE(
      menu.GetIndexOfCommandId(TabStripModel::CommandCloseTab).has_value());
  EXPECT_FALSE(menu.GetIndexOfCommandId(kLoadEssentialInBackgroundCommandId)
                   .has_value());
  EXPECT_FALSE(menu.GetIndexOfCommandId(TabStripModel::CommandCloseOtherTabs)
                   .has_value());

  const std::optional<size_t> remove =
      menu.GetIndexOfCommandId(TabStripModel::CommandTogglePinned);
  ASSERT_TRUE(remove.has_value());
  EXPECT_EQ(std::optional<ui::ColorId>(ui::kColorSysError),
            GetEssentialsMenuItemColor(menu, *remove));
  EXPECT_EQ(std::nullopt, GetEssentialsMenuItemColor(menu, 0));
}

TEST_F(EssentialsTabStripTest, HibernatedEssentialCanLoadInBackground) {
  AddTabs(2);
  MakeEssential(0, "0");
  Hibernate(0);

  ui::SimpleMenuModel menu(nullptr);
  std::unique_ptr<ui::SimpleMenuModel> submenu;
  ASSERT_TRUE(BuildEssentialsMenu(menu, model(), tab(0)->GetHandle(), submenu));
  EXPECT_TRUE(menu.GetIndexOfCommandId(kLoadEssentialInBackgroundCommandId)
                  .has_value());
  EXPECT_FALSE(
      menu.GetIndexOfCommandId(TabStripModel::CommandCloseTab).has_value());
  EXPECT_THAT(IsEssentialsCommandEnabled(kLoadEssentialInBackgroundCommandId,
                                         model(), tab(0)),
              testing::Optional(true));
}

TEST_F(EssentialsTabStripTest, NormalTabsGetTheNormalMenu) {
  AddTabs(2);
  MakeEssential(0, "0");

  ui::SimpleMenuModel menu(nullptr);
  std::unique_ptr<ui::SimpleMenuModel> submenu;
  EXPECT_FALSE(
      BuildEssentialsMenu(menu, model(), tab(1)->GetHandle(), submenu));
  EXPECT_EQ(0u, menu.GetItemCount());
  EXPECT_EQ(std::nullopt,
            IsEssentialsCommandEnabled(TabStripModel::CommandCloseTab, model(),
                                       tab(1)));
}

}  // namespace

}  // namespace zelium
