/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/brave_tab_container.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/brave_tab_strip_region_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_container_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip.h"
#include "chrome/browser/defaults.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_root_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/horizontal_tab_strip_region_view.h"
#include "chrome/browser/ui/views/tabs/tab.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "chrome/browser/ui/views/tabs/tab_strip_control_button.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event_constants.h"
#include "ui/events/test/event_generator.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget_utils.h"
#include "url/url_constants.h"

class HorizontalScrollableTabStripBrowserTest : public InProcessBrowserTest {
 public:
  HorizontalScrollableTabStripBrowserTest() {
    scoped_feature_list_.InitAndEnableFeature(tabs::kBraveScrollableTabStrip);
  }

  BraveBrowserView* browser_view() {
    return BraveBrowserView::GetBrowserViewForBrowser(browser());
  }

  void AppendTab() { chrome::AddTabAt(browser(), GURL(), -1, true); }

  BrowserRootView* browser_root_view() {
    return static_cast<BrowserRootView*>(
        browser_view()->GetWidget()->GetRootView());
  }

  // Dispatches a wheel event at the horizontal tab strip, as
  // chrome/browser/ui/views/frame/browser_root_view_browsertest.cc does for
  // WheelTabChange.
  void PerformMouseWheelOnTabStrip(const gfx::Vector2d& offset, int flags) {
    TabStrip* tabstrip = browser_view()->horizontal_tab_strip_for_testing();
    const gfx::Point tabstrip_center = tabstrip->GetLocalBounds().CenterPoint();
    const gfx::Point location = views::View::ConvertPointToTarget(
        tabstrip, browser_root_view(), tabstrip_center);
    const gfx::Point root_location =
        views::View::ConvertPointToScreen(tabstrip, tabstrip_center);

    ui::MouseWheelEvent wheel_event(offset, location, root_location,
                                    ui::EventTimeForNow(), flags,
                                    /*changed_button_flags=*/0);
    browser_root_view()->OnMouseWheel(wheel_event);
  }

  void StopAnimatingAndLayout(
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    auto* tab_strip = views::AsViewClass<BraveTabStrip>(
        browser_view()->horizontal_tab_strip_for_testing());
    tab_strip->StopAnimating();
    BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
        tab_strip->GetTabContainerForTesting());
    ASSERT_TRUE(container);
    // In order to reset the last layout size cache, call InvalidateLayout()
    container->InvalidateLayout();
    RunScheduledLayouts();
  }

  BraveHorizontalTabStripRegionView* tab_strip_region() {
    views::View* tab_strip = browser_view()->horizontal_tab_strip_for_testing();
    return views::AsViewClass<BraveHorizontalTabStripRegionView>(
        tab_strip->parent());
  }

  // Grows the strip so at least |n| scroll-button steps can apply before
  // clamping (viewport/4 as step is often greater than the max offset after
  // the first few overflow tabs).
  void GrowHorizontalStripUntilMaxOffsetAtLeastNTimesStep(
      BraveTabContainer* container,
      int n,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    for (int i = 0; i < 100; i++) {
      const int max_offset = container->GetMaxScrollOffsetForTesting();
      const int step = container->GetHorizontalTabScrollStep();
      if (step > 0 && max_offset >= n * step) {
        return;
      }
      AppendTab();
      StopAnimatingAndLayout();
    }
    GTEST_FAIL()
        << "Failed to get enough scroll headroom for repeat/hold test.";
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    // Horizontal scrolling requires kBraveScrollableTabStrip and this pref.
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        brave_tabs::kScrollableHorizontalTabStrip, true);
  }

 protected:
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       GetScrollDirectionIsHorizontal) {
  // When the feature and scrollable-horizontal-tab-strip pref are enabled, the
  // scroll direction should be horizontal.
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  auto direction = container->GetScrollDirection();
  ASSERT_TRUE(direction.has_value());
  EXPECT_EQ(direction.value(), views::LayoutOrientation::kHorizontal);
}

