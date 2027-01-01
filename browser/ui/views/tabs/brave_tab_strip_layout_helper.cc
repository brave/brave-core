/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/brave_tab_strip_layout_helper.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <ranges>

#include "base/check.h"
#include "base/check_op.h"
#include "brave/browser/ui/views/tabs/brave_tab_group_header.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_style.h"
#include "chrome/browser/ui/tabs/tab_types.h"
#include "chrome/browser/ui/views/tabs/tab_container.h"
#include "chrome/browser/ui/views/tabs/tab_layout_state.h"
#include "chrome/browser/ui/views/tabs/tab_strip_controller.h"
#include "chrome/browser/ui/views/tabs/tab_strip_layout.h"
#include "chrome/browser/ui/views/tabs/tab_width_constraints.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace tabs {

namespace {

// Tabs in the same split have no spacing between them. Each of them takes half
// of the spacing between tabs, so that the outer edges of the split stay the
// same.
constexpr int kSplitTabsSpacingPerTab = kVerticalTabsSpacing / 2;
static_assert(kVerticalTabsSpacing % 2 == 0);

bool AreAdjacentSplitTabs(const TabLayoutState& state,
                          const TabLayoutState& next_state) {
  return state.split().has_value() && state.split() == next_state.split() &&
         state.open() == TabOpen::kOpen && next_state.open() == TabOpen::kOpen;
}

// Computes the horizontal offset to apply to a tab at |level| within a tree
// whose height is |tree_height|, given |available_width_for_tab| and
// |tab_minimum_width|. Shared between the static vertical layout and the
// dragged-views layout so indentation looks the same in both states.
int CalculateNestingOffset(int available_width_for_tab,
                           int tab_minimum_width,
                           int level,
                           int tree_height) {
  const int available_width_for_tree =
      available_width_for_tab - tab_minimum_width;
  const int clamped_available_width_for_tree =
      std::max(0, available_width_for_tree);
  const int tree_levels = std::max(1, tree_height + 1);
  const int even_offset_per_level =
      clamped_available_width_for_tree / tree_levels;

  // Fallback should be based on tree-wide capacity, not the current node's
  // level, to avoid threshold jumps at specific depths.
  const bool should_use_narrow_offset =
      even_offset_per_level < kBaseOffsetPerLevel;
  const int offset_per_level = should_use_narrow_offset
                                   ? std::max(1, even_offset_per_level)
                                   : kBaseOffsetPerLevel;

  int offset = offset_per_level * level;
  // This ensures that the tab is always at least the minimum width.
  return std::clamp(offset, 0, clamped_available_width_for_tree);
}

void CalculateVerticalLayout(const std::vector<TabWidthConstraints>& tabs,
                             std::optional<int> width,
                             int pinned_tabs_extra_width,
                             std::vector<gfx::Rect>* result) {
  DCHECK(tabs.size());
  DCHECK(result);

  if (result->size() == tabs.size()) {
    // No tabs to lay out vertically.
    return;
  }

  int start = kMarginForVerticalTabContainers;  // margin before the first tab
  bool consider_separator_bounds = false;
  if (result->empty()) {
    // We still can have pinned tabs. If we have pinend tabs,
    // we should layout unpinned tabs after separator.
    consider_separator_bounds =
        std::ranges::any_of(tabs, [](const TabWidthConstraints& tab) {
          return tab.state().pinned() == TabPinned::kPinned;
        });
  } else {
    // This means pinned tabs are already laid out in grid. So start from the
    // bottom of the last pinned tab and add spacing and separator height.
    start += result->back().bottom() +
             kVerticalTabsSpacing /* spacing after the last pinned tab */ +
             kPinnedUnpinnedSeparatorHeight;
  }

  const size_t first_index = result->size();
  gfx::Rect rect;
  rect.set_y(start);
  for (auto iter = tabs.begin() + first_index; iter != tabs.end(); iter++) {
    auto& tab = *iter;

    if (consider_separator_bounds &&
        tab.state().pinned() != TabPinned::kPinned) {
      rect.Offset(0,
                  kVerticalTabsSpacing /* spacing after the last pinned tab */ +
                      kPinnedUnpinnedSeparatorHeight);
      // Do this only once.
      consider_separator_bounds = false;
    }

    // Tabs in a group are indented from the left, but still extend to the same
    // right edge as tabs outside of a group.
    rect.set_x(
        kMarginForVerticalTabContainers +
        (tab.is_tab_in_group() ? BraveTabGroupHeader::kPaddingForGroup : 0));
    const int extra_width = width && tab.state().pinned() == TabPinned::kPinned
                                ? pinned_tabs_extra_width
                                : 0;
    rect.set_width(width.value_or(tab.GetPreferredWidth()) + extra_width -
                   rect.x() - kMarginForVerticalTabContainers);

    if (int level = iter->state().nesting_info().level) {
      // In case of a tab has nesting level, we need to adjust the x position
      // and width of the tab to fit the nesting level.
      const int tab_minimum_width = tab.size_info().min_inactive_width;
      const int tree_height = tab.state().nesting_info().tree_height;
      const int offset = CalculateNestingOffset(rect.width(), tab_minimum_width,
                                                level, tree_height);

      rect.set_x(offset + rect.x());
      rect.set_width(rect.width() - offset);
    }

    rect.set_height(tab.state().open() == TabOpen::kOpen ? kVerticalTabHeight
                                                         : 0);
    result->push_back(rect);

    // Update rect for the next tab.
    if (tab.state().open() == TabOpen::kOpen) {
      rect.set_y(rect.bottom() + kVerticalTabsSpacing);
    }
  }

  // Tabs in the same split are stacked without spacing. They grow toward each
  // other to keep the outer edges of the split.
  for (size_t index = first_index; index + 1 < result->size(); ++index) {
    if (!AreAdjacentSplitTabs(tabs[index].state(), tabs[index + 1].state())) {
      continue;
    }

    gfx::Rect& first = (*result)[index];
    gfx::Rect& second = (*result)[index + 1];
    first.set_height(first.height() + kSplitTabsSpacingPerTab);
    second.set_y(second.y() - kSplitTabsSpacingPerTab);
    second.set_height(second.height() + kSplitTabsSpacingPerTab);
  }
}

}  // namespace

