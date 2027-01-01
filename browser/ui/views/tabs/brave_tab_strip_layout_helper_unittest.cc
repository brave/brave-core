// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/views/tabs/brave_tab_strip_layout_helper.h"

#include <optional>
#include <string>
#include <vector>

#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "brave/browser/ui/views/tabs/brave_tab_group_header.h"
#include "chrome/browser/ui/tabs/tab_types.h"
#include "chrome/browser/ui/views/tabs/fake_tab_slot_controller.h"
#include "chrome/browser/ui/views/tabs/tab_layout_state.h"
#include "chrome/browser/ui/views/tabs/tab_strip_layout_types.h"
#include "chrome/browser/ui/views/tabs/tab_width_constraints.h"
#include "chrome/test/views/chrome_views_test_base.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tab_groups/tab_group_id.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"

namespace tabs {

namespace {

// Helper function to create TabWidthConstraints for testing
TabWidthConstraints MakeTabConstraints(TabPinned pinned,
                                       TabOpen open = TabOpen::kOpen,
                                       TabActive active = TabActive::kInactive,
                                       bool in_group = false,
                                       int tree_height = 0,
                                       int level = 0) {
  TabSizeInfo size_info;
  size_info.pinned_tab_width = kVerticalTabMinWidth;
  size_info.min_active_width = 56;
  size_info.min_inactive_width = 32;
  size_info.standard_width = 256;

  TabLayoutState state(open, pinned, active, std::nullopt);
  state.set_nesting_info({.tree_height = tree_height, .level = level});
  TabWidthConstraints constraints(state, size_info);
  constraints.set_is_tab_in_group(in_group);
  return constraints;
}

// Helper function to create TabWidthConstraints for a pinned tab in |split|.
TabWidthConstraints MakePinnedSplitTabConstraints(
    split_tabs::SplitTabId split) {
  TabSizeInfo size_info;
  size_info.pinned_tab_width = kVerticalTabMinWidth;
  size_info.min_active_width = 56;
  size_info.min_inactive_width = 32;
  size_info.standard_width = 256;

  TabLayoutState state(TabOpen::kOpen, TabPinned::kPinned, TabActive::kInactive,
                       split);
  return TabWidthConstraints(state, size_info);
}

// A BraveTab whose GetTabNestingInfo() is directly settable, so tests can
// exercise tree-tab indentation/stacking without wiring up a real tree-tab
// node graph.
class TestBraveTab : public BraveTab {
  METADATA_HEADER(TestBraveTab, BraveTab)

 public:
  TestBraveTab(tabs::TabHandle handle, TabSlotController* controller)
      : BraveTab(handle, controller) {}

  void set_nesting_info(TabNestingInfo info) { nesting_info_ = info; }
  TabNestingInfo GetTabNestingInfo() const override { return nesting_info_; }