IN_PROC_BROWSER_TEST_F(
    HorizontalScrollableTabStripBrowserTest,
    GetScrollDirectionNotHorizontalWhenScrollableHorizontalPrefDisabled) {
  // kBraveScrollableTabStrip is enabled in the fixture, but horizontal strip
  // scrolling is still gated by kScrollableHorizontalTabStrip.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kScrollableHorizontalTabStrip, false);
  RunScheduledLayouts();

  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  EXPECT_NE(std::optional<views::LayoutOrientation>(
                views::LayoutOrientation::kHorizontal),
            container->GetScrollDirection());
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       MaxScrollOffsetZeroWithFewTabs) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);
  auto* model = browser()->tab_strip_model();

  ASSERT_EQ(1, model->count());
  StopAnimatingAndLayout();
  EXPECT_EQ(0, container->GetMaxScrollOffsetForTesting());
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       MaxScrollOffsetZeroWithPinnedAndUnpinnedTab) {
  // With one pinned tab and one unpinned tab, and enough space so that the
  // tab strip does not need to scroll, GetMaxScrollOffset() should be 0.
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);
  auto* model = browser()->tab_strip_model();

  ASSERT_EQ(1, model->count());
  AppendTab();
  ASSERT_EQ(2, model->count());
  model->SetTabPinned(0, true);
  StopAnimatingAndLayout();

  EXPECT_EQ(0, container->GetMaxScrollOffsetForTesting())
      << "Pinned + one unpinned tab with enough space should not be scrollable";
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       MaxScrollOffsetPositiveWithManyTabs) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  while (container->GetMaxScrollOffsetForTesting() == 0) {
    AppendTab();
    StopAnimatingAndLayout();
  }
  // In case of failure, the test will hang.
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       AddingNewTabShouldScrollToBeVisible) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  while (container->GetMaxScrollOffsetForTesting() == 0) {
    AppendTab();
    StopAnimatingAndLayout();
  }
  // Adding foreground tab should scroll to be visible.
  EXPECT_EQ(container->GetScrollOffsetForTesting(),
            container->GetMaxScrollOffsetForTesting());

  container->SetScrollOffsetForTesting(0);

  // Also adding background tab should scroll to be visible.
  chrome::AddTabAt(browser(), GURL(), -1, /*foreground=*/false);
  StopAnimatingAndLayout();
  EXPECT_EQ(container->GetScrollOffsetForTesting(),
            container->GetMaxScrollOffsetForTesting());
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       ActiveTabScrollsIntoViewWhenSelectingLast) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);
  auto* model = browser()->tab_strip_model();

  while (container->GetMaxScrollOffsetForTesting() <= 200) {
    AppendTab();
    StopAnimatingAndLayout();
  }

  model->SelectTabAt(0);
  StopAnimatingAndLayout();
  EXPECT_EQ(container->GetScrollOffsetForTesting(), 0);

  // After activating the last tab, the scroll offset should be the maximum.
  model->SelectLastTab();
  StopAnimatingAndLayout();

  EXPECT_EQ(model->active_index(), static_cast<int>(model->count() - 1));
  EXPECT_EQ(container->GetScrollOffsetForTesting(),
            container->GetMaxScrollOffsetForTesting());
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       ScrollOffsetClampedWhenTabRemoved) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);
  auto* model = browser()->tab_strip_model();

  while (container->GetMaxScrollOffsetForTesting() < 200) {
    AppendTab();
    StopAnimatingAndLayout();
  }

  model->SelectLastTab();
  StopAnimatingAndLayout();
  const int scroll_before = container->GetScrollOffsetForTesting();

  model->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  StopAnimatingAndLayout();

  EXPECT_LT(container->GetScrollOffsetForTesting(), scroll_before)
      << "Scroll should be clamped after closing a tab";
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       CtrlWheelSwitchesTabPlainWheelDoesNot) {
  if (!browser_defaults::kScrollEventChangesTab) {
    GTEST_SKIP() << "Scroll-to-change-tab is disabled on this platform.";
  }

  TabStripModel* model = browser()->tab_strip_model();
  while (model->count() < 2) {
    ASSERT_TRUE(
        AddTabAtIndex(0, GURL(url::kAboutBlankURL), ui::PAGE_TRANSITION_LINK));
  }
  model->ActivateTabAt(1);
  ASSERT_EQ(1, model->active_index());

  const gfx::Vector2d kWheelUp(0, ui::MouseWheelEvent::kWheelDelta);
  const gfx::Vector2d kWheelDown(0, -ui::MouseWheelEvent::kWheelDelta);

  // With kBraveScrollableTabStrip, only Ctrl+wheel should change tabs; plain
  // wheel is left for horizontal tab-strip scrolling.
  PerformMouseWheelOnTabStrip(kWheelUp, /*flags=*/0);
  EXPECT_EQ(1, model->active_index())
      << "Plain wheel should not activate another tab";

  PerformMouseWheelOnTabStrip(kWheelUp, ui::EF_CONTROL_DOWN);
  EXPECT_EQ(0, model->active_index())
      << "Ctrl+wheel should activate the previous tab";

  PerformMouseWheelOnTabStrip(kWheelDown, /*flags=*/0);
  EXPECT_EQ(0, model->active_index())
      << "Plain wheel should not activate the next tab";

  PerformMouseWheelOnTabStrip(kWheelDown, ui::EF_CONTROL_DOWN);
  EXPECT_EQ(1, model->active_index())
      << "Ctrl+wheel should activate the next tab";
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       HorizontalScrollButtonsHiddenWhenPrefOff) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, false);

  while (container->GetMaxScrollOffsetForTesting() == 0) {
    AppendTab();
    StopAnimatingAndLayout();
  }

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  ASSERT_TRUE(region->tab_scroll_previous_for_testing());
  EXPECT_FALSE(region->tab_scroll_previous_for_testing()->GetVisible());
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       HorizontalScrollButtonsHiddenWhenPrefOnButNoOverflow) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);
  StopAnimatingAndLayout();

  ASSERT_EQ(0, container->GetMaxScrollOffsetForTesting())
      << "Default tab count should not overflow the strip";

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  ASSERT_TRUE(region->tab_scroll_previous_for_testing());
  EXPECT_FALSE(region->tab_scroll_previous_for_testing()->GetVisible());
}

