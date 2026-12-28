/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <vector>

#include "base/command_line.h"
#include "base/i18n/rtl.h"
#include "base/i18n/test/scoped_rtl_for_testing.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/focus_mode/focus_mode_controller.h"
#include "brave/browser/ui/focus_mode/focus_mode_features.h"
#include "brave/browser/ui/tabs/brave_tab_menu_model.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/switches.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/brave_contents_view_util.h"
#include "brave/browser/ui/views/frame/layout/brave_browser_view_tabbed_layout_impl.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_container_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_container_view.h"
#include "brave/browser/ui/views/tabs/brave_browser_tab_strip_controller.h"
#include "brave/browser/ui/views/tabs/brave_new_tab_button.h"
#include "brave/browser/ui/views/tabs/brave_tab_container.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip_layout_helper.h"
#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"
#include "brave/common/pref_names.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "build/build_config.h"
#include "cc/paint/display_item_list.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_group_sync/tab_group_sync_service_factory.h"
#include "chrome/browser/ui/animation/browser_animation_controller.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_menu_model_delegate.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/animations/tab_strip_animations.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/custom_floating_corner.h"
#include "chrome/browser/ui/views/frame/horizontal_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/tabs/new_tab_button.h"
#include "chrome/browser/ui/views/tabs/tab/tab_context_menu_controller.h"
#include "chrome/browser/ui/views/tabs/tab_group_header.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_scroll_bar.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_top_container.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/saved_tab_groups/public/tab_group_sync_service.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/hit_test.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/test/ui_controls.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/paint_context.h"
#include "ui/display/screen.h"
#include "ui/display/test/test_screen.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/layout_manager.h"
#include "ui/views/paint_info.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view_utils.h"

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_frame_view_win.h"
#endif

#if BUILDFLAG(IS_MAC)
#include "ui/base/test/scoped_fake_nswindow_fullscreen.h"
#include "ui/views/widget/native_widget_mac.h"
#endif

#if defined(USE_AURA)
#include "chrome/browser/ui/views/frame/opaque_browser_frame_view.h"
#include "ui/aura/test/ui_controls_aurawin.h"
#include "ui/aura/window.h"
#endif

#if BUILDFLAG(IS_OZONE)
#include "ui/ozone/public/ozone_platform.h"
#include "ui/platform_window/common/platform_window_defaults.h"
#endif

// Defined in //brave/browser/ui/views/tabs/vertical_tab_utils.cc.
bool BraveIsInVerticalTabHotCorner(const gfx::PointF& point_in_screen,
                                   BrowserView* browser_view,
                                   bool is_on_right);

class VerticalTabStripBrowserTest : public InProcessBrowserTest {
 public:
  VerticalTabStripBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kBraveRoundedCornersByDefault);
  }
  ~VerticalTabStripBrowserTest() override = default;

  const BraveBrowserView* browser_view() const {
    return BraveBrowserView::GetBrowserViewForBrowser(browser());
  }
  BraveBrowserView* browser_view() {
    return BraveBrowserView::GetBrowserViewForBrowser(browser());
  }
  BrowserFrameView* browser_non_client_frame_view() {
    return browser_view()->browser_widget()->GetFrameView();
  }
  const BrowserFrameView* browser_non_client_frame_view() const {
    return browser_view()->browser_widget()->GetFrameView();
  }

  void ToggleVerticalTabStrip() {
    brave::ToggleVerticalTabStrip(browser());
    browser_non_client_frame_view()->DeprecatedLayoutImmediately();
  }

  void AppendTab(BrowserWindowInterface* browser) {
    chrome::AddTabAt(browser, GURL(), -1, true);
  }

  tab_groups::TabGroupId AddTabToNewGroup(BrowserWindowInterface* browser,
                                          int tab_index) {
    return browser->tab_strip_model()->AddToNewGroup({tab_index});
  }

  void AddTabToExistingGroup(BrowserWindowInterface* browser,
                             int tab_index,
                             tab_groups::TabGroupId group) {
    ASSERT_TRUE(browser->tab_strip_model()->SupportsTabGroups());
    browser->tab_strip_model()->AddToExistingGroup({tab_index}, group);
  }

  TabStrip* GetTabStrip(BrowserWindowInterface* browser) {
    return BrowserView::GetBrowserViewForBrowser(browser)
        ->horizontal_tab_strip_for_testing();
  }

  Tab* GetTabAt(BrowserWindowInterface* browser, int index) {
    return GetTabStrip(browser)->tab_at(index);
  }

  gfx::Rect GetBoundsInScreen(views::View* view, const gfx::Rect& rect) {
    auto bounds_in_screen = rect;
    views::View::ConvertRectToScreen(view, &bounds_in_screen);
    return bounds_in_screen;
  }

  // Returns the visibility of window title is actually changed by a frame or
  // a widget. If we can't access to actual title view, returns a value which
  // window title will be synchronized to.
  bool IsWindowTitleViewVisible() const {
#if BUILDFLAG(IS_MAC)
    auto* native_widget = static_cast<const views::NativeWidgetMac*>(
        browser_view()->GetWidget()->native_widget_private());
    if (!native_widget->has_overridden_window_title_visibility()) {
      // Returns default visibility
      return browser_view()
          ->GetWidget()
          ->widget_delegate()
          ->ShouldShowWindowTitle();
    }

    return native_widget->GetOverriddenWindowTitleVisibility();
#elif BUILDFLAG(IS_WIN)
    if (browser_view()->GetWidget()->ShouldUseNativeFrame()) {
      return static_cast<const BrowserFrameViewWin*>(
                 browser_non_client_frame_view())
          ->GetViewByID(VIEW_ID_WINDOW_TITLE)
          ->GetVisible();
    }
#endif

#if defined(USE_AURA)
    return static_cast<const OpaqueBrowserFrameView*>(
               browser_non_client_frame_view())
        ->ShouldShowWindowTitle();
#endif
  }

  void WaitUntil(base::RepeatingCallback<bool()> condition) {
    if (condition.Run()) {
      return;
    }

    base::RepeatingTimer scheduler;
    scheduler.Start(FROM_HERE, base::Milliseconds(100),
                    base::BindLambdaForTesting([this, &condition] {
                      if (condition.Run()) {
                        run_loop_->Quit();
                      }
                    }));
    RunLoop();
  }

  void RunLoop() {
    run_loop_ = std::make_unique<base::RunLoop>();
    run_loop_->Run();
  }

  void InvalidateAndRunLayoutForVerticalTabStrip() {
    auto* container_view =
        browser_view()->vertical_tab_strip_container_view_.get();
    ASSERT_TRUE(container_view);
    container_view->vertical_tab_strip_region_view()->InvalidateLayout();
    views::test::RunScheduledLayout(
        container_view->vertical_tab_strip_region_view());
  }

 protected:
  HorizontalTabStripRegionView* tab_strip_region_view() {
    return views::AsViewClass<HorizontalTabStripRegionView>(
        BrowserView::GetBrowserViewForBrowser(browser())->tab_strip_view());
  }

 private:
  std::unique_ptr<base::RunLoop> run_loop_;
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, ToggleVerticalTabStrip) {
  // Pre-conditions
  // The default orientation is horizontal.
  ASSERT_FALSE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  ASSERT_EQ(browser_view()->GetWidget(),
            browser_view()->horizontal_tab_strip_for_testing()->GetWidget());

  // Show vertical tab strip. This will move tabstrip to its own widget.
  ToggleVerticalTabStrip();
  EXPECT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  EXPECT_EQ(browser_view()->GetWidget(),
            browser_view()->horizontal_tab_strip_for_testing()->GetWidget());

  // Hide vertical tab strip and restore to the horizontal tabstrip.
  ToggleVerticalTabStrip();
  EXPECT_FALSE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  EXPECT_EQ(browser_view()->GetWidget(),
            browser_view()->horizontal_tab_strip_for_testing()->GetWidget());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       TabLayoutAfterToggleVerticalTabStrip) {
  AppendTab(browser());
  auto* model = browser()->tab_strip_model();
  ASSERT_EQ(model->count(), 2);
  model->SetTabPinned(0, true);
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kToolbarButton);
  ASSERT_EQ(model->count(), 3);
  auto assert_tab_insets = [this]() {
    for (int i = 0; i < browser()->tab_strip_model()->count(); i++) {
      auto* tab = GetTabAt(browser(), i);
      EXPECT_EQ(tab->GetInsets(), tab->tab_style_views()->GetContentsInsets())
          << "Tab " << i << " internal insets should match style";
    }
  };

  // Horizontal mode (vertical tab off).
  ASSERT_FALSE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  assert_tab_insets();

  // Vertical mode (vertical tab on).
  ToggleVerticalTabStrip();
  ASSERT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  assert_tab_insets();

  // Back to horizontal, then vertical again.
  ToggleVerticalTabStrip();
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  assert_tab_insets();

  ToggleVerticalTabStrip();
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  assert_tab_insets();
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, WindowTitle) {
  ToggleVerticalTabStrip();

#if BUILDFLAG(IS_LINUX)
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kUseCustomChromeFrame,
                                                  true);
#endif

  // Pre-condition: Window title visibility differs per platform
#if BUILDFLAG(IS_WIN)
  constexpr bool kWindowTitleVisibleByDefault = true;
#else
  constexpr bool kWindowTitleVisibleByDefault = false;
#endif

  ASSERT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  ASSERT_EQ(kWindowTitleVisibleByDefault,
            VerticalTabController::From(browser())
                ->ShouldShowWindowTitleForVerticalTabs());
  ASSERT_EQ(kWindowTitleVisibleByDefault,
            browser_view()->ShouldShowWindowTitle());
  ASSERT_EQ(kWindowTitleVisibleByDefault, IsWindowTitleViewVisible());

  auto check_if_window_title_gets_visible = [&]() {
    // Show window title bar
    brave::ToggleWindowTitleVisibilityForVerticalTabs(browser());
    browser_non_client_frame_view()->DeprecatedLayoutImmediately();
    EXPECT_TRUE(VerticalTabController::From(browser())
                    ->ShouldShowWindowTitleForVerticalTabs());
    EXPECT_TRUE(browser_view()->ShouldShowWindowTitle());
    EXPECT_GE(browser_non_client_frame_view()->GetTopInset(/*restored=*/false),
              0);
    EXPECT_TRUE(IsWindowTitleViewVisible());
  };

  if constexpr (!kWindowTitleVisibleByDefault) {
    check_if_window_title_gets_visible();
  }

  // Hide window title bar
  brave::ToggleWindowTitleVisibilityForVerticalTabs(browser());
  browser_non_client_frame_view()->DeprecatedLayoutImmediately();
  EXPECT_FALSE(VerticalTabController::From(browser())
                   ->ShouldShowWindowTitleForVerticalTabs());
  EXPECT_FALSE(browser_view()->ShouldShowWindowTitle());
#if !BUILDFLAG(IS_LINUX)
  // TODO(sko) For now, we can't hide window title bar entirely on Linux.
  // We're using a minimum height for it.
#if BUILDFLAG(IS_WIN)
  // Restored windows reserve the 1px top border outline so that it doesn't
  // cover the toolbar.
  ASSERT_FALSE(browser_view()->GetWidget()->IsMaximized());
  constexpr int kExpectedTopInset = 1;
#else
  constexpr int kExpectedTopInset = 0;
#endif  // BUILDFLAG(IS_WIN)
  EXPECT_EQ(kExpectedTopInset,
            browser_non_client_frame_view()->GetTopInset(/*restored=*/false));