int GetTabCornerRadius(const Tab& tab) {
  return tabs::kTabBorderRadius;
}

int GetSplitViewTabCornerRadius(const Tab& tab) {
  return GetTabCornerRadius(tab);
}

int GetSplitViewTileCornerRadius(const Tab& tab, bool is_vertical_tab) {
  return GetSplitViewTabCornerRadius(tab) + kSplitViewTilePadding;
}

void CalculatePinnedTabsBoundsInGrid(
    const std::vector<TabWidthConstraints>& tabs,
    std::optional<int> width,
    int pinned_tabs_extra_width,
    std::vector<gfx::Rect>* result) {
  DCHECK(tabs.size());
  DCHECK(result);
  DCHECK(result->empty());

  const int pinned_tab_count =
      std::ranges::count_if(tabs, [](const TabWidthConstraints& tab) {
        return tab.state().pinned() == TabPinned::kPinned &&
               tab.state().open() == TabOpen::kOpen;
      });
  if (!pinned_tab_count) {
    // No pinned tabs to lay out in grid.
    return;
  }

  // We need to lay out pinned tabs in a grid while filling the available width.
  // This will be done with base width and distributing extra widths to the
  // first few tabs by 1 pixels.
  auto base_pinned_tab_width = kVerticalTabMinWidth;
  std::vector<int> extra_widths;
  int tabs_in_one_row = 1;

  if (width.has_value()) {
    auto available_width = width.value() - 2 * kMarginForVerticalTabContainers;
    // 1. Check if how many pinned tabs can fit in one row.
    tabs_in_one_row = (available_width + kVerticalTabsSpacing) /
                      (kVerticalTabMinWidth + kVerticalTabsSpacing);
    tabs_in_one_row = std::min(pinned_tab_count, std::max(1, tabs_in_one_row));

    // The extra width is applied after counting the tabs in a row. Otherwise
    // the row count, and with it the height of the pinned tabs area, could
    // change when the scroll bar is shown and make it hide again.
    width = width.value() + pinned_tabs_extra_width;
    available_width += pinned_tabs_extra_width;

    // 2. Calculate pinned tabs width so that they fit in one row.
    base_pinned_tab_width =
        (available_width + kVerticalTabsSpacing) / tabs_in_one_row -
        kVerticalTabsSpacing;

    // 3. Distribute extra widths to the first few pinned tabs.
    extra_widths.resize(tabs_in_one_row, 0);
    int total_extra_width =
        available_width + kVerticalTabsSpacing -
        (base_pinned_tab_width + kVerticalTabsSpacing) * tabs_in_one_row;
    CHECK_GE(total_extra_width, 0);
    for (int i = 0; i < total_extra_width; i++) {
      extra_widths[i]++;
    }
  }

  auto* tab_style = TabStyle::Get();

  gfx::Rect rect(/* x= */ kMarginForVerticalTabContainers,
                 /* y= */ kMarginForVerticalTabContainers,
                 /* width= */ base_pinned_tab_width +
                     (extra_widths.empty() ? 0 : extra_widths[0]),
                 /* height= */ kVerticalTabHeight);
  int i = 0;
  for (const auto& tab : tabs) {
    if (tab.state().pinned() != TabPinned::kPinned) {
      break;
    }

    result->push_back(rect);

    if (tab.state().open() != TabOpen::kOpen) {
      // Tabs being closed should not take space, so skip updating rect.
      continue;
    }

    i++;
    const auto tab_width =
        base_pinned_tab_width +
        (extra_widths.empty() ? 0 : extra_widths[i % tabs_in_one_row]);
    rect.set_width(tab_width);

    // Update rect for the next pinned tabs. If overflowed, break into new line.
    // Use the bounds of the tab that was just added. |rect|'s width has already
    // been updated for the next tab, so |rect.right()| would be off when the
    // widths differ.
    const int previous_right = result->back().right();
    if (previous_right + kVerticalTabMinWidth + kVerticalTabsSpacing +
            kMarginForVerticalTabContainers <
        width.value_or(tab_style->GetStandardWidth(/*is_split*/ true))) {
      rect.set_x(previous_right + kVerticalTabsSpacing);
    } else {
      // New line
      rect.set_x(kMarginForVerticalTabContainers);
      rect.set_y(result->back().bottom() + kVerticalTabsSpacing);
    }
  }

  // Split tabs next to each other, in the same row or stacked in a single
  // column, have no spacing between them. They grow toward each other to keep
  // the outer edges of the split.
  for (size_t index = 0; index + 1 < result->size(); ++index) {
    if (!AreAdjacentSplitTabs(tabs[index].state(), tabs[index + 1].state())) {
      continue;
    }

    gfx::Rect& first = (*result)[index];
    gfx::Rect& second = (*result)[index + 1];
    if (first.y() == second.y()) {
      first.set_width(first.width() + kSplitTabsSpacingPerTab);
      second.set_x(second.x() - kSplitTabsSpacingPerTab);
      second.set_width(second.width() + kSplitTabsSpacingPerTab);
    } else if (first.x() == second.x()) {
      first.set_height(first.height() + kSplitTabsSpacingPerTab);
      second.set_y(second.y() - kSplitTabsSpacingPerTab);
      second.set_height(second.height() + kSplitTabsSpacingPerTab);
    }
  }
}

