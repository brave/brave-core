// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"

namespace brave_shields {

class SameDomainNavigationBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  HostContentSettingsMap* content_settings() {
    BrowserWindowInterface* window = browser();
    return HostContentSettingsMapFactory::GetForProfile(window->GetProfile());
  }

  PrefService* prefs() {
    BrowserWindowInterface* window = browser();
    return window->GetProfile()->GetPrefs();
  }

  TabStripModel* tab_strip_model() {
    BrowserWindowInterface* window = browser();
    return window->GetTabStripModel();
  }

  content::WebContents* web_contents() {
    return tab_strip_model()->GetActiveWebContents();
  }
};

IN_PROC_BROWSER_TEST_F(SameDomainNavigationBrowserTest,
                       AllowsCrossDomainByDefault) {
  const GURL source_url =
      embedded_test_server()->GetURL("a.test", "/title1.html");
  const GURL target_url =
      embedded_test_server()->GetURL("b.test", "/title2.html");

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), source_url));

  content::TestNavigationObserver observer(web_contents());
  ASSERT_TRUE(content::ExecJs(
      web_contents(),
      content::JsReplace("window.location.href = $1;", target_url)));
  observer.Wait();

  EXPECT_EQ(web_contents()->GetLastCommittedURL(), target_url);
}

IN_PROC_BROWSER_TEST_F(SameDomainNavigationBrowserTest,
                       BlocksCrossDomainAndAllowsSubdomainNavigation) {
  const GURL source_url =
      embedded_test_server()->GetURL("www.a.test", "/title1.html");
  const GURL subdomain_url =
      embedded_test_server()->GetURL("sub.a.test", "/title2.html");
  const GURL cross_domain_url =
      embedded_test_server()->GetURL("b.test", "/title2.html");

  prefs()->SetBoolean(prefs::kSameDomainNavigationOnlyEnabled, true);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), source_url));

  // Page-initiated cross-domain navigation is blocked.
  {
    content::TestNavigationObserver observer(web_contents());
    ASSERT_TRUE(content::ExecJs(
        web_contents(),
        content::JsReplace("window.location.href = $1;", cross_domain_url)));
    observer.Wait();
    EXPECT_FALSE(observer.last_navigation_succeeded());
    EXPECT_EQ(web_contents()->GetLastCommittedURL(), source_url);
  }

  // Page-initiated cross-domain popup (window.open) is blocked before creating
  // a new tab.
  EXPECT_EQ(1, tab_strip_model()->count());
  EXPECT_EQ(true, content::EvalJs(
                      web_contents(),
                      content::JsReplace("window.open($1, '_blank') === null;",
                                         cross_domain_url)));
  EXPECT_EQ(1, tab_strip_model()->count());

  // Same-domain / subdomain navigation is allowed.
  {
    content::TestNavigationObserver observer(web_contents());
    ASSERT_TRUE(content::ExecJs(
        web_contents(),
        content::JsReplace("window.location.href = $1;", subdomain_url)));
    observer.Wait();
    EXPECT_TRUE(observer.last_navigation_succeeded());
    EXPECT_EQ(web_contents()->GetLastCommittedURL(), subdomain_url);
  }

  // User/browser-initiated navigation to another domain is never blocked.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), cross_domain_url));
  EXPECT_EQ(web_contents()->GetLastCommittedURL(), cross_domain_url);
}

IN_PROC_BROWSER_TEST_F(SameDomainNavigationBrowserTest,
                       BlocksCrossDomainServerRedirect) {
  const GURL source_url =
      embedded_test_server()->GetURL("a.test", "/title1.html");
  const GURL cross_domain_url =
      embedded_test_server()->GetURL("b.test", "/title2.html");
  const GURL redirect_url = embedded_test_server()->GetURL(
      "a.test", "/server-redirect?" + cross_domain_url.spec());

  prefs()->SetBoolean(prefs::kSameDomainNavigationOnlyEnabled, true);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), source_url));

  content::TestNavigationObserver observer(web_contents());
  ASSERT_TRUE(content::ExecJs(
      web_contents(),
      content::JsReplace("window.location.href = $1;", redirect_url)));
  observer.Wait();

  EXPECT_FALSE(observer.last_navigation_succeeded());
  EXPECT_EQ(web_contents()->GetLastCommittedURL(), source_url);
}

IN_PROC_BROWSER_TEST_F(SameDomainNavigationBrowserTest,
                       ShieldsDownAllowsCrossDomainNavigation) {
  const GURL source_url =
      embedded_test_server()->GetURL("a.test", "/title1.html");
  const GURL cross_domain_url =
      embedded_test_server()->GetURL("b.test", "/title2.html");

  prefs()->SetBoolean(prefs::kSameDomainNavigationOnlyEnabled, true);
  SetBraveShieldsEnabled(content_settings(), false, source_url);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), source_url));

  content::TestNavigationObserver observer(web_contents());
  ASSERT_TRUE(content::ExecJs(
      web_contents(),
      content::JsReplace("window.location.href = $1;", cross_domain_url)));
  observer.Wait();

  EXPECT_TRUE(observer.last_navigation_succeeded());
  EXPECT_EQ(web_contents()->GetLastCommittedURL(), cross_domain_url);
}

}  // namespace brave_shields