#endif  // !BUILDFLAG(IS_LINUX)
  EXPECT_FALSE(IsWindowTitleViewVisible());

  if constexpr (kWindowTitleVisibleByDefault) {
    check_if_window_title_gets_visible();
  }
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, NewTabVisibility) {
  EXPECT_TRUE(tab_strip_region_view()->new_tab_button()->GetVisible());

  ToggleVerticalTabStrip();
  EXPECT_FALSE(tab_strip_region_view()->new_tab_button()->GetVisible());

  ToggleVerticalTabStrip();
  EXPECT_TRUE(tab_strip_region_view()->new_tab_button()->GetVisible());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, MinHeight) {
  ToggleVerticalTabStrip();

  // Add a tab to flush cached min size.
  AppendTab(browser());

  const auto browser_view_min_size = browser_view()->GetMinimumSize();
  const auto browser_non_client_frame_view_min_size =
      browser_view()->browser_widget()->GetFrameView()->GetMinimumSize();

  // Add tabs as much as it can grow mih height of tab strip.
  auto tab_strip_min_height =
      tab_strip_region_view()->GetMinimumSize().height();
  for (int i = 0; i < 10; i++) {
    AppendTab(browser());
  }
  ASSERT_LE(tab_strip_min_height,
            tab_strip_region_view()->GetMinimumSize().height());

  // TabStrip's min height shouldn't affect that of browser window.
  EXPECT_EQ(browser_view_min_size.height(),
            browser_view()->GetMinimumSize().height());
  EXPECT_EQ(browser_non_client_frame_view_min_size.height(),
            browser_view()
                ->browser_widget()
                ->GetFrameView()
                ->GetMinimumSize()
                .height());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, VisualState) {
  ToggleVerticalTabStrip();

  // Pre-condition: Floating mode is enabled by default.
  using State = BraveVerticalTabStripRegionView::State;
  ASSERT_TRUE(
      VerticalTabController::From(browser())->IsFloatingVerticalTabsEnabled());
  auto* container_view = browser_view()->vertical_tab_strip_container_view();
  ASSERT_TRUE(container_view);

  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);
  ASSERT_EQ(State::kExpanded, region_view->state());

  // The strip needs no border inset unless floating (covered by
  // VerticalTabStripInteractiveUITest), because its tabs' own padding spaces
  // them from the contents. See
  // BraveVerticalTabStripRegionView::UpdateBorder().
  const int inset_for_expanded_collapsed = 0;
  EXPECT_EQ(inset_for_expanded_collapsed, region_view->GetInsets().width());

  // Try Expanding / collapsing
  auto* prefs = browser()->GetProfile()->GetOriginalProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  EXPECT_EQ(State::kCollapsed, region_view->state());
  EXPECT_EQ(inset_for_expanded_collapsed, region_view->GetInsets().width());
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, false);
  EXPECT_EQ(State::kExpanded, region_view->state());
  EXPECT_EQ(inset_for_expanded_collapsed, region_view->GetInsets().width());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       HidingToggleButtonCollapsesAndForcesFloating) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* container_view = browser_view()->vertical_tab_strip_container_view();
  ASSERT_TRUE(container_view);
  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);

  // Vertical tabs default to expanded. Explicitly turn off floating mode.
  prefs->SetBoolean(prefs::kVerticalTabsFloatingEnabled, false);
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());

  // Hiding the toggle button should force the tab strip to collapse, since
  // there is no other way to expand/collapse it, and should force floating
  // mode on regardless of kVerticalTabsFloatingEnabled.
  prefs->SetBoolean(prefs::kVerticalTabsShowToggleButton, false);
  // A hovered cursor may float the strip, so only check it isn't expanded.
  EXPECT_NE(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());
  EXPECT_TRUE(prefs->GetBoolean(prefs::kVerticalTabsCollapsed));
  EXPECT_TRUE(
      VerticalTabController::From(browser())->IsFloatingVerticalTabsEnabled());

  // Re-showing the toggle button should restore normal floating behavior.
  prefs->SetBoolean(prefs::kVerticalTabsShowToggleButton, true);
  EXPECT_FALSE(
      VerticalTabController::From(browser())->IsFloatingVerticalTabsEnabled());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, LayoutSanity) {
  // Pre-conditions ------------------------------------------------------------

  ToggleVerticalTabStrip();

  AppendTab(browser());

  auto* container_view = browser_view()->vertical_tab_strip_container_view();
  ASSERT_TRUE(container_view);

  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());

  auto* model = browser()->tab_strip_model();
  ASSERT_EQ(2, model->count());
  model->SetTabPinned(0, true);

  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Test if every tabs are laid out inside tab strip region -------------------
  // This is a regression test for
  // https://github.com/brave/brave-browser/issues/28084
  const auto region_view_bounds =
      GetBoundsInScreen(region_view, region_view->GetLocalBounds());
  for (int i = 0; i < model->count(); i++) {
    auto* tab = GetTabAt(browser(), i);
    const auto tab_bounds = GetBoundsInScreen(tab, tab->GetLocalBounds());
    EXPECT_TRUE(region_view_bounds.Contains(tab_bounds))
        << "Region view bounds: " << region_view_bounds.ToString()
        << " vs. Tab bounds: " << tab_bounds.ToString();
  }

  // Check resize area is top-most view.
  auto resize_area_index = region_view->GetIndexOf(region_view->resize_area_);
  EXPECT_TRUE(resize_area_index.has_value() &&
              resize_area_index == region_view->children().size() - 1);
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       LayoutAfterFirstTabCreation) {
  ToggleVerticalTabStrip();

  auto* container_view = browser_view()->vertical_tab_strip_container_view();
  ASSERT_TRUE(container_view);

  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());

  auto* model = browser()->tab_strip_model();
  model->SetTabPinned(0, true);
  ASSERT_EQ(1, model->count());

  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // At this point, the contents_view_height already contains spacing after the
  // last pinned tab
  int contents_view_height = region_view->original_region_view_->height();
  AppendTab(browser());  // Add first unpinned tab
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_FALSE(brave_tab_container->GetTabAtModelIndex(1)->data().pinned);
  EXPECT_EQ(brave_tab_container->GetPinnedTabsAreaBottom(),
            brave_tab_container->GetIdealBounds(1).y() -
                /*spacing before the first unpinned tab*/
                tabs::kMarginForVerticalTabContainers)
      << "The firs unpinned tabs y should be aligned to the pinned tab + "
         "separator's bottom";
  contents_view_height += tabs::kPinnedUnpinnedSeparatorHeight;
  contents_view_height += tabs::kVerticalTabsSpacing +
                          tabs::kVerticalTabHeight + tabs::kVerticalTabsSpacing;
  EXPECT_EQ(contents_view_height, region_view->original_region_view_->height());

  // Check first unpinned tab's position in floating mode.
  region_view->SetState(BraveVerticalTabStripRegionView::State::kFloating);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  EXPECT_EQ(contents_view_height, region_view->original_region_view_->height());
  region_view->SetState(BraveVerticalTabStripRegionView::State::kExpanded);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  // Check if separator is laid out correctly
  EXPECT_TRUE(brave_tab_container->separator_->GetVisible());
  EXPECT_EQ(brave_tab_container->separator_->bounds().y(),
            brave_tab_container->GetPinnedTabsAreaBottom() -
                tabs::kPinnedUnpinnedSeparatorHeight);

  AppendTab(browser());  // Add second unpinned tab
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  // When second tab is added, height should be increased with tab height plus
  // tab spacing.
  contents_view_height +=
      (tabs::kVerticalTabHeight + tabs::kVerticalTabsSpacing);
  ASSERT_EQ(region_view->original_region_view_->height(), contents_view_height);
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, LockLayoutCoalescesLayout) {
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  // Freeze layout the way AddTabs() does during session restore.
  base::OnceClosure unlock = brave_tab_container->LockLayout();

  AppendTab(browser());
  AppendTab(browser());
  // TabContainer::AddTabs() may post its animation pass, which counts as
  // animating until it has run.
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !brave_tab_container->IsAnimating(); }));
  InvalidateAndRunLayoutForVerticalTabStrip();

  // While locked, inserts must not run any layout: the new tabs' ideal
  // bounds stay unset and the preferred size is collapsed.
  EXPECT_TRUE(brave_tab_container->CalculatePreferredSize({}).IsEmpty());
  EXPECT_TRUE(brave_tab_container->GetIdealBounds(1).IsEmpty());
  EXPECT_TRUE(brave_tab_container->GetIdealBounds(2).IsEmpty());

  // Running the unlock closure lays out the whole batch in a single pass.
  std::move(unlock).Run();
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  ASSERT_EQ(3, browser()->tab_strip_model()->count());
  for (int i = 0; i < 3; ++i) {
    EXPECT_FALSE(brave_tab_container->GetIdealBounds(i).IsEmpty());
  }
  EXPECT_LT(brave_tab_container->GetIdealBounds(0).y(),
            brave_tab_container->GetIdealBounds(1).y());
  EXPECT_LT(brave_tab_container->GetIdealBounds(1).y(),
            brave_tab_container->GetIdealBounds(2).y());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       LockLayoutClosureOutlivesTabContainer) {
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  base::OnceClosure unlock = brave_tab_container->LockLayout();
  CloseBrowserSynchronously(browser());

  // The unlock closure is bound to a weak pointer, so running it after the
  // container has been destroyed (e.g. the window was closed while a
  // session-restore batch held the lock) must be a safe no-op.
  std::move(unlock).Run();
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, ScrollBarMode) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* pref = prefs->FindPreference(prefs::kVerticalTabsShowScrollbar);

  // Check if the default value is false
  EXPECT_TRUE(pref && pref->IsDefaultValue());
  EXPECT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsShowScrollbar));

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());

  EXPECT_TRUE(brave_tab_container);
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kHiddenButEnabled,
            brave_tab_container->GetScrollBarMode());

  // Turn on the prefs and checks if scrollbar becomes visible
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kEnabled,
            brave_tab_container->GetScrollBarMode());

  // Turning off and on vertical tabs and see if the visibility persists.
  ToggleVerticalTabStrip();
  ToggleVerticalTabStrip();
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kEnabled,
            brave_tab_container->GetScrollBarMode());

  // Checks if scrollbar is hidden when the pref is turned off.
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, false);
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kHiddenButEnabled,
            brave_tab_container->GetScrollBarMode());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       ScrollBarDisabledWhenHorizontal) {
  // Pre-condition: horizontal tab strip
  ASSERT_FALSE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());

  EXPECT_TRUE(brave_tab_container);
  // Scrollbar should be disabled when not in vertical tab mode
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kDisabled,
            brave_tab_container->GetScrollBarMode());
  EXPECT_FALSE(brave_tab_container->scroll_bar_->GetVisible());

  // Even if the pref is enabled, scrollbar should be disabled in horizontal
  // mode
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kDisabled,
            brave_tab_container->GetScrollBarMode());
  EXPECT_FALSE(brave_tab_container->scroll_bar_->GetVisible());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       ScrollBarVisibilityWithManyTabs) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());

  EXPECT_TRUE(brave_tab_container);
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kEnabled,
            brave_tab_container->GetScrollBarMode());
  // Scrollbar should be invisible as max scroll offset is 0
  EXPECT_EQ(0, brave_tab_container->GetMaxScrollOffset());
  EXPECT_FALSE(brave_tab_container->scroll_bar_->GetVisible());

  // Add many tabs to trigger scrollbar visibility
  // The scrollbar should be visible when content height exceeds viewport
  for (int i = 0; i < 50; i++) {
    AppendTab(browser());
  }

  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  EXPECT_GT(brave_tab_container->GetMaxScrollOffset(), 0);

  // After adding many tabs, scrollbar mode should still be enabled
  EXPECT_EQ(views::ScrollView::ScrollBarMode::kEnabled,
            brave_tab_container->GetScrollBarMode());

  // And scrollbar should be visible as max scroll offset is greater than 0
  EXPECT_TRUE(brave_tab_container->scroll_bar_->GetVisible());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       ScrollBarDoesNotCoverCollapsedTabs) {
  const gfx::AnimationTestApi::RenderModeResetter render_mode_resetter =
      gfx::AnimationTestApi::SetRichAnimationRenderMode(
          gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  ToggleVerticalTabStrip();

  // The scroll bar is hidden while collapsed in floating mode.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsFloatingEnabled, false);
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);

  auto* region_view = browser_view()
                          ->vertical_tab_strip_container_view()
                          ->vertical_tab_strip_region_view();
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kCollapsed,
            region_view->state());

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);
  ASSERT_FALSE(brave_tab_container->scroll_bar_->GetVisible());
  EXPECT_EQ(0, brave_tab_container->GetScrollBarReservedWidth());
  const int width_without_scroll_bar = region_view->GetPreferredSize().width();

  for (int i = 0; i < 50; i++) {
    AppendTab(browser());
  }
  browser()->tab_strip_model()->SetTabPinned(0, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  auto* scroll_bar = brave_tab_container->scroll_bar_.get();
  ASSERT_TRUE(scroll_bar->GetVisible());
  const int reserved_width =
      scroll_bar->OverlapsContent() ? 0 : scroll_bar->GetThickness();
  EXPECT_EQ(reserved_width, brave_tab_container->GetScrollBarReservedWidth());

  // The strip widens by the scroll bar's width.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return region_view->GetPreferredSize().width() ==
           width_without_scroll_bar + reserved_width;
  }));

  // Unpinned tabs keep their collapsed width and stay clear of the scroll bar.
  // The scroll bar doesn't span the pinned tabs, which extend into its space.
  const Tab* pinned_tab = brave_tab_container->GetTabAtModelIndex(0);
  const Tab* unpinned_tab = brave_tab_container->GetTabAtModelIndex(
      browser()->tab_strip_model()->count() - 1);
  ASSERT_TRUE(pinned_tab->data().pinned);
  if (reserved_width) {
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return unpinned_tab->bounds().right() <= scroll_bar->x() &&
             pinned_tab->bounds().right() ==
                 brave_tab_container->width() -
                     tabs::kMarginForVerticalTabContainers;
    }));
    EXPECT_LE(pinned_tab->bounds().bottom(), scroll_bar->y());
  }
  EXPECT_EQ(tabs::kVerticalTabMinWidth, unpinned_tab->width());
  EXPECT_EQ(tabs::kVerticalTabMinWidth + reserved_width, pinned_tab->width());

  // The strip goes back to its width once the scroll bar is hidden.
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, false);
  EXPECT_EQ(0, brave_tab_container->GetScrollBarReservedWidth());
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return region_view->GetPreferredSize().width() == width_without_scroll_bar;
  }));
}

// Due to flakiness, this test is disabled
IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       DISABLED_ScrollBarBoundsWithPinnedTabs) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());

  EXPECT_TRUE(brave_tab_container);

  // Add many tabs to make scrollbar visible
  for (int i = 0; i < 30; i++) {
    AppendTab(browser());
  }
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  ASSERT_TRUE(brave_tab_container->scroll_bar_->GetVisible());

  views::ScrollBar* scroll_bar = brave_tab_container->scroll_bar_.get();
  EXPECT_TRUE(scroll_bar);
  EXPECT_TRUE(scroll_bar->GetVisible());

  // Get initial scrollbar bounds when no pinned tabs
  gfx::Rect initial_bounds = scroll_bar->bounds();
  EXPECT_GT(initial_bounds.height(), 0);
  EXPECT_EQ(initial_bounds.y(),
            0);  // Should start from top when no pinned tabs
  int initial_pinned_area_bottom =
      brave_tab_container->GetPinnedTabsAreaBottom();
  EXPECT_EQ(initial_pinned_area_bottom, 0);

  auto* model = browser()->tab_strip_model();

  // Pin first tab and check if scrollbar bounds are updated
  model->SetTabPinned(0, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  // Get pinned area bottom after pinning
  // Note: GetPinnedTabsAreaBottom() uses GetIdealBounds() which may not be
  // updated immediately, so we check the actual scrollbar bounds instead
  int pinned_area_bottom = brave_tab_container->GetPinnedTabsAreaBottom();
  ASSERT_GE(pinned_area_bottom, 0);

  // At least verify that scrollbar bounds changed
  gfx::Rect bounds_after_pinning = scroll_bar->bounds();
  EXPECT_GT(bounds_after_pinning.y(), initial_bounds.y());

  // Verify scrollbar bounds are updated
  EXPECT_EQ(bounds_after_pinning.y(), pinned_area_bottom);
  // Height should be container height minus pinned area bottom
  EXPECT_EQ(bounds_after_pinning.height(),
            brave_tab_container->height() - pinned_area_bottom);

  // Pin more tabs and verify bounds continue to update
  while (brave_tab_container->GetPinnedTabsAreaBottom() <= pinned_area_bottom) {
    model->SetTabPinned(model->IndexOfFirstNonPinnedTab(), true);
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
    InvalidateAndRunLayoutForVerticalTabStrip();
  }
  pinned_area_bottom = brave_tab_container->GetPinnedTabsAreaBottom();

  // After pinning multiple tabs, scrollbar should be positioned below pinned
  // area
  gfx::Rect bounds_after_pinning_multiple = scroll_bar->bounds();
  EXPECT_EQ(bounds_after_pinning_multiple.y(), pinned_area_bottom);
  EXPECT_EQ(bounds_after_pinning_multiple.height(),
            brave_tab_container->height() - pinned_area_bottom);

  // Unpin all tabs and verify bounds return to initial state
  while (model->IndexOfFirstNonPinnedTab() != 0) {
    model->SetTabPinned(0, false);
  }
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  pinned_area_bottom = brave_tab_container->GetPinnedTabsAreaBottom();
  ASSERT_EQ(pinned_area_bottom, 0);

  // After unpinning, scrollbar should return to top when no pinned tabs
  gfx::Rect bounds_after_unpinning = scroll_bar->bounds();
  EXPECT_EQ(bounds_after_unpinning.y(), 0);
  EXPECT_EQ(bounds_after_unpinning.height(), brave_tab_container->height());
}

