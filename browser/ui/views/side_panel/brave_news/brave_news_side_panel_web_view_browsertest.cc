// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <string>
#include <string_view>
#include <vector>

#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/test/run_until.h"
#include "brave/components/constants/webui_url_constants.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/side_panel/side_panel_coordinator.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// Links followed from the Brave News sidebar must reach the linked site (B) as
// cross-site navigations initiated by the sidebar, not as browser-initiated
// ones (which would send SameSite=Strict cookies and `Sec-Fetch-Site: none`).
// Mirrors `AIChatSidePanelLinkBrowserTest`.
class BraveNewsSidePanelLinkBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    // Sec-Fetch-* headers are only sent over HTTPS.
    ASSERT_TRUE(embedded_https_test_server().Start());
  }

 protected:
  struct EchoedHeaders {
    std::string cookie;
    std::string sec_fetch_site;
  };

  // Site A: the tab next to the side panel.
  GURL GetSiteAURL() {
    return embedded_https_test_server().GetURL("a.com", "/title1.html");
  }

  // Site B: echoes the `Cookie` and `Sec-Fetch-Site` headers, one per line.
  GURL GetSiteBEchoURL() {
    return embedded_https_test_server().GetURL(
        "b.com", "/echoheader?Cookie&Sec-Fetch-Site");
  }

  void SetSameSiteCookies(const GURL& url) {
    ASSERT_TRUE(
        content::SetCookie(browser()->GetProfile(), url,
                           "strict=1; SameSite=Strict; Secure; Path=/"));
    ASSERT_TRUE(content::SetCookie(browser()->GetProfile(), url,
                                   "lax=1; SameSite=Lax; Secure; Path=/"));
    ASSERT_TRUE(content::SetCookie(browser()->GetProfile(), url,
                                   "none=1; SameSite=None; Secure; Path=/"));
  }

  static EchoedHeaders GetEchoedHeaders(content::WebContents* contents) {
    const std::string body =
        content::EvalJs(contents, "document.body.innerText",
                        content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                        ISOLATED_WORLD_ID_BRAVE_INTERNAL)
            .ExtractString();
    const std::vector<std::string> lines = base::SplitString(
        body, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
    EXPECT_EQ(lines.size(), 2u) << body;
    if (lines.size() != 2u) {
      return {};
    }
    return {lines[0], lines[1]};
  }

  // Shows the Brave News sidebar next to site A and returns its contents.
  content::WebContents* ShowBraveNewsSidePanel() {
    EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), GetSiteAURL()));

    auto* coordinator = SidePanelCoordinator::From(browser());
    EXPECT_TRUE(coordinator);
    if (!coordinator) {
      return nullptr;
    }
    // Creates and caches the sidebar's contents, which `Show()` then displays.
    // Called once the sidebar is showing, it would create new contents instead.
    content::WebContents* panel_contents =
        coordinator->GetWebContentsForTest(SidePanelEntry::Id::kBraveNews);
    EXPECT_TRUE(panel_contents);
    if (!panel_contents) {
      return nullptr;
    }
    coordinator->Show(SidePanelEntry::Id::kBraveNews);

    EXPECT_TRUE(base::test::RunUntil([&]() {
      return coordinator->IsSidePanelShowing() &&
             coordinator->GetCurrentEntryId() ==
                 SidePanelEntry::Id::kBraveNews &&
             panel_contents->GetLastCommittedURL() == GURL(kBraveNewsURL) &&
             !panel_contents->IsLoading();
    }));
    return panel_contents;
  }

  // Runs `script` (with `url` as $1) in the sidebar and returns the tab that
  // `url` loaded in.
  content::WebContents* RunInSidePanelAndWait(
      content::WebContents* panel_contents,
      std::string_view script,
      const GURL& url,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    content::TestNavigationObserver observer(url);
    observer.StartWatchingNewWebContents();
    observer.WatchExistingWebContents();
    EXPECT_TRUE(content::ExecJs(panel_contents, content::JsReplace(script, url),
                                content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                ISOLATED_WORLD_ID_BRAVE_INTERNAL));
    observer.Wait();
    content::WebContents* active =
        browser()->tab_strip_model()->GetActiveWebContents();
    EXPECT_EQ(active->GetLastCommittedURL(), url);
    return active;
  }

  // Checks that B saw a cross-site request without the Strict cookie.
  void ExpectCrossSiteNavigation(
      content::WebContents* opened,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    const EchoedHeaders headers = GetEchoedHeaders(opened);
    const std::string context =
        base::StrCat({"Cookie: ", headers.cookie,
                      ", Sec-Fetch-Site: ", headers.sec_fetch_site,
                      ", URL: ", opened->GetLastCommittedURL().spec()});
    EXPECT_EQ(headers.sec_fetch_site, "cross-site") << context;
    EXPECT_THAT(headers.cookie, testing::Not(testing::HasSubstr("strict=1")))
        << context;
    EXPECT_THAT(headers.cookie, testing::HasSubstr("lax=1")) << context;
    EXPECT_THAT(headers.cookie, testing::HasSubstr("none=1")) << context;
  }
};