 private:
  TabNestingInfo nesting_info_;
};

BEGIN_METADATA(TestBraveTab)
END_METADATA

}  // namespace

// Tests for CalculatePinnedTabsBoundsInGrid

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_FloatingMode_DoesNothing) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 200, /*pinned_tabs_extra_width=*/0,
                                  &result);

  // Two pinned tabs should be laid out in grid
  EXPECT_EQ(2u, result.size());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_ShouldCalculateOnlyPinnedTabs) {
  std::vector<TabWidthConstraints> tabs;

  // Should only lay out the 2 pinned tabs
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));

  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 200, /*pinned_tabs_extra_width=*/0,
                                  &result);

  EXPECT_EQ(2u, result.size());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_SinglePinnedTab) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  std::vector<gfx::Rect> result;
  constexpr int kAvailableWidth = 100;
  CalculatePinnedTabsBoundsInGrid(tabs, kAvailableWidth,
                                  /*pinned_tabs_extra_width=*/0, &result);

  ASSERT_EQ(1u, result.size());

  // Check the first tab's bounds
  EXPECT_EQ(kMarginForVerticalTabContainers, result[0].x());
  EXPECT_EQ(kMarginForVerticalTabContainers, result[0].y());
  EXPECT_EQ(kVerticalTabHeight, result[0].height());
  EXPECT_EQ(kAvailableWidth - 2 * kMarginForVerticalTabContainers,
            result[0].width());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_TwoPinnedTabs_FitInOneRow) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  // Enough width that allows both tabs to fit in one row
  std::vector<gfx::Rect> result;
  constexpr int kAvailableWidth = 200;
  CalculatePinnedTabsBoundsInGrid(tabs, kAvailableWidth,
                                  /*pinned_tabs_extra_width=*/0, &result);
  ASSERT_EQ(2u, result.size());

  // Both tabs should be in the same row (y-coordinate should be the same)
  EXPECT_EQ(result[0].y(), result[1].y());

  // Second tab should be to the right of first tab
  EXPECT_GT(result[1].x(), result[0].right());

  // Second tab's right should be the edge of available width minus margin
  EXPECT_EQ(kAvailableWidth - kMarginForVerticalTabContainers,
            result[1].right());

  // All tabs should have the same height
  EXPECT_EQ(result[0].height(), result[1].height());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_ThreePinnedTabs_FitInOneRow) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  // Width that allows all three tabs to fit in one row
  std::vector<gfx::Rect> result;
  constexpr int kAvailableWidth = 200;
  CalculatePinnedTabsBoundsInGrid(tabs, kAvailableWidth,
                                  /*pinned_tabs_extra_width=*/0, &result);

  ASSERT_EQ(3u, result.size());

  // All tabs should be in the same row
  EXPECT_EQ(result[0].y(), result[1].y());
  EXPECT_EQ(result[1].y(), result[2].y());

  // Tabs should be laid out left to right
  EXPECT_LT(result[0].right(), result[1].x());
  EXPECT_LT(result[1].right(), result[2].x());

  // The last tab's right should be the edge of available width minus margin
  EXPECT_EQ(kAvailableWidth - kMarginForVerticalTabContainers,
            result[2].right());

  // The spacing between tabs is the same even when their widths differ.
  EXPECT_EQ(kVerticalTabsSpacing, result[1].x() - result[0].right());
  EXPECT_EQ(kVerticalTabsSpacing, result[2].x() - result[1].right());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_MultiplePinnedTabs_WrapToNewRow) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  // Narrow width that forces wrapping - the width is set so that only 2 tabs
  // fit per row
  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 100, /*pinned_tabs_extra_width=*/0,
                                  &result);

  ASSERT_EQ(4u, result.size());

  // First two tabs should be in the first row
  EXPECT_EQ(result[0].y(), result[1].y());

  // Third tab should be in a new row (different y-coordinate)
  EXPECT_GT(result[2].y(), result[0].bottom());

  // Fourth tab should be in the same row as third
  EXPECT_EQ(result[2].y(), result[3].y());

  // Check spacing between rows
  EXPECT_EQ(result[2].y(), result[0].bottom() + kVerticalTabsSpacing);
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_ExtraWidthDistribution) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  // Width that creates extra pixels to distribute.
  // When there are three tabs, and width is 150,
  // available width would be 150 - kVeriticalTabMargins(4)*2 = 142
  // And we need to take away spacing between tabs (2 * 4) = 8
  // So effective available width = 134
  // Then all three tabs should be based on 134 / 3 = 44 pixels each,
  // with 2 extra pixels to distribute, so first two tabs should be 45 pixels
  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 150, /*pinned_tabs_extra_width=*/0,
                                  &result);

  ASSERT_EQ(3u, result.size());

  // First two tabs should be 1 pixel wider than the third
  EXPECT_EQ(result[0].width(), result[1].width());
  EXPECT_EQ(45, result[0].width());
  EXPECT_EQ(result[0].width(), result[2].width() + 1);
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_SplitTabsInSameRowShareSpacing) {
  std::vector<gfx::Rect> expected;
  {
    std::vector<TabWidthConstraints> unsplit_tabs;
    for (int i = 0; i < 3; ++i) {
      unsplit_tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
    }
    CalculatePinnedTabsBoundsInGrid(unsplit_tabs, 150,
                                    /*pinned_tabs_extra_width=*/0, &expected);
  }

  const split_tabs::SplitTabId split = split_tabs::SplitTabId::GenerateNew();
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakePinnedSplitTabConstraints(split));
  tabs.push_back(MakePinnedSplitTabConstraints(split));

  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 150, /*pinned_tabs_extra_width=*/0,
                                  &result);
  ASSERT_EQ(3u, result.size());

  // The tab outside of the split isn't affected.
  EXPECT_EQ(expected[0], result[0]);

  // Split tabs share the spacing between them, keeping their outer edges.
  EXPECT_EQ(result[1].y(), result[2].y());
  EXPECT_EQ(0, result[2].x() - result[1].right());
  EXPECT_EQ(expected[1].x(), result[1].x());
  EXPECT_EQ(expected[2].right(), result[2].right());
  EXPECT_EQ(expected[1].height(), result[1].height());
  EXPECT_EQ(expected[2].height(), result[2].height());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_StackedSplitTabsShareSpacing) {
  const split_tabs::SplitTabId split = split_tabs::SplitTabId::GenerateNew();
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakePinnedSplitTabConstraints(split));
  tabs.push_back(MakePinnedSplitTabConstraints(split));

  // Only one tab fits in a row.
  constexpr int kAvailableWidth =
      kVerticalTabMinWidth + 2 * kMarginForVerticalTabContainers;
  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, kAvailableWidth,
                                  /*pinned_tabs_extra_width=*/0, &result);
  ASSERT_EQ(2u, result.size());

  EXPECT_EQ(result[0].x(), result[1].x());
  EXPECT_EQ(0, result[1].y() - result[0].bottom());
  EXPECT_EQ(kMarginForVerticalTabContainers, result[0].y());
  EXPECT_EQ(kMarginForVerticalTabContainers + 2 * kVerticalTabHeight +
                kVerticalTabsSpacing,
            result[1].bottom());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_SplitTabsKeepOuterEdges) {
  const split_tabs::SplitTabId split = split_tabs::SplitTabId::GenerateNew();
  auto make_unpinned_split_tab = [&]() {
    TabSizeInfo size_info;
    size_info.pinned_tab_width = kVerticalTabMinWidth;
    size_info.min_active_width = 56;
    size_info.min_inactive_width = 32;
    size_info.standard_width = 256;
    return TabWidthConstraints(
        TabLayoutState(TabOpen::kOpen, TabPinned::kUnpinned,
                       TabActive::kInactive, split),
        size_info);
  };

  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));
  tabs.push_back(make_unpinned_split_tab());
  tabs.push_back(make_unpinned_split_tab());
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));

  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, 200, /*should_layout_pinned_tabs_in_grid=*/false,
      /*pinned_tabs_extra_width=*/0);
  ASSERT_EQ(4u, bounds.size());

  // Split tabs have no spacing between them, but grow toward each other to
  // keep the outer edges of the split.
  EXPECT_EQ(bounds[0].bottom() + kVerticalTabsSpacing, bounds[1].y());
  EXPECT_EQ(bounds[1].bottom(), bounds[2].y());
  EXPECT_EQ(bounds[2].bottom() + kVerticalTabsSpacing, bounds[3].y());
  EXPECT_EQ(2 * kVerticalTabHeight + kVerticalTabsSpacing,
            bounds[2].bottom() - bounds[1].y());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_ClosedTabsDoNotTakeSpace) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned, TabOpen::kOpen));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned, TabOpen::kClosed));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned, TabOpen::kOpen));

  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 200, /*pinned_tabs_extra_width=*/0,
                                  &result);

  ASSERT_EQ(3u, result.size());

  // All tabs get bounds, but closed tab shouldn't affect layout of next tab
  EXPECT_LT(result[0].right(), result[1].x());
  EXPECT_EQ(result[1].x(), result[2].x());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_NoWidthProvided) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, std::nullopt,
                                  /*pinned_tabs_extra_width=*/0, &result);

  ASSERT_EQ(2u, result.size());

  // Without width, should use minimum width
  EXPECT_EQ(kVerticalTabMinWidth, result[0].width());
  EXPECT_EQ(kVerticalTabMinWidth, result[1].width());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_MarginsApplied) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 100, /*pinned_tabs_extra_width=*/0,
                                  &result);

  ASSERT_EQ(1u, result.size());

  // First tab should start at the margin
  EXPECT_EQ(kMarginForVerticalTabContainers, result[0].x());
  EXPECT_EQ(kMarginForVerticalTabContainers, result[0].y());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculatePinnedTabsBoundsInGrid_SpacingBetweenTabs) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  std::vector<gfx::Rect> result;
  CalculatePinnedTabsBoundsInGrid(tabs, 200, /*pinned_tabs_extra_width=*/0,
                                  &result);

  ASSERT_EQ(2u, result.size());

  // Check spacing between tabs in the same row
  EXPECT_EQ(kVerticalTabsSpacing, result[1].x() - result[0].right());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_PinnedTabsNotInGrid_LayOutVertically) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));

  constexpr int kAvailableWidth = 200;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/false,
      /*pinned_tabs_extra_width=*/0);

  ASSERT_EQ(5u, bounds.size());

  // When should_layout_pinned_tabs_in_grid is false, pinned tabs should be
  // laid out vertically (stacked on top of each other) not in a grid
  // All tabs should have the same x-coordinate (left edge)
  EXPECT_EQ(bounds[0].x(), bounds[1].x());
  EXPECT_EQ(bounds[1].x(), bounds[2].x());
  EXPECT_EQ(bounds[2].x(), bounds[3].x());
  EXPECT_EQ(bounds[3].x(), bounds[4].x());

  // Pinned tabs should be stacked vertically with proper spacing
  EXPECT_EQ(kMarginForVerticalTabContainers, bounds[0].y());
  EXPECT_EQ(bounds[0].bottom() + kVerticalTabsSpacing, bounds[1].y());
  EXPECT_EQ(bounds[1].bottom() + kVerticalTabsSpacing, bounds[2].y());

  // Unpinned tabs should continue the vertical layout after separator.
  EXPECT_EQ(bounds[2].bottom() + kVerticalTabsSpacing +
                kPinnedUnpinnedSeparatorHeight + kVerticalTabsSpacing,
            bounds[3].y());
  EXPECT_EQ(bounds[3].bottom() + kVerticalTabsSpacing, bounds[4].y());

  // All tabs should have the same width
  EXPECT_EQ(bounds[0].width(), bounds[1].width());
  EXPECT_EQ(bounds[1].width(), bounds[2].width());
  EXPECT_EQ(bounds[2].width(), bounds[3].width());
  EXPECT_EQ(bounds[3].width(), bounds[4].width());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_PinnedTabsInGrid_LayOutInGrid) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));

  constexpr int kAvailableWidth = 200;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/true,
      /*pinned_tabs_extra_width=*/0);

  ASSERT_EQ(3u, bounds.size());

  // When should_layout_pinned_tabs_in_grid is true, pinned tabs should be
  // laid out in a grid (side by side when width allows)
  // First three tabs are pinned and should be in grid layout
  // With width of 200, all 3 pinned tabs should fit in one row
  EXPECT_EQ(bounds[0].y(), bounds[1].y());
  EXPECT_EQ(bounds[1].y(), bounds[2].y());

  // Tabs should be laid out left to right in the same row
  EXPECT_LT(bounds[0].right(), bounds[1].x());
  EXPECT_LT(bounds[1].right(), bounds[2].x());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_PinnedTabsInGrid_ExtendIntoExtraWidth) {
  std::vector<TabWidthConstraints> tabs;
  for (int i = 0; i < 4; ++i) {
    tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  }
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));

  // Two pinned tabs fit in a row of 100px. Three would fit in 130px, but the
  // extra width must not change the row count.
  constexpr int kAvailableWidth = 100;
  constexpr int kExtraWidth = 30;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/true,
      kExtraWidth);

  ASSERT_EQ(5u, bounds.size());
  EXPECT_EQ(bounds[0].y(), bounds[1].y());
  EXPECT_GT(bounds[2].y(), bounds[1].bottom());
  EXPECT_EQ(bounds[2].y(), bounds[3].y());

  // Pinned tabs fill the extra width, unpinned tabs don't.
  EXPECT_EQ(kAvailableWidth + kExtraWidth - kMarginForVerticalTabContainers,
            bounds[1].right());
  EXPECT_EQ(kAvailableWidth + kExtraWidth - kMarginForVerticalTabContainers,
            bounds[3].right());
  EXPECT_EQ(kAvailableWidth - kMarginForVerticalTabContainers,
            bounds[4].right());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_PinnedTabsNotInGrid_ExtendIntoExtraWidth) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kPinned));
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned));

  constexpr int kAvailableWidth = 200;
  constexpr int kExtraWidth = 15;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/false,
      kExtraWidth);

  ASSERT_EQ(2u, bounds.size());
  EXPECT_EQ(kAvailableWidth + kExtraWidth - kMarginForVerticalTabContainers,
            bounds[0].right());
  EXPECT_EQ(kAvailableWidth - kMarginForVerticalTabContainers,
            bounds[1].right());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_GroupedTabIsIndentedOnLeftOnly) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned, TabOpen::kOpen,
                                    TabActive::kInactive, /*in_group=*/false));
  tabs.push_back(MakeTabConstraints(TabPinned::kUnpinned, TabOpen::kOpen,
                                    TabActive::kInactive, /*in_group=*/true));

  constexpr int kAvailableWidth = 200;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/false,
      /*pinned_tabs_extra_width=*/0);

  ASSERT_EQ(2u, bounds.size());

  // A tab outside of a group is only inset by the container margins.
  EXPECT_EQ(kMarginForVerticalTabContainers, bounds[0].x());
  EXPECT_EQ(kAvailableWidth - 2 * kMarginForVerticalTabContainers,
            bounds[0].width());

  // A tab in a group is additionally indented from the left by the group
  // padding, but not from the right.
  constexpr int kGroupedTabX =
      kMarginForVerticalTabContainers + BraveTabGroupHeader::kPaddingForGroup;
  EXPECT_EQ(kGroupedTabX, bounds[1].x());
  EXPECT_EQ(kAvailableWidth - kGroupedTabX - kMarginForVerticalTabContainers,
            bounds[1].width());

  // So it ends at the same right edge as a tab outside of a group.
  EXPECT_EQ(bounds[0].right(), bounds[1].right());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_NestingUsesBaseOffsetWhenEnoughSpace) {
  // Same three-node chain. With enough width, even_offset_per_level >= 20,
  // so offset per level is tabs::kBaseOffsetPerLevel.
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/2, /*level=*/0));
  tabs.push_back(MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/2, /*level=*/1));
  tabs.push_back(MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/2, /*level=*/2));

  constexpr int kAvailableWidth = 200;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/false,
      /*pinned_tabs_extra_width=*/0);

  ASSERT_EQ(3u, bounds.size());
  EXPECT_EQ(kMarginForVerticalTabContainers, bounds[0].x());
  EXPECT_EQ(kMarginForVerticalTabContainers + tabs::kBaseOffsetPerLevel,
            bounds[1].x());
  EXPECT_EQ(kMarginForVerticalTabContainers + 2 * tabs::kBaseOffsetPerLevel,
            bounds[2].x());

  EXPECT_EQ(bounds[0].right(), bounds[1].right());
  EXPECT_EQ(bounds[1].right(), bounds[2].right());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_NestingFallbackUsesTreeHeightThreshold) {
  // Three nodes in a chain: root (level 0), child (level 1), grandchild (level
  // 2). Tree height is 2. Level starts at 0 for the root.
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/2, /*level=*/0));
  tabs.push_back(MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/2, /*level=*/1));
  tabs.push_back(MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/2, /*level=*/2));

  // For this width, tree-wide even spacing is less than base offset.
  constexpr int kAvailableWidth = 80;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/false,
      /*pinned_tabs_extra_width=*/0);

  ASSERT_EQ(3u, bounds.size());

  // Level 0 (root): no offset applied. Level 1 and 2 use narrow offset.
  // tree_levels = tree_height + 1 = 3, available = 80 - 2*4 - 32 = 40,
  // even_offset_per_level = 40 / 3 = 13.
  EXPECT_EQ(kMarginForVerticalTabContainers, bounds[0].x());
  EXPECT_EQ(kMarginForVerticalTabContainers + 13, bounds[1].x());
  EXPECT_EQ(kMarginForVerticalTabContainers + 26, bounds[2].x());

  EXPECT_EQ(bounds[0].right(), bounds[1].right());
  EXPECT_EQ(bounds[1].right(), bounds[2].right());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_NestingDoesNotApplyNegativeOffset) {
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/4, /*level=*/3));

  // This width is smaller than min width + margins and can produce
  // negative available tree width, which should be clamped to 0.
  constexpr int kAvailableWidth = 20;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/false,
      /*pinned_tabs_extra_width=*/0);

  ASSERT_EQ(1u, bounds.size());
  EXPECT_EQ(kMarginForVerticalTabContainers, bounds[0].x());
  EXPECT_EQ(kAvailableWidth - 2 * kMarginForVerticalTabContainers,
            bounds[0].width());
}