// Due to flakiness, this test is disabled
IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       DISABLED_ScrollBarThumbState) {
  ToggleVerticalTabStrip();

  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());

  EXPECT_TRUE(brave_tab_container);

  // Add many tabs to make scrollbar visible and enable scrolling
  for (int i = 0; i < 30; i++) {
    AppendTab(browser());
  }
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  views::ScrollBar* scroll_bar = brave_tab_container->scroll_bar_.get();
  ASSERT_TRUE(scroll_bar->GetVisible());
  const int track_bounds_y = scroll_bar->GetTrackBounds().y();

  EXPECT_TRUE(scroll_bar);
  EXPECT_TRUE(scroll_bar->GetVisible());

  // Get initial thumb state
  EXPECT_EQ(scroll_bar->GetMinPosition(), 0);
  EXPECT_GT(scroll_bar->GetMaxPosition(), 0);

  // ## Scroll to middle
  int middle_offset = brave_tab_container->GetMaxScrollOffset() / 2;
  ASSERT_GT(middle_offset, 0);

  brave_tab_container->SetScrollOffset(middle_offset);
  ASSERT_EQ(scroll_bar->GetTrackBounds().y(), track_bounds_y)
      << "Track bounds y should not changed";

  // Verify scroll offset was set correctly
  ASSERT_EQ(brave_tab_container->scroll_offset_, middle_offset);

  int position_at_middle = scroll_bar->GetPosition();
  EXPECT_GT(position_at_middle, 0) << scroll_bar->GetTrackBounds().y();
  EXPECT_LT(position_at_middle, scroll_bar->GetMaxPosition());

  // ## Scroll to maximum
  brave_tab_container->SetScrollOffset(
      brave_tab_container->GetMaxScrollOffset());
  ASSERT_EQ(scroll_bar->GetTrackBounds().y(), track_bounds_y)
      << "Track bounds y should not changed";

  // Verify scroll offset was set correctly
  ASSERT_EQ(brave_tab_container->scroll_offset_,
            brave_tab_container->GetMaxScrollOffset());
  EXPECT_GT(scroll_bar->GetPosition(), position_at_middle);

  // ## Scroll back to top
  brave_tab_container->SetScrollOffset(0);
  ASSERT_EQ(scroll_bar->GetTrackBounds().y(), track_bounds_y)
      << "Track bounds y should not changed";
  // Verify scroll offset was reset
  ASSERT_EQ(brave_tab_container->scroll_offset_, 0);
  EXPECT_EQ(scroll_bar->GetPosition(), 0);

  // Verify min position remains 0
  EXPECT_EQ(scroll_bar->GetMinPosition(), 0);
  EXPECT_GT(scroll_bar->GetMaxPosition(), 0);
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, RichAnimationIsDisabled) {
  // Regression test for https://github.com/brave/brave-browser/issues/52044
  // Given that rich animation is disabled,
  auto scoped_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  ASSERT_FALSE(gfx::Animation::ShouldRenderRichAnimation());

  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());

  EXPECT_TRUE(brave_tab_container);

  // Add many tabs to make scrollbar visible and enable scrolling
  for (int i = 0; i < 30; i++) {
    AppendTab(browser());
  }
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  brave_tab_container->SetScrollOffset(
      brave_tab_container->GetMaxScrollOffset());
  InvalidateAndRunLayoutForVerticalTabStrip();

  // When closing the last tab from the scrollable vertical tab strip,
  // It should not fall to infinite loop.
  auto* model = browser()->tab_strip_model();
  model->CloseWebContentsAt(model->count() - 1,
                            TabCloseTypes::CLOSE_USER_GESTURE);
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       PinnedTabVisibilityAfterRestore) {
  // Regression test: newly inserted pinned tabs must be visible after
  // SetTabVisibility() runs following tab restoration in vertical tab mode.
  ToggleVerticalTabStrip();

  auto* model = browser()->tab_strip_model();
  auto* tab_strip = browser_view()->horizontal_tab_strip_for_testing();

  // Navigate to a real URL so the first tab is restorable (about:blank tabs
  // are not saved by TabRestoreService).
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("brave://version/")));

  // Create 3 tabs total.
  AppendTab(browser());
  AppendTab(browser());
  tab_strip->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  ASSERT_EQ(3, model->count());

  // Pin the first two tabs.
  model->SetTabPinned(0, true);
  model->SetTabPinned(1, true);
  tab_strip->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();

  // Step 1: verify pinned state and visibility of all three tabs.
  EXPECT_TRUE(tab_strip->tab_at(0)->data().pinned);
  EXPECT_TRUE(tab_strip->tab_at(1)->data().pinned);
  EXPECT_FALSE(tab_strip->tab_at(2)->data().pinned);
  EXPECT_TRUE(tab_strip->tab_at(0)->GetVisible());
  EXPECT_TRUE(tab_strip->tab_at(1)->GetVisible());
  EXPECT_TRUE(tab_strip->tab_at(2)->GetVisible());

  // Step 2: close the first pinned tab.
  model->CloseWebContentsAt(0, TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  tab_strip->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  ASSERT_EQ(2, model->count());

  // Step 3: restore the closed pinned tab and wait for it to land.
  ui_test_utils::TabAddedWaiter tab_added_waiter(browser());
  chrome::RestoreTab(browser());
  tab_added_waiter.Wait();

  tab_strip->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  ASSERT_EQ(3, model->count());

  // All three tabs must be visible after restoration.
  EXPECT_TRUE(tab_strip->tab_at(0)->GetVisible())
      << "Restored pinned tab should be visible";
  EXPECT_TRUE(tab_strip->tab_at(1)->GetVisible())
      << "Second pinned tab should be visible";
  EXPECT_TRUE(tab_strip->tab_at(2)->GetVisible())
      << "Unpinned tab should be visible";

  // Pinned state must be preserved.
  EXPECT_TRUE(tab_strip->tab_at(0)->data().pinned);
  EXPECT_TRUE(tab_strip->tab_at(1)->data().pinned);
  EXPECT_FALSE(tab_strip->tab_at(2)->data().pinned);
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       BraveTabContainerSeparator) {
  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  EXPECT_FALSE(brave_tab_container->separator_->GetVisible());

  auto* model = browser()->tab_strip_model();
  model->SetTabPinned(0, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  EXPECT_FALSE(brave_tab_container->separator_->GetVisible());

  AppendTab(browser());
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  EXPECT_FALSE(brave_tab_container->separator_->GetVisible());

  ToggleVerticalTabStrip();
  EXPECT_TRUE(brave_tab_container->separator_->GetVisible());

  auto* tab_strip = browser_view()->horizontal_tab_strip_for_testing();
  EXPECT_EQ(
      tab_strip->tab_at(0)->bounds().bottom() + tabs::kVerticalTabsSpacing,
      brave_tab_container->separator_->bounds().y());

  model->SetTabPinned(0, false);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  EXPECT_FALSE(brave_tab_container->separator_->GetVisible());

  // Add enough pinned tabs to move separator bounds by creating unpinned tab
  // and pinning it. Check separator bounds is updated properly after pinning
  // new tab.
  for (int i = 0; i < 20; i++) {
    AppendTab(browser());
    model->SetTabPinned(model->count() - 1, true);
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
    EXPECT_EQ(tab_strip->tab_at(model->IndexOfFirstNonPinnedTab() - 1)
                      ->bounds()
                      .bottom() +
                  tabs::kVerticalTabsSpacing,
              brave_tab_container->separator_->bounds().y());
  }

  // Check separator bounds by unpinning all tabs.
  const int tab_count = model->count();
  for (int i = 0; i < tab_count; i++) {
    model->SetTabPinned(i, false);
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

    const int first_unpinned_tab_index = model->IndexOfFirstNonPinnedTab();
    if (first_unpinned_tab_index == 0) {
      EXPECT_FALSE(brave_tab_container->separator_->GetVisible());
    } else {
      EXPECT_EQ(
          tab_strip->tab_at(first_unpinned_tab_index - 1)->bounds().bottom() +
              tabs::kVerticalTabsSpacing,
          brave_tab_container->separator_->bounds().y());
    }
  }
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, ExpandedState) {
  // Given that kVerticalTabsExpandedStatePerWindow is false,
  auto* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsExpandedStatePerWindow));

  // When clicking the toggle button,
  using State = BraveVerticalTabStripRegionView::State;
  auto* region_view_1 = browser_view()
                            ->vertical_tab_strip_container_view_
                            ->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view_1);
  ASSERT_EQ(State::kExpanded, region_view_1->state());

  static_cast<BraveToolbarView*>(browser_view()->toolbar())
      ->vertical_tab_toggle_button()
      ->button_controller()
      ->NotifyClick();
  EXPECT_EQ(State::kCollapsed, region_view_1->state());
  EXPECT_TRUE(prefs->GetBoolean(prefs::kVerticalTabsCollapsed));

  // it affects all browsers.
  auto* region_view_2 = BraveBrowserView::GetBrowserViewForBrowser(
                            CreateBrowserWindow(BrowserWindowCreateParams(
                                browser()->GetProfile(), true)))
                            ->vertical_tab_strip_container_view_
                            ->vertical_tab_strip_region_view();
  EXPECT_EQ(State::kCollapsed, region_view_2->state());

  // Given that kVerticalTabsExpandedStatePerWindow is true,
  prefs->SetBoolean(prefs::kVerticalTabsExpandedStatePerWindow, true);

  // When clicking the toggle button,
  static_cast<BraveToolbarView*>(browser_view()->toolbar())
      ->vertical_tab_toggle_button()
      ->button_controller()
      ->NotifyClick();

  // it affects only the browser
  EXPECT_EQ(State::kExpanded, region_view_1->state());
  EXPECT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsCollapsed));
  EXPECT_EQ(State::kCollapsed, region_view_2->state());

  // Check expanded state is toggled via command.
  auto* command_controller = chrome::BrowserCommandController::From(browser());
  command_controller->ExecuteCommandWithDisposition(
      IDC_TOGGLE_VERTICAL_TABS_EXPANDED,
      ui::mojom::WindowOpenDisposition::kCurrentTab);
  EXPECT_EQ(State::kCollapsed, region_view_1->state());

  // And new browser should follow the preference.
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  auto* region_view_3 = BraveBrowserView::GetBrowserViewForBrowser(
                            CreateBrowserWindow(BrowserWindowCreateParams(
                                browser()->GetProfile(), true)))
                            ->vertical_tab_strip_container_view_
                            ->vertical_tab_strip_region_view();
  EXPECT_EQ(State::kCollapsed, region_view_3->state());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, ExpandedWidth) {
  // Given that kVerticalTabsExpandedStatePerWindow is false,
  auto* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsExpandedStatePerWindow));

  // When setting the expanded width,
  using State = BraveVerticalTabStripRegionView::State;
  auto* region_view_1 = browser_view()
                            ->vertical_tab_strip_container_view_
                            ->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view_1);
  ASSERT_EQ(State::kExpanded, region_view_1->state());

  region_view_1->SetExpandedWidth(100);
  EXPECT_EQ(100, region_view_1->expanded_width_);
  EXPECT_EQ(100, prefs->GetValue(prefs::kVerticalTabsExpandedWidth));

  // it affects all browsers.
  auto* region_view_2 = BraveBrowserView::GetBrowserViewForBrowser(
                            CreateBrowserWindow(BrowserWindowCreateParams(
                                browser()->GetProfile(), true)))
                            ->vertical_tab_strip_container_view_
                            ->vertical_tab_strip_region_view();
  EXPECT_EQ(100, region_view_2->expanded_width_);

  // Given that kVerticalTabsExpandedStatePerWindow is true,
  prefs->SetBoolean(prefs::kVerticalTabsExpandedStatePerWindow, true);

  // When clicking the toggle button,
  region_view_1->SetExpandedWidth(200);

  // it affects only the browser
  EXPECT_EQ(200, region_view_1->expanded_width_);
  EXPECT_EQ(200, prefs->GetValue(prefs::kVerticalTabsExpandedWidth));
  EXPECT_EQ(100, region_view_2->expanded_width_);

  // And new browser should follow the preference.
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  auto* region_view_3 = BraveBrowserView::GetBrowserViewForBrowser(
                            CreateBrowserWindow(BrowserWindowCreateParams(
                                browser()->GetProfile(), true)))
                            ->vertical_tab_strip_container_view_
                            ->vertical_tab_strip_region_view();
  EXPECT_EQ(200, region_view_3->expanded_width_);
}

class VerticalTabStripStringBrowserTest : public VerticalTabStripBrowserTest {
 public:
  using VerticalTabStripBrowserTest::VerticalTabStripBrowserTest;
  ~VerticalTabStripStringBrowserTest() override = default;

  // VerticalTabStripBrowserTest:
  void SetUp() override {
    base::CommandLine::ForCurrentProcess()->AppendSwitchASCII("lang", "en");
    VerticalTabStripBrowserTest::SetUp();
  }

  std::unique_ptr<TabContextMenuController> CreateMenuControllerAt(
      int tab_index) {
    auto* controller = static_cast<BraveBrowserTabStripController*>(
        BrowserView::GetBrowserViewForBrowser(browser())
            ->horizontal_tab_strip_for_testing()
            ->controller());

    auto context_menu_controller = std::make_unique<TabContextMenuController>(
        browser()->tab_strip_model()->GetTabAtIndex(tab_index)->GetHandle(),
        controller);

    return context_menu_controller;
  }

  ui::SimpleMenuModel* CreateMenuModelAt(
      TabContextMenuController* context_menu_controller,
      int tab_index) {
    auto model = std::make_unique<BraveTabMenuModel>(
        context_menu_controller, TabMenuModelDelegate::From(browser()),
        browser()->tab_strip_model(),
        browser()->tab_strip_model()->GetTabAtIndex(tab_index)->GetHandle());

    auto* model_ptr = model.get();
    context_menu_controller->LoadModel(std::move(model));

    return model_ptr;
  }
};

