/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <atomic>
#include <optional>
#include <string_view>
#include <vector>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/i18n/test/scoped_rtl_for_testing.h"
#include "base/memory/weak_ptr.h"
#include "base/run_loop.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_timeouts.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/focus_mode/focus_mode_controller.h"
#include "brave/browser/ui/focus_mode/focus_mode_features.h"
#include "brave/browser/ui/sidebar/sidebar_browsertest_base.h"
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/sidebar/sidebar_web_panel_controller.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/brave_layout_provider.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/brave_contents_view_util.h"
#include "brave/browser/ui/views/frame/split_view/brave_contents_container_view.h"
#include "brave/browser/ui/views/frame/split_view/brave_multi_contents_view.h"
#include "brave/browser/ui/views/frame/split_view/brave_multi_contents_view_mini_toolbar.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_container_view.h"
#include "brave/browser/ui/views/frame/vertical_tabs/vertical_tab_strip_region_view.h"
#include "brave/browser/ui/views/side_panel/brave_side_panel_header.h"
#include "brave/browser/ui/views/side_panel/side_panel_utils.h"
#include "brave/browser/ui/views/sidebar/sidebar_container_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_control_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_item_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_items_contents_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_items_scroll_view.h"
#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"
#include "brave/browser/ui/views/toolbar/side_panel_button.h"
#include "brave/common/pref_names.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/brave_switches.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/sidebar/browser/constants.h"
#include "brave/components/sidebar/browser/pref_names.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "brave/components/sidebar/common/features.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/side_panel/side_panel_entry.h"
#include "chrome/browser/ui/side_panel/side_panel_registry.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/search_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "testing/gmock/include/gmock/gmock-matchers.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/ui_base_features.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/display/test/test_screen.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/test/event_generator.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget_utils.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/components/playlist/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_manager.h"
#endif

using ::testing::Eq;
using ::testing::Ne;
using ::testing::Optional;

namespace sidebar {

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, BasicTest) {
  EXPECT_TRUE(!!GetSidePanelToolbarButton()->context_menu_controller());

  // Initially, active index is not set.
  EXPECT_THAT(model()->active_index(), Eq(std::nullopt));

  // Check sidebar UI is initalized properly.
  EXPECT_TRUE(!!controller()->sidebar());

  // `active_index()` is updated synchronously when the panel is shown/closed,
  // but `IsSidePanelShowing()` only flips once the entry finishes loading
  // asynchronously. Toggling again before the panel is actually showing makes
  // SidePanelCoordinator::Toggle() re-show instead of close, so wait on both.
  auto* panel_ui = SidePanelUI::From(browser());
  chrome::BrowserCommandController::From(browser())->ExecuteCommand(
      IDC_TOGGLE_SIDEBAR);
  WaitUntil(base::BindLambdaForTesting([&]() {
    return !!model()->active_index() && panel_ui->IsSidePanelShowing();
  }));
  // Check active index is non-null.
  EXPECT_THAT(model()->active_index(), Ne(std::nullopt));

  chrome::BrowserCommandController::From(browser())->ExecuteCommand(
      IDC_TOGGLE_SIDEBAR);
  WaitUntil(base::BindLambdaForTesting([&]() {
    return !model()->active_index() && !panel_ui->IsSidePanelShowing();
  }));
  // Check active index is null.
  EXPECT_THAT(model()->active_index(), Eq(std::nullopt));

  auto expected_count = GetDefaultItemCount();
  EXPECT_EQ(expected_count, model()->GetAllSidebarItems().size());

  // Activate item that opens in panel.
  const size_t first_panel_item_index = GetFirstPanelItemIndex();
  const auto& first_panel_item =
      controller()->model()->GetAllSidebarItems()[first_panel_item_index];

  controller()->OnItemPressed(first_panel_item_index);
  WaitUntil(
      base::BindLambdaForTesting([&]() { return !!model()->active_index(); }));
  EXPECT_THAT(model()->active_index(), Optional(first_panel_item_index));
  EXPECT_TRUE(controller()->IsActiveIndex(first_panel_item_index));

  // Get first index of item that opens in a new tab (not panel).
  // Note: Web-type items (e.g., kBraveTalk) may not exist if their
  // respective features are disabled.
  const size_t first_web_item_index = GetFirstWebItemIndex();
  int active_item_index = first_panel_item_index;
  if (first_web_item_index < model()->GetAllSidebarItems().size()) {
    const auto item = model()->GetAllSidebarItems()[first_web_item_index];
    EXPECT_FALSE(item.opens_in_panel());
    controller()->OnItemPressed(first_web_item_index);
  }
  EXPECT_THAT(model()->active_index(), Optional(active_item_index));

  SidePanelUI::From(browser())->Close();
  WaitUntil(
      base::BindLambdaForTesting([&]() { return !model()->active_index(); }));
  EXPECT_THAT(model()->active_index(), Eq(std::nullopt));

  SidePanelUI::From(browser())->Show(sidebar::SidePanelIdFromSideBarItemType(
      first_panel_item.built_in_item_type));
  WaitUntil(
      base::BindLambdaForTesting([&]() { return !!model()->active_index(); }));
  EXPECT_THAT(model()->active_index(), Optional(active_item_index));

  auto* sidebar_service =
      SidebarServiceFactory::GetForProfile(browser()->GetProfile());

  // Move active item to the next index to make sure it's not the first item.
  sidebar_service->MoveItem(first_panel_item_index, first_panel_item_index + 1);
  active_item_index++;
  EXPECT_THAT(model()->active_index(), Eq(active_item_index));

  // Remove Item at index 0 to change active index.
  sidebar_service->RemoveItemAt(0);
  active_item_index--;
  --expected_count;

  // Wait for sidebar item removal to complete before navigation.
  WaitUntil(base::BindLambdaForTesting([&]() {
    return model()->GetAllSidebarItems().size() == expected_count;
  }));
  EXPECT_EQ(expected_count, model()->GetAllSidebarItems().size());
  EXPECT_THAT(model()->active_index(), Optional(active_item_index));

  // Navigate to a non-NTP page first to ensure we can add it to sidebar
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("brave://settings/")));

  // If current active tab is not NTP, we can add current url to sidebar.
  EXPECT_TRUE(CanAddCurrentActiveTabToSidebar(browser()));

  // If current active tab is NTP, we can't add current url to sidebar.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("brave://newtab/")));
  EXPECT_FALSE(CanAddCurrentActiveTabToSidebar(browser()));

  // Check |BrowserView::find_bar_host_view_| is the last child view.
  // If not, findbar dialog is not positioned properly.
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto find_bar_host_view_index =
      browser_view->GetIndexOf(browser_view->find_bar_host_view());
  EXPECT_THAT(find_bar_host_view_index,
              Optional(browser_view->children().size() - 1));
}

// Web and wallet items load in a tab only while the features that open them in
// a panel are off.
class SidebarBrowserTestWebTypeItems : public SidebarBrowserTest {
 public:
  SidebarBrowserTestWebTypeItems() {
    std::vector<base::test::FeatureRef> disabled_features = {
        features::kSidebarWebPanel};
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    disabled_features.push_back(brave_wallet::features::kBraveWalletSidePanel);
#endif
    scoped_features_.InitWithFeatures({}, disabled_features);
  }

 private:
  base::test::ScopedFeatureList scoped_features_;
};

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWebTypeItems, WebTypePanelTest) {
  auto expected_count = GetDefaultItemCount();
  EXPECT_EQ(expected_count, model()->GetAllSidebarItems().size());

  // Add an item
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("brave://settings/")));
  int current_tab_index = tab_model()->active_index();
  EXPECT_EQ(0, current_tab_index);
  EXPECT_TRUE(CanAddCurrentActiveTabToSidebar(browser()));
  controller()->AddItemWithCurrentTab();
  // Verify new size
  EXPECT_EQ(++expected_count, model()->GetAllSidebarItems().size());

  // Load NTP in a new tab and activate it. (tab index 1)
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  current_tab_index = tab_model()->active_index();
  EXPECT_EQ(1, current_tab_index);

  // Activate sidebar item(brave://settings) and check existing first tab is
  // activated.
  auto items = model()->GetAllSidebarItems();
  auto iter =
      std::ranges::find(items, GURL("chrome://settings/"), &SidebarItem::url);
  ASSERT_NE(items.end(), iter);
  controller()->OnItemPressed(std::distance(items.begin(), iter));
  EXPECT_EQ(0, tab_model()->active_index());
  EXPECT_EQ(tab_model()->GetWebContentsAt(0)->GetVisibleURL(), iter->url);

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  // Activate second sidebar item(wallet) and check it's loaded at current tab.
  iter = std::ranges::find(items, SidebarItem::BuiltInItemType::kWallet,
                           &SidebarItem::built_in_item_type);
  ASSERT_NE(items.end(), iter);
  controller()->OnItemPressed(std::distance(items.begin(), iter));
  EXPECT_EQ(0, tab_model()->active_index());
  EXPECT_EQ(tab_model()->GetWebContentsAt(0)->GetVisibleURL(), iter->url);
#endif

  // New tab is not created.
  EXPECT_EQ(2, tab_model()->count());
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
// Wallet sidebar tests with kBraveWalletSidePanel enabled: wallet item opens
// as a side panel instead of navigating a tab. Pin the flag so these tests do
// not depend on the compiled-in default.
class SidebarBrowserTestWalletSidePanel : public SidebarBrowserTest {
 protected:
  // Activates the wallet side panel via SidePanelUI (not OnItemPressed, which
  // also toggles the panel). Returns the item index.
  std::optional<size_t> ActivateWalletPanel() {
    auto index = model()->GetIndexOf(SidebarItem::BuiltInItemType::kWallet);
    EXPECT_TRUE(index.has_value());

    auto* panel_ui = SidePanelUI::From(browser());
    if (!panel_ui) {
      ADD_FAILURE() << "No SidePanelUI";
      return std::nullopt;
    }
    panel_ui->Show(SidePanelEntryId::kWallet);

    EXPECT_TRUE(base::test::RunUntil([&]() {
      return panel_ui->GetCurrentEntryId() == SidePanelEntryId::kWallet;
    }));
    return index;
  }

 private:
  base::test::ScopedFeatureList wallet_feature_{
      brave_wallet::features::kBraveWalletSidePanel};
};

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWalletSidePanel, WalletSidePanel) {
  const auto items = model()->GetAllSidebarItems();
  const auto wallet_item_iter =
      std::ranges::find(items, SidebarItem::BuiltInItemType::kWallet,
                        &SidebarItem::built_in_item_type);
  ASSERT_NE(wallet_item_iter, items.cend());
  EXPECT_TRUE(wallet_item_iter->is_side_panel_type());

  const int initial_tab_count = tab_model()->count();

  ActivateWalletPanel();

  auto* panel_ui = SidePanelUI::From(browser());
  ASSERT_TRUE(panel_ui);
  auto current_entry = panel_ui->GetCurrentEntryId();
  ASSERT_TRUE(current_entry.has_value());
  EXPECT_EQ(SidePanelEntryId::kWallet, *current_entry);

  // Opening wallet as a side panel should not create a new tab.
  EXPECT_EQ(initial_tab_count, tab_model()->count());
}

// Wallet is contextual (per-tab): opening it on one tab should not keep it
// active after switching to another tab that has not opened it.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWalletSidePanel,
                       WalletSidePanelIsTabSpecific) {
  auto wallet_item_index = ActivateWalletPanel();
  ASSERT_TRUE(wallet_item_index.has_value());

  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_EQ(2, tab_model()->count());

  // New tab should not show the wallet panel as active.
  EXPECT_NE(model()->active_index(), wallet_item_index);

  // Returning to the original tab restores the contextual wallet panel.
  tab_model()->ActivateTabAt(0);
  EXPECT_EQ(model()->active_index(), wallet_item_index);
  auto* panel_ui = SidePanelUI::From(browser());
  ASSERT_TRUE(panel_ui);
  EXPECT_EQ(SidePanelEntryId::kWallet, panel_ui->GetCurrentEntryId());
}

// Built-in Wallet keeps its page URL even when it opens a side panel, so the
// + bubble does not offer the current brave://wallet tab as a web shortcut.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWalletSidePanel,
                       CannotAddWalletPageWhenBuiltInItemExists) {
  const auto items = model()->GetAllSidebarItems();
  const auto wallet_item_iter =
      std::ranges::find(items, SidebarItem::BuiltInItemType::kWallet,
                        &SidebarItem::built_in_item_type);
  ASSERT_NE(wallet_item_iter, items.cend());
  EXPECT_EQ(GURL(kBraveUIWalletPageURL), wallet_item_iter->url);
  EXPECT_TRUE(wallet_item_iter->is_side_panel_type());

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("brave://wallet/")));
  EXPECT_FALSE(CanAddCurrentActiveTabToSidebar(browser()));
}
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PRE_LastlyUsedSidePanelItemTest) {
  auto* panel_ui = SidePanelUI::From(browser());
  panel_ui->Show(SidePanelEntryId::kBookmarks);

  // Wait till panel UI opens.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return GetSidePanel()->GetVisible(); }));

  // Check bookmarks panel is shown.
  auto bookmark_item_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  ASSERT_TRUE(bookmark_item_index.has_value());
  EXPECT_TRUE(controller()->IsActiveIndex(bookmark_item_index));
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, LastlyUsedSidePanelItemTest) {
  auto* panel_ui = SidePanelUI::From(browser());
  panel_ui->Toggle();

  // Wait till panel UI opens.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return GetSidePanel()->GetVisible(); }));

  // Check bookmarks item is opened after toggle.
  auto bookmark_item_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  ASSERT_TRUE(bookmark_item_index.has_value());
  EXPECT_TRUE(controller()->IsActiveIndex(bookmark_item_index));
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, DefaultEntryTest) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto bookmark_item_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  ASSERT_TRUE(bookmark_item_index.has_value());
  panel_ui->Show(SidePanelEntryId::kBookmarks);

  // Wait till bookmark panel is activated.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return controller()->IsActiveIndex(bookmark_item_index); }));

  panel_ui->Close();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !panel_ui->GetCurrentEntryId().has_value(); }));

  // Remove bookmarks and check it's gone.
  SidebarServiceFactory::GetForProfile(browser()->GetProfile())
      ->RemoveItemAt(*bookmark_item_index);
  EXPECT_FALSE(!!model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks));

  // Open panel w/o entry id.
  panel_ui->Toggle();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return panel_ui->GetCurrentEntryId().has_value(); }));
  // Check bookmark panel is not opened again as it's deleted item.
  EXPECT_NE(SidePanelEntryId::kBookmarks, panel_ui->GetCurrentEntryId());
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, ItemDragIndicatorCalcTest) {
  auto sidebar_items_contents_view = GetSidebarItemsContentsView(controller());
  gfx::Rect contents_view_rect = sidebar_items_contents_view->GetLocalBounds();
  views::View::ConvertRectToScreen(sidebar_items_contents_view,
                                   &contents_view_rect);
  gfx::Point screen_position = contents_view_rect.origin();
  screen_position.Offset(5, 0);

  // Any point from items contents view should have proper drag indicator index.
  for (int i = 0; i < contents_view_rect.height(); ++i) {
    gfx::Point simulated_mouse_drag_point = screen_position;
    simulated_mouse_drag_point.Offset(0, i);
    VerifyTargetDragIndicatorIndexCalc(simulated_mouse_drag_point);
  }
}