std::pair<std::vector<gfx::Rect>, LayoutDomain> CalculateVerticalTabBounds(
    const std::vector<TabWidthConstraints>& tabs,
    std::optional<int> width,
    bool should_layout_pinned_tabs_in_grid,
    int pinned_tabs_extra_width) {
  // We can return LayoutDomain::kInactiveWidthEqualsActiveWidth always because
  // vertical tab uses same width for active and inactive tabs.
  if (tabs.empty()) {
    return {std::vector<gfx::Rect>(),
            LayoutDomain::kInactiveWidthEqualsActiveWidth};
  }

  std::vector<gfx::Rect> bounds;
  if (should_layout_pinned_tabs_in_grid) {
    CalculatePinnedTabsBoundsInGrid(tabs, width, pinned_tabs_extra_width,
                                    &bounds);
  }
  CalculateVerticalLayout(tabs, width, pinned_tabs_extra_width, &bounds);

  DCHECK_EQ(tabs.size(), bounds.size());
  return {bounds, LayoutDomain::kInactiveWidthEqualsActiveWidth};
}

std::vector<gfx::Rect> CalculateBoundsForVerticalDraggedViews(
    const std::vector<views::View*>& dragged_views,
    int drag_area_width,
    bool is_vertical_tabs_floating) {
  // Fan-out offset between successively stacked pinned tabs.
  constexpr int kStackedOffset = 4;

  std::vector<const TabSlotView*> views;
  views.reserve(dragged_views.size());
  for (const views::View* dragged_view : dragged_views) {
    const TabSlotView* slot_view =
        views::AsViewClass<TabSlotView>(dragged_view);
    CHECK(slot_view);
    views.push_back(slot_view);
  }

  std::vector<gfx::Rect> bounds;
  int x = 0;
  int y = 0;
  for (size_t i = 0; i < views.size(); ++i) {
    const TabSlotView* view = views[i];
    int width = drag_area_width;
    const int height = view->height();
    const bool is_slot_tab =
        view->GetTabSlotViewType() == TabSlotView::ViewType::kTab;
    if (is_slot_tab) {
      if (!is_vertical_tabs_floating &&
          static_cast<const Tab*>(view)->data().pinned) {
        // In case it's a pinned tab, lay out them horizontally
        bounds.emplace_back(x, y, tabs::kVerticalTabMinWidth, height);
        x += kStackedOffset;
        continue;
      }

      if (view->group().has_value()) {
        // In case it's a tab in a group, set left padding only, matching the
        // static vertical layout.
        x = BraveTabGroupHeader::kPaddingForGroup;
        width -= x;
      }
    }

    int tab_x = x;
    const auto nesting_info = view->GetTabNestingInfo();
    if (nesting_info.level) {
      // Indent nested (tree) tabs the same way the static vertical layout
      // does, so the dragged pile still communicates the tab hierarchy.
      const int offset =
          CalculateNestingOffset(width, tabs::kVerticalTabMinWidth,
                                 nesting_info.level, nesting_info.tree_height);
      tab_x += offset;
      width -= offset;
    }

    bounds.emplace_back(tab_x, y, width, height);

    // Unpinned dragged tabs are laid out vertically. If the next tab is a
    // tree-tab child, stack it tightly under this one (partial overlap) to
    // keep the dragged subtree compact; otherwise use normal spacing.
    const bool next_is_nested_child =
        i + 1 < views.size() && views[i + 1]->GetTabNestingInfo().level > 0;
    y += next_is_nested_child ? kNestedTabStackedOffset
                              : height + kVerticalTabsSpacing;
  }

  return bounds;
}

