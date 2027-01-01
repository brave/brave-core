/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>

#include "base/command_line.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/ui/tabs/brave_tab_menu_model.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/switches.h"
#include "brave/browser/ui/views/tabs/brave_browser_tab_strip_controller.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/split_tab_menu_model.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_menu_model_delegate.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/browser_tab_strip_controller.h"
#include "chrome/browser/ui/views/tabs/tab/tab_context_menu_controller.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/grit/brave_components_strings.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/components/containers/core/browser/containers_test_utils.h"
#include "brave/components/containers/core/common/features.h"
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

class BraveTabMenuBrowserTest : public InProcessBrowserTest {
 public:
  BraveTabMenuBrowserTest() = default;
  ~BraveTabMenuBrowserTest() override = default;

 protected:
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

  BrowserWindowInterface* CreateBrowser(bool incognito) {
    if (incognito) {
      return chrome::OpenEmptyWindow(
          browser()->GetProfile()->GetPrimaryOTRProfile(
              /*create_if_needed=*/true),
          /*should_trigger_session_restore=*/false);
    }
    return chrome::OpenEmptyWindow(browser()->GetProfile(),
                                   /*should_trigger_session_restore=*/false);
  }

  void AddTabs(BrowserWindowInterface* browser,
               int new_tab_count,
               int pinned_tab_count) {
    std::vector expected = {browser->GetTabStripModel()->GetWebContentsAt(0)};
    for (int i = 0; i < new_tab_count; ++i) {
      expected.push_back(chrome::AddAndReturnTabAt(browser, GURL(),
                                                   /*index=*/-1,
                                                   /*foreground=*/false));
    }
    for (int i = 0; i < pinned_tab_count; ++i) {
      browser->GetTabStripModel()->SetTabPinned(i, true);
    }
  }

  std::vector<content::WebContents*> GetWebContentses(
      BrowserWindowInterface* browser) {
    std::vector<content::WebContents*> web_contentses;
    const auto count = browser->GetTabStripModel()->count();
    for (int i = 0; i < count; i++) {
      web_contentses.push_back(
          browser->GetTabStripModel()->GetWebContentsAt(i));
    }
    return web_contentses;
  }
};

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest, Basics) {
  auto menu = CreateMenuControllerAt(0);
  CreateMenuModelAt(menu.get(), 0);

  // All items are disable state when there is only one tab.
  EXPECT_FALSE(menu->IsCommandIdEnabled(TabStripModel::CommandRestoreTab));
  EXPECT_FALSE(menu->IsCommandIdEnabled(TabStripModel::CommandBookmarkAllTabs));

  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  // Still restore tab menu is disabled because there is no closed tab.
  EXPECT_FALSE(menu->IsCommandIdEnabled(TabStripModel::CommandRestoreTab));
  // Bookmark all tabs item is enabled if the number of tabs are 2 or more.
  EXPECT_TRUE(menu->IsCommandIdEnabled(TabStripModel::CommandBookmarkAllTabs));

  // When a tab is closed, restore tab menu item is enabled.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("brave://version/")));
  chrome::CloseTab(browser());
  EXPECT_TRUE(menu->IsCommandIdEnabled(TabStripModel::CommandRestoreTab));
  EXPECT_FALSE(menu->IsCommandIdEnabled(TabStripModel::CommandBookmarkAllTabs));
}

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest, CopyLinks) {
  const GURL url1("data:text/html,1");
  const GURL url2("data:text/html,2");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url1));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), url2, WindowOpenDisposition::NEW_FOREGROUND_TAB,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  auto* tab_strip_model = browser()->tab_strip_model();
  ASSERT_EQ(tab_strip_model->count(), 2);

  auto read_clipboard = [] {
    base::test::TestFuture<std::u16string> future;
    ui::Clipboard::GetForCurrentThread()->ReadText(
        ui::ClipboardBuffer::kCopyPaste, std::nullopt, future.GetCallback());
    return future.Take();
  };

  // Only the clicked tab's link is copied when it isn't part of a selection.
  auto menu = CreateMenuControllerAt(1);
  auto* menu_model = CreateMenuModelAt(menu.get(), 1);
  ASSERT_TRUE(menu_model->GetIndexOfCommandId(TabStripModel::CommandCopyURL)
                  .has_value());
  EXPECT_TRUE(menu->IsCommandIdEnabled(TabStripModel::CommandCopyURL));
  menu->ExecuteCommand(TabStripModel::CommandCopyURL, /*event_flags=*/0);
  EXPECT_EQ(read_clipboard(), u"data:text/html,2");

  // All selected tabs' links are copied, one per line, in tab order.
  tab_strip_model->AddSelectionFromAnchorTo(0);
  menu = CreateMenuControllerAt(0);
  CreateMenuModelAt(menu.get(), 0);
  menu->ExecuteCommand(TabStripModel::CommandCopyURL, /*event_flags=*/0);