// Regression tests for brave/brave-browser#54971 and #54988: when horizontal
// scroll controls exist but are hidden (no overflow), the new tab button must
// still sit to the right of the tab strip with kTabStripPadding; when they are
// visible, it must follow the trailing scroll button with padding + divider
// spacing.
IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       NewTabButtonTrailingGapWhenScrollButtonsHidden) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);
  StopAnimatingAndLayout();

  ASSERT_EQ(0, container->GetMaxScrollOffsetForTesting())
      << "Need few tabs so trailing scroll stays hidden";

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  ASSERT_TRUE(region->tab_scroll_next_for_testing());
  ASSERT_FALSE(region->tab_scroll_next_for_testing()->GetVisible());

  views::View* ntb = region->new_tab_button();
  ASSERT_TRUE(ntb);

  const int pad = GetLayoutConstant(LayoutConstant::kTabStripPadding);
  EXPECT_EQ(ntb->x(), tab_strip->bounds().right() + pad)
      << "ntb->x()=" << ntb->x()
      << " tab_strip->bounds().right()=" << tab_strip->bounds().right();
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       NewTabButtonTrailingGapWhenScrollButtonsVisible) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);

  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  while (container->GetMaxScrollOffsetForTesting() == 0) {
    AppendTab();
    StopAnimatingAndLayout();
  }

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  TabStripControlButton* next = region->tab_scroll_next_for_testing();
  ASSERT_TRUE(next);
  ASSERT_TRUE(next->GetVisible());

  views::View* ntb = region->new_tab_button();
  ASSERT_TRUE(ntb);

  const int pad = GetLayoutConstant(LayoutConstant::kTabStripPadding);
  EXPECT_EQ(ntb->x(), next->bounds().right() + pad)
      << "ntb->x()=" << ntb->x()
      << " next->bounds().right()=" << next->bounds().right() << " pad=" << pad;
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       HorizontalScrollButtonsVisibleWhenPrefOnAndOverflow) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  // Grow overflow with scroll buttons off first (same pattern as
  // HorizontalScrollButtonsHiddenWhenPrefOff). Adding many tabs while the
  // scroll-button chrome is visible can change active-tab sizing so much that
  // the strip no longer reports overflow, which makes ScrollTabsBy a no-op.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, false);
  while (container->GetMaxScrollOffsetForTesting() == 0) {
    AppendTab();
    StopAnimatingAndLayout();
  }

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);
  StopAnimatingAndLayout();

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  ASSERT_TRUE(region->tab_scroll_previous_for_testing());
  EXPECT_TRUE(region->tab_scroll_previous_for_testing()->GetVisible());

  ASSERT_GT(container->GetMaxScrollOffsetForTesting(), 0);
  container->SetScrollOffsetForTesting(
      container->GetMaxScrollOffsetForTesting());
  StopAnimatingAndLayout();
  EXPECT_TRUE(region->tab_scroll_previous_for_testing()->GetEnabled());
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !region->tab_scroll_next_for_testing()->GetEnabled(); }));

  ASSERT_TRUE(container->ShouldShowHorizontalScrollButton());
  container->SetScrollOffsetForTesting(0);
  StopAnimatingAndLayout();
  ASSERT_FALSE(container->CanScrollTabsStart());
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !region->tab_scroll_previous_for_testing()->GetEnabled();
  }));

  container->SetScrollOffsetForTesting(
      container->GetMaxScrollOffsetForTesting());
  StopAnimatingAndLayout();
  const int scroll_at_end = container->GetScrollOffsetForTesting();
  ASSERT_GT(scroll_at_end, 0);
  const int step = container->GetHorizontalTabScrollStep();
  ASSERT_GT(step, 0);
  container->ScrollTabsBy(step);
  StopAnimatingAndLayout();
  EXPECT_LT(container->GetScrollOffsetForTesting(), scroll_at_end);
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       HorizontalScrollButtonsHiddenWithVerticalTabs) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);

  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  while (container->GetMaxScrollOffsetForTesting() == 0) {
    AppendTab();
    StopAnimatingAndLayout();
  }

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kBraveVerticalTabsEnabled, true);
  StopAnimatingAndLayout();

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  ASSERT_TRUE(region->tab_scroll_previous_for_testing());
  EXPECT_FALSE(region->tab_scroll_previous_for_testing()->GetVisible());
}