class SidebarBrowserWithSplitViewTest
    : public SidebarBrowserTest,
      public testing::WithParamInterface<bool> {
 public:
  SidebarBrowserWithSplitViewTest() = default;
  ~SidebarBrowserWithSplitViewTest() override = default;

  void SetUpOnMainThread() override {
    SidebarBrowserTest::SetUpOnMainThread();
    browser()->GetProfile()->GetPrefs()->SetBoolean(kWebViewRoundedCorners,
                                                    GetParam());
  }

  void NewSplitTab() {
    chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                        split_tabs::SplitTabCreatedSource::kTabContextMenu);
  }

  // Use this when left split view is active.
  views::View* GetStartSplitContentsView() {
    return browser_view()
        ->GetBraveMultiContentsView()
        ->GetActiveContentsContainerView();
  }

  // Use this when left split view is active.
  views::View* GetEndSplitContentsView() {
    return browser_view()
        ->GetBraveMultiContentsView()
        ->GetInactiveContentsContainerView();
  }

  BraveBrowserView* browser_view() {
    return BraveBrowserView::From(
        BrowserView::GetBrowserViewForBrowser(browser()));
  }

 private:
  display::test::TestScreen screen{/*create_display=*/true,
                                   /*register_screen=*/true};
};

IN_PROC_BROWSER_TEST_P(SidebarBrowserWithSplitViewTest,
                       ShowSidebarOnMouseOverTest) {
  auto scoped_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);

  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->SetSidebarShowOption(
      SidebarService::ShowSidebarOption::kShowOnMouseOver);

  // To put sidebar right position after changing show option.
  browser_view()->DeprecatedLayoutImmediately();

  auto* browser_view = BraveBrowserView::GetBrowserViewForBrowser(browser());

  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* sidebar_container = GetSidebarContainerView();
  auto* screen = display::Screen::Get();

  auto contents_area_view_rect =
      browser_view->GetBoundingBoxInScreenForMouseOverHandling();
  EXPECT_EQ(browser_view->width(), contents_area_view_rect.width());

  // Check sidebar is not shown.
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());

  // Set mouse position inside the mouse hover area to check sidebar UI is shown
  // with that mouse position when sidebar is on right side.
  gfx::Point mouse_position = contents_area_view_rect.top_right();
  mouse_position.Offset(-2, 2);
  screen->SetCursorScreenPointForTesting(mouse_position);
  HandleBrowserWindowMouseEvent();
  EXPECT_TRUE(sidebar_container->IsSidebarVisible());

  // Check when sidebar on left.
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);

  // Hide sidebar.
  HideSidebar();
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());

  // Set mouse position inside the mouse hover area to check sidebar UI is shown
  // with that mouse position when sidebar is on left side.
  mouse_position = contents_area_view_rect.origin();
  mouse_position.Offset(2, 2);
  screen->SetCursorScreenPointForTesting(mouse_position);
  HandleBrowserWindowMouseEvent();
  EXPECT_TRUE(sidebar_container->IsSidebarVisible());

  // Hide sidebar.
  HideSidebar();
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());

  // Check with the space between window border and contents.
  // We have that space with rounded corners.
  // When mouse moves into that space, sidebar should be visible.
  mouse_position = contents_area_view_rect.origin();
  screen->SetCursorScreenPointForTesting(mouse_position);
  HandleBrowserWindowMouseEvent();
  EXPECT_TRUE(sidebar_container->IsSidebarVisible());

  // Hide sidebar.
  HideSidebar();
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());

  // Test with split view.
  // With sidebar on left, only left split view contents' left side hot
  // corner should trigger split view.
  NewSplitTab();
  auto* tab_strip_model = browser()->tab_strip_model();
  EXPECT_EQ(2, tab_strip_model->count());

  // Make left split view as active to make secondary container put
  // at right side(end).
  tab_strip_model->ActivateTabAt(0);

  // Split containers are positioned by a scheduled layout. Flush it before
  // reading their bounds, otherwise the end container still has its initial
  // empty bounds at the contents area's origin.
  RunScheduledLayouts();

  auto* left_split_view = GetStartSplitContentsView();
  auto* right_split_view = GetEndSplitContentsView();
  ASSERT_FALSE(right_split_view->bounds().IsEmpty());

  // Check left split view's left hot corner handles.
  mouse_position = left_split_view->GetLocalBounds().origin();
  mouse_position.Offset(2, 2);
  views::View::ConvertPointToScreen(left_split_view, &mouse_position);
  screen->SetCursorScreenPointForTesting(mouse_position);
  HandleBrowserWindowMouseEvent();
  EXPECT_TRUE(sidebar_container->IsSidebarVisible());

  // Hide sidebar.
  HideSidebar();
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());

  // Check right split view's left hot corner doesn't handle.
  mouse_position = right_split_view->GetLocalBounds().origin();
  mouse_position.Offset(2, 2);
  views::View::ConvertPointToScreen(right_split_view, &mouse_position);
  screen->SetCursorScreenPointForTesting(mouse_position);
  HandleBrowserWindowMouseEvent();
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());
}

INSTANTIATE_TEST_SUITE_P(
    /* no prefix */,
    SidebarBrowserWithSplitViewTest,
    ::testing::Bool());

// The vertical tab strip is laid out outside the sidebar, so when both are on
// the same side the sidebar's hot corner has to start where the strip ends.
class SidebarBrowserTestWithVerticalTabs : public SidebarBrowserTest {
 public:
  SidebarBrowserTestWithVerticalTabs() {
    // The "hide completely when collapsed" pref is only registered behind this
    // flag.
    feature_list_.InitAndEnableFeature(tabs::kBraveVerticalTabHideCompletely);
  }
  ~SidebarBrowserTestWithVerticalTabs() override = default;

  void SetUpOnMainThread() override {
    SidebarBrowserTest::SetUpOnMainThread();

    SidebarServiceFactory::GetForProfile(browser()->GetProfile())
        ->SetSidebarShowOption(
            SidebarService::ShowSidebarOption::kShowOnMouseOver);
    brave::ToggleVerticalTabStrip(browser());
    ASSERT_TRUE(
        VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
    RunScheduledLayouts();
  }

  PrefService* GetPrefs() { return browser()->GetProfile()->GetPrefs(); }

  void SetSidebarOnRight(bool on_right) {
    GetPrefs()->SetBoolean(prefs::kSidePanelHorizontalAlignment, on_right);
    RunScheduledLayouts();
    ASSERT_EQ(on_right, !IsSidebarUIOnLeft());
  }

  void SetVerticalTabOnRight(bool on_right) {
    GetPrefs()->SetBoolean(prefs::kVerticalTabsOnRight, on_right);
    RunScheduledLayouts();
  }

  // Width the vertical tab strip renders at the window edge. With rounded
  // contents this is wider than the width the layout insets the contents by.
  int GetVerticalTabStripWidth() {
    return browser_view()->vertical_tab_strip_container_view()->width();
  }

  BraveVerticalTabStripRegionView* GetVerticalTabStripRegionView() {
    return browser_view()
        ->vertical_tab_strip_container_view()
        ->vertical_tab_strip_region_view();
  }

  // Point |offset_from_edge| inward from the sidebar's window edge.
  gfx::Point PointAtOffsetFromEdge(int offset_from_edge) {
    const bool on_left = IsSidebarUIOnLeft();
    const auto detect_bounds =
        browser_view()->GetBoundingBoxInScreenForMouseOverHandling();
    gfx::Point position =
        on_left ? detect_bounds.origin() : detect_bounds.top_right();
    position.Offset(on_left ? offset_from_edge : -offset_from_edge, 2);
    return position;
  }

  // Hides the sidebar, then moves the cursor |offset_from_edge| inward from the
  // sidebar's window edge and dispatches a mouse move.
  bool RevealsSidebarAtOffsetFromEdge(int offset_from_edge) {
    HideSidebar();
    EXPECT_FALSE(GetSidebarContainerView()->IsSidebarVisible());

    display::Screen::Get()->SetCursorScreenPointForTesting(
        PointAtOffsetFromEdge(offset_from_edge));
    HandleBrowserWindowMouseEvent();
    return GetSidebarContainerView()->IsSidebarVisible();
  }

  // Moves the cursor to the middle of the window and dispatches a mouse move,
  // which collapses the strip if it was floating.
  void CollapseVerticalTabStrip() {
    display::Screen::Get()->SetCursorScreenPointForTesting(
        browser_view()->GetBoundsInScreen().CenterPoint());
    HandleBrowserWindowMouseEvent();
    RunScheduledLayouts();
    ASSERT_EQ(BraveVerticalTabStripRegionView::State::kCollapsed,
              GetVerticalTabStripRegionView()->state());
  }

 private:
  base::test::ScopedFeatureList feature_list_;

  // The hot corner is checked against Screen::GetCursorScreenPoint() rather
  // than the event location, and only TestScreen implements
  // SetCursorScreenPointForTesting().
  display::test::TestScreen screen_{/*create_display=*/true,
                                    /*register_screen=*/true};
};

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithVerticalTabs,
                       HotCornerExcludesVerticalTabStripOnSameSideTest) {
  // Rounded contents move the strip's inner edge past the width the layout
  // insets the contents by, so the hot corner has to follow the rendered edge.
  for (const bool rounded_corners : {false, true}) {
    SCOPED_TRACE(rounded_corners ? "rounded corners" : "square corners");
    GetPrefs()->SetBoolean(kWebViewRoundedCorners, rounded_corners);
    RunScheduledLayouts();

    for (const bool on_right : {false, true}) {
      SCOPED_TRACE(on_right ? "both on right" : "both on left");
      SetVerticalTabOnRight(on_right);
      SetSidebarOnRight(on_right);

      const int vertical_tab_width = GetVerticalTabStripWidth();
      ASSERT_GT(vertical_tab_width, 0);

      // The window edge belongs to the vertical tab strip.
      EXPECT_FALSE(RevealsSidebarAtOffsetFromEdge(2));

      // Just inside the strip's inner edge is the sidebar's hot corner.
      EXPECT_TRUE(RevealsSidebarAtOffsetFromEdge(vertical_tab_width + 2));
    }
  }
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithVerticalTabs,
                       HotCornerKeepsWindowEdgeOnOppositeSideTest) {
  SetVerticalTabOnRight(false);
  SetSidebarOnRight(true);

  ASSERT_GT(GetVerticalTabStripWidth(), 0);

  // Nothing sits outside the sidebar, so the window edge still reveals it.
  EXPECT_TRUE(RevealsSidebarAtOffsetFromEdge(2));
}

// When the strip is collapsed to zero width it floats over the contents and
// keeps the window edge for its own hover handling.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithVerticalTabs,
                       HotCornerYieldsToFloatingVerticalTabStripTest) {
  SetVerticalTabOnRight(false);
  SetSidebarOnRight(false);

  GetPrefs()->SetBoolean(prefs::kVerticalTabsHideCompletelyWhenCollapsed, true);
  GetPrefs()->SetBoolean(prefs::kVerticalTabsCollapsed, true);
  RunScheduledLayouts();
  ASSERT_EQ(0, GetVerticalTabStripWidth());

  EXPECT_FALSE(RevealsSidebarAtOffsetFromEdge(2));
}

// While floating, the strip draws over the contents without taking any extra
// width from them, so it covers where the sidebar's hot corner sits at rest.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithVerticalTabs,
                       HotCornerYieldsToFloatedOpenVerticalTabStripTest) {
  GetPrefs()->SetBoolean(prefs::kVerticalTabsFloatingEnabled, true);
  GetPrefs()->SetBoolean(prefs::kVerticalTabsHideCompletelyWhenCollapsed,
                         false);
  GetPrefs()->SetBoolean(prefs::kVerticalTabsCollapsed, true);

  for (const bool on_right : {false, true}) {
    SCOPED_TRACE(on_right ? "both on right" : "both on left");
    SetVerticalTabOnRight(on_right);
    SetSidebarOnRight(on_right);
    CollapseVerticalTabStrip();

    const int collapsed_width = GetVerticalTabStripWidth();
    ASSERT_GT(collapsed_width, 0);

    // The window edge belongs to the collapsed strip, and hovering it floats
    // the strip open over the contents.
    EXPECT_FALSE(RevealsSidebarAtOffsetFromEdge(2));
    RunScheduledLayouts();
    ASSERT_EQ(BraveVerticalTabStripRegionView::State::kFloating,
              GetVerticalTabStripRegionView()->state());
    ASSERT_GT(GetVerticalTabStripWidth(), collapsed_width);

    // The hot corner the collapsed strip left behind is now under the floated
    // open strip.
    EXPECT_FALSE(RevealsSidebarAtOffsetFromEdge(collapsed_width + 2));
  }
}