#if BUILDFLAG(IS_WIN)
  EXPECT_EQ(read_clipboard(), u"data:text/html,1\r\ndata:text/html,2");
#else
  EXPECT_EQ(read_clipboard(), u"data:text/html,1\ndata:text/html,2");
#endif
}

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest,
                       BringAllTabsToThisWindow_VisibleWhenOtherBrowserExists) {
  auto is_command_visible = [&]() {
    auto menu = CreateMenuControllerAt(0);
    auto* menu_model = CreateMenuModelAt(menu.get(), 0);
    return menu_model
        ->GetIndexOfCommandId(TabStripModel::CommandBringAllTabsToThisWindow)
        .has_value();
  };

  // No other browser exists, so the command is not visible.
  EXPECT_FALSE(is_command_visible());

  // Open a new browser and the command becomes visible.
  auto* new_browser = CreateBrowser(/*incognito=*/false);
  ASSERT_FALSE(new_browser->GetTabStripModel()->empty());
  EXPECT_TRUE(is_command_visible());

  // Close the new browser and the command becomes invisible again.
  CloseBrowserSynchronously(new_browser);
  EXPECT_FALSE(is_command_visible());

  // New incognito window shouldn't affect the visibility of the command.
  new_browser = CreateBrowser(/*incognito=*/true);
  ASSERT_FALSE(new_browser->GetTabStripModel()->empty());
  EXPECT_FALSE(is_command_visible());
}

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest,
                       BringAllTabsToThisWindow_TabsInOrder) {
  // Each window needs its own pinned tabs.
  browser()->GetProfile()->GetPrefs()->SetBoolean(brave_tabs::kSharedPinnedTab,
                                                  false);

  // Prepare a new browser with multiple tabs.
  auto* new_browser = CreateBrowser(/*incognito=*/false);
  constexpr auto kNewTabCount = 4;
  constexpr auto kPinnedTabCount = 2;
  AddTabs(new_browser, kNewTabCount, kPinnedTabCount);
  ASSERT_EQ(new_browser->GetTabStripModel()->count(), kNewTabCount + 1);
  ASSERT_EQ(new_browser->GetTabStripModel()->IndexOfFirstNonPinnedTab(),
            kPinnedTabCount);
  auto expected = GetWebContentses(new_browser);

  auto* tab_strip_model = browser()->GetTabStripModel();
  AddTabs(browser(), /*new_tab_count*/ 1, /*pinned_tab*/ 1);
  ASSERT_EQ(tab_strip_model->count(), 2);
  ASSERT_TRUE(tab_strip_model->IsTabPinned(0));
  ASSERT_FALSE(tab_strip_model->IsTabPinned(1));

  // All other unpinned tab should be appended after the existing tabs.
  expected.insert(expected.begin() + kPinnedTabCount,
                  tab_strip_model->GetWebContentsAt(1));
  expected.insert(expected.begin(), tab_strip_model->GetWebContentsAt(0));

  // Bring all tabs to this browser
  auto menu = CreateMenuControllerAt(0);
  auto* menu_model = CreateMenuModelAt(menu.get(), 0);
  ASSERT_TRUE(
      menu_model
          ->GetIndexOfCommandId(TabStripModel::CommandBringAllTabsToThisWindow)
          .has_value());
  menu->ExecuteCommand(TabStripModel::CommandBringAllTabsToThisWindow,
                       /*event_flags=*/0);

  // The tabs should be moved to the current browser in the order.
  EXPECT_EQ(tab_strip_model->IndexOfFirstNonPinnedTab(), kPinnedTabCount + 1);
  EXPECT_THAT(GetWebContentses(browser()), testing::ElementsAreArray(expected));
}

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest,
                       BringAllTabsToThisWindow_MultipleWindows) {
  auto* new_browser_1 = CreateBrowser(/*incognito=*/false);
  AddTabs(new_browser_1, /*new_tab_count=*/2, /*pinned_tab_count=*/0);
  auto tab_count = new_browser_1->GetTabStripModel()->count();

  auto* new_browser_2 = CreateBrowser(/*incognito=*/false);
  AddTabs(new_browser_2, /*new_tab_count=*/3, /*pinned_tab_count=*/0);
  tab_count += new_browser_2->GetTabStripModel()->count();

  auto* incognito_browser = CreateBrowser(/*incognito=*/true);
  AddTabs(incognito_browser, /*new_tab_count=*/4, /*pinned_tab_count=*/0);
  const auto incognito_tab_count =
      incognito_browser->GetTabStripModel()->count();

  auto menu = CreateMenuControllerAt(0);
  auto* menu_model = CreateMenuModelAt(menu.get(), 0);
  ASSERT_TRUE(
      menu_model
          ->GetIndexOfCommandId(TabStripModel::CommandBringAllTabsToThisWindow)
          .has_value());
  menu->ExecuteCommand(TabStripModel::CommandBringAllTabsToThisWindow,
                       /*event_flags=*/0);

  EXPECT_EQ(browser()->tab_strip_model()->count(), tab_count + 1);
  EXPECT_EQ(incognito_browser->GetTabStripModel()->count(),
            incognito_tab_count);
}

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest,
                       SplitViewMenuCustomizationTest) {
  // Smoke test for normal tab closing to verify split view's tab closing
  // customization doesn't affect original tab closing behavior.
  auto* tab_strip_model = browser()->tab_strip_model();

  // Create another normal tab.
  chrome::AddTabAt(browser(), GURL(), -1, /*foreground*/ true);

  // Now we have two normal tab at 0 and 1.
  EXPECT_EQ(2, tab_strip_model->count());
  EXPECT_EQ(1, tab_strip_model->active_index());
  {
    // Cache tab at 0's handle to check it's not closed when closing active tab
    // at 1 via tab context menu.
    auto tab0_handle = tab_strip_model->GetTabAtIndex(0)->GetHandle();
    auto menu = CreateMenuControllerAt(1);
    CreateMenuModelAt(menu.get(), 1);
    menu->ExecuteCommand(TabStripModel::CommandCloseTab,
                         /*event_flags=*/0);
    EXPECT_EQ(1, tab_strip_model->count());
    EXPECT_EQ(0, tab_strip_model->active_index());
    EXPECT_EQ(tab0_handle, tab_strip_model->GetTabAtIndex(0)->GetHandle());
  }

  // Create another normal tab.
  chrome::AddTabAt(browser(), GURL(), -1, /*foreground*/ false);

  // Now we have two normal tab at 0 and 1.
  EXPECT_EQ(2, tab_strip_model->count());
  EXPECT_EQ(0, tab_strip_model->active_index());
  {
    // Cache tab at 0's handle to check it's not closed when closing inactive
    // tab at 1 via tab context menu.
    auto tab0_handle = tab_strip_model->GetTabAtIndex(0)->GetHandle();
    auto menu = CreateMenuControllerAt(1);
    CreateMenuModelAt(menu.get(), 1);
    menu->ExecuteCommand(TabStripModel::CommandCloseTab,
                         /*event_flags=*/0);
    EXPECT_EQ(tab0_handle, tab_strip_model->GetTabAtIndex(0)->GetHandle());
  }

  // Now we have one normal tab at 0.
  EXPECT_EQ(1, tab_strip_model->count());
  EXPECT_EQ(0, tab_strip_model->active_index());

  // Check split view context menu with normal tab.
  {
    auto menu = CreateMenuControllerAt(0);
    auto* menu_model = CreateMenuModelAt(menu.get(), 0);
    auto index =
        menu_model->GetIndexOfCommandId(TabStripModel::CommandAddToSplit);
    ASSERT_TRUE(index.has_value());
    EXPECT_FALSE(menu_model->IsNewFeatureAt(*index));
  }

  // Create another normal tab.
  chrome::AddTabAt(browser(), GURL(), -1, /*foreground*/ true);

  // Now we have two normal tab at 0 and 1.
  EXPECT_EQ(2, tab_strip_model->count());
  EXPECT_EQ(1, tab_strip_model->active_index());

  // Create split tabs with tab at 1 and 2.
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);

  // Now we have one normal tab at 0 and split tab at 1 and 2.
  EXPECT_EQ(3, tab_strip_model->count());
  EXPECT_EQ(2, tab_strip_model->active_index());

  // split tab's context menu has arrange command.
  {
    auto menu = CreateMenuControllerAt(2);
    auto* menu_model = CreateMenuModelAt(menu.get(), 2);
    auto index =
        menu_model->GetIndexOfCommandId(TabStripModel::CommandArrangeSplit);
    ASSERT_TRUE(index.has_value());
    EXPECT_FALSE(menu_model->IsNewFeatureAt(*index));

    // Execute close tab menu on tab at 2 and check only that active tab is
    // closed from split tab.
    auto tab1_handle = tab_strip_model->GetTabAtIndex(1)->GetHandle();
    menu->ExecuteCommand(TabStripModel::CommandCloseTab,
                         /*event_flags=*/0);
    EXPECT_EQ(2, tab_strip_model->count());
    EXPECT_EQ(1, tab_strip_model->active_index());
    EXPECT_EQ(tab1_handle, tab_strip_model->GetTabAtIndex(1)->GetHandle());
  }

  // Create split tabs with tab at 1 and 2.
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);

  // Now we have one normal tab at 0 and split tab at 1 and 2.
  EXPECT_EQ(3, tab_strip_model->count());
  EXPECT_EQ(2, tab_strip_model->active_index());

  // split tab's context menu has arrange command.
  {
    auto tab2_handle = tab_strip_model->GetTabAtIndex(2)->GetHandle();
    auto menu = CreateMenuControllerAt(1);
    CreateMenuModelAt(menu.get(), 1);
    // Execute close tab menu on tab at 1 and check only that inactive tab is
    // closed from split tab.
    menu->ExecuteCommand(TabStripModel::CommandCloseTab,
                         /*event_flags=*/0);
    EXPECT_EQ(2, tab_strip_model->count());
    EXPECT_EQ(1, tab_strip_model->active_index());
    EXPECT_EQ(tab2_handle, tab_strip_model->GetTabAtIndex(1)->GetHandle());
  }

  // Create split tabs with tab at 1 and 2.
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);

  // Now we have one normal tab at 0 and split tab at 1 and 2.
  EXPECT_EQ(3, tab_strip_model->count());
  EXPECT_EQ(2, tab_strip_model->active_index());

  // Close normal tab when split tab is active and check only that normal tab is
  // closed.
  {
    auto normal_tab_handle = tab_strip_model->GetTabAtIndex(0)->GetHandle();
    auto menu = CreateMenuControllerAt(0);
    menu->ExecuteCommand(TabStripModel::CommandCloseTab,
                         /*event_flags=*/0);
    EXPECT_EQ(2, tab_strip_model->count());
    EXPECT_EQ(1, tab_strip_model->active_index());
    EXPECT_NE(normal_tab_handle,
              tab_strip_model->GetTabAtIndex(0)->GetHandle());
    EXPECT_NE(normal_tab_handle,
              tab_strip_model->GetTabAtIndex(1)->GetHandle());
    // Now we have one split view at tab 0 and 1.
  }

  // Create another normal tab at 0.
  chrome::AddTabAt(browser(), GURL(), 0, /*foreground*/ true);

  // Now we have one normal tab at 0 and split tab at 1 and 2.
  EXPECT_EQ(3, tab_strip_model->count());
  EXPECT_EQ(0, tab_strip_model->active_index());

  // Close normal tab when split tab is active and check only that normal tab is
  // closed.
  {
    auto normal_tab_handle = tab_strip_model->GetTabAtIndex(0)->GetHandle();
    auto menu = CreateMenuControllerAt(0);
    menu->ExecuteCommand(TabStripModel::CommandCloseTab,
                         /*event_flags=*/0);
    EXPECT_EQ(2, tab_strip_model->count());
    EXPECT_NE(normal_tab_handle,
              tab_strip_model->GetTabAtIndex(0)->GetHandle());
    EXPECT_NE(normal_tab_handle,
              tab_strip_model->GetTabAtIndex(1)->GetHandle());
    // Now we have one split view at tab 0 and 1.
  }

  // Create another normal tab at 0.
  chrome::AddTabAt(browser(), GURL(), 0, /*foreground*/ false);
  tab_strip_model->ActivateTabAt(2);

  // Now we have one normal tab at 0 and split tab at 1 and 2.
  EXPECT_EQ(3, tab_strip_model->count());
  EXPECT_EQ(2, tab_strip_model->active_index());
  {
    auto menu = CreateMenuControllerAt(2);
    auto* menu_model = CreateMenuModelAt(menu.get(), 2);
    auto index =
        menu_model->GetIndexOfCommandId(TabStripModel::CommandArrangeSplit);
    ASSERT_TRUE(index);
    EXPECT_FALSE(menu_model->IsNewFeatureAt(*index));
    auto* arrange_split_menu_model =
        static_cast<BraveTabMenuModel*>(menu_model)
            ->arrange_split_view_submenu_for_testing();
    ASSERT_TRUE(arrange_split_menu_model);
    index = arrange_split_menu_model->GetIndexOfCommandId(
        SplitTabMenuModel::GetCommandIdInt(
            SplitTabMenuModel::CommandId::kReversePosition));
    ASSERT_TRUE(index);
    EXPECT_EQ(l10n_util::GetStringUTF16(IDS_IDC_SWAP_SPLIT_VIEW),
              arrange_split_menu_model->GetLabelAt(*index));
    index = arrange_split_menu_model->GetIndexOfCommandId(
        SplitTabMenuModel::GetCommandIdInt(
            SplitTabMenuModel::CommandId::kExitSplit));
    ASSERT_TRUE(index);
    EXPECT_EQ(l10n_util::GetStringUTF16(IDS_IDC_BREAK_TILE),
              arrange_split_menu_model->GetLabelAt(*index));
  }

  // Non active tab's context menu has swap menu when
  // active tab is split tab.
  {
    auto menu = CreateMenuControllerAt(0);
    auto* menu_model = CreateMenuModelAt(menu.get(), 0);
    auto index = menu_model->GetIndexOfCommandId(
        TabStripModel::CommandSwapWithActiveSplit);
    ASSERT_TRUE(index.has_value());
    EXPECT_FALSE(menu_model->IsNewFeatureAt(*index));
  }
}

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest,
                       SplitTabEntryIsLastInFirstSection) {
  auto* tab_strip_model = browser()->tab_strip_model();

  // Returns true if |command_id| is the last item before the first separator.
  auto IsLastBeforeFirstSeparator = [](ui::SimpleMenuModel* model,
                                       int command_id) {
    auto cmd_index = model->GetIndexOfCommandId(command_id);
    if (!cmd_index) {
      return false;
    }
    for (size_t i = 0; i < model->GetItemCount(); i++) {
      if (model->GetTypeAt(i) == ui::MenuModel::TYPE_SEPARATOR) {
        return *cmd_index + 1 == i;
      }
    }
    return false;
  };

  // Case 1: Normal tab, no active split → CommandAddToSplit.
  {
    auto menu = CreateMenuControllerAt(0);
    auto* menu_model = CreateMenuModelAt(menu.get(), 0);
    EXPECT_TRUE(IsLastBeforeFirstSeparator(menu_model,
                                           TabStripModel::CommandAddToSplit))
        << "Case 1: CommandAddToSplit should be last before first separator";
  }

  // Add a second tab and open a split view so we can test the remaining cases.
  chrome::AddTabAt(browser(), GURL(), -1, /*foreground=*/true);
  ASSERT_EQ(2, tab_strip_model->count());
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  ASSERT_EQ(3, tab_strip_model->count());
  ASSERT_EQ(2, tab_strip_model->active_index());

  // Case 2: Tab in split view → CommandArrangeSplit.
  {
    auto menu = CreateMenuControllerAt(2);
    auto* menu_model = CreateMenuModelAt(menu.get(), 2);
    EXPECT_TRUE(IsLastBeforeFirstSeparator(menu_model,
                                           TabStripModel::CommandArrangeSplit))
        << "Case 2: CommandArrangeSplit should be last before first separator";
  }

  // Case 3: Normal tab while active tab is split → CommandSwapWithActiveSplit.
  {
    auto menu = CreateMenuControllerAt(0);
    auto* menu_model = CreateMenuModelAt(menu.get(), 0);
    EXPECT_TRUE(IsLastBeforeFirstSeparator(
        menu_model, TabStripModel::CommandSwapWithActiveSplit))
        << "Case 3: CommandSwapWithActiveSplit should be last before first "
           "separator";
  }
}