TEST(BraveTabStripLayoutHelperUnitTest,
     CalculateVerticalTabBounds_NestingPreservesMinWidthAtHighLevel) {
  auto constraints = MakeTabConstraints(
      TabPinned::kUnpinned, TabOpen::kOpen, TabActive::kInactive,
      /*in_group=*/false, /*tree_height=*/10, /*level=*/10);
  std::vector<TabWidthConstraints> tabs;
  tabs.push_back(constraints);

  // With this narrow width, available tree width becomes 4 and
  // even_offset_per_level is 4 / (10 + 1) = 0.
  // Even though offset_per_level is floored to 1, final offset should be
  // clamped to preserve tab minimum width.
  constexpr int kAvailableWidth = 44;
  auto [bounds, _] = CalculateVerticalTabBounds(
      tabs, kAvailableWidth, /*should_layout_pinned_tabs_in_grid=*/false,
      /*pinned_tabs_extra_width=*/0);

  ASSERT_EQ(1u, bounds.size());
  EXPECT_EQ(kMarginForVerticalTabContainers + 4, bounds[0].x());
  EXPECT_EQ(constraints.size_info().min_inactive_width, bounds[0].width());
}

// Tests for CalculateBoundsForVerticalDraggedViews

class CalculateBoundsForVerticalDraggedViewsTest : public ChromeViewsTestBase {
};

