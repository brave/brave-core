// Copyright (c) 2022 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// you can obtain one at http://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_TAB_H_
#define BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_TAB_H_

#include <optional>
#include <string>

#include "base/gtest_prod_util.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/views/tabs/accent_color/brave_tab_accent_types.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "chrome/browser/ui/views/tabs/tab.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/geometry/point.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/components/containers/core/browser/containers_service_observer.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

namespace views {
class ImageButton;
}  // namespace views

namespace tabs {
class TreeTabNode;
}  // namespace tabs

namespace containers {
class ContainersService;
}  // namespace containers

// Brave specific tab implementation that extends the base Tab class.
// It includes features like vertical tab support.
// Also customizes the tab layout and visual appearance for Brave's UI.
class BraveTab : public Tab
#if BUILDFLAG(ENABLE_CONTAINERS)
    ,
                 public containers::ContainersServiceObserver
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
{
  METADATA_HEADER(BraveTab, Tab)

 public:
  static constexpr int kTabAccentIconAreaWidth = 22;
  static constexpr int kExtraLeftPadding = 4;

  static int GetTabMinWidthForMode(brave_tabs::TabMinWidthMode mode,
                                   int min_width,
                                   int standard_width);

  explicit BraveTab(tabs::TabHandle handle, TabSlotController* controller);
  BraveTab(const BraveTab&) = delete;
  BraveTab& operator=(const BraveTab&) = delete;
  ~BraveTab() override;

  // Resets tab_style_views_ so that it can have correct style for orientation.
  void UpdateTabStyle();

  // Updates the icon of the tree toggle button based on the collapsed state of
  // the tree tab node.
  void UpdateTreeToggleButtonIcon();

  // Tab:
  views::BubbleBorder::Arrow GetAnchorPosition() const override;
  std::u16string GetRenderedTooltipText(const gfx::Point& p) const override;

  // Overridden because we moved alert button to left side in the tab whereas
  // upstream put it on right side. Need to consider this change for
  // calculating largest selectable region.
  int GetWidthOfLargestSelectableRegion() const override;

  void ActiveStateChanged() override;

  std::optional<SkColor> GetGroupColor() const override;

  void UpdateIconVisibility() override;
  bool ShouldRenderAsNormalTab() const override;
  void Layout(PassKey) override;
  void MaybeAdjustLeftForPinnedTab(gfx::Rect* bounds,
                                   int visual_width) const override;
  void OnTabDataChanged(TabChangeType tab_change_type,
                        const tabs::TabData& tab_data) override;
  bool IsActive() const override;
  TabSizeInfo GetTabSizeInfo() const override;
  TabNestingInfo GetTabNestingInfo() const override;
  bool IsInCollapsedTreeTabNode() const override;
  void MaybeUpdateHoverStatus(const ui::MouseEvent& event) override;
  void AddedToWidget() override;
  void RemovedFromWidget() override;
  bool IsHovering() const override;
  void PaintChildren(const views::PaintInfo& info) override;

  // gfx::AnimationDelegate:
  void AnimationEnded(const gfx::Animation* animation) override;
  void AnimationProgressed(const gfx::Animation* animation) override;

  // Plays a short highlight, a light circling this tab's outline, to show that
  // it duplicates a page just opened in another tab. Does nothing if it's
  // already playing.
  void PlayDuplicateShimmer();
  bool IsDuplicateShimmerPlaying() const;
  // Marks this tab as the one the duplicate tab highlight promo bubble anchors
  // to, while the promo is pending or showing.
  void set_is_duplicate_highlight_promo_anchor(bool is_anchor) {
    is_duplicate_highlight_promo_anchor_ = is_anchor;
  }
  bool is_duplicate_highlight_promo_anchor() const {
    return is_duplicate_highlight_promo_anchor_;
  }

  gfx::LinearAnimation& duplicate_shimmer_animation_for_test() {
    return duplicate_shimmer_animation_;
  }

  // Returns whether this tab should have an accent painted.
  bool ShouldPaintTabAccent() const;

  // Returns whether this tab should show a large accent icon on the left side.
  // Otherwise, it should show a small accent icon on the left-bottom cornder of
  // the tab.
  bool ShouldShowLargeAccentIcon() const;

  // Returns the accent colors (border, background) for this tab if it should
  // have an accent. Returns nullopt if the tab should not have an accent or
  // colors cannot be determined.
  std::optional<TabAccentColors> GetTabAccentColors() const;

  // Returns the accent icon for this tab if it should have an accent.
  // Returns an empty ImageModel if the tab should not have an accent or icon
  // cannot be determined.
  ui::ImageModel GetTabAccentIcon() const;

  base::WeakPtr<BraveTab> GetWeakPtr();

  views::View* small_accent_icon_view_for_test() const {
    return small_accent_icon_view_;
  }

  // Updates whether the small accent icon paints to a composited layer.
  void UpdateSmallAccentIconLayer();

#if BUILDFLAG(ENABLE_CONTAINERS)
  std::optional<ContainerCardData> GetContainerCardData() const override;
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

 private:
  friend class BraveTabTest;

  class SmallAccentIconView : public views::View {
    METADATA_HEADER(SmallAccentIconView, views::View)

   public:
    SmallAccentIconView();
    ~SmallAccentIconView() override;

    // Sets whether this view can paint to a composited layer. When allowed,
    // painting to a layer ensures the icon is clipped by Tab::PaintChildren().
    void SetCanPaintToLayer(bool can_paint_to_layer);

    // views::View:
    void OnPaint(gfx::Canvas* canvas) override;
    gfx::Size CalculatePreferredSize(
        const views::SizeBounds& available_size) const override;

   private:
    void RefreshLayer();

    bool can_paint_to_layer_ = false;
  };

  FRIEND_TEST_ALL_PREFIXES(BraveTabTest, ShouldAlwaysHideTabCloseButton);
  FRIEND_TEST_ALL_PREFIXES(BraveTabTest,
                           IconVisibilityWhenVerticalTabsAnimating);
  FRIEND_TEST_ALL_PREFIXES(
      BraveTabTest,
      PinnedTabIconCenteredWhenFloatingFromCompletelyHiddenMode);
  FRIEND_TEST_ALL_PREFIXES(BraveTabTestWithTreeTab,
                           TreeToggleButtonVisibleInsteadOfCloseButton);
  FRIEND_TEST_ALL_PREFIXES(
      BraveTabTestWithTreeTab,
      TreeToggleButtonAlwaysVisibleWhenCollapsedAndHasDescendants);
  FRIEND_TEST_ALL_PREFIXES(
      BraveTabTestWithTreeTab,
      TreeToggleButtonVisibleMouseHoveredEvenWhenCloseButtonHiddenByPref);
  FRIEND_TEST_ALL_PREFIXES(
      BraveTabTestWithTreeTabToggleVisibility,
      InactiveVerticalTreeTabAtMinWidthDoesNotShowToggleButton);

  bool IsAtMinWidthForVerticalTabStrip() const;

  // Initializes the tree toggle button.
  void InitTreeToggleButton();

  // Called when the tree toggle button is pressed.
  void OnTreeToggleButtonPressed();

  // Returns whether this tab has tree tab node descendants.
  bool HasTreeTabNodeDescendants() const;

  // Lays out the tree toggle button. This will update the bounds and visibility
  // of the tree toggle button.
  void LayoutTreeToggleButton();

  // Returns whether the tree tab node is collapsed.
  bool IsTreeNodeCollapsed() const;

  // Returns whether the tree toggle button should currently be shown. At
  // minimum width, the toggle button covers the tab's entire clickable area,
  // so an inactive tab must remain selectable regardless of whether its tree
  // is collapsed or expanded (issue #58992).
  bool CanShowTreeTabToggle() const;

  raw_ptr<views::ImageButton> tree_toggle_button_ = nullptr;

  // Returns the tree tab node for this tab.
  const tabs::TreeTabNode* GetTreeTabNode() const;

  // Returns the height of the tree tab node for this tab.
  int GetTreeHeight() const;

  // Lays out the small tab accent icon view (visibility and bounds).
  void LayoutSmallTabAccentIcon();

  // Centers the favicon and alert indicator within the painted shape of a
  // pinned tab in a split view tile.
  void CenterIconsInPinnedSplitTab();

  void PaintDuplicateShimmer(gfx::Canvas* canvas) const;

  // Returns how long the duplicate highlight lasts, which depends on the tab
  // strip orientation.
  base::TimeDelta GetDuplicateHighlightDuration() const;

#if BUILDFLAG(ENABLE_CONTAINERS)
  // Starts observing container list changes if not already observing.
  void MaybeObserveContainerChanges();

  // containers::ContainersServiceObserver:
  void OnContainersListChanged() override;

  void OnFullscreenStateChanged();

  // Starts observing fullscreen changes if not already observing.
  void MaybeStartObservingFullscreenChanges();
  void StopObservingFullscreenChanges();
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  // Test accessors to reveal base class members.
  TabCloseButton* close_button_for_test() const { return close_button_.get(); }
  bool center_icon_for_test() const { return center_icon_; }
  bool showing_close_button_for_test() const { return showing_close_button_; }

  raw_ptr<SmallAccentIconView> small_accent_icon_view_ = nullptr;  // not owned

  gfx::LinearAnimation duplicate_shimmer_animation_{this};
  // Length of the duplicate highlight that's playing, set when it starts.
  base::TimeDelta duplicate_highlight_duration_;
  bool is_duplicate_highlight_promo_anchor_ = false;

#if BUILDFLAG(ENABLE_CONTAINERS)
  base::ScopedObservation<containers::ContainersService,
                          containers::ContainersServiceObserver>
      containers_service_observation_{this};
  // Subscription to be notified when the browser window enters fullscreen.
  base::CallbackListSubscription fullscreen_subscription_;
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  base::WeakPtrFactory<BraveTab> weak_factory_{this};
};

#endif  // BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_TAB_H_