IN_PROC_BROWSER_TEST_F(BraveTabMenuBrowserTest,
                       UpstreamVerticalTabsToggleIsNotDuplicated) {
  auto menu = CreateMenuControllerAt(0);
  auto* menu_model = CreateMenuModelAt(menu.get(), 0);

  EXPECT_TRUE(
      menu_model->GetIndexOfCommandId(TabStripModel::CommandShowVerticalTabs)
          .has_value());
  EXPECT_FALSE(
      menu_model->GetIndexOfCommandId(TabStripModel::CommandToggleVertical)
          .has_value());
}

#if BUILDFLAG(ENABLE_CONTAINERS)
class BraveTabMenuWithContainersBrowserTest : public BraveTabMenuBrowserTest {
 public:
  BraveTabMenuWithContainersBrowserTest() = default;
  ~BraveTabMenuWithContainersBrowserTest() override = default;

  void SetUpOnMainThread() override {
    BraveTabMenuBrowserTest::SetUpOnMainThread();
    containers::SetContainersEnabled(true, browser()->GetProfile()->GetPrefs());
  }

 private:
  base::test::ScopedFeatureList feature_list_{
      containers::features::kContainers};
};

IN_PROC_BROWSER_TEST_F(BraveTabMenuWithContainersBrowserTest,
                       ContainersSubMenuExists) {
  // Regression test for https://github.com/brave/brave-browser/issues/47808
  // The Containers submenu should be added even if CommandMoveTabsToNewWindow
  // doesn't exist in the tab context menu.
  auto menu = CreateMenuControllerAt(0);
  auto* menu_model = CreateMenuModelAt(menu.get(), 0);
  auto index =
      menu_model->GetIndexOfCommandId(TabStripModel::CommandOpenInContainer);
  EXPECT_TRUE(index.has_value());

  chrome::NewEmptyWindow(browser()->GetProfile());

  menu = CreateMenuControllerAt(0);
  menu_model = CreateMenuModelAt(menu.get(), 0);
  index =
      menu_model->GetIndexOfCommandId(TabStripModel::CommandOpenInContainer);
  EXPECT_TRUE(index.has_value());
}
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