class SidebarBrowserWithWebPanelTest
    : public SidebarBrowserTest,
      public testing::WithParamInterface<bool> {
 public:
  SidebarBrowserWithWebPanelTest() {
    scoped_features_.InitWithFeatureState(sidebar::features::kSidebarWebPanel,
                                          GetParam());
  }
  ~SidebarBrowserWithWebPanelTest() override = default;

  BraveMultiContentsView* GetBraveMultiContentsView() {
    return browser_view()->GetBraveMultiContentsView();
  }

  bool IsWebPanelEnabled() const {
    return base::FeatureList::IsEnabled(features::kSidebarWebPanel);
  }

  SidebarWebPanelController* web_panel_controller() {
    return controller()->GetWebPanelController();
  }

 private:
  base::test::ScopedFeatureList scoped_features_;
};

IN_PROC_BROWSER_TEST_P(SidebarBrowserWithWebPanelTest, WebPanelTest) {
  // The container is created on first use, so it doesn't exist yet regardless
  // of the feature state.
  EXPECT_FALSE(
      GetBraveMultiContentsView()->contents_container_view_for_web_panel_);

  if (!IsWebPanelEnabled()) {
    // Even web panel feature is disabled, sidebar could have web panel
    // type because it could be added when that feature enabled.
    // In this sitaution, web panel type should work like web type that
    // load its url in a tab.
    // Test it works in that way after adding web panel type.
    auto* sidebar_service =
        SidebarServiceFactory::GetForProfile(browser()->GetProfile());
    GURL item_url("http://foo.bar/");
    sidebar_service->AddItem(
        sidebar::SidebarItem::CreateWebPanelItem(item_url, u"title"));
    EXPECT_NE(tab_model()->GetActiveWebContents()->GetVisibleURL(), item_url);
    // Above item is added at last.
    controller()->OnItemPressed(sidebar_service->items().size() - 1);
    EXPECT_EQ(tab_model()->GetActiveWebContents()->GetVisibleURL(), item_url);

    // Test toggle existing panel doesn't have any issue even web panel type
    // exists.
    auto* panel_ui = SidePanelUI::From(browser());
    panel_ui->Show(SidePanelEntryId::kCustomizeChrome);
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return GetSidePanel()->GetVisible(); }));
    panel_ui->Close();
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return !GetSidePanel()->GetVisible(); }));
    return;
  }

  GetBraveMultiContentsView()->UseContentsContainerViewForWebPanel();
  auto contents_container_view_for_web_panel =
      GetBraveMultiContentsView()->contents_container_view_for_web_panel_;
  ASSERT_TRUE(contents_container_view_for_web_panel);
  EXPECT_FALSE(contents_container_view_for_web_panel->GetVisible());
  EXPECT_GT(GetBraveMultiContentsView()->web_panel_width_for_testing(), 0);
  EXPECT_EQ(GetBraveMultiContentsView()->GetWebPanelWidth(), 0);
  EXPECT_EQ(contents_container_view_for_web_panel->width(), 0);
  EXPECT_FALSE(GetBraveMultiContentsView()->web_panel_on_left_);
  EXPECT_EQ(
      GetBraveMultiContentsView()->width(),
      GetBraveMultiContentsView()->GetActiveContentsContainerView()->width());

  contents_container_view_for_web_panel->SetVisible(true);
  EXPECT_GT(GetBraveMultiContentsView()->GetWebPanelWidth(), 0);
  GetBraveMultiContentsView()->InvalidateLayout();
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return contents_container_view_for_web_panel->width() ==
           GetBraveMultiContentsView()->web_panel_width_for_testing();
  }));
  // The resize area sits between the contents area and the panel.
  const int resize_area_width =
      GetBraveMultiContentsView()->web_panel_resize_area_for_testing()->width();
  gfx::Point expected_panel_origin = GetBraveMultiContentsView()
                                         ->GetActiveContentsContainerView()
                                         ->bounds()
                                         .top_right();
  expected_panel_origin.Offset(resize_area_width, 0);
  EXPECT_EQ(contents_container_view_for_web_panel->bounds().origin(),
            expected_panel_origin);

  GetBraveMultiContentsView()->SetWebPanelOnLeft(true);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    gfx::Point expected_contents_origin =
        contents_container_view_for_web_panel->bounds().top_right();
    expected_contents_origin.Offset(resize_area_width, 0);
    return expected_contents_origin == GetBraveMultiContentsView()
                                           ->GetActiveContentsContainerView()
                                           ->bounds()
                                           .origin();
  }));

  contents_container_view_for_web_panel->SetVisible(false);

  // To prevent item added bubble launching.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetInteger(sidebar::kSidebarItemAddedFeedbackBubbleShowCount, 3);

  // Add two web panel items and check panel is shown by activating it.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("https://brave.com/")));
  EXPECT_TRUE(CanAddCurrentActiveTabToSidebar(browser()));
  controller()->AddItemWithCurrentTab();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("https://basicattentiontoken.com/")));
  EXPECT_TRUE(CanAddCurrentActiveTabToSidebar(browser()));
  controller()->AddItemWithCurrentTab();
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());

  // Activate web panel item and check panel gets visible.
  // We have 1 tabs now and will check another pinned tab is created for web
  // panel.
  auto* tab_strip_model = browser()->tab_strip_model();
  EXPECT_EQ(1, tab_strip_model->count());

  const int web_panel_item_index = model()->GetAllSidebarItems().size() - 1;
  EXPECT_TRUE(
      model()->GetAllSidebarItems()[web_panel_item_index].is_web_panel_type());
  EXPECT_TRUE(model()
                  ->GetAllSidebarItems()[web_panel_item_index - 1]
                  .is_web_panel_type());
  controller()->OnItemPressed(web_panel_item_index - 1);
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_TRUE(
      contents_container_view_for_web_panel->mini_toolbar()->GetVisible());

  // Activate another web panel and check panel is still visible.
  controller()->OnItemPressed(web_panel_item_index);
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_TRUE(
      contents_container_view_for_web_panel->mini_toolbar()->GetVisible());

  // Now we have another pinned tab for web panel at 0.
  EXPECT_EQ(2, tab_strip_model->count());
  auto* tab_for_web_panel = tab_strip_model->GetTabAtIndex(0);
  EXPECT_TRUE(tab_for_web_panel->IsPinned());
  EXPECT_FALSE(tab_for_web_panel->IsActivated());
  EXPECT_EQ(tab_for_web_panel->GetContents(),
            web_panel_controller()->panel_contents());

  // Toggle web panel item and check panel gets hidden.
  controller()->OnItemPressed(web_panel_item_index);
  EXPECT_FALSE(web_panel_controller()->panel_contents());
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(1, tab_strip_model->count());

  // Open web panel.
  controller()->OnItemPressed(web_panel_item_index);
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(2, tab_strip_model->count());
  tab_for_web_panel = tab_strip_model->GetTabAtIndex(0);
  EXPECT_EQ(tab_for_web_panel->GetContents(),
            web_panel_controller()->panel_contents());

  // Web panel contents should be treated as active contents without
  // explicitly forcing focus (avoids macOS focus teardown issues).
  EXPECT_EQ(
      web_panel_controller()->panel_contents(),
      contents_container_view_for_web_panel->contents_view()->GetWebContents());

  // Check tab contents test with split view.
  // Create split view with tab at 1.
  tab_strip_model->ActivateTabAt(1);
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  EXPECT_EQ(2, tab_strip_model->active_index());
  EXPECT_TRUE(tab_strip_model->GetTabAtIndex(1)->IsSplit());
  EXPECT_TRUE(tab_strip_model->GetTabAtIndex(2)->IsSplit());
  EXPECT_FALSE(GetBraveMultiContentsView()->is_web_panel_active_for_testing());

  // Cache current inactive split tab contents and check it's not changed for
  // inactive contents view when web panel is activated. Only active contents
  // view is changed to panel's contents as
  // BraveMultiContentsView::GetActiveContentsView() will give panel's contents.
  auto* inactive_split_tab_contents =
      GetBraveMultiContentsView()->GetInactiveContentsView()->GetWebContents();
  tab_strip_model->ActivateTabAt(0);
  EXPECT_TRUE(GetBraveMultiContentsView()->is_web_panel_active_for_testing());
  EXPECT_EQ(0, tab_strip_model->active_index());
  EXPECT_EQ(
      web_panel_controller()->panel_contents(),
      GetBraveMultiContentsView()->GetActiveContentsView()->GetWebContents());
  EXPECT_EQ(
      inactive_split_tab_contents,
      GetBraveMultiContentsView()->GetInactiveContentsView()->GetWebContents());

  // Check web panel is closed by closing its pinned tab.
  tab_for_web_panel->Close();
  EXPECT_FALSE(web_panel_controller()->panel_contents());
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(2, tab_strip_model->count());
}

INSTANTIATE_TEST_SUITE_P(
    /* no prefix */,
    SidebarBrowserWithWebPanelTest,
    ::testing::Bool());

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, HideSidebarUITest) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto* sidebar_container = GetSidebarContainerView();

  // Set to on mouse over and check sidebar ui is not shown.
  service->SetSidebarShowOption(
      SidebarService::ShowSidebarOption::kShowOnMouseOver);
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return sidebar_container->width() == 0; }));

  // Ask to show sidebar ui and check it's shown.
  ShowSidebar();
  const int target_control_view_width =
      GetSidebarControlView()->GetPreferredSize().width();
  EXPECT_GT(target_control_view_width, 0);
  WaitUntil(base::BindLambdaForTesting([&]() {
    return sidebar_container->width() == target_control_view_width;
  }));

  // Ask to hide sidebar ui and check it's not shown.
  HideSidebar();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return sidebar_container->width() == 0; }));
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, ItemAddedBubbleAnchorViewTest) {
  auto* sidebar_service =
      SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto sidebar_items_contents_view = GetSidebarItemsContentsView(controller());
  SetItemAddedBubbleLaunchedCallback(sidebar_items_contents_view);
  size_t lastly_added_item_index = 0;

  // Add item at last.
  item_added_bubble_anchor_ = nullptr;
  sidebar_service->AddItem(sidebar::SidebarItem::CreateWebTabItem(
      GURL("http://foo.bar/"), u"title"));

  // Check item is added at last and check that bubble is anchored to
  // it properly.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !!item_added_bubble_anchor_; }));
  lastly_added_item_index = sidebar_items_contents_view->children().size() - 1;
  EXPECT_EQ(item_added_bubble_anchor_,
            sidebar_items_contents_view->children()[lastly_added_item_index]);

  // Add item at index 0.
  item_added_bubble_anchor_ = nullptr;
  sidebar_service->AddItemAtForTesting(
      sidebar::SidebarItem::CreateWebTabItem(GURL("http://foo.bar/"), u"title"),
      0);

  // Check item is added at first and check that bubble is anchored to
  // it properly.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !!item_added_bubble_anchor_; }));
  lastly_added_item_index = 0;
  EXPECT_EQ(item_added_bubble_anchor_,
            sidebar_items_contents_view->children()[lastly_added_item_index]);
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, ItemActivatedScrollTest) {
  // To prevent item added bubble launching.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetInteger(sidebar::kSidebarItemAddedFeedbackBubbleShowCount, 3);

  auto bookmark_item_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  ASSERT_TRUE(bookmark_item_index.has_value());

  auto* sidebar_service =
      SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto* scroll_view = GetSidebarItemsScrollView(controller());

  // Move bookmark item at zero index to make it hidden.
  sidebar_service->MoveItem(*bookmark_item_index, 0);
  bookmark_item_index = 0;
  AddItemsTillScrollable(scroll_view, sidebar_service);

  // Check bookmarks item is hidden.
  EXPECT_TRUE(NeedScrollForItemAt(*bookmark_item_index, scroll_view));

  // Open bookmark panel.
  SidePanelUI::From(browser())->Show(SidePanelEntryId::kBookmarks);

  // Wait till bookmarks item is visible.
  WaitUntil(base::BindLambdaForTesting([&]() {
    return !NeedScrollForItemAt(*bookmark_item_index, scroll_view);
  }));
  EXPECT_TRUE(controller()->IsActiveIndex(bookmark_item_index));
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, ItemAddedScrollTest) {
  // To prevent item added bubble launching.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetInteger(sidebar::kSidebarItemAddedFeedbackBubbleShowCount, 3);

  auto* sidebar_service =
      SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto* scroll_view = GetSidebarItemsScrollView(controller());
  auto sidebar_items_contents_view = GetSidebarItemsContentsView(controller());

  AddItemsTillScrollable(scroll_view, sidebar_service);

  // Check first item is not visible in scroll view.
  EXPECT_TRUE(NeedScrollForItemAt(0, scroll_view));

  // After inserting item at index 0, it should be visible as sidebar
  // scrolls to make that new item visible. So last item becomes invisible.
  sidebar_service->AddItemAtForTesting(
      sidebar::SidebarItem::CreateWebTabItem(GURL("https://abcd"), u"title"),
      0);
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !NeedScrollForItemAt(0, scroll_view); }));

  int last_item_index = sidebar_items_contents_view->children().size() - 1;
  EXPECT_TRUE(NeedScrollForItemAt(last_item_index, scroll_view));

  // After inserting item at last, it should be visible as sidebar
  // scrolls to make that new item visible. So fisrt item becomes invisible.
  last_item_index++;
  sidebar_service->AddItem(sidebar::SidebarItem::CreateWebTabItem(
      GURL("https://abcdefg"), u"title"));
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !NeedScrollForItemAt(last_item_index, scroll_view); }));
  EXPECT_TRUE(NeedScrollForItemAt(0, scroll_view));
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PRE_PrefsMigrationTest) {
  // Prepare temporarily changed condition.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(sidebar::kSidebarAlignmentChangedTemporarily, true);
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, true);
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PrefsMigrationTest) {
  // Check all prefs are changed to default.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  EXPECT_TRUE(prefs->FindPreference(prefs::kSidePanelHorizontalAlignment)
                  ->IsDefaultValue());
  EXPECT_TRUE(prefs->FindPreference(prefs::kSidePanelHorizontalAlignment)
                  ->IsDefaultValue());
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, DisabledItemsTest) {
  using BuiltInItemType = SidebarItem::BuiltInItemType;

  const auto has_item = [](BrowserWindowInterface* browser,
                           BuiltInItemType type) {
    const auto items = sidebar::SidebarController::From(browser)
                           ->model()
                           ->GetAllSidebarItems();
    return std::ranges::contains(items, type, &SidebarItem::built_in_item_type);
  };

  // Ids a build doesn't ship are absent anyway, so no buildflags are needed.
  auto* guest_browser = CreateGuestBrowser();
  for (const auto type :
       {BuiltInItemType::kBookmarks, BuiltInItemType::kReadingList,
        BuiltInItemType::kChatUI, BuiltInItemType::kPlaylist,
        BuiltInItemType::kBraveNews}) {
    EXPECT_FALSE(has_item(guest_browser, type))
        << "guest window offers built-in item " << static_cast<int>(type);
  }

  auto* private_browser = CreateIncognitoBrowser(browser()->GetProfile());
  for (const auto type : {BuiltInItemType::kChatUI, BuiltInItemType::kPlaylist,
                          BuiltInItemType::kBraveNews}) {
    EXPECT_FALSE(has_item(private_browser, type))
        << "private window offers built-in item " << static_cast<int>(type);
  }
}

