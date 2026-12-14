/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <string>
#include <string_view>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/escape.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/unexportable_keys/features.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/base/features.h"
#include "net/base/schemeful_site.h"
#include "net/device_bound_sessions/session_access.h"
#include "net/device_bound_sessions/session_key.h"
#include "net/device_bound_sessions/test_support.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/network/public/mojom/device_bound_sessions.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace {

using net::device_bound_sessions::SessionAccess;

// Observes Device Bound Session access (registration/refresh) events on a
// WebContents so tests can deterministically wait for a session to be created.
class DeviceBoundSessionAccessObserver : public content::WebContentsObserver {
 public:
  DeviceBoundSessionAccessObserver(
      content::WebContents* web_contents,
      base::RepeatingCallback<void(const SessionAccess&)> on_access_callback)
      : WebContentsObserver(web_contents),
        on_access_callback_(std::move(on_access_callback)) {}

  void OnDeviceBoundSessionAccessed(content::NavigationHandle* navigation,
                                    const SessionAccess& access) override {
    on_access_callback_.Run(access);
  }
  void OnDeviceBoundSessionAccessed(content::RenderFrameHost* rfh,
                                    const SessionAccess& access) override {
    on_access_callback_.Run(access);
  }

 private:
  base::RepeatingCallback<void(const SessionAccess&)> on_access_callback_;
};

}  // namespace

// Verifies that Device Bound Session Credentials (DBSC) follow Brave's real
// third-party cookie policy instead of the ephemeral-storage allowance. A DBSC
// session store is keyed only by the embedded site (not the top-level site), so
// a session registered in a third-party context would otherwise be shared
// across every top-level site the resource is embedded in. Brave disables DBSC
// for requests that resolve to ephemeral storage, so no session should be
// registered in a third-party context while first-party registration keeps
// working. See MaybeDisableDeviceBoundSessionForEphemeralStorage in
// chromium_src/services/network/network_service_network_delegate.cc.
class EphemeralStorageDbscBrowserTest : public InProcessBrowserTest {
 public:
  EphemeralStorageDbscBrowserTest() {
    scoped_feature_list_.InitWithFeatures(
        {net::features::kDeviceBoundSessions,
         net::features::kDeviceBoundSessionsBypassDeferralsForRefreshRequests,
         net::features::kBlockDeviceBoundSessionInThirdParty,
         unexportable_keys::
             kEnableBoundSessionCredentialsSoftwareKeysForManualTesting},
        {});
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_https_test_server().SetSSLConfig(
        net::EmbeddedTestServer::CERT_TEST_NAMES);
    ASSERT_TRUE(embedded_https_test_server().InitializeAndListen());
    embedded_https_test_server().RegisterRequestHandler(base::BindRepeating(
        [](const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          if (request.relative_url == "/clear_site_data_cookies" ||
              request.relative_url == "/clear_site_data_wildcard") {
            auto response =
                std::make_unique<net::test_server::BasicHttpResponse>();
            response->set_code(net::HTTP_OK);
            response->set_content_type("text/html");
            response->AddCustomHeader(
                "Clear-Site-Data",
                request.relative_url == "/clear_site_data_wildcard"
                    ? "\"*\""
                    : "\"cookies\"");
            response->set_content("<html><body>cleared</body></html>");
            return response;
          }
          return nullptr;
        }));
    embedded_https_test_server().RegisterRequestHandler(
        net::device_bound_sessions::GetTestRequestHandler(
            GetURL("a.test", "/")));
    embedded_https_test_server().StartAcceptingConnections();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    command_line->AppendSwitchASCII(
        "origin-trial-public-key",
        net::device_bound_sessions::kTestOriginTrialPublicKey);
  }