TEST_F(CalculateBoundsForVerticalDraggedViewsTest,
       IndentsNestedChildRelativeToParent) {
  FakeTabSlotController controller;
  views::View parent;

  TestBraveTab* root = parent.AddChildView(
      std::make_unique<TestBraveTab>(tabs::TabHandle(1), &controller));
  root->SetBoundsRect({0, 0, 0, kVerticalTabHeight});
  root->set_nesting_info({.tree_height = 1, .level = 0});

  TestBraveTab* child = parent.AddChildView(
      std::make_unique<TestBraveTab>(tabs::TabHandle(2), &controller));
  child->SetBoundsRect({0, 0, 0, kVerticalTabHeight});
  child->set_nesting_info({.tree_height = 1, .level = 1});

  // With this width, level, and tree_height, even_offset_per_level =
  // (200 - kVerticalTabMinWidth) / (tree_height + 1) = (200 - 32) / 2 = 84,
  // which is >= kBaseOffsetPerLevel, so the offset is exactly
  // kBaseOffsetPerLevel * level = 20 (same formula as
  // CalculateVerticalTabBounds_NestingUsesBaseOffsetWhenEnoughSpace above).
  constexpr int kDragAreaWidth = 200;
  constexpr int kExpectedOffset = kBaseOffsetPerLevel;

  std::vector<views::View*> views = {root, child};
  std::vector<gfx::Rect> bounds = CalculateBoundsForVerticalDraggedViews(
      views, kDragAreaWidth, /*is_vertical_tabs_floating=*/false);

  ASSERT_EQ(2u, bounds.size());

  // The root (level 0) isn't indented and spans the full drag area width.
  EXPECT_EQ(0, bounds[0].x());
  EXPECT_EQ(kDragAreaWidth, bounds[0].width());

  // The nested child is indented (and narrowed) relative to its parent, the
  // same way tabs are indented in the static (non-dragging) layout.
  EXPECT_EQ(bounds[0].x() + kExpectedOffset, bounds[1].x());
  EXPECT_EQ(bounds[0].width() - kExpectedOffset, bounds[1].width());
}

