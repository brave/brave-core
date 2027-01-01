/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_TAB_STRIP_H_
#define BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_TAB_STRIP_H_

#include <memory>
#include <optional>

#include "base/gtest_prod_util.h"
#include "base/timer/timer.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "chrome/browser/ui/tabs/tab_data.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "components/prefs/pref_member.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/browser/ui/containers/container_model.h"
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

class BraveTabContainer;
class BraveVerticalTabStripRegionView;
class Tab;
class BraveTabStrip : public TabStrip {
  METADATA_HEADER(BraveTabStrip, TabStrip)
 public:
  explicit BraveTabStrip(
      std::unique_ptr<TabStripController> tab_strip_controller,
      std::unique_ptr<BraveTabHoverCardController> hover_card_controller);
  ~BraveTabStrip() override;
  BraveTabStrip(const BraveTabStrip&) = delete;
  BraveTabStrip& operator=(const BraveTabStrip&) = delete;

  bool ShouldShowPinnedTabsInGrid() const;

  // Returns the width the vertical tab strip's scroll bar takes next to the
  // unpinned tabs. See BraveTabContainer::GetScrollBarReservedWidth().
  int GetScrollBarReservedWidth();

  TabContainer* GetTabContainerForTesting();

  BraveTabContainer* GetBraveTabContainer();

  void InvalidateTabContainerLayout();

  // TabStrip:
  void ShowHover(Tab* tab, TabStyle::ShowHoverStyle style) override;
  void HideHover(Tab* tab, TabStyle::HideHoverStyle style) override;
  void UpdateHoverCard(HoverCardAnchorTarget* anchor_target,
                       HoverCardUpdateType update_type) override;
  void MaybeStartDrag(TabSlotView* source,
                      const ui::LocatedEvent& event,
                      ui::ListSelectionModel original_selection) override;
  void ViewHierarchyChanged(
      const views::ViewHierarchyChangedDetails& details) override;
  bool ShouldAlwaysHideCloseButton() const override;
  int GetTreeHeight(const tree_tab::TreeTabNodeId& id) const override;
  const tabs::TreeTabNode* GetTreeTabNode(
      const tree_tab::TreeTabNodeId& id) const override;
  void SetTreeTabNodeCollapsed(const tree_tab::TreeTabNodeId& id,
                               bool collapsed) override;
  bool IsInCollapsedTreeTabNode(
      const tree_tab::TreeTabNodeId& id) const override;
  bool IsVerticalTabsFloating() const override;
  bool IsVerticalTabsAnimatingButNotFinalState() const override;
  bool CanPaintThrobberToLayer() const override;
  bool CanCloseTabViaMiddleButtonClick() const override;
  void AddTabToGroup(std::optional<tab_groups::TabGroupId> group,
                     int model_index) override;
  void OnTabPinnedStateChanged(int model_index, bool is_pinned) override;

  // TabSlotController:
  bool ShouldPaintTabAccent(const Tab* tab) const override;
  std::optional<TabAccentColors> GetTabAccentColors(
      const Tab* tab) const override;
  ui::ImageModel GetTabAccentIcon(const Tab* tab) const override;
  bool ShouldAlwaysShowMiniTabAccent() const override;
  brave_tabs::TabMinWidthMode GetTabMinWidthMode() const override;
  bool IsHorizontalScrollingEnabled() const override;

 private:
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest, ScrollBarMode);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest,
                           BraveTabContainerSeparator);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest, ScrollOffset);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest,
                           GetMaxScrollOffsetWithGroups);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest, ClipPathOnScrollOffset);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest,
                           LayoutAfterFirstTabCreation);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest,
                           ScrollBarDisabledWhenHorizontal);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest,
                           ScrollBarVisibilityWithManyTabs);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest,
                           ScrollBarBoundsWithPinnedTabs);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest, ScrollBarThumbState);
  FRIEND_TEST_ALL_PREFIXES(VerticalTabStripBrowserTest,
                           RichAnimationIsDisabled);

#if BUILDFLAG(ENABLE_CONTAINERS)
  // Internal helper methods for container detection
  bool IsTabInContainer(const Tab* tab) const;

  // These methods must be called only when IsTabInContainer() returns true.
  std::string GetContainerIdForTab(const Tab* tab) const;
  std::optional<containers::ContainerModel> GetContainerModelForTab(
      const Tab* tab) const;
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  // Updates the available-width callback and tab layout for the current tab
  // strip orientation.
  void UpdateOrientation();
  bool ShouldShowVerticalTabs() const;

  // Helper method to get the vertical tab strip region view if available.
  // Returns nullptr if vertical tabs are not shown or the view is not
  // available (e.g., during startup or window closing).
  BraveVerticalTabStripRegionView* GetVerticalTabStripRegionView() const;

  void OnAlwaysHideCloseButtonPrefChanged();
  void OnTabMinWidthModePrefChanged();
  void OnScrollableHorizontalTabStripPrefChanged();
  void OnCompactModePrefChanged();
#if BUILDFLAG(ENABLE_CONTAINERS)
  void OnAlwaysUseMiniAccentIconPrefChanged();
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  // Clears tree-tab-node UI state when a tab becomes pinned. There is no
  // dedicated notification when pinning from a group.
  void OnPinnedStateChanged(int model_index, bool new_pinned_state);

  BooleanPrefMember always_hide_close_button_;
  BooleanPrefMember middle_click_close_tab_enabled_;
  BooleanPrefMember scrollable_horizontal_tab_strip_;
  BooleanPrefMember compact_horizontal_tabs_;
#if BUILDFLAG(ENABLE_CONTAINERS)
  BooleanPrefMember always_use_mini_accent_icon_;
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
  IntegerPrefMember tab_min_width_mode_;
  base::OneShotTimer orientation_update_timer_;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_TAB_STRIP_H_