IN_PROC_BROWSER_TEST_F(VerticalTabStripStringBrowserTest, ContextMenuString) {
  // Pre-conditions ------------------------------------------------------------
  auto get_all_labels = [&]() {
    auto menu = CreateMenuControllerAt(/*tab_index=*/0);
    auto* menu_model = CreateMenuModelAt(menu.get(), /*tab_index=*/0);
    std::vector<std::u16string> labels;
    for (auto i = 0u; i < menu_model->GetItemCount(); i++) {
      labels.push_back(menu_model->GetLabelAt(i));
    }
    return labels;
  };

  {
    ASSERT_FALSE(get_all_labels().empty());
  }

  // Tests ---------------------------------------------------------------------
  {
    // Check if there's no "Below" in context menu labels when it's horizontal
    // tab strip
    EXPECT_TRUE(std::ranges::none_of(get_all_labels(), [](const auto& label) {
#if BUILDFLAG(IS_MAC)
      return label.contains(u"Below");
#else
      return label.contains(u"below");
#endif
    }));
  }

  ToggleVerticalTabStrip();
  {
    // Check if there's no "Right" or "Left" in context menu labels when it's
    // vertical tab strip. When this fails, we should revisit
    // BraveTabMenuModel::GetLabelAt().
    EXPECT_TRUE(std::ranges::none_of(get_all_labels(), [](const auto& label) {
#if BUILDFLAG(IS_MAC)
      return label.contains(u"Right") || label.contains(u"Left");
#else
      return label.contains(u"right") ||
          label.contains(u"left");
#endif
    }));
  }
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, PinningGroupedTab) {
  auto* tab_groups_service =
      tab_groups::TabGroupSyncServiceFactory::GetForProfile(
          browser()->GetProfile());
  ASSERT_TRUE(tab_groups_service);
  tab_groups_service->SetIsInitializedForTesting(true);

  // Regression check for https://github.com/brave/brave-browser/issues/40201
  ToggleVerticalTabStrip();

  AppendTab(browser());
  AppendTab(browser());
  AppendTab(browser());

  tab_groups::TabGroupId group = AddTabToNewGroup(browser(), 0);
  AddTabToExistingGroup(browser(), 1, group);
  AddTabToExistingGroup(browser(), 2, group);
  AddTabToExistingGroup(browser(), 3, group);

  browser()->tab_strip_model()->SetTabPinned(1, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  EXPECT_EQ(GetTabStrip(browser())->tab_at(0)->group(), std::nullopt);

  browser()->tab_strip_model()->SetTabPinned(2, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  EXPECT_EQ(GetTabStrip(browser())->tab_at(1)->group(), std::nullopt);

  ASSERT_TRUE(GetTabStrip(browser())->tab_at(2)->group().has_value());
  EXPECT_EQ(GetTabStrip(browser())->tab_at(2)->group().value(), group);
  ASSERT_TRUE(GetTabStrip(browser())->tab_at(3)->group().has_value());
  EXPECT_EQ(GetTabStrip(browser())->tab_at(3)->group().value(), group);
}

class VerticalTabStripDragAndDropBrowserTest
    : public VerticalTabStripBrowserTest {
 public:
  using VerticalTabStripBrowserTest::VerticalTabStripBrowserTest;
  ~VerticalTabStripDragAndDropBrowserTest() override = default;

  gfx::Point GetCenterPointInScreen(views::View* view) {
    return GetBoundsInScreen(view, view->GetLocalBounds()).CenterPoint();
  }

  void PressTabAt(BrowserWindowInterface* browser, int index) {
    ASSERT_TRUE(ui_test_utils::SendMouseMoveSync(
        GetCenterPointInScreen(GetTabAt(browser, index))));
    ASSERT_TRUE(ui_test_utils::SendMouseEventsSync(ui_controls::LEFT,
                                                   ui_controls::DOWN));
  }

  void ReleaseMouse() {
    ASSERT_TRUE(
        ui_controls::SendMouseEvents(ui_controls::LEFT, ui_controls::UP));
  }

  void MoveMouseTo(
      const gfx::Point& point_in_screen,
      base::OnceClosure task_on_mouse_moved = base::NullCallback()) {
    base::test::TestFuture<void> moved;
    ui_controls::SendMouseMoveNotifyWhenDone(
        point_in_screen.x(), point_in_screen.y(),
        base::BindLambdaForTesting([&]() {
          if (task_on_mouse_moved) {
            std::move(task_on_mouse_moved).Run();
          }
          moved.SetValue();
        }));
    ASSERT_TRUE(moved.Wait());
  }

  bool IsDraggingTabStrip(BrowserWindowInterface* b) {
    return GetTabStrip(b)->GetDragContext()->GetDragController() != nullptr;
  }

  // VerticalTabStripBrowserTest:
  void SetUpOnMainThread() override {
    VerticalTabStripBrowserTest::SetUpOnMainThread();

#if BUILDFLAG(IS_WIN)
    aura::test::EnableUIControlsAuraWin();

    auto* container_view =
        browser_view()->vertical_tab_strip_container_view_.get();
    ASSERT_TRUE(container_view);
#endif  // defined(IS_WIN)

#if BUILDFLAG(IS_OZONE)
    // Notifies the platform that test config is needed. For Wayland, for
    // example, makes it possible to use emulated input.
    ui::test::EnableTestConfigForPlatformWindows();

    ui::OzonePlatform::InitParams params;
    params.single_process = true;
    ui::OzonePlatform::InitializeForUI(params);
#endif

#if !BUILDFLAG(IS_WIN)
    ui_controls::EnableUIControls();
#endif

    ToggleVerticalTabStrip();

#if BUILDFLAG(IS_WIN)
    // Sometimes, the window is not activated and it causes flakiness. In order
    // to make sure the window is the front, do these.
    BrowserWindow::FromBrowser(browser())->Minimize();
    BrowserWindow::FromBrowser(browser())->Restore();
    BrowserWindow::FromBrowser(browser())->Activate();
#endif
  }
};

// Before we have our own interactive ui tests, we need to disable this test as
// it's flaky when running test suits.
#define MAYBE_DragTabToReorder DISABLED_DragTabToReorder

IN_PROC_BROWSER_TEST_F(VerticalTabStripDragAndDropBrowserTest,
                       MAYBE_DragTabToReorder) {
  // Pre-conditions ------------------------------------------------------------
  AppendTab(browser());

  auto* container_view =
      browser_view()->vertical_tab_strip_container_view_.get();
  ASSERT_TRUE(container_view);

  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());

  // Drag and drop a tab to reorder it -----------------------------------------
  GetTabStrip(browser())->StopAnimating();  // Drag-and-drop doesn't start when
                                            // animation is running.
  auto* pressed_tab = GetTabAt(browser(), 0);
  PressTabAt(browser(), 0);
  auto point_to_move_to = GetCenterPointInScreen(GetTabAt(browser(), 1));
  point_to_move_to.set_y(point_to_move_to.y() + pressed_tab->height());
  for (gfx::Point pos = GetCenterPointInScreen(pressed_tab);
       pos != point_to_move_to; pos.set_y(pos.y() + 1)) {
    MoveMouseTo(pos);
  }

  if (!IsDraggingTabStrip(browser())) {
    // Even when we try to simulate drag-n-drop, some CI node seems to fail
    // to enter drag-n-drop mode. In this case, we can't proceed to further test
    // so just return.
    return;
  }

  WaitUntil(base::BindLambdaForTesting(
      [&]() { return pressed_tab == GetTabAt(browser(), 1); }));

  EXPECT_TRUE(IsDraggingTabStrip(browser()));
  ReleaseMouse();
  GetTabStrip(browser())->StopAnimating();  // Drag-and-drop doesn't start when
                                            // animation is running.
  {
    // Regression test for https://github.com/brave/brave-browser/issues/28488
    // Check if the tab is positioned properly after drag-and-drop.
    auto* moved_tab = GetTabAt(browser(), 1);
    EXPECT_TRUE(GetBoundsInScreen(region_view, region_view->GetLocalBounds())
                    .Contains(GetBoundsInScreen(moved_tab,
                                                moved_tab->GetLocalBounds())));
  }
}

// Before we have our own interactive ui tests, we need to disable this test as
// it's flaky when running test suits.
#define MAYBE_DragTabToDetach DISABLED_DragTabToDetach

IN_PROC_BROWSER_TEST_F(VerticalTabStripDragAndDropBrowserTest,
                       MAYBE_DragTabToDetach) {
  // Pre-conditions ------------------------------------------------------------
  AppendTab(browser());

  // Drag a tab out of tab strip to create browser -----------------------------
  GetTabStrip(browser())->StopAnimating();  // Drag-and-drop doesn't start when
                                            // animation is running.
  PressTabAt(browser(), 0);
  gfx::Point point_out_of_tabstrip =
      GetCenterPointInScreen(GetTabAt(browser(), 0));
  point_out_of_tabstrip.set_x(point_out_of_tabstrip.x() +
                              2 * GetTabAt(browser(), 0)->width());
  MoveMouseTo(
      point_out_of_tabstrip, base::BindLambdaForTesting([&]() {
        // Creating new browser during drag-and-drop will create
        // a nested run loop. So we should do things within callback.
        int same_profile = 0;
        GlobalBrowserCollection::GetInstance()->ForEach(
            [&same_profile, this](BrowserWindowInterface* bwi) {
              if (bwi->GetProfile() == browser()->GetProfile()) {
                ++same_profile;
              }
              return true;
            });
        EXPECT_EQ(2, same_profile);
        auto* new_browser = GetLastActiveBrowserWindowInterfaceWithAnyProfile();
        auto* browser_view = BrowserView::GetBrowserViewForBrowser(new_browser);
        auto* tab = browser_view->horizontal_tab_strip_for_testing()->tab_at(0);
        ASSERT_TRUE(tab);
        // During the tab detaching, mouse should be over the dragged
        // tab.
        EXPECT_TRUE(tab->IsMouseHovered());
        EXPECT_TRUE(tab->dragging());
        ReleaseMouse();
        new_browser->GetWindow()->Close();
      }));
}

// Before we have our own interactive ui tests, we need to disable this test as
// it's flaky when running test suits.
#define MAYBE_DragURL DISABLED_DragURL

IN_PROC_BROWSER_TEST_F(VerticalTabStripDragAndDropBrowserTest, MAYBE_DragURL) {
  // Pre-conditions ------------------------------------------------------------
  auto convert_point_in_screen = [&](views::View* view,
                                     const gfx::Point& point) {
    auto point_in_screen = point;
    views::View::ConvertPointToScreen(view, &point_in_screen);
    return point_in_screen;
  };

  auto press_view = [&](views::View* view) {
    ASSERT_TRUE(ui_test_utils::SendMouseMoveSync(
        convert_point_in_screen(view, view->GetLocalBounds().CenterPoint())));
    ASSERT_TRUE(ui_test_utils::SendMouseEventsSync(ui_controls::LEFT,
                                                   ui_controls::DOWN));
  };

  auto drag_mouse_to_point_and_drop = [&](const gfx::Point& point_in_screen) {
    base::test::TestFuture<void> moved;
    ui_controls::SendMouseMoveNotifyWhenDone(
        point_in_screen.x(), point_in_screen.y(),
        base::BindLambdaForTesting([&]() {
          ui_controls::SendMouseEvents(ui_controls::LEFT, ui_controls::UP);
          moved.SetValue();
        }));

    ASSERT_TRUE(moved.Wait());
  };

  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("https://brave.com/")));

  // Test if dragging a URL on browser cause a crash. When this happens, the
  // browser root view could try inserting a new tab with the given URL.
  // https://github.com/brave/brave-browser/issues/28592
  auto* location_icon_view =
      browser_view()->GetLocationBarView()->location_icon_view();
  press_view(location_icon_view);

  auto position_to_drag_to =
      convert_point_in_screen(location_icon_view, location_icon_view->origin());
  position_to_drag_to.set_x(position_to_drag_to.x() - 3);
  drag_mouse_to_point_and_drop(
      position_to_drag_to);  // This shouldn't end up in a crash
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, Sanity) {
  // Make sure browser works with both vertical tab and scrollable tab strip
  // https://github.com/brave/brave-browser/issues/28877
  ToggleVerticalTabStrip();
  CreateBrowserWindow(BrowserWindowCreateParams(browser()->GetProfile(), true));
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, ToggleWithGroups) {
  // Deflake the test by setting TabGroupSyncService initialized.
  tab_groups::TabGroupSyncService* service =
      tab_groups::TabGroupSyncServiceFactory::GetForProfile(
          browser()->GetProfile());
  service->SetIsInitializedForTesting(true);

  // Make sure browser works with both vertical tab and scrollable tab strip
  // even with groups.
  // https://github.com/brave/brave-browser/issues/46615
  AddTabToNewGroup(browser(), 0);
  ToggleVerticalTabStrip();  // To vertical tab strip
  ToggleVerticalTabStrip();  // To horizontal tab strip
}

// Group header chips are sized and styled per orientation, so switching
// orientation must rebuild them as a change to the group's visuals would.
IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       GroupHeaderChipUpdatesOnToggle) {
  tab_groups::TabGroupSyncServiceFactory::GetForProfile(browser()->GetProfile())
      ->SetIsInitializedForTesting(true);

  const tab_groups::TabGroupId group = AddTabToNewGroup(browser(), 0);
  browser()->tab_strip_model()->ChangeTabGroupVisuals(
      group, tab_groups::TabGroupVisualData(
                 u"Hola", tab_groups::TabGroupColorId::kGreen));

  struct ChipState {
    gfx::Rect bounds;
    SkPath clip_path;
  };
  auto capture = [&]() {
    GetTabStrip(browser())->StopAnimating();
    views::test::RunScheduledLayout(browser_view());
    const views::View* chip =
        GetTabStrip(browser())->group_header(group)->title_chip_for_testing();
    return ChipState{chip->bounds(), chip->clip_path()};
  };
  auto capture_rebuilt = [&]() {
    GetTabStrip(browser())->group_header(group)->VisualsChanged();
    return capture();
  };
  auto expect_rebuilt = [&](const char* orientation) {
    SCOPED_TRACE(orientation);
    const ChipState toggled = capture();
    const ChipState rebuilt = capture_rebuilt();
    EXPECT_EQ(rebuilt.bounds, toggled.bounds);
    EXPECT_EQ(rebuilt.clip_path, toggled.clip_path);
  };

  const ChipState horizontal = capture_rebuilt();

  ToggleVerticalTabStrip();
  expect_rebuilt("vertical");
  EXPECT_NE(horizontal.bounds, capture().bounds);

  ToggleVerticalTabStrip();
  expect_rebuilt("horizontal");
  EXPECT_EQ(horizontal.bounds, capture().bounds);
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       TabsBelowViewportAreHidden) {
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  auto* model = browser()->tab_strip_model();
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Add tabs until the strip overflows the viewport by a few tab heights.
  while (brave_tab_container->GetMaxScrollOffsetForTesting() <
         3 * tabs::kVerticalTabHeight) {
    AppendTab(browser());
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
    InvalidateAndRunLayoutForVerticalTabStrip();
  }

  // Scroll to the top: the first tab is in the viewport, the last tab is
  // below it and must be hidden.
  brave_tab_container->SetScrollOffsetForTesting(0);
  InvalidateAndRunLayoutForVerticalTabStrip();
  EXPECT_TRUE(GetTabAt(browser(), 0)->GetVisible());
  EXPECT_FALSE(GetTabAt(browser(), model->count() - 1)->GetVisible());

  // Scroll to the bottom: visibility flips.
  brave_tab_container->SetScrollOffsetForTesting(
      brave_tab_container->GetMaxScrollOffsetForTesting());
  InvalidateAndRunLayoutForVerticalTabStrip();
  EXPECT_FALSE(GetTabAt(browser(), 0)->GetVisible());
  EXPECT_TRUE(GetTabAt(browser(), model->count() - 1)->GetVisible());
}

// BraveTabContainer::PaintChildren() paints slot views from the z-order cache
// owned by TabContainer. The cache must be refreshed by the paint when it
// is dirty, so an activation change has to be reflected in the paint order of
// the very next paint: the active tab is painted last, on top of the others.
IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       PaintOrderFollowsActiveTab) {
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  auto* tab_strip = browser_view()->horizontal_tab_strip_for_testing();
  auto* model = browser()->tab_strip_model();
  AppendTab(browser());
  AppendTab(browser());
  tab_strip->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  ASSERT_EQ(3, model->count());

  // Paints the container into a throwaway display list. This goes through
  // BraveTabContainer::PaintChildren() without waiting for a compositor frame.
  // The empty invalidation rect makes View::Paint() paint every view
  // unconditionally and skips its paint-root consistency DCHECKs, which would
  // fire because the container is not the root of this paint walk.
  auto paint = [&]() {
    auto list = base::MakeRefCounted<cc::DisplayItemList>();
    brave_tab_container->Paint(views::PaintInfo::CreateRootPaintInfo(
        ui::PaintContext(list.get(), 1.f, gfx::Rect(), false),
        brave_tab_container->size()));
  };
  auto topmost = [&]() -> views::View* {
    const auto& cache = brave_tab_container->GetZOrderCacheForTesting();
    return cache.empty() ? nullptr : cache.back().view();
  };

  model->ActivateTabAt(0);
  tab_strip->StopAnimating();
  paint();
  EXPECT_EQ(3u, brave_tab_container->GetZOrderCacheForTesting().size());
  EXPECT_EQ(static_cast<views::View*>(GetTabAt(browser(), 0)), topmost());

  // Activating another tab marks the cache dirty. The next paint must rebuild
  // it so the new active tab is painted on top.
  model->ActivateTabAt(2);
  tab_strip->StopAnimating();
  paint();
  EXPECT_EQ(static_cast<views::View*>(GetTabAt(browser(), 2)), topmost());
}