TEST_F(CalculateBoundsForVerticalDraggedViewsTest,
       IndentsGroupedTabOnLeftOnly) {
  FakeTabSlotController controller;
  views::View parent;

  TestBraveTab* ungrouped = parent.AddChildView(
      std::make_unique<TestBraveTab>(tabs::TabHandle(1), &controller));
  ungrouped->SetBoundsRect({0, 0, 0, kVerticalTabHeight});

  TestBraveTab* grouped = parent.AddChildView(
      std::make_unique<TestBraveTab>(tabs::TabHandle(2), &controller));
  grouped->SetBoundsRect({0, 0, 0, kVerticalTabHeight});
  grouped->SetGroup(tab_groups::TabGroupId::GenerateNew());

  constexpr int kDragAreaWidth = 200;
  std::vector<views::View*> views = {ungrouped, grouped};
  std::vector<gfx::Rect> bounds = CalculateBoundsForVerticalDraggedViews(
      views, kDragAreaWidth, /*is_vertical_tabs_floating=*/false);

  ASSERT_EQ(2u, bounds.size());

  // A dragged tab in a group is indented from the left by the group padding,
  // but keeps the same right edge as an ungrouped one, the same way tabs are
  // laid out in the static (non-dragging) layout.
  EXPECT_EQ(0, bounds[0].x());
  EXPECT_EQ(BraveTabGroupHeader::kPaddingForGroup, bounds[1].x());
  EXPECT_EQ(bounds[0].right(), bounds[1].right());
}