 protected:
  GURL GetURL(std::string_view host, std::string_view relative_url) {
    return embedded_https_test_server().GetURL(host, relative_url);
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  std::vector<net::device_bound_sessions::SessionKey> GetAllSessions() {
    base::test::TestFuture<std::vector<net::device_bound_sessions::SessionKey>>
        future;
    browser()
        ->GetProfile()
        ->GetDefaultStoragePartition()
        ->GetDeviceBoundSessionManager()
        ->GetAllSessions(
            future.GetCallback<
                const std::vector<net::device_bound_sessions::SessionKey>&>());
    return future.Take();
  }

  bool HasSession(
      const std::vector<net::device_bound_sessions::SessionKey>& sessions,
      const GURL& url,
      std::string_view id) {
    const net::SchemefulSite site(url);
    const net::device_bound_sessions::SessionKey::Id session_id{
        std::string(id)};
    for (const auto& session : sessions) {
      if (session.site == site && session.id == session_id) {
        return true;
      }
    }
    return false;
  }

  // Navigates `web_contents()` to `url` (expected to trigger a DBSC
  // registration in a first-party context) and blocks until the session is
  // registered.
  void RegisterFirstPartySessionAndWait(const GURL& url) {
    base::test::TestFuture<SessionAccess> future;
    DeviceBoundSessionAccessObserver observer(
        web_contents(), future.GetRepeatingCallback<const SessionAccess&>());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    ASSERT_TRUE(future.Wait());
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// Baseline: a first-party DBSC registration still creates a session in Brave.
IN_PROC_BROWSER_TEST_F(EphemeralStorageDbscBrowserTest,
                       FirstPartyRegistrationCreatesSession) {
  const GURL a_site = GetURL("a.test", "/resource_triggered_dbsc_registration");
  RegisterFirstPartySessionAndWait(a_site);

  auto sessions = GetAllSessions();
  EXPECT_TRUE(HasSession(sessions, a_site, "session_id"))
      << "First-party DBSC registration did not create a session for "
      << a_site;
}

// A DBSC registration triggered from a third-party iframe (a.test embedded in
// top-level b.test) must not create a session, because Brave serves such
// third-party requests from ephemeral storage. Without the fix the session
// would be registered (and, since the store is unpartitioned by top-level
// site, leaked across sites).
IN_PROC_BROWSER_TEST_F(EphemeralStorageDbscBrowserTest,
                       ThirdPartyEmbeddedRegistrationCreatesNoSession) {
  // Register a SameSite=None;Secure session so that, absent the fix, nothing
  // other than our ephemeral-storage policy would stop the third-party
  // registration from succeeding. Use a distinct session id so it can be told
  // apart from the first-party barrier session below (both are keyed to the
  // a.test site).
  const GURL third_party_registration = GetURL(
      "a.test",
      "/resource_triggered_dbsc_registration?session_id=third_party_session&"
      "cookie_attributes=" +
          base::EscapeQueryParamValue("SameSite=None; Secure",
                                      /*use_plus=*/false));
  const GURL top_level = GetURL(
      "b.test", "/page_with_subframe?iframe_src=" +
                    base::EscapeQueryParamValue(third_party_registration.spec(),
                                                /*use_plus=*/false));

  // Navigate to b.test and wait for the a.test subframe to finish loading and
  // run its registration-triggering fetch.
  content::TestNavigationObserver subframe_observer(third_party_registration);
  subframe_observer.WatchExistingWebContents();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), top_level));
  subframe_observer.Wait();

  content::RenderFrameHost* subframe =
      content::ChildFrameAt(web_contents()->GetPrimaryMainFrame(), 0);
  ASSERT_NE(subframe, nullptr);

  // Ensure the registration-triggering response has been processed by the
  // network stack before we check for a session.
  ASSERT_TRUE(content::ExecJs(
      subframe,
      "fetch('/dbsc_required?session_id=third_party_session&cookie_attributes="
      "SameSite%3DNone%3B%20Secure').then(() => true)"));

  // Deterministic barrier: perform a first-party registration on a.test with a
  // different session id and wait for it to complete. Because DBSC work is
  // processed on the network service's session sequence, once this succeeds any
  // earlier third-party registration attempt has also been processed. This also
  // re-confirms first-party DBSC keeps working.
  const GURL barrier = GetURL(
      "a.test", "/resource_triggered_dbsc_registration?session_id=barrier");
  RegisterFirstPartySessionAndWait(barrier);