// A scroll of a settled strip takes a fast path (BraveTabContainer::
// ScrollByDelta) that shifts the existing ideal bounds instead of running the
// full layout. Its result must be indistinguishable from a full layout at the
// same offset: bounds, visibility and clip paths of every slot view.
IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       ScrollFastPathMatchesFullLayout) {
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  auto* tab_strip = browser_view()->horizontal_tab_strip_for_testing();
  auto* model = browser()->tab_strip_model();

  // Initialize the sync service before a group exists. Otherwise its deferred
  // init can run during QuitBrowsers() and CHECK on the closed browser.
  auto* tab_groups_service =
      tab_groups::TabGroupSyncServiceFactory::GetForProfile(
          browser()->GetProfile());
  ASSERT_TRUE(tab_groups_service);
  tab_groups_service->SetIsInitializedForTesting(true);

  // A pinned tab gives the unpinned tabs a clip path that depends on their
  // position, and a group adds header views that scroll along with the tabs.
  model->SetTabPinned(0, true);
  tab_strip->StopAnimating();
  while (brave_tab_container->GetMaxScrollOffsetForTesting() <
         4 * tabs::kVerticalTabHeight) {
    AppendTab(browser());
    tab_strip->StopAnimating();
    InvalidateAndRunLayoutForVerticalTabStrip();
  }
  const tab_groups::TabGroupId group = AddTabToNewGroup(browser(), 2);
  AddTabToExistingGroup(browser(), 3, group);
  tab_strip->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  TabGroupHeader* header = tab_strip->group_header(group);
  ASSERT_TRUE(header);

  struct SlotState {
    gfx::Rect bounds;
    bool visible = false;
    SkPath clip_path;
  };
  auto capture = [&]() {
    std::vector<SlotState> states;
    for (int i = 0; i < model->count(); ++i) {
      Tab* tab = GetTabAt(browser(), i);
      states.push_back({tab->bounds(), tab->GetVisible(), tab->clip_path()});
    }
    states.push_back(
        {header->bounds(), header->GetVisible(), header->clip_path()});
    return states;
  };

  // Settle the strip so that the first scroll below takes the fast path.
  brave_tab_container->CompleteAnimationAndLayout();

  const int max_offset = brave_tab_container->GetMaxScrollOffsetForTesting();
  ASSERT_GT(max_offset, 0);
  for (int offset : {max_offset / 2, max_offset, 0}) {
    SCOPED_TRACE(testing::Message() << "offset " << offset);

    // Preconditions of ScrollByDelta(): without them the scroll would fall
    // back to the full layout and this test would compare it with itself.
    ASSERT_TRUE(brave_tab_container->last_layout_size_ ==
                brave_tab_container->size());
    ASSERT_FALSE(brave_tab_container->IsAnimating());

    brave_tab_container->SetScrollOffsetForTesting(offset);
    const std::vector<SlotState> fast = capture();

    // Run the full layout at the same offset, which is exactly what
    // SetScrollOffset() did before the fast path existed, and compare.
    brave_tab_container->InvalidateIdealBounds();
    brave_tab_container->CompleteAnimationAndLayout();
    ASSERT_EQ(offset, brave_tab_container->GetScrollOffsetForTesting());
    const std::vector<SlotState> full = capture();

    ASSERT_EQ(fast.size(), full.size());
    for (size_t i = 0; i < fast.size(); ++i) {
      SCOPED_TRACE(testing::Message() << "slot " << i);
      EXPECT_EQ(fast[i].bounds, full[i].bounds);
      EXPECT_EQ(fast[i].visible, full[i].visible);
      EXPECT_TRUE(fast[i].clip_path == full[i].clip_path);
    }
  }
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, ScrollOffset) {
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  auto* model = browser()->tab_strip_model();
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Pre-condition: With only one tab, max scroll offset should be 0
  ASSERT_EQ(1, model->count());
  EXPECT_EQ(0, brave_tab_container->GetMaxScrollOffset());

  // Adding tabs until they hit the height of the tab strip. When they exceed
  // the height, max scroll offset should be greater than 0.
  while (brave_tab_container->GetMaxScrollOffset() <= 0) {
    AppendTab(browser());
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  }

  // ## Basic test -------------------------------------------------------------
  // Max scroll offset should be the total height of unpinned tabs minus the
  // height of the container.
  auto unpinned_tabs_total_height = [](int unpinned_tab_count) {
    return unpinned_tab_count *
               (tabs::kVerticalTabHeight + tabs::kVerticalTabsSpacing) -
           tabs::kVerticalTabsSpacing +
           2 * tabs::kMarginForVerticalTabContainers;
  };

  auto available_height = [&]() {
    return brave_tab_container->height() -
           brave_tab_container->GetPinnedTabsAreaBottom();
  };
  EXPECT_EQ(unpinned_tabs_total_height(model->count()) - available_height(),
            brave_tab_container->GetMaxScrollOffset());

  // When adding foreground tabs, the current scroll offset should be updated
  // so that the new active tab is visible.
  EXPECT_EQ(brave_tab_container->scroll_offset_,
            brave_tab_container->GetMaxScrollOffset());

  // ## Pinning a tab test -----------------------------------------------------
  // Add a few more tabs for further testing
  while (brave_tab_container->GetMaxScrollOffset() <
         5 * tabs::kVerticalTabHeight) {
    AppendTab(browser());
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
    InvalidateAndRunLayoutForVerticalTabStrip();
  }
  // Make sure that the container has a reasonable height.
  ASSERT_GT(brave_tab_container->height(), 40);

  // When pin a tab from the last, pinned tabs area should be updated.
  const int max_scroll_offset_before_pinning =
      brave_tab_container->GetMaxScrollOffset();
  int scroll_offset_before_pinning = brave_tab_container->scroll_offset_;
  ASSERT_EQ(max_scroll_offset_before_pinning, scroll_offset_before_pinning)
      << "As we added active tabs at the end, the scroll offset should be "
         "equal to the max scroll offset";

  model->SetTabPinned(model->count() - 1, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  ASSERT_EQ(1, model->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(brave_tab_container->GetPinnedTabsAreaBottom(),
            tabs::kVerticalTabHeight +
                2 * tabs::kMarginForVerticalTabContainers +
                tabs::kPinnedUnpinnedSeparatorHeight);

  // Also max scroll offset should be updated.
  EXPECT_EQ(max_scroll_offset_before_pinning - tabs::kVerticalTabHeight -
                tabs::kVerticalTabsSpacing +
                brave_tab_container->GetPinnedTabsAreaBottom(),
            brave_tab_container->GetMaxScrollOffset());
  EXPECT_EQ(unpinned_tabs_total_height(model->count() -
                                       model->IndexOfFirstNonPinnedTab()) -
                available_height(),
            brave_tab_container->GetMaxScrollOffset());

  // Pin the last tab again, so that the max scroll offset could be smaller
  scroll_offset_before_pinning = brave_tab_container->scroll_offset_;
  model->SetTabPinned(model->count() - 1, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Then, current scroll offset should be clamped to the max scroll offset.
  EXPECT_GT(scroll_offset_before_pinning, brave_tab_container->scroll_offset_);
  EXPECT_EQ(brave_tab_container->scroll_offset_,
            brave_tab_container->GetMaxScrollOffset());

  // ## Unpin the tab
  model->SetTabPinned(0, false);
  model->SetTabPinned(0, false);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  ASSERT_EQ(0, brave_tab_container->GetPinnedTabsAreaBottom());

  // Max scroll offset should be restored after unpinning
  EXPECT_EQ(max_scroll_offset_before_pinning,
            brave_tab_container->GetMaxScrollOffset());
  EXPECT_EQ(unpinned_tabs_total_height(model->count()) - available_height(),
            brave_tab_container->GetMaxScrollOffset());

  // ## Removing a tab
  // Scroll offset should be updated
  int scroll_offset_before_removing = brave_tab_container->scroll_offset_;
  model->SelectLastTab();
  model->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  ASSERT_EQ(model->GetIndexOfWebContents(model->GetActiveWebContents()),
            model->count() - 1);

  // Max scroll offset should be updated
  EXPECT_EQ(unpinned_tabs_total_height(model->count()) - available_height(),
            brave_tab_container->GetMaxScrollOffset());
  // also the current scroll offset should be clamped to the max scroll offset.
  EXPECT_GT(scroll_offset_before_removing, brave_tab_container->scroll_offset_);
  EXPECT_EQ(brave_tab_container->scroll_offset_,
            brave_tab_container->GetMaxScrollOffset());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       ScrollOffsetKeptWhenTogglingExpandedState) {
  // https://github.com/brave/brave-browser/issues/52270
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  // Add tabs until the tab strip overflows enough to scroll by a few tabs.
  while (brave_tab_container->GetMaxScrollOffsetForTesting() <
         2 * tabs::kVerticalTabHeight) {
    AppendTab(browser());
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
    InvalidateAndRunLayoutForVerticalTabStrip();
  }

  // Scroll to the middle of the tab strip.
  const int scroll_offset =
      brave_tab_container->GetMaxScrollOffsetForTesting() / 2;
  ASSERT_GT(scroll_offset, 0);
  brave_tab_container->SetScrollOffsetForTesting(scroll_offset);
  ASSERT_EQ(scroll_offset, brave_tab_container->GetScrollOffsetForTesting());

  // Collapsing the tab strip shouldn't reset the scroll offset. Note that
  // collapsing only changes the tab strip width, so the max scroll offset
  // stays the same and no clamping should happen.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  EXPECT_EQ(scroll_offset, brave_tab_container->GetScrollOffsetForTesting());

  // Expanding the tab strip shouldn't reset the scroll offset either.
  prefs->SetBoolean(prefs::kVerticalTabsCollapsed, false);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();
  InvalidateAndRunLayoutForVerticalTabStrip();
  EXPECT_EQ(scroll_offset, brave_tab_container->GetScrollOffsetForTesting());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, ClipPathOnScrollOffset) {
  // https://github.com/brave/brave-browser/issues/51734
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  auto* model = browser()->tab_strip_model();
  model->SetTabPinned(0, true);

  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Add enough tabs to make the tab strip scrollable
  while (brave_tab_container->GetMaxScrollOffset() <=
         5 * tabs::kVerticalTabHeight) {
    AppendTab(browser());
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

    InvalidateAndRunLayoutForVerticalTabStrip();
  }
  const int container_height = brave_tab_container->height();
  ASSERT_GT(container_height, 40);

  const int pinned_tabs_area_bottom =
      brave_tab_container->GetPinnedTabsAreaBottom();

  ASSERT_GT(pinned_tabs_area_bottom, 0);
  ASSERT_NE(brave_tab_container->scroll_offset_, 0);

  // Set scroll offset to 0 (top)
  brave_tab_container->SetScrollOffset(0);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Verify that UpdateClipPathForSlotViews() was called by checking clip paths
  // All unpinned tabs should have clip path set when pinned tabs exist
  // The clip path should match the visible area bounds
  gfx::Rect expected_clip_bounds_in_container(
      0, pinned_tabs_area_bottom, brave_tab_container->width(),
      container_height - pinned_tabs_area_bottom);

  for (int i = 0; i < model->count(); ++i) {
    Tab* tab = GetTabAt(browser(), i);
    if (tab->data().pinned) {
      // Pinned tabs should not have clip path
      EXPECT_TRUE(tab->clip_path().isEmpty())
          << "Pinned tab at index " << i << " should not have clip path";
      continue;
    }

    // Unpinned tabs should have clip path set (when pinned tabs exist)
    // The clip path should match the visible area bounds in tab's coordinate
    // system
    EXPECT_FALSE(tab->clip_path().isEmpty())
        << "Unpinned tab at index " << i << " should have clip path";

    // Verify the clip path bounds match the expected visible area
    SkRect clip_bounds_sk = tab->clip_path().computeTightBounds();
    gfx::RectF clip_bounds_in_tab_f = gfx::SkRectToRectF(clip_bounds_sk);
    gfx::Rect clip_bounds_in_tab = gfx::ToEnclosingRect(clip_bounds_in_tab_f);

    // Convert expected clip bounds from container to tab coordinate system
    gfx::Rect expected_clip_bounds_in_tab = views::View::ConvertRectToTarget(
        brave_tab_container, tab, expected_clip_bounds_in_container);

    // The clip path bounds should match the expected bounds
    EXPECT_EQ(clip_bounds_in_tab, expected_clip_bounds_in_tab)
        << "Unpinned tab at index " << i << " should have clip path";
  }

  // Set scroll offset to maximum (bottom)
  const int max_offset = brave_tab_container->GetMaxScrollOffset();
  brave_tab_container->SetScrollOffset(max_offset);
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Verify clip paths are updated after scrolling to bottom
  // The clip path should still match the visible area bounds
  for (int i = 0; i < model->count(); ++i) {
    Tab* tab = GetTabAt(browser(), i);
    if (tab->data().pinned) {
      // Pinned tabs should not have clip path
      EXPECT_TRUE(tab->clip_path().isEmpty())
          << "Pinned tab at index " << i << " should not have clip path";
      continue;
    }

    // Unpinned tabs should have clip path set (when pinned tabs exist)
    EXPECT_FALSE(tab->clip_path().isEmpty())
        << "Unpinned tab at index " << i << " should have clip path";

    // Verify the clip path bounds match the expected visible area
    SkRect clip_bounds_sk = tab->clip_path().computeTightBounds();
    gfx::RectF clip_bounds_in_tab_f = gfx::SkRectToRectF(clip_bounds_sk);
    gfx::Rect clip_bounds_in_tab = gfx::ToEnclosingRect(clip_bounds_in_tab_f);

    // Convert expected clip bounds from container to tab coordinate system
    gfx::Rect expected_clip_bounds_in_tab = views::View::ConvertRectToTarget(
        brave_tab_container, tab, expected_clip_bounds_in_container);

    // The clip path bounds should match the expected bounds
    EXPECT_EQ(clip_bounds_in_tab, expected_clip_bounds_in_tab)
        << "Unpinned tab at index " << i << " should have clip path";
  }
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest,
                       GetMaxScrollOffsetWithGroups) {
  // Test GetMaxScrollOffset with tab groups
  ToggleVerticalTabStrip();

  auto* brave_tab_container = views::AsViewClass<BraveTabContainer>(
      views::AsViewClass<BraveTabStrip>(
          browser_view()->horizontal_tab_strip_for_testing())
          ->GetTabContainerForTesting());
  ASSERT_TRUE(brave_tab_container);

  // Deflake the test by setting TabGroupSyncService initialized.
  tab_groups::TabGroupSyncService* service =
      tab_groups::TabGroupSyncServiceFactory::GetForProfile(
          browser()->GetProfile());
  service->SetIsInitializedForTesting(true);

  auto* model = browser()->tab_strip_model();
  browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

  // Create enough tabs to make the tab strip scrollable
  while (brave_tab_container->GetMaxScrollOffset() <=
         5 * tabs::kVerticalTabHeight) {
    AppendTab(browser());
    browser_view()->horizontal_tab_strip_for_testing()->StopAnimating();

    InvalidateAndRunLayoutForVerticalTabStrip();
  }

  int last_max_scroll_offset = brave_tab_container->GetMaxScrollOffset();
  tab_groups::TabGroupId group1 =
      AddTabToNewGroup(browser(), model->count() - 1);
  EXPECT_GT(brave_tab_container->GetMaxScrollOffset(), last_max_scroll_offset)
      << "When adding a tab to a group, max scroll offset should increase, as "
         "group header should be visible";
  last_max_scroll_offset = brave_tab_container->GetMaxScrollOffset();

  // Collapse the group
  browser_view()
      ->horizontal_tab_strip_for_testing()
      ->controller()
      ->ToggleTabGroupCollapsedState(group1);
  ASSERT_TRUE(browser_view()
                  ->horizontal_tab_strip_for_testing()
                  ->controller()
                  ->IsGroupCollapsed(group1));

  EXPECT_EQ(brave_tab_container->GetMaxScrollOffset(),
            last_max_scroll_offset - tabs::kVerticalTabHeight -
                tabs::kVerticalTabsSpacing)
      << "When collapsing a group, max scroll offset should decrease, by the "
         "height of the contained tabs and spacing";

  // Even though all tabs in the group are invisible, the group should be
  // considered as the last visible slot view.
  // https://github.com/brave/brave-browser/issues/51635#issuecomment-3702630411
  EXPECT_EQ(brave_tab_container->FindVisibleUnpinnedSlotViews()
                .second->GetTabSlotViewType(),
            TabSlotView::ViewType::kTabGroupHeader);
}

// * Non-type argument of 'float' or 'double' for template is unsupported
// * Passing template as argument of IN_PROC_BROWSER_TEST_F is not working
// > thus, use macro instead.
#define VERTICAL_TAB_STRIP_DPI_TEST(RATIO, DPI)                              \
  class DPI##VerticalTabStripBrowserTest                                     \
      : public VerticalTabStripBrowserTest {                                 \
   public:                                                                   \
    void SetUp() override {                                                  \
      base::CommandLine::ForCurrentProcess()->AppendSwitchASCII(             \
          "force-device-scale-factor", base::NumberToString(RATIO));         \
      VerticalTabStripBrowserTest::SetUp();                                  \
    }                                                                        \
    void SetUpOnMainThread() override {                                      \
      VerticalTabStripBrowserTest::SetUpOnMainThread();                      \
      /* Start up with vertical tab enabled - there shouldn't be crash */    \
      ToggleVerticalTabStrip();                                              \
    }                                                                        \
  };                                                                         \
                                                                             \
  IN_PROC_BROWSER_TEST_F(DPI##VerticalTabStripBrowserTest, DPI) {            \
    /* Manipulate size and state */                                          \
    auto* prefs = browser()->GetProfile()->GetOriginalProfile()->GetPrefs(); \
    browser_view()->Maximize();                                              \
    prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);                  \
    prefs->SetBoolean(prefs::kVerticalTabsCollapsed, false);                 \
    prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);                  \
                                                                             \
    browser_view()->Restore();                                               \
    prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);                  \
    prefs->SetBoolean(prefs::kVerticalTabsCollapsed, false);                 \
    prefs->SetBoolean(prefs::kVerticalTabsCollapsed, true);                  \
                                                                             \
    /* Get back to horizontal tab strip - there shouldn't be crash */        \
    ToggleVerticalTabStrip();                                                \
  }