class MockSidebarModelObserver : public SidebarModel::Observer {
 public:
  MockSidebarModelObserver() = default;
  ~MockSidebarModelObserver() override = default;

  MOCK_METHOD(void,
              OnItemAdded,
              (const SidebarItem& item, size_t index, bool user_gesture),
              (override));
  MOCK_METHOD(void,
              OnItemMoved,
              (const SidebarItem& item, size_t from, size_t to),
              (override));
  MOCK_METHOD(void, OnItemRemoved, (size_t index), (override));
  MOCK_METHOD(void,
              OnActiveIndexChanged,
              (std::optional<size_t> old_index,
               std::optional<size_t> new_index),
              (override));
  MOCK_METHOD(void,
              OnItemUpdated,
              (const SidebarItem& item, const SidebarItemUpdate& update),
              (override));
  MOCK_METHOD(void,
              OnFaviconUpdatedForItem,
              (const SidebarItem& item, const gfx::ImageSkia& image),
              (override));
};

#if BUILDFLAG(ENABLE_AI_CHAT)
class SidebarBrowserTestWithkSidebarShowAlwaysOnStable
    : public testing::WithParamInterface<bool>,
      public SidebarBrowserTest {
 public:
  SidebarBrowserTestWithkSidebarShowAlwaysOnStable() {
    if (GetParam()) {
      feature_list_.InitAndEnableFeatureWithParameters(
          sidebar::features::kSidebarShowAlwaysOnStable,
          {{"open_one_shot_leo_panel", "true"}});
    } else {
      feature_list_.InitAndEnableFeature(
          sidebar::features::kSidebarShowAlwaysOnStable);
    }
  }
  ~SidebarBrowserTestWithkSidebarShowAlwaysOnStable() override = default;

  void SetUp() override { SidebarBrowserTest::SetUp(); }

  void TearDown() override { SidebarBrowserTest::TearDown(); }

  // This test verifies the default show option, so the shared setup must not
  // write one.
  bool ShouldForceShowAlwaysOption() const override { return false; }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    SidebarBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitch(switches::kDontShowSidebarOnNonStable);
    command_line->AppendSwitch(switches::kForceFirstRun);
  }

  base::test::ScopedFeatureList feature_list_;
  testing::NiceMock<MockSidebarModelObserver> observer_;
  base::ScopedObservation<SidebarModel, SidebarModel::Observer> observation_{
      &observer_};
};

IN_PROC_BROWSER_TEST_P(SidebarBrowserTestWithkSidebarShowAlwaysOnStable,
                       SidebarShowAlwaysTest) {
  auto* sidebar_service =
      SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  EXPECT_EQ(SidebarService::ShowSidebarOption::kShowAlways,
            sidebar_service->GetSidebarShowOption());

  observation_.Observe(model());

  // Check one shot Leo panel is opened or not based on test parameter.
  if (GetParam()) {
    // If Leo panel is opened, panel active index is changed.
    EXPECT_CALL(observer_, OnActiveIndexChanged(testing::_, testing::_))
        .Times(1);
  } else {
    EXPECT_CALL(observer_, OnActiveIndexChanged(testing::_, testing::_))
        .Times(0);
  }

  // Need to make sure template url service is loaded before testing one-shot
  // leo panel open. As we don't want to show one-shot leo panel open for
  // SERP, SidebarTabHelper uses template url service for checking current
  // url is SERP page or not. If template url service is not loaded, it just
  // does early return w/o opening leo panel.
  // See SidebarTabHelper::PrimaryPageChanged() for more details.
  auto* service =
      TemplateURLServiceFactory::GetForProfile(browser()->GetProfile());
  search_test_utils::WaitForTemplateURLServiceToLoad(service);

  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("https://www.brave.com/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));

  auto* panel_ui = SidePanelUI::From(browser());
  if (GetParam()) {
    // Wait till browser has active panel.
    WaitUntil(base::BindLambdaForTesting(
        [&]() { return !!panel_ui->GetCurrentEntryId(); }));

    EXPECT_EQ(SidePanelEntryId::kChatUI, panel_ui->GetCurrentEntryId());
  }
  testing::Mock::VerifyAndClearExpectations(&observer_);

  panel_ui->Close();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !panel_ui->IsSidePanelShowing(); }));

  // Check one shot panel is not opened anymore.
  EXPECT_CALL(observer_, OnActiveIndexChanged(testing::_, testing::_)).Times(0);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("https://www.brave.com/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  EXPECT_FALSE(panel_ui->IsSidePanelShowing());
  testing::Mock::VerifyAndClearExpectations(&observer_);

  observation_.Reset();
}

INSTANTIATE_TEST_SUITE_P(
    /* no prefix */,
    SidebarBrowserTestWithkSidebarShowAlwaysOnStable,
    ::testing::Bool());
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_PLAYLIST)
class SidebarBrowserTestWithPlaylist : public SidebarBrowserTest {
 public:
  SidebarBrowserTestWithPlaylist() {
    feature_list_.InitAndEnableFeature(playlist::features::kPlaylist);
  }
  ~SidebarBrowserTestWithPlaylist() override = default;

  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithPlaylist, Incognito) {
  // There should be no crash with incognito.
  auto* private_browser = CreateIncognitoBrowser(browser()->GetProfile());
  ASSERT_TRUE(private_browser);

  auto* sidebar_service =
      SidebarServiceFactory::GetForProfile(private_browser->GetProfile());
  const auto& items = sidebar_service->items();
  auto iter = std::ranges::find_if(items, [](const auto& item) {
    return item.type == SidebarItem::Type::kTypeBuiltIn &&
           item.built_in_item_type == SidebarItem::BuiltInItemType::kPlaylist;
  });

  // Check playlist item is not included in private window.
  EXPECT_EQ(iter, items.end());

  // Try Adding an item
  sidebar_service->AddItem(sidebar::SidebarItem::CreateWebTabItem(
      GURL("http://foo.bar/"), u"title"));

  // Try moving an item
  sidebar_service->MoveItem(sidebar_service->items().size() - 1, 0);

  // Try Remove an item
  sidebar_service->RemoveItemAt(0);
}
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if BUILDFLAG(ENABLE_AI_CHAT)

// Fixture for the tab-scoped (non-global) AI Chat sidebar panel. The
// TabSpecific tests below rely on the AI Chat sidebar item being a tab-specific
// entry, which only happens when kAIChatGlobalSidePanelEverywhere is disabled —
// with the global side panel feature on, AI Chat is registered as a global
// entry.
class SidebarBrowserTestWithTabSpecificAIChat : public SidebarBrowserTest {
 public:
  SidebarBrowserTestWithTabSpecificAIChat() {
    feature_list_.InitWithFeatures(
        /*enabled_features=*/{ai_chat::features::kAIChat},
        /*disabled_features=*/
        {ai_chat::features::kAIChatGlobalSidePanelEverywhere});
  }
  ~SidebarBrowserTestWithTabSpecificAIChat() override = default;

  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithTabSpecificAIChat,
                       TabSpecificPanel) {
  // Collect item indexes for test
  constexpr auto kGlobalItemType = SidebarItem::BuiltInItemType::kBookmarks;
  constexpr auto kTabSpecificItemType = SidebarItem::BuiltInItemType::kChatUI;
  auto global_item_index = model()->GetIndexOf(kGlobalItemType);
  ASSERT_TRUE(global_item_index.has_value());
  auto tab_specific_item_index = model()->GetIndexOf(kTabSpecificItemType);
  ASSERT_TRUE(tab_specific_item_index.has_value());

  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_EQ(tab_model()->count(), 2);

  // Open contextual panel from Tab 0.
  tab_model()->ActivateTabAt(0);
  SimulateSidebarItemClickAt(tab_specific_item_index.value());
  EXPECT_EQ(model()->active_index(), tab_specific_item_index);

  // Delete Tab 0 and check model doesn't have active index.
  tab_model()->DetachAndDeleteWebContentsAt(0);
  EXPECT_FALSE(!!model()->active_index());
  ASSERT_EQ(tab_model()->count(), 1);

  // Create two more tab for test below.
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_EQ(tab_model()->count(), 3);

  // Open a "global" panel from Tab 0
  tab_model()->ActivateTabAt(0);
  SimulateSidebarItemClickAt(global_item_index.value());
  // Open a "tab specific" panel from Tab 1
  tab_model()->ActivateTabAt(1);
  SimulateSidebarItemClickAt(tab_specific_item_index.value());
  // Tab Specific panel should be open when Tab 1 is active
  EXPECT_EQ(model()->active_index(), tab_specific_item_index);
  // Global panel should be open when Tab 0 is active
  tab_model()->ActivateTabAt(0);
  EXPECT_EQ(model()->active_index(), global_item_index);
  // Global panel should be open when Tab 2 is active
  tab_model()->ActivateTabAt(2);
  EXPECT_EQ(model()->active_index(), global_item_index);
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithTabSpecificAIChat,
                       TabSpecificPanelAndUnManagedPanel) {
  // Collect item indexes for test and remove global item.
  constexpr auto kGlobalItemType = SidebarItem::BuiltInItemType::kBookmarks;
  constexpr auto kTabSpecificItemType = SidebarItem::BuiltInItemType::kChatUI;
  auto global_item_index = model()->GetIndexOf(kGlobalItemType);
  ASSERT_TRUE(global_item_index.has_value());
  SidebarServiceFactory::GetForProfile(browser()->GetProfile())
      ->RemoveItemAt(*global_item_index);
  EXPECT_FALSE(!!model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks));

  auto tab_specific_item_index = model()->GetIndexOf(kTabSpecificItemType);
  ASSERT_TRUE(tab_specific_item_index.has_value());
  // Open 2 more tabs
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_EQ(tab_model()->count(), 3);

  // Open a unmanaged "global" panel from Tab 0
  tab_model()->ActivateTabAt(0);
  auto* panel_ui = SidePanelUI::From(browser());
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  // Wait till sidebar show ends.
  WaitUntil(base::BindLambdaForTesting([&]() {
    return GetSidePanel()->width() >=
           SidePanelEntry::kSidePanelDefaultContentWidth;
  }));
  // Unmanaged entry becomes managed when its panel is shown
  // and it becomes active item.
  EXPECT_TRUE(model()->active_index().has_value());
  EXPECT_EQ(model()->active_index(),
            model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks));

  // Open a "tab specific" panel from Tab 1
  tab_model()->ActivateTabAt(1);
  SimulateSidebarItemClickAt(tab_specific_item_index.value());
  EXPECT_EQ(SidePanelEntryId::kChatUI, panel_ui->GetCurrentEntryId());
  EXPECT_TRUE(GetSidePanel()->GetVisible());
  // Tab Specific panel should be open when Tab 1 is active
  EXPECT_EQ(model()->active_index(), tab_specific_item_index);

  // Global panel should be open when Tab 0 is active
  tab_model()->ActivateTabAt(0);
  EXPECT_EQ(SidePanelEntryId::kBookmarks, panel_ui->GetCurrentEntryId());
  EXPECT_TRUE(model()->active_index().has_value());
  EXPECT_EQ(model()->active_index(),
            model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks));

  // Global panel should be open when Tab 2 is active
  tab_model()->ActivateTabAt(2);
  EXPECT_EQ(SidePanelEntryId::kBookmarks, panel_ui->GetCurrentEntryId());
  EXPECT_TRUE(model()->active_index().has_value());
  EXPECT_EQ(model()->active_index(),
            model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks));

  // Check tab specific panel item is still activated after moving to another
  // browser.
  tab_model()->ActivateTabAt(1);
  EXPECT_EQ(model()->active_index(), tab_specific_item_index);

  auto* browser2 = CreateBrowser(browser()->GetProfile());
  auto* browser2_model = sidebar::SidebarController::From(browser2)->model();
  auto* browser2_tab_model = browser2->tab_strip_model();

  auto detached_tab = tab_model()->DetachTabAtForInsertion(1);
  browser2_tab_model->AppendTab(std::move(detached_tab), /* foreground */ true);
  EXPECT_EQ(browser2_model->active_index(),
            browser2_model->GetIndexOf(SidebarItem::BuiltInItemType::kChatUI));
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithTabSpecificAIChat,
                       TabSpecificPanelIdxChange) {
  // Collect item indexes for test
  constexpr auto kGlobalItemType = SidebarItem::BuiltInItemType::kBookmarks;
  constexpr auto kTabSpecificItemType = SidebarItem::BuiltInItemType::kChatUI;
  auto global_item_index = model()->GetIndexOf(kGlobalItemType);
  ASSERT_TRUE(global_item_index.has_value());
  auto tab_specific_item_index = model()->GetIndexOf(kTabSpecificItemType);
  ASSERT_TRUE(tab_specific_item_index.has_value());
  // Open 2 more tabs
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("brave://newtab/"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_EQ(tab_model()->count(), 3);
  // Open a "global" panel from Tab 0
  tab_model()->ActivateTabAt(0);
  SimulateSidebarItemClickAt(global_item_index.value());
  // Open a "tab specific" panel from Tab 1
  tab_model()->ActivateTabAt(1);
  SimulateSidebarItemClickAt(tab_specific_item_index.value());
  // Move global item
  size_t new_global_item_index = (global_item_index > 0u) ? 0u : 1u;
  SidebarServiceFactory::GetForProfile(browser()->GetProfile())
      ->MoveItem(global_item_index.value(), new_global_item_index);
  tab_specific_item_index = model()->GetIndexOf(kTabSpecificItemType);
  // Tab Specific panel should be open when Tab 1 is active
  EXPECT_EQ(model()->active_index(), tab_specific_item_index);
  // Global panel should be open when Tab 0 is active
  tab_model()->ActivateTabAt(0);
  EXPECT_EQ(model()->active_index(), new_global_item_index);
  // Global panel should be open when Tab 2 is active
  tab_model()->ActivateTabAt(2);
  EXPECT_EQ(model()->active_index(), new_global_item_index);
}

#endif  // BUILDFLAG(ENABLE_AI_CHAT)

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, SidebarRightSideTest) {
  // Sidebar is on right by default
  EXPECT_FALSE(IsSidebarUIOnLeft());

  brave::ToggleVerticalTabStrip(browser());
  ASSERT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());

  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* vertical_tabs_container = GetVerticalTabsContainer();
  views::View* sidebar_container = GetSidebarContainerView();

  // Check if vertical tabs is located at first and sidebar is located on the
  // right side.
  EXPECT_LT(vertical_tabs_container->GetBoundsInScreen().x(),
            sidebar_container->GetBoundsInScreen().x());

  // Changed to sidebar on left side.
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);
  EXPECT_TRUE(IsSidebarUIOnLeft());

  int expected_sidebar_x = vertical_tabs_container->GetBoundsInScreen().right();
  if (BraveContentsViewUtil::GetRoundedCornersWebViewMargin(browser())) {
    expected_sidebar_x += 1;
  }

  // Check if vertical tabs is located first and sidebar is following it.
  EXPECT_EQ(sidebar_container->GetBoundsInScreen().x(), expected_sidebar_x);

  // Check sidebar position option is synced between normal and private window.
  auto* private_browser = CreateIncognitoBrowser(browser()->GetProfile());
  auto* private_prefs = private_browser->GetProfile()->GetPrefs();
  EXPECT_EQ(prefs->GetBoolean(prefs::kSidePanelHorizontalAlignment),
            private_prefs->GetBoolean(prefs::kSidePanelHorizontalAlignment));
  EXPECT_FALSE(prefs->GetBoolean(prefs::kSidePanelHorizontalAlignment));
  private_prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, true);
  EXPECT_TRUE(prefs->GetBoolean(prefs::kSidePanelHorizontalAlignment));
}