IN_PROC_BROWSER_TEST_F(
    HorizontalScrollableTabStripBrowserTest,
    HorizontalScrollPreviousButtonSingleClickScrollsByOneStep) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);
  StopAnimatingAndLayout();
  GrowHorizontalStripUntilMaxOffsetAtLeastNTimesStep(container, 2);

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  const int max_scroll_offset = container->GetMaxScrollOffsetForTesting();
  ASSERT_GT(max_scroll_offset, 0);
  // Exercise the leading (back) control at max scroll. The trailing (forward)
  // button is disabled at the end; growing many tabs often leaves the last
  // tab active with the strip scrolled to the end.
  browser()->tab_strip_model()->ActivateTabAt(
      std::max(0, browser()->tab_strip_model()->count() - 1));
  container->SetScrollOffsetForTesting(max_scroll_offset);
  StopAnimatingAndLayout();

  TabStripControlButton* back = region->tab_scroll_previous_for_testing();
  ASSERT_TRUE(back);
  ASSERT_TRUE(back->GetVisible());
  ASSERT_TRUE(back->GetEnabled());

  const int step = container->GetHorizontalTabScrollStep();
  ASSERT_GT(step, 0);

  const int before = container->GetScrollOffsetForTesting();

  ui::test::EventGenerator event_generator(
      views::GetRootWindow(browser_view()->GetWidget()),
      browser_view()->GetNativeWindow());
  event_generator.MoveMouseTo(back->GetBoundsInScreen().CenterPoint());
  event_generator.PressLeftButton();
  event_generator.ReleaseLeftButton();
  StopAnimatingAndLayout();

  EXPECT_EQ(before - container->GetScrollOffsetForTesting(), step)
      << "before: " << before
      << " after: " << container->GetScrollOffsetForTesting()
      << " One press+release should match one scroll action (not double on "
         "press, "
         "repeater should not have fired).";
}