// Available DPIs on Windows
VERTICAL_TAB_STRIP_DPI_TEST(1.00f, Dpi100)
VERTICAL_TAB_STRIP_DPI_TEST(1.25f, Dpi125)
VERTICAL_TAB_STRIP_DPI_TEST(1.50f, Dpi150)
VERTICAL_TAB_STRIP_DPI_TEST(1.75f, Dpi175)
VERTICAL_TAB_STRIP_DPI_TEST(2.00f, Dpi200)
VERTICAL_TAB_STRIP_DPI_TEST(2.25f, Dpi225)
VERTICAL_TAB_STRIP_DPI_TEST(2.50f, Dpi250)
VERTICAL_TAB_STRIP_DPI_TEST(3.00f, Dpi300)
VERTICAL_TAB_STRIP_DPI_TEST(3.50f, Dpi350)

#undef VERTICAL_TAB_STRIP_DPI_TEST

class VerticalTabStripSwitchTest : public VerticalTabStripBrowserTest {
 public:
  using VerticalTabStripBrowserTest::VerticalTabStripBrowserTest;
  ~VerticalTabStripSwitchTest() override = default;

  // VerticalTabStripBrowserTest:
  void SetUp() override {
    base::CommandLine::ForCurrentProcess()->AppendSwitch(
        tabs::switches::kDisableVerticalTabsSwitch);
    VerticalTabStripBrowserTest::SetUp();
  }
};

IN_PROC_BROWSER_TEST_F(VerticalTabStripSwitchTest, DisableSwitch) {
  EXPECT_FALSE(
      VerticalTabController::From(browser())->SupportsBraveVerticalTabs());

  EXPECT_FALSE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  // Even when we toggle on the tab strip, this state should persist.
  ToggleVerticalTabStrip();
  EXPECT_FALSE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
}

class VerticalTabStripMigrationSwitchTest : public VerticalTabStripBrowserTest {
 public:
  using VerticalTabStripBrowserTest::VerticalTabStripBrowserTest;
  ~VerticalTabStripMigrationSwitchTest() override = default;

  // VerticalTabStripBrowserTest:
  void SetUp() override {
    base::CommandLine::ForCurrentProcess()->AppendSwitchASCII(
        tabs::switches::kVerticalTabMigrationSwitch,
        tabs::switches::kVerticalTabMigrationForceUpstreamValue);
    VerticalTabStripBrowserTest::SetUp();
  }
};

// Regression/smoke test for the `--vertical-tab-migration=force-upstream`
// dev/QA switch (see docs/chrome/browser/ui/tabs/vertical_tab_migration.md
// §8): verifies startup doesn't crash when the switch forces
// prefs::kVerticalTabsEnabled on before the browser window is created, and
// that Brave's vertical tabs correctly yield to upstream as a result.
IN_PROC_BROWSER_TEST_F(VerticalTabStripMigrationSwitchTest,
                       ForceUpstreamNoCrashOnStartup) {
  ASSERT_TRUE(browser());
  EXPECT_TRUE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      prefs::kVerticalTabsEnabled));
  EXPECT_FALSE(
      VerticalTabController::From(browser())->SupportsBraveVerticalTabs());
}

class VerticalTabStripScrollBarFlagTest : public VerticalTabStripBrowserTest {
 public:
  VerticalTabStripScrollBarFlagTest()
      : feature_list_(tabs::kBraveVerticalTabScrollBar) {}

  ~VerticalTabStripScrollBarFlagTest() override = default;

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(VerticalTabStripScrollBarFlagTest, MigrationTest) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* pref = prefs->FindPreference(prefs::kVerticalTabsShowScrollbar);
  ASSERT_TRUE(pref);

  // Check if pref is set to true when user turned on the feature flag.
  EXPECT_FALSE(pref->IsDefaultValue());
  EXPECT_TRUE(prefs->GetBoolean(prefs::kVerticalTabsShowScrollbar));
}

class VerticalTabStripHideCompletelyTest : public VerticalTabStripBrowserTest {
 public:
  VerticalTabStripHideCompletelyTest()
      : feature_list_(tabs::kBraveVerticalTabHideCompletely) {}

  ~VerticalTabStripHideCompletelyTest() override = default;

  void SetHideCompletelyWhenCollapsed(bool hide) {
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        prefs::kVerticalTabsHideCompletelyWhenCollapsed, hide);
  }

  void SetUpOnMainThread() override {
    VerticalTabStripBrowserTest::SetUpOnMainThread();

    SetHideCompletelyWhenCollapsed(true);
  }

  ui::MouseEvent GetDummyEvent() {
    return ui::MouseEvent(ui::EventType::kMouseMoved, gfx::PointF(),
                          gfx::PointF(), base::TimeTicks::Now(), 0, 0);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
  display::test::TestScreen screen{/*create_display=*/true,
                                   /*register_screen=*/true};
};

IN_PROC_BROWSER_TEST_F(VerticalTabStripHideCompletelyTest, GetMinimumWidth) {
  // Given vertical tab strip is enabled and collapsed with the flag is on
  ToggleVerticalTabStrip();
  auto* container_view =
      browser_view()->vertical_tab_strip_container_view_.get();
  ASSERT_TRUE(container_view);

  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);

  region_view->ToggleState();
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kCollapsed,
            region_view->state());

  // The minimum width of the region view should be 0px as it's hidden
  // completely when collapsed.
  EXPECT_EQ(0, region_view->GetMinimumSize().width());

  // When the preference is disabled, the minimum width should be back to
  // 41px(w/o rounded corners) or 40px(with rounded corners) -- the separator
  // thickness is only reserved when the separator is drawn. See
  // BraveVerticalTabStripRegionView::UpdateBorder().
  SetHideCompletelyWhenCollapsed(false);

  // As rounded corners is on by default minimum size is 40px.
  EXPECT_EQ(40, region_view->GetMinimumSize().width());

  // 41px w/o rounded corners.
  browser()->GetProfile()->GetPrefs()->SetBoolean(kWebViewRoundedCorners,
                                                  false);
  EXPECT_EQ(41, region_view->GetMinimumSize().width());

  region_view->ToggleState();
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());

  // When expanded, minimum size should not be affected when the hide
  // completely option changes.
  const auto minimum_size_no_collapsed = region_view->GetMinimumSize().width();
  SetHideCompletelyWhenCollapsed(true);
  EXPECT_EQ(minimum_size_no_collapsed, region_view->GetMinimumSize().width());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripHideCompletelyTest, ShouldBeInvisible) {
  ToggleVerticalTabStrip();

  const gfx::AnimationTestApi::RenderModeResetter render_mode_resetter =
      gfx::AnimationTestApi::SetRichAnimationRenderMode(
          gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);

  auto* container_view =
      browser_view()->vertical_tab_strip_container_view_.get();
  ASSERT_TRUE(container_view);

  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);

  region_view->ToggleState();
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kCollapsed,
            region_view->state());

  // When collapsed, it should be invisible.
  EXPECT_FALSE(region_view->GetVisible());

  const bool rounded_corners =
      BraveBrowserView::ShouldUseBraveWebViewRoundedCornersForContents(
          browser());
  // Check contents container doesn't have insets for frame border.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return browser_view()->contents_container()->x() ==
           (rounded_corners ? 4 : 0);
  }));

  region_view->ToggleState();
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());

  // When expanded, it should get visible again.
  EXPECT_TRUE(region_view->GetVisible());

  // When we turn off the preference, it should be visible even when collapsed.
  region_view->ToggleState();
  ASSERT_EQ(BraveVerticalTabStripRegionView::State::kCollapsed,
            region_view->state());
  ASSERT_FALSE(region_view->GetVisible());
  SetHideCompletelyWhenCollapsed(false);
  EXPECT_TRUE(region_view->GetVisible());
}

IN_PROC_BROWSER_TEST_F(VerticalTabStripHideCompletelyTest,
                       ShowVerticalTabOnMouseOverTest) {
  auto scoped_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);

  ToggleVerticalTabStrip();

  auto* container_view =
      browser_view()->vertical_tab_strip_container_view_.get();
  ASSERT_TRUE(container_view);

  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);

  // Collapse the region view so it's hidden completely.
  SetHideCompletelyWhenCollapsed(true);
  region_view->ToggleState();
  EXPECT_EQ(BraveVerticalTabStripRegionView::State::kCollapsed,
            region_view->state());
  EXPECT_FALSE(region_view->GetVisible());
  EXPECT_FALSE(region_view->GetVisible());

  auto contents_area_view_rect =
      browser_view()->GetBoundingBoxInScreenForMouseOverHandling();
  EXPECT_EQ(browser_view()->width(), contents_area_view_rect.width());

  // Check region view is not visible.
  EXPECT_FALSE(region_view->GetVisible());

  auto* screen = display::Screen::Get();

  // Set mouse position inside hot corner area to check region view is shown
  // with that mouse position.
  gfx::Point mouse_position = contents_area_view_rect.origin();
  mouse_position.Offset(2, 2);
  screen->SetCursorScreenPointForTesting(mouse_position);
  browser_view()->HandleBrowserWindowMouseEvent(GetDummyEvent());
  EXPECT_TRUE(region_view->GetVisible());

  // Completely hide again to test mouse position outside hot corner area.
  region_view->ToggleState();
  EXPECT_EQ(BraveVerticalTabStripRegionView::State::kExpanded,
            region_view->state());
  EXPECT_TRUE(region_view->GetVisible());

  region_view->ToggleState();
  EXPECT_EQ(BraveVerticalTabStripRegionView::State::kCollapsed,
            region_view->state());
  EXPECT_FALSE(region_view->GetVisible());

  // Set mouse position outside of hot corner area to check region view is not
  // shown with that mouse position.
  mouse_position = contents_area_view_rect.origin();
  mouse_position.Offset(10, 2);
  screen->SetCursorScreenPointForTesting(mouse_position);
  browser_view()->HandleBrowserWindowMouseEvent(GetDummyEvent());
  EXPECT_FALSE(region_view->GetVisible());
}