class BraveTabMenuVerticalTabsBrowserTest : public BraveTabMenuBrowserTest {
 public:
  BraveTabMenuVerticalTabsBrowserTest() = default;
  ~BraveTabMenuVerticalTabsBrowserTest() override = default;

  void SetUpOnMainThread() override {
    BraveTabMenuBrowserTest::SetUpOnMainThread();

    base::CommandLine::ForCurrentProcess()->AppendSwitchASCII(
        tabs::switches::kVerticalTabMigrationSwitch,
        tabs::switches::kVerticalTabMigrationForceUpstreamValue);
  }
};

IN_PROC_BROWSER_TEST_F(BraveTabMenuVerticalTabsBrowserTest,
                       ShowVerticalTabsAndToggleVerticalAreMutuallyExclusive) {
  // Regression test for the vertical tab migration effort: when upstream's
  // vertical tab is enabled, VerticalTabController::
  // SupportsBraveVerticalTabs() returns false, so Brave's own
  // CommandShowVerticalTabs item must not be present, and upstream's
  // CommandToggleVertical item (added because
  // VerticalTabStripStateController::From() now returns non-null) must be
  // the one shown instead.
  auto menu = CreateMenuControllerAt(0);
  auto* menu_model = CreateMenuModelAt(menu.get(), 0);

  EXPECT_FALSE(
      menu_model->GetIndexOfCommandId(TabStripModel::CommandShowVerticalTabs)
          .has_value());
  EXPECT_TRUE(
      menu_model->GetIndexOfCommandId(TabStripModel::CommandToggleVertical)
          .has_value());
}