IN_PROC_BROWSER_TEST_F(
    HorizontalScrollableTabStripBrowserTest,
    HorizontalScrollPreviousButtonHoldScrollsByMoreThanOneStep) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, false);
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);
  StopAnimatingAndLayout();
  GrowHorizontalStripUntilMaxOffsetAtLeastNTimesStep(container, 2);

  const int max_scroll_offset = container->GetMaxScrollOffsetForTesting();
  const int step = container->GetHorizontalTabScrollStep();
  ASSERT_GT(step, 0);
  ASSERT_GE(max_scroll_offset, 2 * step);

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  browser()->tab_strip_model()->ActivateTabAt(
      std::max(0, browser()->tab_strip_model()->count() - 1));
  container->SetScrollOffsetForTesting(max_scroll_offset);
  StopAnimatingAndLayout();

  TabStripControlButton* back = region->tab_scroll_previous_for_testing();
  ASSERT_TRUE(back);
  ASSERT_TRUE(back->GetVisible());
  ASSERT_TRUE(back->GetEnabled());

  const int before = container->GetScrollOffsetForTesting();

  ui::test::EventGenerator event_generator(
      views::GetRootWindow(browser_view()->GetWidget()),
      browser_view()->GetNativeWindow());
  event_generator.MoveMouseTo(back->GetBoundsInScreen().CenterPoint());
  event_generator.PressLeftButton();
  // The press scrolls one step; wait until the repeat timer scrolls further.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return before - container->GetScrollOffsetForTesting() > step;
  }));
  event_generator.ReleaseLeftButton();
  StopAnimatingAndLayout();

  const int after = container->GetScrollOffsetForTesting();
  EXPECT_GT(before - after, step)
      << "Holding should run the repeat timer and scroll more than one action.";
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       DisabledScrollButton_RepeaterShouldStop) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, false);
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);
  GrowHorizontalStripUntilMaxOffsetAtLeastNTimesStep(container, 2);

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);

  TabStripControlButton* back = region->tab_scroll_previous_for_testing();
  ASSERT_TRUE(back);
  ASSERT_TRUE(back->GetVisible());
  ASSERT_TRUE(back->GetEnabled());

  ui::test::EventGenerator event_generator(
      views::GetRootWindow(browser_view()->GetWidget()),
      browser_view()->GetNativeWindow());
  event_generator.MoveMouseTo(back->GetBoundsInScreen().CenterPoint());
  event_generator.PressLeftButton();
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return back->GetState() == views::Button::STATE_DISABLED; }));
  StopAnimatingAndLayout();

  // When the button is disabled, the repeater should stop even if the mouse
  // released event didn't happen - when button is disabled, event won't be
  // delivered to the button.
  EXPECT_FALSE(region->IsRepeatingEventForTesting(back));
}

// Regression test: when horizontal scrolling is disabled via pref, every tab
// must be visible (not clipped away or hidden by a scroll offset) and must
// have its clip path cleared.  The key code under test is
// BraveTabContainer::OnScrollableHorizontalTabStripPrefChanged().
IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       WhenScrollingDisabledAllTabsVisibleAndClipsCleared) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);
  GrowHorizontalStripUntilMaxOffsetAtLeastNTimesStep(container, 2);

  // We need at least one pinned tab to have a clip path, so that the area
  // intersected with pinned area can be clipped for tabs.
  auto* model = browser()->tab_strip_model();
  model->SetTabPinned(0, true);

  // Scroll to the maximum offset.
  const int max_offset = container->GetMaxScrollOffsetForTesting();
  ASSERT_GT(max_offset, 0);
  container->SetScrollOffsetForTesting(max_offset);
  StopAnimatingAndLayout();

  // ---- "before" sanity check ----
  // With scrolling on and it overflows, there must be at least one tab that
  // has a clip path.
  bool any_clipped = false;
  for (int i = 0; i < model->count(); ++i) {
    Tab* tab = tab_strip->tab_at(i);
    ASSERT_TRUE(tab);
    if (!tab->data().pinned && !tab->clip_path().isEmpty()) {
      any_clipped = true;
      break;
    }
  }
  ASSERT_TRUE(any_clipped)
      << "Expected at least one unpinned tab to have a clip path while "
         "horizontal scrolling is enabled with a pinned tab present.";

  // When scrolling on and it's overflows a lot, a tab that is completely out of
  // viewport bounds should be invisible
  bool any_invisible = false;
  for (int i = 0; i < model->count(); ++i) {
    Tab* tab = tab_strip->tab_at(i);
    ASSERT_TRUE(tab);
    if (!tab->GetVisible()) {
      any_invisible = true;
      break;
    }
  }
  ASSERT_TRUE(any_invisible)
      << "Expected at least one tab to be invisible while horizontal scrolling "
         "is enabled with a pinned tab present.";

  // ---- Disable horizontal scrolling ----
  // OnScrollableHorizontalTabStripPrefChanged() fires synchronously and
  // must clear all clip paths and make all tabs visible.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kScrollableHorizontalTabStrip, false);
  StopAnimatingAndLayout();

  // ---- "after" assertions ----
  // Every tab must be visible and must have no clip path.
  for (int i = 0; i < model->count(); ++i) {
    Tab* tab = tab_strip->tab_at(i);
    ASSERT_TRUE(tab);
    EXPECT_TRUE(tab->GetVisible())
        << "Tab " << i << " should be visible after scrolling is disabled.";
    EXPECT_TRUE(tab->clip_path().isEmpty())
        << "Tab " << i
        << " should have an empty clip path after scrolling is disabled.";
  }
}

IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       DisabledScrollButton_InkDropShouldBeOff) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, false);
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);
  GrowHorizontalStripUntilMaxOffsetAtLeastNTimesStep(container, 2);

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);

  TabStripControlButton* back = region->tab_scroll_previous_for_testing();
  ASSERT_TRUE(back);
  ASSERT_TRUE(back->GetVisible());
  ASSERT_TRUE(back->GetEnabled());
  EXPECT_EQ(views::InkDrop::Get(back)->GetMode(),
            views::InkDropHost::InkDropMode::ON);

  // When the button is disabled, the ink drop should be off.
  container->SetScrollOffsetForTesting(0);
  StopAnimatingAndLayout();
  ASSERT_EQ(back->GetState(), views::Button::STATE_DISABLED);
  EXPECT_EQ(views::InkDrop::Get(back)->GetMode(),
            views::InkDropHost::InkDropMode::OFF);

  // When the button is enabled, the ink drop should be on.
  container->SetScrollOffsetForTesting(
      container->GetMaxScrollOffsetForTesting());
  StopAnimatingAndLayout();
  ASSERT_EQ(back->GetState(), views::Button::STATE_NORMAL);
  EXPECT_EQ(views::InkDrop::Get(back)->GetMode(),
            views::InkDropHost::InkDropMode::ON);
}

IN_PROC_BROWSER_TEST_F(
    HorizontalScrollableTabStripBrowserTest,
    TabStripRightMarginShouldBeZeroWhenScrollButtonsAreVisible) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kShowHorizontalTabScrollButtons, true);

  while (container->GetMaxScrollOffsetForTesting() == 0) {
    AppendTab();
    StopAnimatingAndLayout();
  }

  BraveHorizontalTabStripRegionView* region = tab_strip_region();
  ASSERT_TRUE(region);
  ASSERT_TRUE(region->tab_scroll_next_for_testing());
  ASSERT_TRUE(region->tab_scroll_next_for_testing()->GetVisible());

  auto* margins = tab_strip->GetProperty(views::kMarginsKey);
  ASSERT_TRUE(margins);
  EXPECT_EQ(margins->right(), 0)
      << "When scroll buttons are visible, the tab strip's right margin "
         "should be zero to avoid extra spacing between the last tab and "
         "the scroll button.";
}

// Regression test for https://github.com/brave/brave-browser/issues/62823 and
// https://github.com/brave/brave-browser/issues/62642. Tabs are sized for the
// width available to the tab strip, which can change while the tab container's
// size doesn't (e.g. scroll buttons are shown or hidden). TabStrip::Layout()
// relies on laying out the container to pick up such a change; otherwise tabs
// keep the stale width and overflow, which shows scroll buttons even though the
// tabs could still shrink.
IN_PROC_BROWSER_TEST_F(HorizontalScrollableTabStripBrowserTest,
                       AvailableWidthChangeWithoutResizeRelayoutsTabs) {
  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      browser_view()->horizontal_tab_strip_for_testing());
  BraveTabContainer* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  AppendTab();
  StopAnimatingAndLayout();
  ASSERT_EQ(2, container->GetTabCount());
  ASSERT_EQ(0, container->GetMaxScrollOffsetForTesting());

  const gfx::Size container_size = container->size();
  const int full_tabs_right = container->GetIdealBounds(1).right();
  ASSERT_GT(full_tabs_right, 0);

  // Narrow the available width only. The tab strip's preferred width doesn't
  // depend on it, so the container keeps its size.
  const int narrowed_width = full_tabs_right * 3 / 4;
  tab_strip->SetAvailableWidthCallback(
      base::BindRepeating([](int width) { return width; }, narrowed_width));
  tab_strip->InvalidateLayout();
  RunScheduledLayouts();

  ASSERT_EQ(container_size, container->size());
  EXPECT_LE(container->GetIdealBounds(1).right(), narrowed_width)
      << "Tabs should shrink to the new available width even though the tab "
         "container's size didn't change.";

  // Restore the available width. Tabs should grow back.
  tab_strip->SetAvailableWidthCallback(base::RepeatingCallback<int()>());
  tab_strip->InvalidateLayout();
  RunScheduledLayouts();

  ASSERT_EQ(container_size, container->size());
  EXPECT_EQ(full_tabs_right, container->GetIdealBounds(1).right());
  EXPECT_EQ(0, container->GetMaxScrollOffsetForTesting());
}