// Verifies that the vertical tab strip host view and the web contents are
// positioned correctly in RTL mode for both "tab on left" and "tab on right"
// user preferences. The layout flips the pref into a leading-edge boolean in
// stored coordinates (IsVerticalTabStripLeading), so the user's visual intent
// is preserved regardless of locale directionality.
IN_PROC_BROWSER_TEST_F(VerticalTabStripBrowserTest, VerticalTabLayoutInRTL) {
  ToggleVerticalTabStrip();
  ASSERT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());

  // Disable rounded corners as vertical tab is 1px-off when it's on right-side.
  // This could make this test flaky.
  // https://github.com/brave/brave-browser/issues/53498
  browser()->GetProfile()->GetPrefs()->SetBoolean(kWebViewRoundedCorners,
                                                  false);

  auto* container_view =
      browser_view()->vertical_tab_strip_container_view_.get();
  ASSERT_TRUE(container_view);
  auto* region_view = container_view->vertical_tab_strip_region_view();
  ASSERT_TRUE(region_view);

  auto* host_view = browser_view()->vertical_tab_strip_host_view_.get();
  ASSERT_TRUE(host_view);
  auto* contents = browser_view()->contents_container();
  ASSERT_TRUE(contents);

  auto* prefs = browser()->GetProfile()->GetPrefs();

  // Trigger RTL layout.
  base::i18n::ScopedRTLForTesting scoped_rtl(/*rtl=*/true);
  browser_view()->InvalidateLayout();
  RunScheduledLayouts();

  // --- Tab strip on left (default, kVerticalTabsOnRight = false) ---
  ASSERT_FALSE(VerticalTabController::From(browser())->IsVerticalTabOnRight());

  // GetMirroredBounds() returns the visually-rendered position within the
  // browser view. With the RTL layout fix, tab strip should still appear on
  // the left and contents to its right, matching the user's preference.
  EXPECT_LE(host_view->GetMirroredBounds().right(),
            contents->GetMirroredBounds().x());

  gfx::Rect vertical_tab_bounds;
  // The embedded view should now be on the left in screen coordinates.
  vertical_tab_bounds = container_view->GetBoundsInScreen();
  const gfx::Rect contents_bounds_in_screen = contents->GetBoundsInScreen();
  EXPECT_LE(vertical_tab_bounds.right(), contents_bounds_in_screen.x());

  // --- Tab strip on right (kVerticalTabsOnRight = true) ---
  prefs->SetBoolean(prefs::kVerticalTabsOnRight, true);
  ASSERT_TRUE(VerticalTabController::From(browser())->IsVerticalTabOnRight());

  // Put sidebar on left to make vertical alone on right-side.
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);
  browser_view()->InvalidateLayout();
  RunScheduledLayouts();

  // Tab strip should appear on the right, contents to its left.
  EXPECT_LE(contents->GetMirroredBounds().right(),
            host_view->GetMirroredBounds().x());

  gfx::Rect vertical_tab_bounds_right;
  // The embedded view should now be on the left in screen coordinates.
  vertical_tab_bounds_right = container_view->GetBoundsInScreen();
  const gfx::Rect contents_bounds_right = contents->GetBoundsInScreen();
  EXPECT_LE(contents_bounds_right.right(), vertical_tab_bounds_right.x());
}

// Tests for Chromium's upstream vertical tabs, which are forced via the
// migration switch.
class UpstreamVerticalTabsTest : public InProcessBrowserTest {
 public:
  // InProcessBrowserTest:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();

    base::CommandLine::ForCurrentProcess()->AppendSwitchASCII(
        tabs::switches::kVerticalTabMigrationSwitch,
        tabs::switches::kVerticalTabMigrationForceUpstreamValue);

    scoped_animation_ = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  }

  VerticalTabStripRegionView* region_view() {
    return BrowserView::GetBrowserViewForBrowser(browser())
        ->vertical_tab_strip_region_view_for_testing();
  }

  tabs::VerticalTabStripStateController* state_controller() {
    return tabs::VerticalTabStripStateController::From(browser());
  }

  void SetHideCompletelyWhenCollapsed(bool hide) {
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        prefs::kVerticalTabsHideCompletelyWhenCollapsed, hide);
  }

  void RequestCollapseAndLayout(bool collapse) {
    state_controller()->RequestCollapse(collapse);
    views::test::RunScheduledLayout(
        BrowserView::GetBrowserViewForBrowser(browser()));
  }

  std::unique_ptr<base::AutoReset<gfx::Animation::RichAnimationRenderMode>>
      scoped_animation_;
};

// Regression test: When Chromium's upstream vertical tabs are active,
// TabStrip::Initialize() is never called so tab_container_ remains null.
// BraveTabStrip::UpdateOrientation() was crashing by accessing the null
// tab_container_ via SetAvailableWidthCallback() during startup.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsTest, NoCrashOnStartup) {
  // Simulate the user choosing "Side" in Tab strip position settings,
  // then opening a new window. Verifies no crash when kVerticalTabsEnabled is
  // set, since tab_container_ may be null in that configuration.
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kVerticalTabsEnabled,
                                                  true);
  BrowserWindowInterface* new_browser = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(new_browser);
  EXPECT_EQ(1, new_browser->tab_strip_model()->count());
}

// The collapsed state is shared across windows by default, and kept per window
// when kVerticalTabsExpandedStatePerWindow is on.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsTest,
                       CollapsedStateSharedAcrossWindows) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  state_controller()->SetVerticalTabsEnabled(true);
  BrowserWindowInterface* new_browser = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(new_browser);
  auto* new_controller =
      tabs::VerticalTabStripStateController::From(new_browser);
  ASSERT_TRUE(new_controller);
  ASSERT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsExpandedStatePerWindow));
  ASSERT_FALSE(state_controller()->IsCollapsed());
  ASSERT_FALSE(new_controller->IsCollapsed());

  // Shared: collapsing in one window collapses the other.
  state_controller()->RequestCollapse(true);
  EXPECT_TRUE(state_controller()->IsCollapsed());
  EXPECT_TRUE(new_controller->IsCollapsed());

  // Expanding in the other window expands this one too.
  new_controller->RequestCollapse(false);
  EXPECT_FALSE(new_controller->IsCollapsed());
  EXPECT_FALSE(state_controller()->IsCollapsed());

  // Per window: states are independent.
  prefs->SetBoolean(prefs::kVerticalTabsExpandedStatePerWindow, true);
  state_controller()->RequestCollapse(true);
  EXPECT_TRUE(state_controller()->IsCollapsed());
  EXPECT_FALSE(new_controller->IsCollapsed());
}

// Hiding the toggle button hides upstream's collapse button and forces
// expand-on-hover.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsTest, ShowToggleButtonPref) {
  state_controller()->SetVerticalTabsEnabled(true);
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* collapse_button = region_view()->GetTopContainer()->GetCollapseButton();
  ASSERT_TRUE(collapse_button);

  EXPECT_TRUE(prefs->GetBoolean(prefs::kVerticalTabsShowToggleButton));
  EXPECT_TRUE(collapse_button->GetVisible());

  prefs->SetBoolean(prefs::kVerticalTabsShowToggleButton, false);
  EXPECT_FALSE(collapse_button->GetVisible());
  EXPECT_TRUE(state_controller()->IsExpandOnHoverEnabled());

  prefs->SetBoolean(prefs::kVerticalTabsShowToggleButton, true);
  EXPECT_TRUE(collapse_button->GetVisible());
}

// When "hide completely when collapsed" is on, the collapsed region view must
// be hidden (otherwise its overflowing descendants, e.g. favicons, would paint
// over the web contents) and must clip its descendants to its bounds so they
// don't show outside of the shrinking region.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsTest, HideCompletelyWhenCollapsed) {
  state_controller()->SetVerticalTabsEnabled(true);
  ASSERT_TRUE(state_controller()->ShouldDisplayVerticalTabs());
  auto* region = region_view();
  ASSERT_TRUE(region);
  ASSERT_TRUE(region->layer());

  // Without the setting, the collapsed strip is a visible, unclipped rail.
  SetHideCompletelyWhenCollapsed(false);
  RequestCollapseAndLayout(true);
  EXPECT_TRUE(region->GetVisible());
  EXPECT_GT(region->width(), 0);
  EXPECT_FALSE(region->layer()->GetMasksToBounds());

  // Turning the setting on while collapsed hides the region and clips children.
  SetHideCompletelyWhenCollapsed(true);
  views::test::RunScheduledLayout(
      BrowserView::GetBrowserViewForBrowser(browser()));
  EXPECT_FALSE(region->GetVisible());
  EXPECT_TRUE(region->layer()->GetMasksToBounds());

  // Expanding shows the region again; clipping stays on while the setting is
  // on.
  RequestCollapseAndLayout(false);
  EXPECT_TRUE(region->GetVisible());
  EXPECT_GT(region->width(), 0);
  EXPECT_TRUE(region->layer()->GetMasksToBounds());

  // Collapsing again hides the region.
  RequestCollapseAndLayout(true);
  EXPECT_FALSE(region->GetVisible());

  // Turning the setting off restores the visible, unclipped collapsed rail.
  SetHideCompletelyWhenCollapsed(false);
  views::test::RunScheduledLayout(
      BrowserView::GetBrowserViewForBrowser(browser()));
  EXPECT_TRUE(region->GetVisible());
  EXPECT_FALSE(region->layer()->GetMasksToBounds());
}

// The "show scroll bar" pref must be honored by upstream vertical tabs, and
// changes must apply immediately.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsTest, ShowScrollBarPref) {
  state_controller()->SetVerticalTabsEnabled(true);
  ASSERT_TRUE(state_controller()->ShouldDisplayVerticalTabs());
  auto* region = region_view();
  ASSERT_TRUE(region);

  // Finds the scroll views which use VerticalTabStripScrollBar.
  std::vector<views::ScrollView*> scroll_views;
  std::vector<views::View*> pending = {region};
  while (!pending.empty()) {
    views::View* view = pending.back();
    pending.pop_back();
    if (auto* scroll_view = views::AsViewClass<views::ScrollView>(view);
        scroll_view && views::IsViewClass<VerticalTabStripScrollBar>(
                           scroll_view->vertical_scroll_bar())) {
      scroll_views.push_back(scroll_view);
    }
    for (views::View* child : view->children()) {
      pending.push_back(child);
    }
  }
  ASSERT_FALSE(scroll_views.empty());

  auto* prefs = browser()->GetProfile()->GetPrefs();
  using Mode = views::ScrollView::ScrollBarMode;

  // Hidden by default.
  ASSERT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsShowScrollbar));
  for (auto* scroll_view : scroll_views) {
    EXPECT_EQ(Mode::kHiddenButEnabled, scroll_view->GetVerticalScrollBarMode());
  }

  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);
  for (auto* scroll_view : scroll_views) {
    EXPECT_EQ(Mode::kEnabled, scroll_view->GetVerticalScrollBarMode());
  }

  prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, false);
  for (auto* scroll_view : scroll_views) {
    EXPECT_EQ(Mode::kHiddenButEnabled, scroll_view->GetVerticalScrollBarMode());
  }
}

// The "Show title bar" pref is shared with upstream vertical tabs; it only
// reserves the window title bar area.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsTest, ShowTitleOnWindowPref) {
  state_controller()->SetVerticalTabsEnabled(true);
  ASSERT_TRUE(state_controller()->ShouldDisplayVerticalTabs());
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* vtc = VerticalTabController::From(browser());
  ASSERT_FALSE(vtc->ShouldShowBraveVerticalTabs());

  prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, true);
  EXPECT_TRUE(vtc->ShouldShowWindowTitleForVerticalTabs());
  EXPECT_TRUE(browser_view->ShouldShowWindowTitle());
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
  auto* widget = browser_view->GetWidget();
  auto* frame_view = browser_view->browser_widget()->GetFrameView();
  const int top_inset_with_title = frame_view->GetTopInset(false);
  EXPECT_GT(top_inset_with_title, 0);
  // The title bar area should be secured without resizing the window.
  views::test::RunScheduledLayout(widget);
  EXPECT_EQ(top_inset_with_title, widget->client_view()->y());
#endif

  prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, false);
  EXPECT_FALSE(vtc->ShouldShowWindowTitleForVerticalTabs());
  EXPECT_FALSE(browser_view->ShouldShowWindowTitle());
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
  EXPECT_LT(frame_view->GetTopInset(false), top_inset_with_title);
  views::test::RunScheduledLayout(widget);
  EXPECT_EQ(frame_view->GetTopInset(false), widget->client_view()->y());
#endif
#if BUILDFLAG(IS_MAC)
  EXPECT_EQ(frame_view->GetTopInset(false), 0);
#endif

  // Horizontal tabs never show the title area.
  prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, true);
  state_controller()->SetVerticalTabsEnabled(false);
  EXPECT_FALSE(vtc->ShouldShowWindowTitleForVerticalTabs());
}

// Tests for the "Left/Right" position setting of upstream vertical tabs.
class UpstreamVerticalTabsPositionTest : public UpstreamVerticalTabsTest {
 public:
  // The browser view is constructed differently (e.g. the child view order)
  // when upstream vertical tabs are forced, so the switch must be set before
  // the window is created.
  void SetUpCommandLine(base::CommandLine* command_line) override {
    UpstreamVerticalTabsTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(
        tabs::switches::kVerticalTabMigrationSwitch,
        tabs::switches::kVerticalTabMigrationForceUpstreamValue);
  }

  void SetUpOnMainThread() override {
    UpstreamVerticalTabsTest::SetUpOnMainThread();
    state_controller()->SetVerticalTabsEnabled(true);
    ASSERT_TRUE(state_controller()->ShouldDisplayVerticalTabs());
    state_controller()->RequestCollapse(false);
  }

  BraveBrowserView* brave_browser_view() {
    return BraveBrowserView::GetBrowserViewForBrowser(browser());
  }

  void SetOnRight(bool on_right) {
    browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kVerticalTabsOnRight,
                                                    on_right);
    LayoutNow();
  }

  void LayoutNow() {
    views::test::RunScheduledLayout(brave_browser_view());
    brave_browser_view()->DeprecatedLayoutImmediately();
  }

  void ExpectFloatingCornersAreOnTrailingSide(
      bool trailing,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    int count = 0;
    for (views::View* child : brave_browser_view()->children()) {
      auto* corner = views::AsViewClass<CustomFloatingCorner>(child);
      if (!corner) {
        continue;
      }
      ++count;
      const auto orientation = corner->orientation_for_testing();
      EXPECT_EQ(trailing,
                orientation == CornerOrientation::kTopTrailing ||
                    orientation == CornerOrientation::kBottomTrailing);
    }
    EXPECT_GT(count, 0);
  }
};

IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest, PositionFollowsPref) {
  auto* region = region_view();
  ASSERT_TRUE(region);

  SetOnRight(false);
  EXPECT_TRUE(region->IsVerticalTabStripLeading());
  EXPECT_EQ(0, region->bounds().x());

  SetOnRight(true);
  EXPECT_FALSE(region->IsVerticalTabStripLeading());
  EXPECT_EQ(brave_browser_view()->width(), region->bounds().right());
  EXPECT_GT(region->width(), 0);

  // Contents must sit beside the strip, not under it.
  auto* contents = brave_browser_view()->contents_container();
  EXPECT_LE(contents->bounds().right(), region->bounds().x());
  ExpectFloatingCornersAreOnTrailingSide(/*trailing=*/true);

  SetOnRight(false);
  EXPECT_TRUE(region->IsVerticalTabStripLeading());
  EXPECT_EQ(0, region->bounds().x());
  EXPECT_GE(contents->bounds().x(), region->bounds().right());
  ExpectFloatingCornersAreOnTrailingSide(/*trailing=*/false);
}

