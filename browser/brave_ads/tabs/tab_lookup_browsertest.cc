/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_ads/tabs/tab_lookup.h"

#include <cstdint>

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/session_id.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_ads {

using TabLookupBrowserTest = PlatformBrowserTest;

IN_PROC_BROWSER_TEST_F(TabLookupBrowserTest, FindsTabByIdWithinProfile) {
  content::WebContents* const web_contents =
      chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(web_contents);
  const int32_t tab_id =
      sessions::SessionTabHelper::IdForTab(web_contents).id();

  tabs::TabInterface* const tab =
      FindTabById(*chrome_test_utils::GetProfile(this), tab_id);

  ASSERT_TRUE(tab);
  EXPECT_EQ(web_contents, tab->GetContents());
}

IN_PROC_BROWSER_TEST_F(TabLookupBrowserTest,
                       FindsTheRequestedTabAmongSeveralOpenTabs) {
  content::WebContents* const first_tab_contents =
      chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(first_tab_contents);
  const int32_t first_tab_id =
      sessions::SessionTabHelper::IdForTab(first_tab_contents).id();

  content::WebContents* const second_tab_contents = chrome::AddAndReturnTabAt(
      browser(), GURL("about:blank"), /*index=*/-1, /*foreground=*/true);
  ASSERT_TRUE(second_tab_contents);
  ASSERT_NE(first_tab_contents, second_tab_contents);
  const int32_t second_tab_id =
      sessions::SessionTabHelper::IdForTab(second_tab_contents).id();
  ASSERT_NE(first_tab_id, second_tab_id);

  Profile* const profile = chrome_test_utils::GetProfile(this);

  tabs::TabInterface* const first_tab = FindTabById(*profile, first_tab_id);
  ASSERT_TRUE(first_tab);
  EXPECT_EQ(first_tab_contents, first_tab->GetContents());

  tabs::TabInterface* const second_tab = FindTabById(*profile, second_tab_id);
  ASSERT_TRUE(second_tab);
  EXPECT_EQ(second_tab_contents, second_tab->GetContents());
}

IN_PROC_BROWSER_TEST_F(TabLookupBrowserTest,
                       FindsTabInDifferentBrowserWindowSameProfile) {
  Profile* const profile = chrome_test_utils::GetProfile(this);

  BrowserWindowInterface* const second_browser = CreateBrowser(profile);
  content::WebContents* const web_contents =
      second_browser->GetActiveTabInterface()->GetContents();
  ASSERT_TRUE(web_contents);
  const int32_t tab_id =
      sessions::SessionTabHelper::IdForTab(web_contents).id();

  tabs::TabInterface* const tab = FindTabById(*profile, tab_id);

  ASSERT_TRUE(tab);
  EXPECT_EQ(web_contents, tab->GetContents());
}

IN_PROC_BROWSER_TEST_F(TabLookupBrowserTest, ReturnsNullForInvalidTabId) {
  // `SessionID::InvalidValue` is the sentinel for "no tab", distinct from a
  // valid ID that simply isn't open; see `ReturnsNullForClosedTabId`.
  EXPECT_FALSE(FindTabById(*chrome_test_utils::GetProfile(this),
                           SessionID::InvalidValue().id()));
}

IN_PROC_BROWSER_TEST_F(TabLookupBrowserTest, ReturnsNullForClosedTabId) {
  content::WebContents* const second_tab_contents = chrome::AddAndReturnTabAt(
      browser(), GURL("about:blank"), /*index=*/-1, /*foreground=*/true);
  ASSERT_TRUE(second_tab_contents);
  const int32_t closed_tab_id =
      sessions::SessionTabHelper::IdForTab(second_tab_contents).id();

  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  tab_strip_model->CloseWebContentsAt(
      tab_strip_model->GetIndexOfWebContents(second_tab_contents),
      TabCloseTypes::CLOSE_NONE);

  EXPECT_FALSE(
      FindTabById(*chrome_test_utils::GetProfile(this), closed_tab_id));
}

IN_PROC_BROWSER_TEST_F(TabLookupBrowserTest,
                       DoesNotFindRegularTabFromIncognitoProfile) {
  content::WebContents* const web_contents =
      chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(web_contents);
  const int32_t tab_id =
      sessions::SessionTabHelper::IdForTab(web_contents).id();

  BrowserWindowInterface* const incognito_browser = CreateIncognitoBrowser();

  EXPECT_FALSE(FindTabById(*incognito_browser->GetProfile(), tab_id));
}

IN_PROC_BROWSER_TEST_F(TabLookupBrowserTest,
                       DoesNotFindIncognitoTabFromRegularProfile) {
  BrowserWindowInterface* const incognito_browser = CreateIncognitoBrowser();
  content::WebContents* const incognito_web_contents =
      incognito_browser->GetActiveTabInterface()->GetContents();
  ASSERT_TRUE(incognito_web_contents);
  const int32_t incognito_tab_id =
      sessions::SessionTabHelper::IdForTab(incognito_web_contents).id();

  EXPECT_FALSE(
      FindTabById(*chrome_test_utils::GetProfile(this), incognito_tab_id));
}

}  // namespace brave_ads