// Three fixes work together:
//   - SetMirrored(false) on SidebarControlView prevents
//     the Views framework from flipping internal layout in RTL.
//   - SetFlipCanvasOnPaintForRTLUI(false) on buttons prevents icon flipping.
//   - BraveBrowserViewTabbedLayoutImpl flips the alignment pref into a
//     leading-edge boolean in stored coordinates (IsSideBarLeading), so the
//     sidebar renders on the visual side the user chose in RTL.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, SidebarLayoutInRTLTest) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* sidebar_container = GetSidebarContainerView();
  auto* panel = GetSidePanel();
  panel->DisableAnimationsForTesting();
  auto* contents_view = browser_view->contents_container();
  auto* prefs = browser()->GetProfile()->GetPrefs();

  // --- Right-aligned sidebar ---
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, true);
  ASSERT_FALSE(IsSidebarUIOnLeft());

  // Needs invalidation to apply RTL mode layout.
  base::i18n::ScopedRTLForTesting scoped_rtl(/*rtl=*/true);
  browser_view->InvalidateLayout();
  RunScheduledLayouts();

  // Mirrored bounds are the visual positions in RTL: the sidebar must stay on
  // the visual right, matching the user's alignment pref.
  EXPECT_LE(contents_view->GetMirroredBounds().right(),
            sidebar_container->GetMirroredBounds().x());

  // Open the side panel to verify panel/control positioning.
  chrome::BrowserCommandController::From(browser())->ExecuteCommand(
      IDC_TOGGLE_SIDEBAR);
  RunScheduledLayouts();
  ASSERT_TRUE(base::test::RunUntil([&]() {
    // panel can have border insets.
    return panel->width() >= SidePanelEntry::kSidePanelDefaultContentWidth;
  }));

  // Mirrored bounds are the visual positions in RTL:
  // panel must stay on the visual left.
  EXPECT_LE(panel->GetMirroredBounds().right(),
            sidebar_container->GetMirroredBounds().x());

  // --- Left-aligned sidebar in RTL mode ---
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);
  ASSERT_TRUE(IsSidebarUIOnLeft());
  RunScheduledLayouts();

  // Mirrored bounds are the visual positions in RTL:
  // panel must stay on the visual right.
  EXPECT_LE(sidebar_container->GetMirroredBounds().right(),
            panel->GetMirroredBounds().x());

  // Mirrored bounds are the visual positions in RTL: the sidebar must stay on
  // the visual left, matching the user's alignment pref.
  EXPECT_LE(sidebar_container->GetMirroredBounds().right(),
            contents_view->GetMirroredBounds().x());
}

// The upstream side panel is a direct child of browser_view, positioned
// by CalculateSideBarLayout.  Verify that when the panel is open it sits
// between the contents container and the sidebar control, NOT outside it.
// Covers: right-side, left-side, and VT+sidebar on the same side (regression
// for the vtab_width gap bug fixed in ComputeAdjustedPanelBounds).
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PanelPositionTest) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* panel = browser_view->side_panel();
  panel->DisableAnimationsForTesting();
  SidebarContainerView* sidebar = GetSidebarContainerView();
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* panel_ui = SidePanelUI::From(browser());

  SidePanelUI::From(browser())->Toggle();
  RunScheduledLayouts();
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return panel_ui->IsSidePanelShowing(); }));

  ASSERT_TRUE(panel->GetVisible());
  ASSERT_TRUE(sidebar->IsSidebarVisible());

  // --- Sidebar on right (default LTR: kSidePanelHorizontalAlignment = true)
  ASSERT_FALSE(sidebar->sidebar_on_left());

  auto* contents = browser_view->contents_container();

  // Panel sits immediately left of the sidebar control:
  //   [contents] [panel] [sidebar_control]
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return panel->bounds().right() == sidebar->bounds().x(); }));

  // Panel top must align with the contents container — the upstream layout
  // offsets the panel -1px to overlap the toolbar separator; Brave removes
  // that offset so the separator is fully visible.
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return panel->bounds().y() == contents->bounds().y(); }));

  // --- Sidebar on left (kSidePanelHorizontalAlignment = false)
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);
  RunScheduledLayouts();

  ASSERT_TRUE(sidebar->sidebar_on_left());

  // Panel sits immediately right of the sidebar control:
  //   [sidebar_control] [panel] [contents]
  EXPECT_EQ(sidebar->bounds().right(), panel->bounds().x())
      << "sidebar=" << sidebar->bounds().ToString()
      << " panel=" << panel->bounds().ToString();

  EXPECT_EQ(panel->bounds().y(), contents->bounds().y())
      << "panel y=" << panel->bounds().y()
      << " contents y=" << contents->bounds().y();

  // --- VT and sidebar on the same left side (VT left by default, sidebar
  // left). Before the fix, the panel was misplaced by vtab_width, leaving a gap
  // between the panel and the contents container.
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);
  brave::ToggleVerticalTabStrip(browser());
  ASSERT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());
  // VT defaults to left (kVerticalTabsOnRight = false).
  ASSERT_FALSE(VerticalTabController::From(browser())->IsVerticalTabOnRight());
  RunScheduledLayouts();

  ASSERT_TRUE(sidebar->sidebar_on_left());

  // Panel sits immediately right of the sidebar control; no gap to contents.
  //   [VT] [sidebar_control] [panel] [contents]
  EXPECT_EQ(sidebar->bounds().right(), panel->bounds().x())
      << "sidebar=" << sidebar->bounds().ToString()
      << " panel=" << panel->bounds().ToString();
  EXPECT_EQ(panel->bounds().y(), contents->bounds().y())
      << "panel y=" << panel->bounds().y()
      << " contents y=" << contents->bounds().y();

  // --- VT and sidebar on the same right side (VT right, sidebar right).
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, true);
  prefs->SetBoolean(prefs::kVerticalTabsOnRight, true);
  ASSERT_TRUE(VerticalTabController::From(browser())->IsVerticalTabOnRight());
  RunScheduledLayouts();

  ASSERT_FALSE(sidebar->sidebar_on_left());

  // Panel sits immediately left of the sidebar control; no gap to contents.
  //   [contents] [panel] [sidebar_control] [VT]
  EXPECT_EQ(panel->bounds().right(), sidebar->bounds().x())
      << "panel=" << panel->bounds().ToString()
      << " sidebar=" << sidebar->bounds().ToString();
  EXPECT_EQ(panel->bounds().y(), contents->bounds().y())
      << "panel y=" << panel->bounds().y()
      << " contents y=" << contents->bounds().y();
}

// Verify that the sidebar item active state in SidebarModel is updated:
// - When clicking a panel item via the sidebar UI.
// - When the side panel is opened or closed via the side panel UI directly
//   (e.g. toolbar toggle button), which bypasses SidebarController.
//   SidebarContainerView does not monitor panel show/hide events, so
//   BraveSidePanelCoordinator updates the active state in Show() and Close().
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, SidebarActiveItemStateSync) {
  auto* panel_ui = SidePanelUI::From(browser());
  panel_ui->DisableAnimationsForTesting();

  const auto bookmark_item_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  ASSERT_TRUE(bookmark_item_index.has_value());

  // Initially no item is active.
  EXPECT_FALSE(model()->active_index());

  // Clicking a panel item via the sidebar UI activates it in the model.
  SimulateSidebarItemClickAt(*bookmark_item_index);
  EXPECT_EQ(model()->active_index(), bookmark_item_index);

  // Deactivate by closing the panel.
  panel_ui->Close();
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !model()->active_index().has_value(); }));

  // Opening the side panel via the panel UI (e.g. toolbar toggle button path)
  // also activates the corresponding sidebar item in the model.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return controller()->IsActiveIndex(bookmark_item_index); }));

  // Closing the side panel via the panel UI deactivates the item in the model.
  panel_ui->Close();
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !model()->active_index().has_value(); }));

  // Toggling the panel open (as the toolbar button does) activates the
  // last-used sidebar item in the model.
  panel_ui->Toggle();
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return controller()->IsActiveIndex(bookmark_item_index); }));

  // Wait for the panel to be fully shown before toggling closed, so that
  // BraveSidePanelCoordinator::Toggle() sees IsSidePanelShowing() == true
  // and takes the close branch instead of the show branch.
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return panel_ui->IsSidePanelShowing(); }));

  // Toggling the panel closed deactivates the item in the model.
  panel_ui->Toggle();
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !model()->active_index().has_value(); }));
}

// Verify the Brave-styled side panel header is attached for reading list and
// bookmarks and absent for other entries.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, BraveSidePanelHeaderTest) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* side_panel = browser_view->side_panel();
  side_panel->DisableAnimationsForTesting();

  // Reading list: Brave header attached.
  panel_ui->Show(SidePanelEntryId::kReadingList);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return panel_ui->IsSidePanelEntryShowing(
        SidePanelEntry::Key(SidePanelEntryId::kReadingList));
  }));
  EXPECT_NE(nullptr, side_panel->GetHeaderView<BraveSidePanelHeader>())
      << "BraveSidePanelHeader should be attached for the reading list panel";

  // Bookmarks: Brave header attached.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return panel_ui->IsSidePanelEntryShowing(
        SidePanelEntry::Key(SidePanelEntryId::kBookmarks));
  }));
  EXPECT_NE(nullptr, side_panel->GetHeaderView<BraveSidePanelHeader>())
      << "BraveSidePanelHeader should be attached for the bookmarks panel";

  // CustomizeChrome: no Brave header (the previous one must be cleared when
  // switching to an entry that doesn't request a Brave header).
  panel_ui->Show(SidePanelEntryId::kCustomizeChrome);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return panel_ui->IsSidePanelEntryShowing(
        SidePanelEntry::Key(SidePanelEntryId::kCustomizeChrome));
  }));
  EXPECT_EQ(nullptr, side_panel->GetHeaderView<BraveSidePanelHeader>())
      << "BraveSidePanelHeader should not be attached for CustomizeChrome";
}

namespace {

// Asserts layer-backed content children carry the expected corner radii.
// Children without compositor layers (the typical WebView holder path) are
// silently skipped; their corners can't be observed via public API.
void ExpectContentChildLayerCorners(SidePanel* panel,
                                    const gfx::RoundedCornersF& expected,
                                    const base::Location& loc = FROM_HERE) {
  SCOPED_TRACE(loc.ToString());
  for (const auto child : panel->GetContentParentView()->children()) {
    if (child->layer()) {
      EXPECT_EQ(expected, child->layer()->rounded_corner_radii());
    }
  }
}

}  // namespace