// With the window title bar shown, the strip sits below the title bar, so its
// top corner should be filled instead of following the window's rounded corner.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest,
                       TopCornerIsSquareWithWindowTitle) {
  auto* region = region_view();
  ASSERT_TRUE(region);
  auto* background = region->background()->AsA<CustomCornersBackground>();
  ASSERT_TRUE(background);
  auto* prefs = browser()->GetProfile()->GetPrefs();

  auto top_corner_type = [&](bool on_right) {
    return background
        ->GetCorners()[on_right ? CornerOrientation::kTopTrailing
                                : CornerOrientation::kTopLeading]
        .type;
  };

  for (const bool on_right : {false, true}) {
    SCOPED_TRACE(on_right ? "right" : "left");
    SetOnRight(on_right);

    prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, true);
    LayoutNow();
    EXPECT_EQ(CustomCornersBackground::CornerType::kSquare,
              top_corner_type(on_right));

    // The floating top corner should fill the corner between the strip and the
    // toolbar on the strip's content-facing side.
    CustomFloatingCorner* top_corner = nullptr;
    for (views::View* child : brave_browser_view()->children()) {
      auto* corner = views::AsViewClass<CustomFloatingCorner>(child);
      if (corner && (corner->orientation_for_testing() ==
                         CornerOrientation::kTopLeading ||
                     corner->orientation_for_testing() ==
                         CornerOrientation::kTopTrailing)) {
        top_corner = corner;
      }
    }
    ASSERT_TRUE(top_corner);
    EXPECT_TRUE(top_corner->GetVisible());
    EXPECT_FALSE(top_corner->bounds().IsEmpty());
    EXPECT_EQ(region->bounds().y(), top_corner->bounds().y());
    if (on_right) {
      EXPECT_LT(top_corner->bounds().x(), region->bounds().x());
    } else {
      EXPECT_GT(top_corner->bounds().right(), region->bounds().right());
    }

    prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, false);
    LayoutNow();
    // Without the title bar, the strip is at the window's top edge. Note that
    // a trailing strip below trailing caption buttons stays square.
    if (!on_right) {
      EXPECT_EQ(background->GetWindowCorner(/*upper=*/true).type,
                top_corner_type(on_right));
    }
  }
}

// When the strip on the right is expanded on hover, it floats over the toolbar.
// Its top container's buttons must stay clickable instead of being treated as
// the toolbar's draggable caption area. Note that with trailing caption buttons
// (e.g. Windows) the strip is placed below them, so the buttons may not overlap
// the toolbar; they must still not be caption area.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest,
                       ExpandedOnHoverButtonsOverToolbarAreClickable) {
  auto* region = region_view();
  ASSERT_TRUE(region);
  SetOnRight(true);
  state_controller()->SetExpandOnHoverEnabled(true);
  state_controller()->RequestCollapse(true);
  LayoutNow();
  const int collapsed_x = region->bounds().x();

  auto lock =
      region->GetExpandOnHoverLock(ExpandOnHoverLockType::kKeepExpanded);
  LayoutNow();
  // The strip grows over the toolbar without moving its trailing edge.
  ASSERT_LT(region->bounds().x(), collapsed_x);
  ASSERT_EQ(brave_browser_view()->width(), region->bounds().right());

  views::View* collapse_button = region->GetTopContainer()->GetCollapseButton();
  ASSERT_TRUE(collapse_button);
  ASSERT_TRUE(collapse_button->IsDrawn());

  gfx::Point point = collapse_button->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToWidget(collapse_button, &point);
  auto* frame_view = brave_browser_view()->browser_widget()->GetFrameView();
  EXPECT_NE(HTCAPTION, frame_view->NonClientHitTest(point));
}

IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest,
                       PositionIsFlippedInRTL) {
  base::i18n::ScopedRTLForTesting scoped_rtl(/*rtl=*/true);
  LayoutNow();
  auto* region = region_view();
  ASSERT_TRUE(region);

  // The pref names a physical side; in RTL layout coordinates are mirrored.
  SetOnRight(false);
  EXPECT_FALSE(region->IsVerticalTabStripLeading());
  SetOnRight(true);
  EXPECT_TRUE(region->IsVerticalTabStripLeading());
}

// The sidebar must be a prior sibling of the vertical tab strip so the strip
// is drawn over it.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest,
                       SidebarIsBelowVerticalTabStripInZOrder) {
  auto* sidebar = brave_browser_view()->sidebar_container_view();
  ASSERT_TRUE(sidebar);
  auto sidebar_index = brave_browser_view()->GetIndexOf(sidebar);
  auto region_index = brave_browser_view()->GetIndexOf(region_view());
  ASSERT_TRUE(sidebar_index);
  ASSERT_TRUE(region_index);
  EXPECT_LT(*sidebar_index, *region_index);
}

// When the sidebar is on the same side as the strip, the sidebar is placed
// next to the strip rather than overlapping it.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest,
                       SidebarNextToVerticalTabStripOnSameSide) {
  auto* sidebar = brave_browser_view()->sidebar_container_view();
  ASSERT_TRUE(sidebar);
  sidebar->SetSidebarShowOption(
      sidebar::SidebarService::ShowSidebarOption::kShowAlways);

  // Both on the right.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kSidePanelHorizontalAlignment, true);
  SetOnRight(true);
  ASSERT_TRUE(sidebar->IsSidebarVisible());
  EXPECT_LE(sidebar->bounds().right(), region_view()->bounds().x());

  // Both on the left.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kSidePanelHorizontalAlignment, false);
  SetOnRight(false);
  EXPECT_GE(sidebar->bounds().x(), region_view()->bounds().right());
}

// The upstream strip's reserved width is the region view's preferred width
// when every guard passes, and 0 once Brave's own vertical tabs take over.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest,
                       UpstreamVerticalTabStripWidth) {
  auto* region = region_view();
  ASSERT_TRUE(region);
  auto* layout = static_cast<BraveBrowserViewTabbedLayoutImpl*>(
      brave_browser_view()->GetBrowserViewLayoutForTesting());

  EXPECT_GT(region->GetPreferredSize().width(), 0);
  EXPECT_EQ(region->GetPreferredSize().width(),
            layout->GetUpstreamVerticalTabStripWidthForTesting());

  // Not vertical anymore: no width is reserved.
  state_controller()->SetVerticalTabsEnabled(false);
  EXPECT_EQ(0, layout->GetUpstreamVerticalTabStripWidthForTesting());
}

IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsPositionTest, HotCornerSide) {
  auto* view = brave_browser_view();
  const gfx::Rect bounds = view->GetBoundingBoxInScreenForMouseOverHandling();
  const gfx::PointF left_point(bounds.x() + 2, bounds.y() + 10);
  const gfx::PointF right_point(bounds.right() - 2, bounds.y() + 10);
  const gfx::PointF middle_point(bounds.CenterPoint());

  EXPECT_TRUE(BraveIsInVerticalTabHotCorner(left_point, view, false));
  EXPECT_FALSE(BraveIsInVerticalTabHotCorner(right_point, view, false));
  EXPECT_FALSE(BraveIsInVerticalTabHotCorner(middle_point, view, false));

  EXPECT_FALSE(BraveIsInVerticalTabHotCorner(left_point, view, true));
  EXPECT_TRUE(BraveIsInVerticalTabHotCorner(right_point, view, true));
  EXPECT_FALSE(BraveIsInVerticalTabHotCorner(middle_point, view, true));
}

class VerticalTabStripFocusModeTest : public VerticalTabStripBrowserTest {
 public:
  VerticalTabStripFocusModeTest() : feature_list_(features::kBraveFocusMode) {}
  ~VerticalTabStripFocusModeTest() override = default;

  FocusModeController* focus_mode_controller() {
    return FocusModeController::From(browser());
  }

  BraveVerticalTabStripRegionView* GetRegionView() {
    return browser_view()
        ->vertical_tab_strip_container_view()
        ->vertical_tab_strip_region_view();
  }

  void SetCollapsedPref(bool collapsed) {
    browser()->GetProfile()->GetOriginalProfile()->GetPrefs()->SetBoolean(
        prefs::kVerticalTabsCollapsed, collapsed);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Enabling Focus Mode auto-hides the vertical tab strip into floating mode, and
// disabling it restores the previous expanded state.
IN_PROC_BROWSER_TEST_F(VerticalTabStripFocusModeTest,
                       EntersFloatingAndRestoresExpandedState) {
  ToggleVerticalTabStrip();
  using State = BraveVerticalTabStripRegionView::State;

  ASSERT_TRUE(focus_mode_controller());
  auto* region_view = GetRegionView();
  ASSERT_TRUE(region_view);

  // Pre-condition: expanded and visible.
  ASSERT_EQ(State::kExpanded, region_view->state());
  ASSERT_TRUE(region_view->GetVisible());

  // Enabling Focus Mode enters floating mode: the strip collapses and hides.
  focus_mode_controller()->SetEnabled(true);
  EXPECT_EQ(State::kCollapsed, region_view->state());
  EXPECT_FALSE(region_view->GetVisible());

  // Disabling Focus Mode restores the previous expanded, visible state.
  focus_mode_controller()->SetEnabled(false);
  EXPECT_EQ(State::kExpanded, region_view->state());
  EXPECT_TRUE(region_view->GetVisible());

  // Enabling vertical tabs when Focus Mode is already enabled should also hide
  // the tabstrip.
  ToggleVerticalTabStrip();
  focus_mode_controller()->SetEnabled(true);
  ToggleVerticalTabStrip();
  EXPECT_EQ(State::kCollapsed, region_view->state());
  EXPECT_FALSE(region_view->GetVisible());
}

// The state saved when entering floating mode is round-tripped: a strip that
// was collapsed before Focus Mode is restored to collapsed, not expanded.
IN_PROC_BROWSER_TEST_F(VerticalTabStripFocusModeTest, RestoresCollapsedState) {
  ToggleVerticalTabStrip();
  using State = BraveVerticalTabStripRegionView::State;

  auto* region_view = GetRegionView();
  ASSERT_TRUE(region_view);

  // Pre-condition: collapsed (but still visible) before Focus Mode.
  SetCollapsedPref(true);
  ASSERT_EQ(State::kCollapsed, region_view->state());
  ASSERT_TRUE(region_view->GetVisible());

  focus_mode_controller()->SetEnabled(true);
  EXPECT_EQ(State::kCollapsed, region_view->state());
  EXPECT_FALSE(region_view->GetVisible());

  // Disabling Focus Mode restores the collapsed state and makes it visible.
  focus_mode_controller()->SetEnabled(false);
  EXPECT_EQ(State::kCollapsed, region_view->state());
  EXPECT_TRUE(region_view->GetVisible());
}

// The strip floats (collapsed and hidden completely, shown on hover) in focus
// mode and browser fullscreen with the upstream vertical tabs.
class UpstreamVerticalTabsFloatingTest : public UpstreamVerticalTabsTest {
 public:
  UpstreamVerticalTabsFloatingTest()
      : feature_list_(features::kBraveFocusMode) {}
  ~UpstreamVerticalTabsFloatingTest() override = default;

  void SetUpOnMainThread() override {
    UpstreamVerticalTabsTest::SetUpOnMainThread();
    state_controller()->SetVerticalTabsEnabled(true);
    ASSERT_TRUE(state_controller()->ShouldDisplayVerticalTabs());
    state_controller()->RequestCollapse(false);
    ASSERT_FALSE(state_controller()->IsCollapsed());
  }

  FocusModeController* focus_mode_controller() {
    return FocusModeController::From(browser());
  }

  void ExpectFloating(base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_TRUE(state_controller()->IsCollapsed());
    EXPECT_TRUE(state_controller()->ShouldHideCompletelyWhenCollapsed());
    EXPECT_TRUE(state_controller()->IsExpandOnHoverEnabled());
    EXPECT_FALSE(region_view()->GetVisible());
  }

  void ExpectNotFloating(bool collapsed,
                         base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_EQ(collapsed, state_controller()->IsCollapsed());
    EXPECT_FALSE(state_controller()->ShouldHideCompletelyWhenCollapsed());
    EXPECT_TRUE(region_view()->GetVisible());
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsFloatingTest,
                       FocusModeFloatsAndRestoresExpandedState) {
  ASSERT_TRUE(focus_mode_controller());
  ExpectNotFloating(/*collapsed=*/false);

  focus_mode_controller()->SetEnabled(true);
  ExpectFloating();

  focus_mode_controller()->SetEnabled(false);
  ExpectNotFloating(/*collapsed=*/false);
}

IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsFloatingTest,
                       FocusModeRestoresCollapsedState) {
  ASSERT_TRUE(focus_mode_controller());
  RequestCollapseAndLayout(true);
  ExpectNotFloating(/*collapsed=*/true);

  focus_mode_controller()->SetEnabled(true);
  ExpectFloating();

  focus_mode_controller()->SetEnabled(false);
  ExpectNotFloating(/*collapsed=*/true);
}

// Floating must not be persisted, as it would collapse the other windows
// sharing the collapsed state.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsFloatingTest,
                       FocusModeDoesNotPersistCollapsedState) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsCollapsedState));

  focus_mode_controller()->SetEnabled(true);
  ExpectFloating();
  EXPECT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsCollapsedState));

  focus_mode_controller()->SetEnabled(false);
  EXPECT_FALSE(prefs->GetBoolean(prefs::kVerticalTabsCollapsedState));
}

// The strip is revealed on hover while floating.
IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsFloatingTest,
                       FocusModeStripIsExpandedOnHover) {
  focus_mode_controller()->SetEnabled(true);
  ExpectFloating();

  auto lock =
      region_view()->GetExpandOnHoverLock(ExpandOnHoverLockType::kKeepExpanded);
  EXPECT_TRUE(base::test::RunUntil(
      [&]() { return region_view()->is_expanded_on_hover(); }));
}

IN_PROC_BROWSER_TEST_F(UpstreamVerticalTabsFloatingTest,
                       BrowserFullscreenFloatsAndRestoresState) {
#if BUILDFLAG(IS_MAC)
  // The real NSWindow fullscreen transition is asynchronous and unreliable in
  // browser tests; simulate it like other Mac fullscreen tests do.
  ui::test::ScopedFakeNSWindowFullscreen fake_fullscreen;
#endif
  auto scoped_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  auto* fullscreen_controller =
      ExclusiveAccessManager::From(browser())->fullscreen_controller();
#if BUILDFLAG(IS_MAC)
  // On macOS the strip stays unless the toolbar is hidden in fullscreen.
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kShowFullscreenToolbar,
                                                  false);
#endif
  ExpectNotFloating(/*collapsed=*/false);

  {
    ui_test_utils::FullscreenWaiter waiter(browser(),
                                           {.browser_fullscreen = true});
    fullscreen_controller->ToggleBrowserFullscreenMode(/*user_initiated=*/true);
    waiter.Wait();
  }
  ASSERT_TRUE(fullscreen_controller->IsFullscreenForBrowser());
  ASSERT_TRUE(
      base::test::RunUntil([this]() { return !region_view()->GetVisible(); }));
  ExpectFloating();
  {
    ui_test_utils::FullscreenWaiter waiter(browser(),
                                           {.browser_fullscreen = false});
    fullscreen_controller->ToggleBrowserFullscreenMode(/*user_initiated=*/true);
    waiter.Wait();
  }
  ASSERT_FALSE(fullscreen_controller->IsFullscreenForBrowser());
  ASSERT_TRUE(
      base::test::RunUntil([this]() { return region_view()->GetVisible(); }));
  ExpectNotFloating(/*collapsed=*/false);
}