class VerticalTabsScrollBarModeBrowserTest : public InProcessBrowserTest {
 public:
  BraveBrowserView* browser_view() {
    return static_cast<BraveBrowserView*>(
        BrowserWindow::FromBrowser(browser()));
  }

  BraveTabContainer* container() {
    return views::AsViewClass<BraveTabContainer>(
        views::AsViewClass<BraveTabStrip>(
            browser_view()->horizontal_tab_strip_for_testing())
            ->GetTabContainerForTesting());
  }

  BraveVerticalTabStripRegionView* region_view() {
    auto* container_view = browser_view()->vertical_tab_strip_container_view();
    return container_view ? container_view->vertical_tab_strip_region_view()
                          : nullptr;
  }

  void ToggleVerticalTabStrip() { brave::ToggleVerticalTabStrip(browser()); }
};

// When the vertical tab strip is collapsed while floating mode is enabled,
// the scrollbar shouldn't be shown since hovering over it would expand the
// strip anyway.
IN_PROC_BROWSER_TEST_F(VerticalTabsScrollBarModeBrowserTest,
                       ScrollBarHiddenWhenCollapsedWithFloatingMode) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);

  auto* vtc = VerticalTabController::From(browser());
  ASSERT_TRUE(vtc);
  ASSERT_TRUE(vtc->IsFloatingVerticalTabsEnabled())
      << "Floating mode is enabled by default";

  auto* container_view = container();
  ASSERT_TRUE(container_view);
  auto* region = region_view();
  ASSERT_TRUE(region);

  using State = BraveVerticalTabStripRegionView::State;
  ASSERT_EQ(State::kExpanded, region->state());
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kEnabled,
            container_view->GetScrollBarMode())
      << "Scrollbar should be shown while expanded, even in floating mode";

  // Collapse the strip while floating mode is still enabled.
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  ASSERT_EQ(State::kCollapsed, region->state());
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kHiddenButEnabled,
            container_view->GetScrollBarMode())
      << "Scrollbar should be hidden while collapsed in floating mode";

  // Re-expanding should bring the scrollbar back.
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, false);
  ASSERT_EQ(State::kExpanded, region->state());
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kEnabled,
            container_view->GetScrollBarMode());
}

// When floating mode is disabled, collapsing the vertical tab strip doesn't
// hide the tabs behind a hover-to-expand affordance, so the scrollbar should
// remain visible.
IN_PROC_BROWSER_TEST_F(VerticalTabsScrollBarModeBrowserTest,
                       ScrollBarVisibleWhenCollapsedWithoutFloatingMode) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);
  prefs->SetBoolean(prefs::kVerticalTabsFloatingEnabled, false);

  auto* vtc = VerticalTabController::From(browser());
  ASSERT_TRUE(vtc);
  ASSERT_FALSE(vtc->IsFloatingVerticalTabsEnabled());

  auto* container_view = container();
  ASSERT_TRUE(container_view);
  auto* region = region_view();
  ASSERT_TRUE(region);

  using State = BraveVerticalTabStripRegionView::State;
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  ASSERT_EQ(State::kCollapsed, region->state());
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kEnabled,
            container_view->GetScrollBarMode())
      << "Without floating mode, collapsing shouldn't hide the scrollbar";
}

// When the scrollbar pref itself is off, collapsing/floating state shouldn't
// matter: GetScrollBarMode() should stay kHiddenButEnabled.
IN_PROC_BROWSER_TEST_F(VerticalTabsScrollBarModeBrowserTest,
                       ScrollBarStaysHiddenWhenPrefOffRegardlessOfState) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsShowScrollbar));

  auto* container_view = container();
  ASSERT_TRUE(container_view);
  auto* region = region_view();
  ASSERT_TRUE(region);

  using State = BraveVerticalTabStripRegionView::State;
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kHiddenButEnabled,
            container_view->GetScrollBarMode());

  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  ASSERT_EQ(State::kCollapsed, region->state());
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kHiddenButEnabled,
            container_view->GetScrollBarMode());
}