  auto sessions = GetAllSessions();
  EXPECT_TRUE(HasSession(sessions, barrier, "barrier"))
      << "First-party barrier DBSC registration did not create a session for "
      << barrier;
  EXPECT_FALSE(
      HasSession(sessions, third_party_registration, "third_party_session"))
      << "A DBSC session was registered from a third-party (ephemeral) "
         "context; it should have been disabled.";
}

// A Clear-Site-Data: "cookies" or "*" response in a third-party (ephemeral)
// context must not delete first-party persistent cookies or first-party DBSC
// sessions for the embedded site.
IN_PROC_BROWSER_TEST_F(
    EphemeralStorageDbscBrowserTest,
    ThirdPartyClearSiteDataDoesNotDeleteFirstPartySessionOrCookies) {
  const GURL a_site = GetURL("a.test", "/resource_triggered_dbsc_registration");
  RegisterFirstPartySessionAndWait(a_site);
  ASSERT_TRUE(content::SetCookie(browser()->GetProfile(), a_site,
                                 "fp_cookie=1; Secure; Path=/"));

  ASSERT_TRUE(HasSession(GetAllSessions(), a_site, "session_id"));
  ASSERT_NE(
      content::GetCookies(browser()->GetProfile(), a_site).find("fp_cookie=1"),
      std::string::npos);

  const GURL third_party_clear = GetURL("a.test", "/clear_site_data_cookies");
  const GURL top_level =
      GetURL("b.test", "/page_with_subframe?iframe_src=" +
                           base::EscapeQueryParamValue(third_party_clear.spec(),
                                                       /*use_plus=*/false));

  content::TestNavigationObserver subframe_observer(third_party_clear);
  subframe_observer.WatchExistingWebContents();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), top_level));
  subframe_observer.Wait();

  content::RenderFrameHost* subframe =
      content::ChildFrameAt(web_contents()->GetPrimaryMainFrame(), 0);
  ASSERT_NE(subframe, nullptr);
  ASSERT_TRUE(content::ExecJs(
      subframe, "fetch('/clear_site_data_wildcard').then(() => true)"));

  EXPECT_TRUE(HasSession(GetAllSessions(), a_site, "session_id"))
      << "Third-party Clear-Site-Data deleted the first-party DBSC session.";
  EXPECT_NE(
      content::GetCookies(browser()->GetProfile(), a_site).find("fp_cookie=1"),
      std::string::npos)
      << "Third-party Clear-Site-Data deleted the first-party cookie.";
}

// Baseline: a first-party Clear-Site-Data: "cookies" response still deletes
// first-party cookies and DBSC sessions.
IN_PROC_BROWSER_TEST_F(
    EphemeralStorageDbscBrowserTest,
    FirstPartyClearSiteDataDeletesFirstPartySessionAndCookies) {
  const GURL a_site = GetURL("a.test", "/resource_triggered_dbsc_registration");
  RegisterFirstPartySessionAndWait(a_site);
  ASSERT_TRUE(content::SetCookie(browser()->GetProfile(), a_site,
                                 "fp_cookie=1; Secure; Path=/"));

  ASSERT_TRUE(HasSession(GetAllSessions(), a_site, "session_id"));
  ASSERT_NE(
      content::GetCookies(browser()->GetProfile(), a_site).find("fp_cookie=1"),
      std::string::npos);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GetURL("a.test", "/clear_site_data_cookies")));

  EXPECT_FALSE(HasSession(GetAllSessions(), a_site, "session_id"))
      << "First-party Clear-Site-Data did not delete the DBSC session.";
  EXPECT_EQ(
      content::GetCookies(browser()->GetProfile(), a_site).find("fp_cookie=1"),
      std::string::npos)
      << "First-party Clear-Site-Data did not delete the first-party cookie.";
}