TEST_F(CalculateBoundsForVerticalDraggedViewsTest,
       StacksNestedChildTightlyThenResumesNormalSpacing) {
  FakeTabSlotController controller;
  views::View parent;

  TestBraveTab* root = parent.AddChildView(
      std::make_unique<TestBraveTab>(tabs::TabHandle(1), &controller));
  root->SetBoundsRect({0, 0, 0, kVerticalTabHeight});
  root->set_nesting_info({.tree_height = 1, .level = 0});

  TestBraveTab* child = parent.AddChildView(
      std::make_unique<TestBraveTab>(tabs::TabHandle(2), &controller));
  child->SetBoundsRect({0, 0, 0, kVerticalTabHeight});
  child->set_nesting_info({.tree_height = 1, .level = 1});

  // Not nested: the subtree has ended, so this should get normal spacing.
  TestBraveTab* sibling = parent.AddChildView(
      std::make_unique<TestBraveTab>(tabs::TabHandle(3), &controller));
  sibling->SetBoundsRect({0, 0, 0, kVerticalTabHeight});
  sibling->set_nesting_info({});

  std::vector<views::View*> views = {root, child, sibling};
  std::vector<gfx::Rect> bounds = CalculateBoundsForVerticalDraggedViews(
      views, /*drag_area_width=*/200, /*is_vertical_tabs_floating=*/false);

  ASSERT_EQ(3u, bounds.size());

  // The nested child is stacked tightly under its parent: it starts before
  // the parent's bottom edge (partial overlap), instead of the normal
  // height + kVerticalTabsSpacing gap.
  EXPECT_EQ(bounds[1].y(), bounds[0].y() + tabs::kNestedTabStackedOffset);
  EXPECT_LT(bounds[1].y(), bounds[0].bottom());

  // Once the nested subtree ends, normal spacing resumes.
  EXPECT_EQ(kVerticalTabsSpacing, bounds[2].y() - bounds[1].bottom());
}