// Verify that content corner radii stay correct across three triggers:
//   (a) panel type change (header ↔ no-header entry),
//   (b) rounded-corners pref toggle while the panel is open,
//   (c) panel reopened after the pref changed while it was closed.
// An open panel is itself a rounded-corners trigger, so (b) and (c) assert the
// pref can no longer square the corners.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest,
                       PanelContentCornersUpdateOnStateChange) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto* side_panel =
      BrowserView::GetBrowserViewForBrowser(browser())->side_panel();
  auto* prefs = browser()->GetProfile()->GetPrefs();
  side_panel->DisableAnimationsForTesting();
  prefs->SetBoolean(kWebViewRoundedCorners, true);

  const int r = views::LayoutProvider::Get()->GetCornerRadiusMetric(
      kRoundedCornersBorderRadius);
  const gfx::RoundedCornersF flat_top(0, 0, r, r);
  const gfx::RoundedCornersF all_round(r);

  auto wait_for_entry = [&](SidePanelEntryId id,
                            const base::Location& loc = FROM_HERE) {
    SCOPED_TRACE(loc.ToString());
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return panel_ui->IsSidePanelEntryShowing(SidePanelEntry::Key(id));
    }));
  };

  // (a) Panel type change -----------------------------------------------

  // Bookmarks has a Brave header → top corners must be flat.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  wait_for_entry(SidePanelEntryId::kBookmarks);
  EXPECT_NE(nullptr, side_panel->GetHeaderView<views::View>());
  EXPECT_EQ(flat_top, brave::GetPanelContentsRoundedCorners(browser_view()));
  ExpectContentChildLayerCorners(side_panel, flat_top);

  // CustomizeChrome has no Brave header → all corners must be round.
  panel_ui->Show(SidePanelEntryId::kCustomizeChrome);
  wait_for_entry(SidePanelEntryId::kCustomizeChrome);
  EXPECT_EQ(nullptr, side_panel->GetHeaderView<views::View>());
  EXPECT_EQ(all_round, brave::GetPanelContentsRoundedCorners(browser_view()));
  ExpectContentChildLayerCorners(side_panel, all_round);

  // Back to bookmarks → flat top again.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  wait_for_entry(SidePanelEntryId::kBookmarks);
  EXPECT_NE(nullptr, side_panel->GetHeaderView<views::View>());
  EXPECT_EQ(flat_top, brave::GetPanelContentsRoundedCorners(browser_view()));
  ExpectContentChildLayerCorners(side_panel, flat_top);

  // (b) Pref change while panel is open ---------------------------------

  // Pref OFF: the panel's corners don't depend on the pref.
  prefs->SetBoolean(kWebViewRoundedCorners, false);
  EXPECT_EQ(flat_top, brave::GetPanelContentsRoundedCorners(browser_view()));
  ExpectContentChildLayerCorners(side_panel, flat_top);

  // Pref ON again: unchanged.
  prefs->SetBoolean(kWebViewRoundedCorners, true);
  EXPECT_EQ(flat_top, brave::GetPanelContentsRoundedCorners(browser_view()));
  ExpectContentChildLayerCorners(side_panel, flat_top);

  // (c) Panel reopened after pref changed while closed ------------------

  panel_ui->Close();
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !side_panel->GetVisible(); }));

  prefs->SetBoolean(kWebViewRoundedCorners, false);

  // Reopen with the pref off: the corners come back unchanged.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  wait_for_entry(SidePanelEntryId::kBookmarks);
  EXPECT_EQ(flat_top, brave::GetPanelContentsRoundedCorners(browser_view()));
  ExpectContentChildLayerCorners(side_panel, flat_top);
}

// Verify that toggling the sidebar UI's visibility while a panel is open
// re-applies the panel's content corners. Hiding the control view invalidates
// the layout, which re-applies the panel's border, so the inner bottom corner
// flips between the regular radius (sidebar visible) and the window-corner
// radius (sidebar hidden, panel flush with the window edge) without any other
// trigger. The inner bottom corner is the lower-right for a right-aligned
// panel and the lower-left for a left-aligned panel, so the cycle is exercised
// under both alignments. Each step checks both the helper's computed corners
// and the corners applied to the content child layers.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest,
                       PanelContentCornersFollowSidebarVisibility) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto* side_panel = browser_view()->side_panel();
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  side_panel->DisableAnimationsForTesting();
  prefs->SetBoolean(kWebViewRoundedCorners, true);

  const int r = views::LayoutProvider::Get()->GetCornerRadiusMetric(
      kRoundedCornersBorderRadius);
  const int rw = views::LayoutProvider::Get()->GetCornerRadiusMetric(
      kRoundedCornersBorderRadiusAtWindowCorner);

  // Open a panel with a Brave header, so the top corners are flat and only the
  // inner bottom corner varies with sidebar visibility.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return panel_ui->IsSidePanelEntryShowing(
        SidePanelEntry::Key(SidePanelEntryId::kBookmarks));
  }));

  // Asserts both the computed corners and the corners applied to content
  // layers.
  auto expect_corners = [&](const gfx::RoundedCornersF& expected,
                            const base::Location& loc = FROM_HERE) {
    SCOPED_TRACE(loc.ToString());
    EXPECT_EQ(expected, brave::GetPanelContentsRoundedCorners(browser_view()));
    ExpectContentChildLayerCorners(side_panel, expected);
  };

  // Sidebar visible: the inner bottom corner uses the regular radius regardless
  // of alignment.
  const gfx::RoundedCornersF visible(0, 0, r, r);
  struct Case {
    bool right_aligned;
    gfx::RoundedCornersF hidden;  // inner bottom corner is the window corner.
  };
  const Case cases[] = {
      {true, gfx::RoundedCornersF(0, 0, rw, r)},   // right → lower-right.
      {false, gfx::RoundedCornersF(0, 0, r, rw)},  // left  → lower-left.
  };

  for (const auto& c : cases) {
    SCOPED_TRACE(c.right_aligned ? "right-aligned" : "left-aligned");
    prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, c.right_aligned);

    // Sidebar visible (kShowAlways): regular radius.
    service->SetSidebarShowOption(
        SidebarService::ShowSidebarOption::kShowAlways);
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return browser_view()->IsSidebarVisible(); }));
    expect_corners(visible);

    // Hide the sidebar UI: the relayout must re-apply the border so the inner
    // bottom corner becomes the window-corner radius.
    service->SetSidebarShowOption(
        SidebarService::ShowSidebarOption::kShowNever);
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return !browser_view()->IsSidebarVisible(); }));
    expect_corners(c.hidden);

    // Show the sidebar UI again: back to the regular radius.
    service->SetSidebarShowOption(
        SidebarService::ShowSidebarOption::kShowAlways);
    ASSERT_TRUE(base::test::RunUntil(
        [&]() { return browser_view()->IsSidebarVisible(); }));
    expect_corners(visible);
  }
}

// Verify that the resize area is positioned correctly while the panel is open:
// like upstream, the strip fills the border gap on the panel's content-facing
// edge. An open panel always uses the rounded border, so neither the
// rounded-corners pref nor the entry type may disturb that.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PanelResizeAreaPosition) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* side_panel = browser_view->side_panel();
  side_panel->DisableAnimationsForTesting();
  auto* prefs = browser()->GetProfile()->GetPrefs();

  // Default: sidebar on right.
  ASSERT_TRUE(prefs->GetBoolean(prefs::kSidePanelHorizontalAlignment));

  panel_ui->Toggle();
  ASSERT_TRUE(base::test::RunUntil([&]() { return side_panel->GetVisible(); }));

  auto* resize_area = side_panel->resize_area_for_testing();
  ASSERT_TRUE(resize_area);

  // Verifies resize strip bounds and panel insets. Panel is on the right in
  // LTR, so the content-facing edge is left and the outer edge is right.
  auto verify_state = [&](const base::Location& loc = FROM_HERE) {
    SCOPED_TRACE(loc.ToString());
    const gfx::Insets insets = side_panel->GetInsets();
    EXPECT_EQ(kRoundedCornersContentsViewMargin +
                  kRoundedCornersContentsOutlineThickness,
              insets.left())
        << "content-facing gap hosts the resize strip; the main contents drop "
           "their margin on this side in exchange";
    // The sidebar is visible here, so it sits between the panel and the
    // window edge and supplies the outer margin itself.
    ASSERT_TRUE(GetSidebarContainerView()->IsSidebarVisible());
    EXPECT_EQ(kRoundedCornersContentsOutlineThickness, insets.right())
        << "sidebar visible: outer-side gap is just the outline";
    EXPECT_EQ(gfx::Rect(0, 0, insets.left(), side_panel->height()),
              resize_area->bounds())
        << "resize strip should fill the content-facing border gap";
  };

  prefs->SetBoolean(kWebViewRoundedCorners, true);
  RunScheduledLayouts();
  verify_state();

  prefs->SetBoolean(kWebViewRoundedCorners, false);
  RunScheduledLayouts();
  verify_state();

  // Switch to another panel that has brave panel header.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return panel_ui->IsSidePanelEntryShowing(
        SidePanelEntry::Key(SidePanelEntryId::kBookmarks));
  }));
  RunScheduledLayouts();
  verify_state();

  // Switch to another panel that doesn't have brave panel header.
  panel_ui->Show(SidePanelEntryId::kCustomizeChrome);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return panel_ui->IsSidePanelEntryShowing(
        SidePanelEntry::Key(SidePanelEntryId::kCustomizeChrome));
  }));
  RunScheduledLayouts();
  verify_state();
}

// Verify that the panel border insets follow the sidebar's horizontal
// alignment, in both LTR and RTL. Flipping kSidePanelHorizontalAlignment runs
// through BraveBrowserView::UpdateSideBarHorizontalAlignment() and ends up in
// BraveBrowserViewTabbedLayoutImpl::CalculateSidePanelInsets(). The
// content-facing edge owns the resize strip's gap and the outer edge owns the
// rounded-corner gap.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PanelBorderInsetsFollowAlignment) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* side_panel = browser_view->side_panel();
  side_panel->DisableAnimationsForTesting();
  auto* prefs = browser()->GetProfile()->GetPrefs();

  panel_ui->Toggle();
  ASSERT_TRUE(base::test::RunUntil([&]() { return side_panel->GetVisible(); }));

  // Border insets live in the panel's stored (pre-mirror) coordinate space, so
  // they track the leading edge rather than the visual side: the web contents
  // sit on the panel's high-X (right) stored side when the sidebar is leading,
  // and on the low-X (left) side when it is trailing. browser_view
  // mirror-paints the panel in RTL, so the separator still renders against the
  // contents visually. This mirrors the layout's own
  // (IsSidebarOnLeft() != IsRTL()) leading-edge logic.
  auto verify_state = [&](bool right_aligned,
                          const base::Location& loc = FROM_HERE) {
    SCOPED_TRACE(loc.ToString());
    const bool is_sidebar_leading = (right_aligned == base::i18n::IsRTL());
    const gfx::Insets insets = side_panel->GetInsets();
    const int content_side =
        is_sidebar_leading ? insets.right() : insets.left();
    const int outer_side = is_sidebar_leading ? insets.left() : insets.right();
    EXPECT_EQ(kRoundedCornersContentsViewMargin +
                  kRoundedCornersContentsOutlineThickness,
              content_side)
        << "content-facing gap hosts the resize strip; the main contents drop "
           "their margin on this side in exchange";
    // The sidebar is visible here, so it sits between the panel and the
    // window edge and supplies the outer margin itself.
    ASSERT_TRUE(GetSidebarContainerView()->IsSidebarVisible());
    EXPECT_EQ(kRoundedCornersContentsOutlineThickness, outer_side)
        << "sidebar visible: outer-side gap is just the outline";
  };

  // Both alignment directions (right->left and left->right) are covered. The
  // matrix ends at left-aligned, so the first step of a second call is always a
  // real change that recomputes the border.
  auto run_matrix = [&]() {
    prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, true);
    RunScheduledLayouts();
    ASSERT_TRUE(side_panel->IsRightAligned());
    verify_state(/*right_aligned=*/true);

    prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);
    RunScheduledLayouts();
    ASSERT_FALSE(side_panel->IsRightAligned());
    verify_state(/*right_aligned=*/false);
  };

  // LTR.
  run_matrix();

  // RTL: the same stored-space expectations map to the mirror-image visual
  // sides. The first step inside the scope is a rounded-corners change, so the
  // border is recomputed with IsRTL() == true.
  {
    base::i18n::ScopedRTLForTesting scoped_rtl(/*rtl=*/true);
    run_matrix();
  }
}

// The top container separator follows the rounded-corners state, not the side
// panel's visibility. Upstream clears `top_container_separator` whenever there
// is no infobar, and BraveBrowserViewTabbedLayoutImpl::CalculateSeparatorInfo()
// promotes it back to true only while the contents are square -- once the
// rounded shape is in use it provides the divider itself. Since an open panel
// is a rounded-corners trigger, opening one hides the separator even with the
// pref off.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest,
                       TopContainerSeparatorFollowsRoundedCorners) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(kWebViewRoundedCorners,
                                                  false);

  // Browser tests start with the P3A notice infobar, and upstream keeps the
  // top separator for as long as an infobar is visible -- regardless of the
  // contents' shape. Clear it so the rounded-corners rule is what's measured.
  auto* infobar_manager = infobars::ContentInfoBarManager::FromWebContents(
      tab_model()->GetActiveWebContents());
  infobar_manager->RemoveAllInfoBars(/*animate=*/false);
  ASSERT_THAT(infobar_manager->infobars(), testing::IsEmpty());
  RunScheduledLayouts();

  auto* brave_view =
      BraveBrowserView::From(BrowserView::GetBrowserViewForBrowser(browser()));
  auto* separator = brave_view->top_container_separator_for_testing();
  ASSERT_TRUE(separator);
  EXPECT_TRUE(separator->GetVisible())
      << "square contents: Brave supplies the separator upstream omits";

  auto* panel_ui = SidePanelUI::From(browser());
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return panel_ui->IsSidePanelShowing(); }));
  RunScheduledLayouts();

  EXPECT_FALSE(separator->GetVisible())
      << "open panel rounds the contents, whose shape is the divider";

  panel_ui->Close();
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !brave_view->side_panel()->GetVisible(); }));
  RunScheduledLayouts();

  EXPECT_TRUE(separator->GetVisible());
}

class ScopedSidePanelUIForTesting {
 public:
  ScopedSidePanelUIForTesting(SidebarController* controller, SidePanelUI* ui)
      : controller_(controller) {
    controller_->SetSidePanelUIForTesting(ui);
  }
  ~ScopedSidePanelUIForTesting() {
    controller_->SetSidePanelUIForTesting(nullptr);
  }

