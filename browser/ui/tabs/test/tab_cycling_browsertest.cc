/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/tabs/public/tab_cycling_controller.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "url/gurl.h"
#include "url/url_constants.h"

// Covers what can be driven without real input. Ending a session on Ctrl
// release, a mouse press or window deactivation needs an event generator, so
// those live in tab_cycling_controller_interactive_ui_test.cc. Ctrl is never
// released here, which means consecutive commands all walk the same session.
class TabCyclingBrowserTest : public InProcessBrowserTest {
 public:
  TabStripModel* tab_strip_model() { return browser()->tab_strip_model(); }

  TabCyclingController& controller() {
    return *TabCyclingController::From(browser());
  }

  void EnableMRUCycling() {
    browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kCtrlTabMru, true);
  }

  // Opens `count` tabs, each activated as it opens, so the MRU order ends up
  // the reverse of the tab strip order.
  void OpenTabs(int count) {
    for (int i = 0; i < count; ++i) {
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    }
  }

  // Appends a tab without activating it, as Ctrl+clicking a link does. It has
  // never been used, but reports a last active time of now all the same.
  void AppendUnvisitedTab() {
    chrome::AddTabAt(browser(), GURL(url::kAboutBlankURL),
                     tab_strip_model()->count(), /*foreground=*/false);
  }
};

// With the pref off Brave doesn't intercept, so Ctrl+Tab moves to the adjacent
// tab rather than the most recently used one.
IN_PROC_BROWSER_TEST_F(TabCyclingBrowserTest, FallsBackToAdjacentTabWhenOff) {
  ASSERT_FALSE(
      browser()->GetProfile()->GetPrefs()->GetBoolean(prefs::kCtrlTabMru));
  OpenTabs(2);
  ASSERT_EQ(tab_strip_model()->count(), 3);
  ASSERT_EQ(tab_strip_model()->active_index(), 2);
  // MRU is 2 > 1 > 0, so MRU cycling would pick tab 1.

  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 0);
}

IN_PROC_BROWSER_TEST_F(TabCyclingBrowserTest, CyclesInMRUOrder) {
  EnableMRUCycling();
  OpenTabs(2);
  ASSERT_EQ(tab_strip_model()->count(), 3);
  ASSERT_EQ(tab_strip_model()->active_index(), 2);
  // MRU is 2 > 1 > 0

  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 1);
  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 0);
  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_PREV_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 1);
}

// The order is maintained by activation, so a tab activated any other way
// becomes the next cycle's first stop regardless of its tab strip position.
IN_PROC_BROWSER_TEST_F(TabCyclingBrowserTest, ActivatingTabUpdatesMRUOrder) {
  EnableMRUCycling();
  OpenTabs(3);
  ASSERT_EQ(tab_strip_model()->count(), 4);
  // MRU is 3 > 2 > 1 > 0

  tab_strip_model()->ActivateTabAt(1);
  tab_strip_model()->ActivateTabAt(0);
  // MRU is 0 > 1 > 3 > 2

  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 1);
  // Tab 3 rather than tab 2, which tab strip order would have picked.
  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 3);
}

// A background tab has never been used, so it is cycled to last however
// recently it was opened.
IN_PROC_BROWSER_TEST_F(TabCyclingBrowserTest, UnvisitedTabsCycleLast) {
  EnableMRUCycling();
  OpenTabs(1);
  // Back to tab 0, so tab 1 is the most recently used tab.
  tab_strip_model()->ActivateTabAt(0);
  AppendUnvisitedTab();
  ASSERT_EQ(tab_strip_model()->count(), 3);
  ASSERT_EQ(tab_strip_model()->active_index(), 0);
  // MRU is 0 > 1 > 2, the last of those never having been visited.

  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 1);
  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 2);
}

// A tab moved in from another window starts at the back, like a newly opened
// one: it left the source window's working set, and nothing it arrives with
// says whether it was ever used.
IN_PROC_BROWSER_TEST_F(TabCyclingBrowserTest, TransferredTabsCycleLikeNewTabs) {
  EnableMRUCycling();
  OpenTabs(1);
  // Back to tab 0, so tab 1 is the most recently used tab here.
  tab_strip_model()->ActivateTabAt(0);

  // The other window's tab is activated as that window opens, so it would
  // outrank everything here if its recency travelled with it.
  BrowserWindowInterface* const other_browser =
      CreateBrowser(browser()->GetProfile());
  content::WebContents* const moved_contents =
      other_browser->GetTabStripModel()->GetWebContentsAt(0);

  ASSERT_TRUE(brave::CanBringAllTabs(browser()));
  brave::BringAllTabs(browser());
  ASSERT_EQ(tab_strip_model()->count(), 3);
  ASSERT_EQ(tab_strip_model()->active_index(), 0);
  // MRU is 0 > 1 > 2 (moved in): the moved tab is behind tab 1, which this
  // window saw being used.

  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 1);
  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->GetActiveWebContents(), moved_contents);
}

IN_PROC_BROWSER_TEST_F(TabCyclingBrowserTest, EndsWhenTabInserted) {
  EnableMRUCycling();
  OpenTabs(1);

  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_TRUE(controller().is_cycling());

  OpenTabs(1);
  EXPECT_FALSE(controller().is_cycling());
}

// A tab can be closed mid-cycle, e.g. "Ctrl+Tab -> Ctrl+F4 -> Ctrl+Tab" on
// Linux. That ends the cycle, and the next Ctrl+Tab starts a fresh one from
// the order the close left behind.
IN_PROC_BROWSER_TEST_F(TabCyclingBrowserTest, RestartsAfterTabClosed) {
  EnableMRUCycling();
  OpenTabs(3);
  ASSERT_EQ(tab_strip_model()->count(), 4);
  ASSERT_EQ(tab_strip_model()->active_index(), 3);
  // MRU is 3 > 2 > 1 > 0

  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 2);
  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tab_strip_model()->active_index(), 1);
  EXPECT_TRUE(controller().is_cycling());

  chrome::ExecuteCommand(browser(), IDC_CLOSE_TAB);
  EXPECT_FALSE(controller().is_cycling());
  EXPECT_EQ(tab_strip_model()->active_index(), 1);
  // Ending the cycle promoted the tab it ended on.
  // MRU is 1 (former 2) > 2 (former 3) > 0

  // A fresh session rather than a continuation of the one the close ended.
  chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_TRUE(controller().is_cycling());
  EXPECT_EQ(tab_strip_model()->active_index(), 2);
}