// Control: a typed navigation to B does send the Strict cookie.
IN_PROC_BROWSER_TEST_F(BraveNewsSidePanelLinkBrowserTest,
                       TypedNavigationSendsStrictCookie) {
  const GURL echo_url = GetSiteBEchoURL();
  SetSameSiteCookies(echo_url);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), echo_url));
  const EchoedHeaders headers =
      GetEchoedHeaders(browser()->tab_strip_model()->GetActiveWebContents());
  EXPECT_EQ(headers.sec_fetch_site, "none") << "Cookie: " << headers.cookie;
  EXPECT_THAT(headers.cookie, testing::HasSubstr("strict=1"));
  EXPECT_THAT(headers.cookie, testing::HasSubstr("lax=1"));
  EXPECT_THAT(headers.cookie, testing::HasSubstr("none=1"));
}

// Ctrl/Cmd-clicking a feed card opens the article with `window.open()` (see
// `braveNewsCardClickHandler`), which must open a new tab as a cross-site
// navigation.
IN_PROC_BROWSER_TEST_F(BraveNewsSidePanelLinkBrowserTest,
                       WindowOpenNewTabKeepsInitiator) {
  const GURL echo_url = GetSiteBEchoURL();
  SetSameSiteCookies(echo_url);

  content::WebContents* panel_contents = ShowBraveNewsSidePanel();
  ASSERT_TRUE(panel_contents);
  auto* tab_strip = browser()->tab_strip_model();
  content::WebContents* site_a_tab = tab_strip->GetActiveWebContents();
  const int initial_tab_count = tab_strip->count();

  content::WebContents* opened = RunInSidePanelAndWait(
      panel_contents, "window.open($1, '_blank', 'noopener noreferrer')",
      echo_url);

  EXPECT_NE(opened, site_a_tab);
  EXPECT_EQ(tab_strip->count(), initial_tab_count + 1);
  EXPECT_EQ(site_a_tab->GetLastCommittedURL(), GetSiteAURL());
  ExpectCrossSiteNavigation(opened);
}

// A `window.open()` that keeps its opener is re-issued on the sidebar's behalf
// (so the page can't script the sidebar), still as a cross-site navigation.
IN_PROC_BROWSER_TEST_F(BraveNewsSidePanelLinkBrowserTest,
                       WindowOpenWithOpenerKeepsInitiator) {
  const GURL echo_url = GetSiteBEchoURL();
  SetSameSiteCookies(echo_url);

  content::WebContents* panel_contents = ShowBraveNewsSidePanel();
  ASSERT_TRUE(panel_contents);
  auto* tab_strip = browser()->tab_strip_model();
  content::WebContents* site_a_tab = tab_strip->GetActiveWebContents();
  const int initial_tab_count = tab_strip->count();

  content::WebContents* opened = RunInSidePanelAndWait(
      panel_contents, "window.open($1, '_blank')", echo_url);

  EXPECT_NE(opened, site_a_tab);
  EXPECT_EQ(tab_strip->count(), initial_tab_count + 1);
  EXPECT_FALSE(opened->HasOpener());
  ExpectCrossSiteNavigation(opened);
}