std::vector<gfx::Rect> CalculateBoundsForVerticalDraggedViews(
    const std::vector<views::View*>& views,
    TabStrip* tab_strip) {
  const bool is_vertical_tabs_floating =
      views::AsViewClass<BraveTabStrip>(tab_strip)->IsVerticalTabsFloating();
  const int drag_area_width = tab_strip->GetDragContext()
                                  ->GetPositioningDelegate()
                                  ->GetTabDragAreaWidth();
  return CalculateBoundsForVerticalDraggedViews(views, drag_area_width,
                                                is_vertical_tabs_floating);
}

void ReorderDraggedViewsForStacking(views::View* parent,
                                    const std::vector<views::View*>& views) {
  for (views::View* view : std::views::reverse(views)) {
    const Tab* tab = views::AsViewClass<Tab>(view);
    if (tab && tab->data().pinned) {
      // As can't drag pinned tabs and unpinned tabs together, we don't need to
      // continue.
      return;
    }

    parent->ReorderChildView(view, parent->children().size() - 1);
  }
}

void UpdateInsertionIndexForVerticalTabs(
    const gfx::Rect& dragged_bounds,
    int first_dragged_tab_index,
    int num_dragged_tabs,
    bool dragged_group,
    int candidate_index,
    TabStripController* tab_strip_controller,
    TabContainer* tab_container,
    int& min_distance,
    int& min_distance_index,
    TabStrip* tab_strip) {
  // We don't allow tab groups to be dragged over pinned tabs area.
  if (dragged_group && candidate_index != 0 &&
      tab_strip_controller->IsTabPinned(candidate_index - 1)) {
    return;
  }

  const bool dragging_pinned_tab =
      tab_strip_controller->IsTabPinned(first_dragged_tab_index);
  if (dragging_pinned_tab && candidate_index != 0 &&
      !tab_strip_controller->IsTabPinned(candidate_index - 1)) {
    // Pinned tabs can only be inserted within pinned tabs area.
    return;
  }

  const bool is_vertical_tabs_floating =
      static_cast<BraveTabStrip*>(tab_strip)->IsVerticalTabsFloating();

  int distance = std::numeric_limits<int>::max();
  const gfx::Rect candidate_bounds =
      candidate_index == 0 ? gfx::Rect()
                           : tab_container->GetIdealBounds(candidate_index - 1);
  if (!is_vertical_tabs_floating && dragging_pinned_tab) {
    // Pinned tabs are laid out in a grid.
    distance = std::sqrt(
        std::pow(dragged_bounds.x() - candidate_bounds.CenterPoint().x(), 2) +
        std::pow(dragged_bounds.y() - candidate_bounds.CenterPoint().y(), 2));
  } else {
    // Unpinned tabs are laid out vertically. So we consider only y
    // coordinate
    distance = std::abs(dragged_bounds.y() - candidate_bounds.bottom());
  }

  if (distance < min_distance) {
    min_distance = distance;
    min_distance_index = candidate_index;
  }
}

}  // namespace tabs