// Tests for ReorderDraggedViewsForStacking

class ReorderDraggedViewsForStackingTest : public ChromeViewsTestBase {};

TEST_F(ReorderDraggedViewsForStackingTest, FirstDraggedViewEndsUpOnTop) {
  FakeTabSlotController controller;
  views::View parent;
  BraveTab* a = parent.AddChildView(
      std::make_unique<BraveTab>(tabs::TabHandle(1), &controller));
  BraveTab* b = parent.AddChildView(
      std::make_unique<BraveTab>(tabs::TabHandle(2), &controller));
  BraveTab* c = parent.AddChildView(
      std::make_unique<BraveTab>(tabs::TabHandle(3), &controller));

  ReorderDraggedViewsForStacking(&parent, {a, b, c});

  // `a` is the first dragged view, so it should end up with the highest
  // child index (painted last, i.e. on top of the pile). `c`, the last
  // dragged view, ends up at the bottom.
  ASSERT_EQ(3u, parent.children().size());
  EXPECT_EQ(0u, *parent.GetIndexOf(c));
  EXPECT_EQ(1u, *parent.GetIndexOf(b));
  EXPECT_EQ(2u, *parent.GetIndexOf(a));
}

TEST_F(ReorderDraggedViewsForStackingTest, SingleViewStaysInPlace) {
  FakeTabSlotController controller;
  views::View parent;
  BraveTab* a = parent.AddChildView(
      std::make_unique<BraveTab>(tabs::TabHandle(1), &controller));

  ReorderDraggedViewsForStacking(&parent, {a});

  ASSERT_EQ(1u, parent.children().size());
  EXPECT_EQ(0u, *parent.GetIndexOf(a));
}

}  // namespace tabs