 private:
  raw_ptr<SidebarController> controller_;
};

class MockSidePanelUI : public SidePanelUI {
 public:
  MOCK_METHOD(void,
              Show,
              (SidePanelEntryId, std::optional<SidePanelOpenTrigger>, bool),
              (override));
  MOCK_METHOD(void,
              Show,
              (SidePanelEntryKey, std::optional<SidePanelOpenTrigger>, bool),
              (override));
  MOCK_METHOD(void, Show, (SidePanelEntryId, const ShowOptions&), (override));
  MOCK_METHOD(void, Show, (SidePanelEntryKey, const ShowOptions&), (override));
  MOCK_METHOD(void, ShowFrom, (SidePanelEntryKey, gfx::Rect), (override));
  MOCK_METHOD(void, Close, (SidePanelEntryHideReason, bool), (override));
  MOCK_METHOD(void, ResetLoadingEntry, (const SidePanelEntryKey&), (override));
  MOCK_METHOD(void,
              Toggle,
              (SidePanelEntryKey, SidePanelOpenTrigger),
              (override));
  MOCK_METHOD(std::optional<SidePanelEntryId>,
              GetCurrentEntryId,
              (),
              (const, override));
  MOCK_METHOD(std::optional<SidePanelEntryKey>,
              GetCurrentEntryKey,
              (),
              (const, override));
  MOCK_METHOD(int, GetCurrentEntryDefaultContentWidth, (), (const, override));
  MOCK_METHOD(void, OverrideContentsWidth, (int), (override));
  MOCK_METHOD(void, ResetContentsWidthOverride, (), (override));
  MOCK_METHOD(bool, CanShow, (), (const, override));
  MOCK_METHOD(bool, IsSidePanelShowing, (), (const, override));
  MOCK_METHOD(bool, IsSidePanelLoading, (), (const, override));
  MOCK_METHOD(bool,
              IsSidePanelEntryShowing,
              (const SidePanelEntryKey&),
              (const, override));
  MOCK_METHOD(bool,
              IsSidePanelEntryShowing,
              (const SidePanelEntry::Key&, bool),
              (const, override));
  MOCK_METHOD(base::CallbackListSubscription,
              RegisterSidePanelShown,
              (ShownCallback),
              (override));
  MOCK_METHOD(void,
              OnActiveTabChanged,
              (content::WebContents*, content::WebContents*, bool),
              (override));
  MOCK_METHOD(content::WebContents*,
              GetWebContentsForTest,
              (SidePanelEntryId),
              (override));
  MOCK_METHOD(void, DisableAnimationsForTesting, (), (override));
  MOCK_METHOD(void, SetNoDelaysForTesting, (bool), (override));
};

// Pressing a built-in panel item delegates to SidePanelUI::Toggle() with that
// item's entry key, so that opening, switching and closing are all decided by
// the side panel rather than mirrored sidebar state.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PanelItemTogglesSidePanel) {
  MockSidePanelUI mock_ui;
  ScopedSidePanelUIForTesting scoped_ui(controller(), &mock_ui);

  const auto bookmarks_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  const auto reading_list_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kReadingList);
  ASSERT_TRUE(bookmarks_index.has_value());
  ASSERT_TRUE(reading_list_index.has_value());

  EXPECT_CALL(mock_ui, Toggle(SidePanelEntry::Key(SidePanelEntryId::kBookmarks),
                              SidePanelOpenTrigger::kToolbarButton));
  controller()->OnItemPressed(*bookmarks_index);
  testing::Mock::VerifyAndClearExpectations(&mock_ui);

  // Switching panels goes through Toggle() too; the side panel itself decides
  // whether that opens the new entry or closes the showing one.
  EXPECT_CALL(mock_ui,
              Toggle(SidePanelEntry::Key(SidePanelEntryId::kReadingList),
                     SidePanelOpenTrigger::kToolbarButton));
  controller()->OnItemPressed(*reading_list_index);
}

// The toolbar SidePanelButton acts as a "temporal pin" for the sidebar
// control view: clicking it toggles a session-only pinned state that forces
// the sidebar visible regardless of show option. The pinned state must reset
// when the show option changes. The button is hidden under kShowAlways
// because the sidebar is already always visible.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, ToolbarButtonPinning) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto* sidebar_container = GetSidebarContainerView();
  auto* button = GetSidePanelToolbarButton();
  ASSERT_TRUE(button);
  auto button_highlighted = [&]() {
    return views::InkDrop::Get(button)->GetHighlighted();
  };

  // Park the mouse at the top of the toolbar — well outside the sidebar
  // bounds — so that kShowOnMouseOver doesn't keep the sidebar visible due
  // to an incidental hover. Without this the test is sensitive to wherever
  // the OS leaves the cursor between runs.
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  ui::test::EventGenerator event_generator(
      views::GetRootWindow(browser_view->GetWidget()),
      browser_view->GetNativeWindow());
  event_generator.MoveMouseTo(
      browser_view->toolbar()->GetBoundsInScreen().CenterPoint());
  ASSERT_FALSE(sidebar_container->IsMouseHovered())
      << "Mouse should not be over the sidebar at test start";

  // Pin → assert visible/highlighted; unpin → assert hidden/unhighlighted.
  // Precondition: pinned=false, sidebar hidden. Used once per non-kShowAlways
  // show option. SCOPED_TRACE makes failures point back to the caller.
  auto verify_pin_cycle = [&]() {
    ASSERT_FALSE(controller()->sidebar_pinned())
        << "Precondition: pinned=false before pin";
    ASSERT_FALSE(sidebar_container->IsSidebarVisible())
        << "Precondition: sidebar hidden before pin";

    // Pin: sidebar snaps visible, button highlights (fade-in).
    button->button_controller()->NotifyClick();
    EXPECT_TRUE(controller()->sidebar_pinned()) << "Pin should set pinned=true";
    EXPECT_TRUE(sidebar_container->IsSidebarVisible())
        << "Pin should force sidebar visible regardless of show option";
    ASSERT_TRUE(base::test::RunUntil([&]() { return button_highlighted(); }))
        << "Pin should highlight the toolbar button";

    // Unpin: pinned flips immediately; button highlight + sidebar visibility
    // unwind asynchronously (animations).
    button->button_controller()->NotifyClick();
    EXPECT_FALSE(controller()->sidebar_pinned())
        << "Unpin should set pinned=false";
    ASSERT_TRUE(base::test::RunUntil([&]() { return !button_highlighted(); }))
        << "Unpin should clear the button highlight";
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return !sidebar_container->IsSidebarVisible();
    })) << "Unpin should hide the sidebar (current show option doesn't keep "
           "it visible without pin)";
  };

  // kShowAlways (the fixture default) → button is hidden because the sidebar
  // is always visible.
  ASSERT_EQ(SidebarService::ShowSidebarOption::kShowAlways,
            service->GetSidebarShowOption());
  EXPECT_FALSE(button->GetVisible())
      << "Toolbar button must be hidden under kShowAlways";

  // Switch to kShowNever so the button becomes visible and the sidebar hides.
  service->SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowNever);
  EXPECT_TRUE(button->GetVisible())
      << "Toolbar button must be visible under kShowNever";
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !sidebar_container->IsSidebarVisible();
  })) << "Sidebar should hide after switching to kShowNever";

  {
    SCOPED_TRACE("kShowNever");
    verify_pin_cycle();
  }

  // Pin again, then change the show option → pinned must reset to false and
  // the sidebar must follow the new option (kShowOnMouseOver, mouse parked
  // outside sidebar → hidden).
  button->button_controller()->NotifyClick();
  ASSERT_TRUE(controller()->sidebar_pinned())
      << "Pinning again should set pinned=true (precondition for reset test)";
  ASSERT_TRUE(sidebar_container->IsSidebarVisible())
      << "Sidebar should be visible while pinned (precondition)";
  ASSERT_TRUE(base::test::RunUntil([&]() { return button_highlighted(); }))
      << "Button should be highlighted while pinned (precondition)";

  service->SetSidebarShowOption(
      SidebarService::ShowSidebarOption::kShowOnMouseOver);
  EXPECT_FALSE(controller()->sidebar_pinned())
      << "Changing show option must reset pinned state to false";
  EXPECT_TRUE(button->GetVisible())
      << "Toolbar button must be visible under kShowOnMouseOver";
  ASSERT_TRUE(base::test::RunUntil([&]() { return !button_highlighted(); }))
      << "Button highlight should fade off after pinned reset";
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !sidebar_container->IsSidebarVisible();
  })) << "Sidebar should hide once pinned is reset under kShowOnMouseOver "
         "(mouse is not over sidebar in tests)";

  {
    SCOPED_TRACE("kShowOnMouseOver");
    verify_pin_cycle();
  }

  // Switching back to kShowAlways re-hides the toolbar button.
  service->SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowAlways);
  EXPECT_FALSE(button->GetVisible())
      << "Toolbar button must be hidden again under kShowAlways";
  EXPECT_FALSE(controller()->sidebar_pinned())
      << "Pinned state must remain false after returning to kShowAlways";
}

// Verifies that pinning the sidebar highlights the toolbar button and that the
// highlight survives theme changes (regression test for when OnThemeChanged()
// was clearing the ink-drop highlight state).
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest,
                       ButtonHighlightPersistedAfterThemeChange) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto* theme_service =
      ThemeServiceFactory::GetForProfile(browser()->GetProfile());
  auto* button = GetSidePanelToolbarButton();
  ASSERT_TRUE(button);

  // Set initial theme.
  theme_service->SetBrowserColorScheme(
      ThemeService::BrowserColorScheme::kLight);

  auto button_highlighted = [&]() {
    return views::InkDrop::Get(button)->GetHighlighted();
  };

  // Switch to kShowNever so the toolbar button is visible.
  service->SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowNever);
  ASSERT_TRUE(button->GetVisible());

  // Pin the sidebar — button should become highlighted.
  button->button_controller()->NotifyClick();
  ASSERT_TRUE(controller()->sidebar_pinned());
  ASSERT_TRUE(base::test::RunUntil([&]() { return button_highlighted(); }))
      << "Button should be highlighted after pinning";

  // Switch to dark theme — this previously cleared the ink-drop highlight.
  theme_service->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  EXPECT_TRUE(button_highlighted())
      << "Button highlight should be preserved after switching to dark theme";

  // Switch back to light theme — highlight must survive this change too.
  theme_service->SetBrowserColorScheme(
      ThemeService::BrowserColorScheme::kLight);
  EXPECT_TRUE(button_highlighted())
      << "Button highlight should be preserved after switching to light theme";
}

// Exercises the side panel's own rounded outline (installed by
// SidePanel::UpdateBorderInsets() from the insets that
// BraveBrowserViewTabbedLayoutImpl::CalculateSidePanelInsets() computes).
// An open panel is itself a rounded-corners trigger, so the outline is
// installed even with the pref off:
//   * the border reserves a slim 1px gap on the top/inner edges (where the
//     header/content would otherwise be flush with the panel edge) so the
//     outline has room to show on all four sides, and
//   * the outer edge reserves either the slim gap or the wider window margin
//     depending on whether the sidebar is between the panel and the window
//     edge.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, PanelRoundedOutline) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto* side_panel = browser_view()->side_panel();
  side_panel->DisableAnimationsForTesting();
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());

  // Pref off, so only the open panel can bring the outline in.
  prefs->SetBoolean(kWebViewRoundedCorners, false);
  panel_ui->Toggle();
  ASSERT_TRUE(base::test::RunUntil([&]() { return side_panel->GetVisible(); }));
  RunScheduledLayouts();

  // If panel has header, top insets include the header height.
  int header_height = 0;
  if (auto* header = side_panel->GetHeaderView<BraveSidePanelHeader>()) {
    header_height = header->height();
  }

  // The border reserves a 1px gap on the top edge and the full content margin
  // on the content-facing (inner) edge, where the resize strip lives. The
  // sidebar is visible here, so it sits between the panel and the window edge
  // and supplies the outer gap itself through its buttons' padding -- the panel
  // only needs the outline there.
  ASSERT_TRUE(GetSidebarContainerView()->IsSidebarVisible());
  {
    const gfx::Insets insets = side_panel->GetInsets();
    constexpr int kOutlineThickness = 1;
    EXPECT_EQ(kOutlineThickness, insets.top() - header_height)
        << "1px top gap reserved for the outline";
    EXPECT_EQ(kRoundedCornersContentsViewMargin + kOutlineThickness,
              insets.left())
        << "content-facing gap matches the main content's margin";
    EXPECT_EQ(kRoundedCornersContentsOutlineThickness, insets.right())
        << "sidebar visible: outer-side gap is just the outline, since the "
           "sidebar supplies the margin";
  }

  // Hide the sidebar: the panel's outer edge now faces the window chrome
  // directly, so it reserves the full margin to align with the main content.
  service->SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowNever);
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !GetSidebarContainerView()->IsSidebarVisible(); }));
  RunScheduledLayouts();
  EXPECT_EQ(kRoundedCornersContentsViewMargin +
                kRoundedCornersContentsOutlineThickness,
            side_panel->GetInsets().right())
      << "sidebar hidden: outer-side gap matches main content (margin + "
         "outline thickness)";
}

IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, SidebarItemHighlightState) {
  auto* panel_ui = SidePanelUI::From(browser());
  auto* side_panel = browser_view()->side_panel();
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto items_contents_view = GetSidebarItemsContentsView(controller());
  SidebarContainerView* sidebar = GetSidebarContainerView();

  side_panel->DisableAnimationsForTesting();

  // Start with sidebar hidden so we can drive visibility entirely through
  // ToggleSidebarPinning below.
  service->SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowNever);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !sidebar->IsSidebarVisible(); }));

  // Open a panel to establish an active sidebar item whose ink drop we can
  // inspect. The sidebar must still be hidden afterwards (kShowNever).
  panel_ui->Toggle();
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return panel_ui->IsSidePanelShowing(); }));
  RunScheduledLayouts();
  EXPECT_FALSE(sidebar->IsSidebarVisible());
  const auto active_index = model()->active_index();
  ASSERT_TRUE(active_index);

  // Show the sidebar and verify the active item's ink drop is highlighted.
  // This was broken: ShowSidebar() didn't re-sync item state, and
  // SetActiveState() short-circuited when active_ hadn't changed, so the ink
  // drop remained HIDDEN even though the item was active.
  controller()->ToggleSidebarPinning();
  EXPECT_TRUE(sidebar->IsSidebarVisible());
  auto* active_item_view = views::AsViewClass<SidebarItemView>(
      items_contents_view->children()[*active_index].get());
  ASSERT_TRUE(active_item_view);
  auto* ink_drop = views::InkDrop::Get(active_item_view)->GetInkDrop();
  EXPECT_EQ(views::InkDropState::ACTIVATED, ink_drop->GetTargetInkDropState());

  // Hide and re-show to confirm the fix holds across multiple toggle cycles.
  controller()->ToggleSidebarPinning();
  EXPECT_FALSE(sidebar->IsSidebarVisible());
  EXPECT_EQ(views::InkDropState::HIDDEN, ink_drop->GetTargetInkDropState());

  controller()->ToggleSidebarPinning();
  EXPECT_TRUE(sidebar->IsSidebarVisible());
  EXPECT_EQ(views::InkDropState::ACTIVATED, ink_drop->GetTargetInkDropState());
}

// The control view clips to its layer bounds (see
// SidebarContainerView::AddChildViews), so it must never be laid out narrower
// than its children or the overhang is silently cut off. Its width is the
// button width in every rounded-corners / alignment combination, and no border
// is installed: the gap toward the contents is supplied by the buttons' own
// horizontal padding plus a zeroed contents margin on the sidebar side.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest,
                       ControlViewWidthIgnoresRoundedCorners) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* control_view = GetSidebarControlView();
  const int button_width =
      SidebarButtonView::kSidebarButtonSize + SidebarButtonView::kMargin * 2;

  // Default: sidebar on right (kSidePanelHorizontalAlignment = true).
  ASSERT_FALSE(IsSidebarUIOnLeft());

  for (const bool rounded_corners : {false, true}) {
    for (const bool on_left : {false, true}) {
      SCOPED_TRACE(absl::StrFormat("rounded_corners=%d on_left=%d",
                                   rounded_corners, on_left));

      prefs->SetBoolean(kWebViewRoundedCorners, rounded_corners);
      prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, !on_left);
      RunScheduledLayouts();
      ASSERT_EQ(on_left, IsSidebarUIOnLeft());

      EXPECT_FALSE(control_view->GetBorder())
          << "no border should be installed on the control view";
      EXPECT_EQ(button_width, control_view->GetPreferredSize().width())
          << "control view must stay as wide as its buttons";
    }
  }
}

// Regression test for https://github.com/brave/brave-browser/issues/59817: the
// focus ring around sidebar items was cut off when the vertical tab strip was
// on the same side as the sidebar, because the strip's host view was sized 3px
// narrower than the strip itself and the strip painted the difference over the
// sidebar's edge. Covers both halves of that:
//   * the strip and the sidebar must not overlap, and
//   * every button must stay inside the layers that clip it
//     (SidebarControlView and SidebarItemsScrollView both mask to bounds), so
//     the focus ring it paints stays whole.
// Swept over every sidebar/strip side combination, since only the same-side
// ones put chrome on both of the sidebar's edges at once.
//
// Only the horizontal extent is checked: the items contents view is
// deliberately offset vertically when scrolled, so vertical overflow is by
// design.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTest, SidebarButtonsStayWithinClipBounds) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(kWebViewRoundedCorners, true);

  brave::ToggleVerticalTabStrip(browser());
  ASSERT_TRUE(
      VerticalTabController::From(browser())->ShouldShowBraveVerticalTabs());

  auto* control_view = GetSidebarControlView();
  auto* scroll_view = GetSidebarItemsScrollView(controller());
  auto items_contents_view = GetSidebarItemsContentsView(controller());

  // Reports the full geometry on failure: knowing which view is too narrow and
  // by how much is what pins down a clip like this.
  auto expect_horizontally_inside = [](views::View* child, views::View* clipper,
                                       std::string_view what) {
    gfx::RectF rect(child->GetLocalBounds());
    views::View::ConvertRectToTarget(child, clipper, &rect);
    const gfx::Rect bounds = gfx::ToEnclosingRect(rect);
    const gfx::Rect clip = clipper->GetLocalBounds();
    const std::string detail = absl::StrFormat(
        "%s: bounds=%s in clip=%s (child %s pref=%s, clipper %s pref=%s)", what,
        bounds.ToString(), clip.ToString(), child->GetClassName(),
        child->GetPreferredSize().ToString(), clipper->GetClassName(),
        clipper->GetPreferredSize().ToString());
    // Host containment is the proxy for the focus ring fitting. The ring's own
    // view bounds are deliberately the host outset by
    // `halo_thickness + kFocusRingOutset`, so they always exceed the host and
    // are not a useful thing to assert; what it paints is the highlight path
    // (inset by SidebarButtonView::kMargin) outset by the same budget, which
    // lands exactly on the host bounds. So a host that fits has a ring that
    // fits -- with zero slack, hence the static_assert on kMargin.
    EXPECT_GE(bounds.x(), clip.x()) << "overhangs on the left -- " << detail;
    EXPECT_LE(bounds.right(), clip.right())
        << "overhangs on the right -- " << detail;
  };

  for (const bool sidebar_on_left : {false, true}) {
    for (const bool vtab_on_right : {false, true}) {
      SCOPED_TRACE(absl::StrFormat("sidebar_on_left=%d vtab_on_right=%d",
                                   sidebar_on_left, vtab_on_right));

      prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, !sidebar_on_left);
      prefs->SetBoolean(prefs::kVerticalTabsOnRight, vtab_on_right);
      RunScheduledLayouts();
      ASSERT_EQ(sidebar_on_left, IsSidebarUIOnLeft());
      ASSERT_TRUE(GetSidebarContainerView()->IsSidebarVisible());

      SCOPED_TRACE(absl::StrFormat(
          "container=%s control=%s scroll=%s items_contents=%s",
          GetSidebarContainerView()->bounds().ToString(),
          control_view->bounds().ToString(), scroll_view->bounds().ToString(),
          items_contents_view->bounds().ToString()));

      for (views::View* child : control_view->children()) {
        if (child->GetVisible()) {
          expect_horizontally_inside(child, control_view, "control view child");
        }
      }

      ASSERT_FALSE(items_contents_view->children().empty());
      for (views::View* item : items_contents_view->children()) {
        if (item->GetVisible()) {
          expect_horizontally_inside(item, scroll_view, "sidebar item");
        }
      }

      // The sidebar and the vertical tab strip must abut, not overlap. An
      // overlap lets the strip paint over the sidebar's edge, covering its
      // focus ring -- indistinguishable from a clip on screen, and the actual
      // cause of #59817. Screen coordinates sidestep the stored-vs-mirrored
      // distinction.
      //
      // Check the strip *container*, not the host: the container sizes itself
      // from the region view's preferred width while the sidebar is positioned
      // against the host's, so only the container reveals the overflow.
      const gfx::Rect sidebar_screen =
          GetSidebarContainerView()->GetBoundsInScreen();
      const gfx::Rect vtab_host_screen =
          GetVerticalTabsContainer()->GetBoundsInScreen();
      const gfx::Rect vtab_strip_screen =
          browser_view()
              ->vertical_tab_strip_container_view()
              ->GetBoundsInScreen();
      EXPECT_FALSE(sidebar_screen.Intersects(vtab_host_screen))
          << "sidebar " << sidebar_screen.ToString()
          << " overlaps vertical tab host " << vtab_host_screen.ToString();
      EXPECT_FALSE(sidebar_screen.Intersects(vtab_strip_screen))
          << "sidebar " << sidebar_screen.ToString()
          << " overlaps vertical tab strip " << vtab_strip_screen.ToString()
          << " (host " << vtab_host_screen.ToString() << ")";
    }
  }
}

class SidebarBrowserTestWithFocusMode : public SidebarBrowserTest {
 public:
  SidebarBrowserTestWithFocusMode() {
    feature_list_.InitAndEnableFeature(::features::kBraveFocusMode);
  }
  ~SidebarBrowserTestWithFocusMode() override = default;

  FocusModeController* focus_mode_controller() {
    return FocusModeController::From(browser());
  }

  void SetSidebarShowOption(SidebarService::ShowSidebarOption option) {
    SidebarServiceFactory::GetForProfile(browser()->GetProfile())
        ->SetSidebarShowOption(option);
  }

  // Moves the cursor into the sidebar's hot corner and dispatches a mouse move,
  // mirroring the mechanism used by ShowSidebarOnMouseOverTest.
  void MoveMouseToSidebarHotCorner() {
    browser_view()->DeprecatedLayoutImmediately();
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        prefs::kSidePanelHorizontalAlignment, false);

    gfx::Point hot_corner =
        browser_view()->GetBoundingBoxInScreenForMouseOverHandling().origin();
    hot_corner.Offset(2, 2);
    display::Screen::Get()->SetCursorScreenPointForTesting(hot_corner);
    HandleBrowserWindowMouseEvent();
  }

 private:
  base::test::ScopedFeatureList feature_list_;
  display::test::TestScreen screen_{/*create_display=*/true,
                                    /*register_screen=*/true};
};

// While Focus Mode is active, an always-shown sidebar switches to hover-driven
// auto-hide, then returns to always-shown when Focus Mode is disabled.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithFocusMode,
                       AlwaysShownSidebarAutoHidesInFocusMode) {
  SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowAlways);

  auto* sidebar_container = GetSidebarContainerView();
  ASSERT_TRUE(focus_mode_controller());
  ASSERT_TRUE(sidebar_container->IsSidebarVisible());

  // Enabling Focus Mode auto-hides the always-shown sidebar.
  focus_mode_controller()->SetEnabled(true);
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());

  // The sidebar is now hover-driven: moving into the hot corner reveals it.
  MoveMouseToSidebarHotCorner();
  EXPECT_TRUE(sidebar_container->IsSidebarVisible());

  // Disabling Focus Mode restores the always-shown behavior.
  focus_mode_controller()->SetEnabled(false);
  EXPECT_TRUE(sidebar_container->IsSidebarVisible());
}

// Focus Mode must not reveal a sidebar the user has chosen to never show.
IN_PROC_BROWSER_TEST_F(SidebarBrowserTestWithFocusMode,
                       NeverShownSidebarStaysHiddenInFocusMode) {
  SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowNever);

  auto* sidebar_container = GetSidebarContainerView();
  ASSERT_FALSE(sidebar_container->IsSidebarVisible());

  focus_mode_controller()->SetEnabled(true);
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());

  focus_mode_controller()->SetEnabled(false);
  EXPECT_FALSE(sidebar_container->IsSidebarVisible());
}

#if BUILDFLAG(ENABLE_TOR)
class SidebarTorBrowserTest : public SidebarBrowserTest {
 public:
  SidebarTorBrowserTest() = default;
  ~SidebarTorBrowserTest() override = default;

  void SetUpOnMainThread() override {
    SidebarBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_test_server()->RegisterRequestMonitor(base::BindRepeating(
        &SidebarTorBrowserTest::MonitorRequest, base::Unretained(this)));
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  // Runs on the test server's IO thread.
  void MonitorRequest(const net::test_server::HttpRequest& request) {
    if (request.relative_url != "/favicon.ico") {
      return;
    }
    const auto host = request.headers.find("Host");
    if (host == request.headers.end()) {
      return;
    }
    if (host->second.starts_with("tor-only.test")) {
      ++tor_item_favicon_requests_;
    } else if (host->second.starts_with("regular-only.test")) {
      ++regular_item_favicon_requests_;
    }
  }

  std::atomic<int> tor_item_favicon_requests_ = 0;
  std::atomic<int> regular_item_favicon_requests_ = 0;
};

// A web item's favicon falls back to ImageFetcherService. A Tor window's
// request must go through Tor rather than straight to the item's host. The Tor
// proxy is not reachable in tests, so any request for the Tor item's favicon
// that reaches the test server has bypassed Tor.
IN_PROC_BROWSER_TEST_F(SidebarTorBrowserTest,
                       TorWindowSidebarFaviconNotFetchedOutsideTor) {
  BrowserWindowInterface* tor_browser =
      TorProfileManager::SwitchToTorProfile(browser()->GetProfile());
  ASSERT_TRUE(tor_browser);
  Profile* tor_profile = tor_browser->GetProfile();
  ASSERT_TRUE(tor_profile->IsTor());
  ASSERT_TRUE(sidebar::SidebarController::From(tor_browser));

  // Add a web item in the Tor window. Its favicon is not in the regular
  // profile's favicon database, which is the normal case for a page that was
  // only visited over Tor.
  SidebarServiceFactory::GetForProfile(tor_profile)
      ->AddItem(SidebarItem::CreateWebTabItem(
          embedded_test_server()->GetURL("tor-only.test", "/"), u"tor-only"));

  // Opening another Tor window builds a new SidebarModel, which fetches the
  // favicon of every stored item again.
  chrome::OpenEmptyWindow(tor_profile);

  // Control: a web item added in the regular window still gets its favicon
  // from the network. Waiting for it makes sure the favicon lookups had time
  // to run.
  SidebarServiceFactory::GetForProfile(browser()->GetProfile())
      ->AddItem(SidebarItem::CreateWebTabItem(
          embedded_test_server()->GetURL("regular-only.test", "/"),
          u"regular-only"));
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return regular_item_favicon_requests_ > 0; }));

  // Give any late request from the Tor windows a chance to arrive.
  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, run_loop.QuitClosure(), TestTimeouts::tiny_timeout());
  run_loop.Run();

  EXPECT_EQ(0, tor_item_favicon_requests_);
}
#endif  // BUILDFLAG(ENABLE_TOR)

}  // namespace sidebar