using VerticalTabContainerBrowserTest = VerticalTabsScrollBarModeBrowserTest;

// Upstream refreshes the accessible tab indices at the end of Layout(), which
// BraveTabContainer skips in scroll mode when its size hasn't changed. Moving a
// tab doesn't change the size, so the indices must still be refreshed.
IN_PROC_BROWSER_TEST_F(VerticalTabContainerBrowserTest,
                       AccessibleTabIndicesUpdatedAfterMove) {
  ToggleVerticalTabStrip();
  chrome::AddTabAt(browser(), GURL(), -1, true);
  chrome::AddTabAt(browser(), GURL(), -1, true);

  BraveTabContainer* tab_container = container();
  ASSERT_TRUE(tab_container);
  ASSERT_EQ(views::LayoutOrientation::kVertical,
            tab_container->GetScrollDirection());
  const int tab_count = tab_container->GetTabCount();
  ASSERT_EQ(3, tab_count);

  // Settle the layout so the next one sees an unchanged size.
  tab_container->CompleteAnimationAndLayout();

  browser()->tab_strip_model()->MoveWebContentsAt(0, 2,
                                                  /*select_after_move=*/false);
  RunScheduledLayouts();

  for (int i = 0; i < tab_count; ++i) {
    ui::AXNodeData ax_node_data;
    tab_container->GetTabAtModelIndex(i)
        ->GetViewAccessibility()
        .GetAccessibleNodeData(&ax_node_data);
    EXPECT_EQ(i + 1,
              ax_node_data.GetIntAttribute(ax::mojom::IntAttribute::kPosInSet));
    EXPECT_EQ(tab_count,
              ax_node_data.GetIntAttribute(ax::mojom::IntAttribute::kSetSize));
  }
}

// Setting the startup preference to LAST makes the relaunch in the non-PRE_
// test restore the previous session.
class VerticalTabContainerSessionRestoreBrowserTest
    : public VerticalTabContainerBrowserTest {
 public:
  void SetUpOnMainThread() override {
    VerticalTabContainerBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  }
};

// Builds [pinned][group: tab1, tab2][tab3 (active)] with vertical tabs on.
IN_PROC_BROWSER_TEST_F(VerticalTabContainerSessionRestoreBrowserTest,
                       PRE_RestoreActiveTabAfterLeadingGroup) {
  ToggleVerticalTabStrip();
  ASSERT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());

  auto* model = browser()->tab_strip_model();
  for (int i = 0; i < 3; ++i) {
    chrome::AddTabAt(browser(), GURL(url::kAboutBlankURL), -1, true);
    ASSERT_TRUE(content::NavigateToURL(model->GetWebContentsAt(i + 1),
                                       GURL(url::kAboutBlankURL)));
  }
  ASSERT_TRUE(content::NavigateToURL(model->GetWebContentsAt(0),
                                     GURL(url::kAboutBlankURL)));
  ASSERT_EQ(4, model->count());

  model->SetTabPinned(0, true);
  model->AddToNewGroup({1, 2});
  model->ActivateTabAt(3);
  ASSERT_EQ(3, model->active_index());

  // Force the session to be written so the next launch restores it.
  SessionServiceFactory::GetForProfile(browser()->GetProfile())
      ->ResetFromCurrentBrowsersForTesting();
}

// Restoring a session whose active tab follows a leading tab group must not
// read the group header's ideal bounds while the layout is locked for session
// restore.
IN_PROC_BROWSER_TEST_F(VerticalTabContainerSessionRestoreBrowserTest,
                       RestoreActiveTabAfterLeadingGroup) {
  auto* model = browser()->tab_strip_model();
  // The four tabs from `PRE_RestoreActiveTabAfterLeadingGroup` are restored
  // ahead of the `about:blank` tab that browser tests launch the browser with.
  ASSERT_EQ(5, model->count());
  EXPECT_TRUE(model->IsTabPinned(0));
  EXPECT_TRUE(model->GetTabGroupForTab(1).has_value());
  EXPECT_EQ(model->GetTabGroupForTab(1), model->GetTabGroupForTab(2));

  BraveTabContainer* tab_container = container();
  ASSERT_TRUE(tab_container);
  EXPECT_EQ(views::LayoutOrientation::kVertical,
            tab_container->GetScrollDirection());
  EXPECT_EQ(5, tab_container->GetTabCount());
}