// A `target=_blank` link opens a new tab as a cross-site navigation.
IN_PROC_BROWSER_TEST_F(BraveNewsSidePanelLinkBrowserTest,
                       TargetBlankLinkKeepsInitiator) {
  const GURL echo_url = GetSiteBEchoURL();
  SetSameSiteCookies(echo_url);

  content::WebContents* panel_contents = ShowBraveNewsSidePanel();
  ASSERT_TRUE(panel_contents);
  auto* tab_strip = browser()->tab_strip_model();
  content::WebContents* site_a_tab = tab_strip->GetActiveWebContents();
  const int initial_tab_count = tab_strip->count();

  content::WebContents* opened =
      RunInSidePanelAndWait(panel_contents,
                            "const link = document.createElement('a');"
                            "link.href = $1;"
                            "link.target = '_blank';"
                            "link.rel = 'noopener noreferrer';"
                            "document.body.appendChild(link);"
                            "link.click();",
                            echo_url);

  EXPECT_NE(opened, site_a_tab);
  EXPECT_EQ(tab_strip->count(), initial_tab_count + 1);
  ExpectCrossSiteNavigation(opened);
}

// A popup request navigates the tab next to the sidebar, as a cross-site
// navigation.
IN_PROC_BROWSER_TEST_F(BraveNewsSidePanelLinkBrowserTest,
                       WindowOpenPopupNavigatesActiveTabKeepsInitiator) {
  const GURL echo_url = GetSiteBEchoURL();
  SetSameSiteCookies(echo_url);

  content::WebContents* panel_contents = ShowBraveNewsSidePanel();
  ASSERT_TRUE(panel_contents);
  auto* tab_strip = browser()->tab_strip_model();
  content::WebContents* site_a_tab = tab_strip->GetActiveWebContents();
  const int initial_tab_count = tab_strip->count();

  content::WebContents* opened = RunInSidePanelAndWait(
      panel_contents, "window.open($1, '_blank', 'popup')", echo_url);

  EXPECT_EQ(opened, site_a_tab);
  EXPECT_EQ(tab_strip->count(), initial_tab_count);
  ExpectCrossSiteNavigation(opened);
}

// A plain link click navigates the tab next to the sidebar, as a cross-site
// navigation.
IN_PROC_BROWSER_TEST_F(BraveNewsSidePanelLinkBrowserTest,
                       LinkClickNavigatesActiveTabKeepsInitiator) {
  const GURL echo_url = GetSiteBEchoURL();
  SetSameSiteCookies(echo_url);

  content::WebContents* panel_contents = ShowBraveNewsSidePanel();
  ASSERT_TRUE(panel_contents);
  auto* tab_strip = browser()->tab_strip_model();
  content::WebContents* site_a_tab = tab_strip->GetActiveWebContents();
  const int initial_tab_count = tab_strip->count();

  content::WebContents* opened =
      RunInSidePanelAndWait(panel_contents,
                            "const link = document.createElement('a');"
                            "link.href = $1;"
                            "document.body.appendChild(link);"
                            "link.click();",
                            echo_url);

  EXPECT_EQ(opened, site_a_tab);
  EXPECT_EQ(tab_strip->count(), initial_tab_count);
  EXPECT_EQ(panel_contents->GetLastCommittedURL(), GURL(kBraveNewsURL));
  ExpectCrossSiteNavigation(opened);
}
