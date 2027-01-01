/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "base/base64url.h"
#include "base/path_service.h"
#include "base/test/bind.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/query_filter/browser/test_support/query_filter_test_helper.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_request_headers.h"
#include "net/test/embedded_test_server/default_handlers.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_manager.h"
#include "brave/components/tor/tor_navigation_throttle.h"
#include "brave/net/proxy_resolution/proxy_config_service_tor.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#endif

namespace {

std::unique_ptr<net::test_server::HttpResponse> HandlePingScriptRequest(
    const net::test_server::HttpRequest& request) {
  if (request.GetURL().path() != "/ping.js") {
    return nullptr;
  }

  auto response = std::make_unique<net::test_server::BasicHttpResponse>();
  response->set_content_type("text/javascript");
  response->AddCustomHeader("Cache-Control", "no-store");
  response->set_content("/* ping */");
  return response;
}

}  // namespace

class BraveSiteHacksNetworkDelegateBrowserTest : public PlatformBrowserTest {
 public:
  BraveSiteHacksNetworkDelegateBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir_);
    https_server_.ServeFilesFromDirectory(test_data_dir_);
    https_server_.AddDefaultHandlers(GetChromeTestDataDir());
    content::SetupCrossSiteRedirector(&https_server_);

    https_server_.RegisterRequestHandler(
        base::BindRepeating(&HandlePingScriptRequest));
    https_server_.RegisterRequestMonitor(base::BindRepeating(
        &BraveSiteHacksNetworkDelegateBrowserTest::HandleRequest,
        base::Unretained(this)));
    ASSERT_TRUE(https_server_.Start());

    testing_filter_rules_.emplace();

    simple_landing_url_ = https_server_.GetURL("a.com", "/simple.html");
    redirect_to_cross_site_landing_url_ =
        https_server_.GetURL("redir.b.com", "/cross-site/a.com/simple.html");
    redirect_to_same_site_landing_url_ =
        https_server_.GetURL("redir.a.com", "/cross-site/a.com/simple.html");

    cross_site_url_ = https_server_.GetURL("b.com", "/navigate-to-site.html");
    cross_site_post_url_ = https_server_.GetURL("b.com", "/post-to-site.html");
    same_site_url_ =
        https_server_.GetURL("sub.a.com", "/navigate-to-site.html");

    onion_url_ = https_server_.GetURL("foobar.onion", "/navigate-to-site.html");
    onion_post_url_ =
        https_server_.GetURL("foobar.onion", "/post-to-site.html");
    reflect_referrer_cross_origin_url_ =
        https_server_.GetURL("a.com", "/reflect-referrer.html");
    reflect_referrer_cross_origin_redirect_url_ = https_server_.GetURL(
        "foobar.onion",
        "/server-redirect-307?" + reflect_referrer_cross_origin_url_.spec());
    reflect_referrer_same_origin_url_ =
        https_server_.GetURL("foobar.onion", "/reflect-referrer.html");
    reflect_referrer_same_origin_redirect_url_ = https_server_.GetURL(
        "foobar.onion",
        "/server-redirect-307?" + reflect_referrer_same_origin_url_.spec());
    images_url_ = https_server_.GetURL("foobar.onion", "/referrer_images.html");

    iframe_inner_url_ = https_server_.GetURL("a.com", "/reflect-referrer.html");
    iframe_outer_url_ = https_server_.GetURL("a.com", "/iframe_load.html");
    onion_iframe_inner_url_ =
        https_server_.GetURL("foobar.onion", "/reflect-referrer.html");
    onion_iframe_outer_url_ =
        https_server_.GetURL("foobar.onion", "/iframe_load.html");
  }

  void TearDownOnMainThread() override {
#if BUILDFLAG(ENABLE_TOR)
    // Process-wide, so leave them as a fresh browser would have them.
    net::ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(false);
    tor::TorNavigationThrottle::SetSkipWaitForTorConnectedForTesting(false);
#endif
    PlatformBrowserTest::TearDownOnMainThread();
  }

  void HandleRequest(const net::test_server::HttpRequest& request) {
    base::AutoLock auto_lock(last_headers_lock_);

    auto referrer_it = request.headers.find("Referer");
    if (referrer_it == request.headers.end()) {
      last_referrer_[request.GetURL()] = "";
    } else {
      last_referrer_[request.GetURL()] = referrer_it->second;
    }

    auto origin_it = request.headers.find("Origin");
    if (origin_it == request.headers.end()) {
      last_origin_[request.GetURL()] = "";
    } else {
      last_origin_[request.GetURL()] = origin_it->second;
    }

    auto cookie_it = request.headers.find(net::HttpRequestHeaders::kCookie);
    if (cookie_it == request.headers.end()) {
      last_cookie_[request.GetURL()] = "";
    } else {
      last_cookie_[request.GetURL()] = cookie_it->second;
    }
    seen_urls_.push_back(request.GetURL());
  }

  Profile* GetProfile() { return chrome_test_utils::GetProfile(this); }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  HostContentSettingsMap* content_settings() {
    return HostContentSettingsMapFactory::GetForProfile(GetProfile());
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    PlatformBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    PlatformBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    PlatformBrowserTest::TearDownInProcessBrowserTestFixture();
    testing_filter_rules_.reset();
  }

  GURL url(const GURL& destination_url, const GURL& navigation_url) {
    const std::string encoded_destination = base::Base64UrlEncode(
        destination_url.spec(), base::Base64UrlEncodePolicy::OMIT_PADDING);
    const std::string query = absl::StrFormat("url=%s", encoded_destination);
    GURL::Replacements replacement;
    replacement.SetQueryStr(query);
    return navigation_url.ReplaceComponents(replacement);
  }

  GURL landing_url(std::string_view query, const GURL& landing_url) {
    GURL::Replacements replacement;
    if (!query.empty()) {
      replacement.SetQueryStr(query);
    }
    return landing_url.ReplaceComponents(replacement);
  }

  const GURL& redirect_to_cross_site_landing_url() {
    return redirect_to_cross_site_landing_url_;
  }
  const GURL& redirect_to_same_site_landing_url() {
    return redirect_to_same_site_landing_url_;
  }
  const GURL& simple_landing_url() { return simple_landing_url_; }

  const GURL& cross_site_url() { return cross_site_url_; }
  const GURL& cross_site_post_url() { return cross_site_post_url_; }
  const GURL& redirect_to_cross_site_url() {
    return redirect_to_cross_site_url_;
  }
  const GURL& same_site_url() { return same_site_url_; }

  const GURL& onion_url() { return onion_url_; }
  const GURL& onion_post_url() { return onion_post_url_; }
  const GURL& reflect_referrer_cross_origin_url() {
    return reflect_referrer_cross_origin_url_;
  }
  const GURL& reflect_referrer_cross_origin_redirect_url() {
    return reflect_referrer_cross_origin_redirect_url_;
  }
  const GURL& reflect_referrer_same_origin_url() {
    return reflect_referrer_same_origin_url_;
  }
  const GURL& reflect_referrer_same_origin_redirect_url() {
    return reflect_referrer_same_origin_redirect_url_;
  }

  const GURL& images_url() { return images_url_; }
  GURL image_url(const std::string& number) {
    GURL::Replacements replacements;
    replacements.SetPathStr("/logo-referrer.png");
    replacements.SetQueryStr(number);
    return images_url().ReplaceComponents(replacements);
  }

  const GURL& iframe_inner_url() { return iframe_inner_url_; }
  const GURL& iframe_outer_url() { return iframe_outer_url_; }
  const GURL& onion_iframe_inner_url() { return onion_iframe_inner_url_; }
  const GURL& onion_iframe_outer_url() { return onion_iframe_outer_url_; }

  const std::string& last_referrer(const GURL& url) {
    base::AutoLock auto_lock(last_headers_lock_);
    GURL::Replacements replacements;
    replacements.SetHostStr("127.0.0.1");
    const GURL internal_url = url.ReplaceComponents(replacements);
    return last_referrer_[internal_url];
  }

  const std::string& last_origin(const GURL& url) {
    base::AutoLock auto_lock(last_headers_lock_);
    GURL::Replacements replacements;
    replacements.SetHostStr("127.0.0.1");
    const GURL internal_url = url.ReplaceComponents(replacements);
    return last_origin_[internal_url];
  }

  const std::string& last_cookie(const GURL& url) {
    base::AutoLock auto_lock(last_headers_lock_);
    GURL::Replacements replacements;
    replacements.SetHostStr("127.0.0.1");
    const GURL internal_url = url.ReplaceComponents(replacements);
    return last_cookie_[internal_url];
  }

  bool RequestedUrl(const GURL& url) {
    base::AutoLock auto_lock(last_headers_lock_);
    GURL::Replacements replacements;
    replacements.SetHostStr("127.0.0.1");
    const GURL internal_url = url.ReplaceComponents(replacements);
    return std::ranges::any_of(
        seen_urls_, [&](const GURL& seen) { return seen == internal_url; });
  }

  bool LoadThirdPartyScript(const GURL& script_url) {
    return content::EvalJs(web_contents(),
                           content::JsReplace(R"(
                 new Promise((resolve) => {
                   const script = document.createElement('script');
                   script.src = $1;
                   script.onload = () => resolve(true);
                   script.onerror = () => resolve(false);
                   document.head.appendChild(script);
                 })
               )",
                                              script_url),
                           content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                           ISOLATED_WORLD_ID_BRAVE_INTERNAL)
        .ExtractBool();
  }

  net::test_server::EmbeddedTestServer& https_server() { return https_server_; }

#if BUILDFLAG(ENABLE_TOR)
  content::WebContents* contents(BrowserWindowInterface* browser) {
    return browser->tab_strip_model()->GetActiveWebContents();
  }
#endif

  void NavigateToURLAndWaitForRedirects(content::WebContents* web_contents,
                                        const GURL& original_url,
                                        const GURL& landing_url) {
    content::TestNavigationObserver load_complete(landing_url);
    load_complete.WatchExistingWebContents();
    web_contents->GetController().LoadURL(original_url, content::Referrer(),
                                          ui::PAGE_TRANSITION_TYPED,
                                          std::string());
    load_complete.Wait();
    EXPECT_EQ(web_contents->GetLastCommittedURL(), landing_url);
  }

 private:
  GURL cross_site_url_;
  GURL cross_site_post_url_;
  GURL redirect_to_cross_site_landing_url_;
  GURL redirect_to_cross_site_url_;
  GURL redirect_to_same_site_landing_url_;
  GURL same_site_url_;
  GURL simple_landing_url_;

  GURL onion_url_;
  GURL onion_post_url_;
  GURL reflect_referrer_cross_origin_url_;
  GURL reflect_referrer_cross_origin_redirect_url_;
  GURL reflect_referrer_same_origin_url_;
  GURL reflect_referrer_same_origin_redirect_url_;
  GURL images_url_;
  GURL iframe_inner_url_;
  GURL iframe_outer_url_;
  GURL onion_iframe_inner_url_;
  GURL onion_iframe_outer_url_;
  std::map<GURL, std::string> last_referrer_;
  std::map<GURL, std::string> last_origin_;
  std::map<GURL, std::string> last_cookie_;
  std::vector<GURL> seen_urls_;
  mutable base::Lock last_headers_lock_;

  base::FilePath test_data_dir_;
  content::ContentMockCertVerifier mock_cert_verifier_;
  net::test_server::EmbeddedTestServer https_server_;
  std::optional<query_filter::test::ScopedTestingQueryFilterRules>
      testing_filter_rules_;
};

// Regression test for https://github.com/brave/brave-browser/issues/62979.
// Query-filter internal redirects of main-frame third-party scripts must keep
// the original site_for_cookies so blocked third-party cookies stay blocked.
IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterDoesNotSendThirdPartyCookies) {
  brave_shields::SetCookieControlType(
      content_settings(), GetProfile()->GetPrefs(),
      brave_shields::ControlType::BLOCK_THIRD_PARTY, GURL());

  const GURL cookie_url = https_server().GetURL(
      "b.com", "/set-cookie?tp_none=1;SameSite=None;Secure");
  ASSERT_TRUE(content::NavigateToURL(web_contents(), cookie_url));
  EXPECT_EQ("tp_none=1", content::GetCookies(GetProfile(), cookie_url));

  const GURL first_party_url =
      landing_url("fbclid=1", https_server().GetURL("b.com", "/simple.html"));
  const GURL filtered_first_party_url =
      https_server().GetURL("b.com", "/simple.html");
  NavigateToURLAndWaitForRedirects(web_contents(), first_party_url,
                                   filtered_first_party_url);
  EXPECT_TRUE(RequestedUrl(filtered_first_party_url));
  EXPECT_THAT(last_cookie(filtered_first_party_url),
              testing::HasSubstr("tp_none=1"));

  ASSERT_TRUE(content::NavigateToURL(
      web_contents(), https_server().GetURL("a.com", "/simple.html")));

  const GURL filtered_script =
      landing_url("fbclid=1", https_server().GetURL("b.com", "/ping.js"));
  const GURL stripped_script = https_server().GetURL("b.com", "/ping.js");
  ASSERT_TRUE(LoadThirdPartyScript(filtered_script));
  EXPECT_TRUE(RequestedUrl(stripped_script));
  EXPECT_FALSE(RequestedUrl(filtered_script));
  EXPECT_THAT(last_cookie(stripped_script),
              testing::Not(testing::HasSubstr("tp_none")));

  const GURL unfiltered_script =
      landing_url("keep=1", https_server().GetURL("b.com", "/ping.js"));
  ASSERT_TRUE(LoadThirdPartyScript(unfiltered_script));
  EXPECT_TRUE(RequestedUrl(unfiltered_script));
  EXPECT_THAT(last_cookie(unfiltered_script),
              testing::Not(testing::HasSubstr("tp_none")));
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterCrossSite) {
  static constexpr std::string_view kInputs[] = {
      "",
      "foo=bar",
      "fbclid=1",
      "fbclid=2&key=value",
      "key=value&fbclid=3",
      "mkt_tok=xyz&foo=bar",
      "mkt_tok=xyz&foo=bar&mkt_unsubscribe=1"};
  static constexpr std::string_view kOutputs[] = {
      // URLs without trackers should be untouched.
      "",
      "foo=bar",
      // URLs with trackers should have those removed.
      "",
      "key=value",
      "key=value",
      // URLs with conditional trackers should have those removed
      // only at the right time.
      "foo=bar",
      "mkt_tok=xyz&foo=bar&mkt_unsubscribe=1",
  };

  static_assert(std::size(kInputs) == std::size(kOutputs),
                "kInputs and kOutputs must have the same number of elements.");

  for (auto [input, output] : std::views::zip(kInputs, kOutputs)) {
    NavigateToURLAndWaitForRedirects(
        web_contents(),
        url(landing_url(input, simple_landing_url()), cross_site_url()),
        landing_url(output, simple_landing_url()));
  }
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringCrossSitePost) {
  NavigateToURLAndWaitForRedirects(
      web_contents(),
      url(landing_url("fbclid=1", simple_landing_url()), cross_site_post_url()),
      landing_url("fbclid=1", simple_landing_url()));
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterShieldsDown) {
  static constexpr std::string_view kInputs[] = {
      "", "foo=bar", "fbclid=1", "fbclid=2&key=value", "key=value&fbclid=3",
  };

  for (auto input : kInputs) {
    const GURL dest_url = landing_url(input, simple_landing_url());
    brave_shields::SetBraveShieldsEnabled(content_settings(), false, dest_url);
    NavigateToURLAndWaitForRedirects(web_contents(),
                                     url(dest_url, cross_site_url()), dest_url);
  }
}

// Shields down on the embedding page opt its cross-site iframes out of query
// filtering, even when Shields are up on the iframe's own site.
IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterIframeParentShieldsDown) {
  const GURL parent_url = https_server().GetURL("b.com", "/iframe.html");
  const GURL iframe_url = landing_url("fbclid=1", simple_landing_url());
  brave_shields::SetBraveShieldsEnabled(content_settings(), false, parent_url);

  ASSERT_TRUE(content::NavigateToURL(web_contents(), parent_url));
  ASSERT_TRUE(content::NavigateIframeToURL(web_contents(), "test", iframe_url));
  EXPECT_EQ(iframe_url,
            content::ChildFrameAt(web_contents(), 0)->GetLastCommittedURL());
}

// Shields up on the embedding page filter its cross-site iframes, even when
// Shields are down on the iframe's own site.
IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterIframeParentShieldsUp) {
  const GURL parent_url = https_server().GetURL("b.com", "/iframe.html");
  const GURL iframe_url = landing_url("fbclid=1", simple_landing_url());
  brave_shields::SetBraveShieldsEnabled(content_settings(), false, iframe_url);

  ASSERT_TRUE(content::NavigateToURL(web_contents(), parent_url));
  ASSERT_TRUE(content::NavigateIframeToURL(web_contents(), "test", iframe_url));
  EXPECT_EQ(simple_landing_url(),
            content::ChildFrameAt(web_contents(), 0)->GetLastCommittedURL());
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterSameSite) {
  static constexpr std::string_view kInputs[] = {
      "fbclid=1",
      "fbclid=2&key=value",
      "key=value&fbclid=3",
  };
  // Same-site requests should be untouched.

  for (auto input : kInputs) {
    NavigateToURLAndWaitForRedirects(
        web_contents(),
        url(landing_url(input, simple_landing_url()), same_site_url()),
        landing_url(input, simple_landing_url()));
  }
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterCrossSiteRedirect) {
  static constexpr std::string_view kInputs[] = {
      "",
      "fbclid=1",
  };
  static constexpr std::string_view kOutputs[] = {
      // URLs without trackers should be untouched.
      "",
      // URLs with trackers should have those removed.
      "",
  };

  static_assert(std::size(kInputs) == std::size(kOutputs),
                "kInputs and kOutputs must have the same number of elements.");

  for (auto [input, output] : std::views::zip(kInputs, kOutputs)) {
    // Same-site navigations to a cross-site redirect go through the query
    // filter.
    NavigateToURLAndWaitForRedirects(
        web_contents(),
        url(landing_url(input, redirect_to_cross_site_landing_url()),
            same_site_url()),
        landing_url(output, simple_landing_url()));
  }
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterSameSiteRedirect) {
  static constexpr std::string_view kInputs[] = {
      "",
      "fbclid=1",
  };

  for (auto input : kInputs) {
    // Same-site navigations to a same-site redirect are exempted from the query
    // filter.
    NavigateToURLAndWaitForRedirects(
        web_contents(),
        url(landing_url(input, redirect_to_same_site_landing_url()),
            same_site_url()),
        landing_url(input, simple_landing_url()));
  }
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       QueryStringFilterDirectNavigation) {
  static constexpr std::string_view kInputs[] = {
      "",
      "abc=1",
      "fbclid=1",
  };
  static constexpr std::string_view kOutputs[] = {
      // URLs without trackers should be untouched.
      "",
      "abc=1",
      // URLs with trackers should have those removed.
      "",
  };

  static_assert(std::size(kInputs) == std::size(kOutputs),
                "kInputs and kOutputs must have the same number of elements.");

  for (const auto [input, output] : std::views::zip(kInputs, kOutputs)) {
    // Direct navigations go through the query filter.
    ASSERT_TRUE(content::NavigateToURL(
        web_contents(), landing_url(input, simple_landing_url()),
        landing_url(output, simple_landing_url())));
  }
}

#if BUILDFLAG(ENABLE_TOR)
IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       OnionReferrers) {
  net::ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(true);
  tor::TorNavigationThrottle::SetSkipWaitForTorConnectedForTesting(true);
  BrowserWindowInterface* tor_browser =
      TorProfileManager::SwitchToTorProfile(GetProfile());

  // Same-origin navigations
  {
    const GURL dest_url = reflect_referrer_same_origin_url();
    const GURL same_origin_test_url = url(dest_url, onion_url());
    NavigateToURLAndWaitForRedirects(contents(tor_browser),
                                     same_origin_test_url, dest_url);
    EXPECT_EQ(last_referrer(dest_url), same_origin_test_url.spec());
    EXPECT_EQ(last_origin(dest_url), "");

    // Redirect
    const GURL intermediate_url = reflect_referrer_same_origin_redirect_url();
    const GURL same_origin_redirect_test_url =
        url(intermediate_url, onion_url());
    NavigateToURLAndWaitForRedirects(contents(tor_browser),
                                     same_origin_redirect_test_url, dest_url);
    EXPECT_EQ(last_referrer(dest_url), same_origin_redirect_test_url.spec());
    EXPECT_EQ(last_origin(dest_url), "");
  }
  {
    // POST
    const GURL dest_url = reflect_referrer_same_origin_url();
    const GURL same_origin_test_url = url(dest_url, onion_post_url());
    NavigateToURLAndWaitForRedirects(contents(tor_browser),
                                     same_origin_test_url, dest_url);
    EXPECT_EQ(last_referrer(dest_url), same_origin_test_url.spec());
    std::string full_origin =
        url::Origin::Create(same_origin_test_url).GetURL().spec();
    full_origin.pop_back();  // CORS headers don't use canonical forms.
    EXPECT_EQ(last_origin(dest_url), full_origin);

    // Redirect
    const GURL intermediate_url = reflect_referrer_same_origin_redirect_url();
    const GURL same_origin_redirect_test_url =
        url(intermediate_url, onion_post_url());
    NavigateToURLAndWaitForRedirects(contents(tor_browser),
                                     same_origin_redirect_test_url, dest_url);
    EXPECT_EQ(last_referrer(dest_url), same_origin_redirect_test_url.spec());
    EXPECT_EQ(last_origin(dest_url), full_origin);
  }

  // Cross-origin navigations
  {
    const GURL dest_url = reflect_referrer_cross_origin_url();
    NavigateToURLAndWaitForRedirects(contents(tor_browser),
                                     url(dest_url, onion_url()), dest_url);
    EXPECT_EQ(last_referrer(dest_url), "");
    EXPECT_EQ(last_origin(dest_url), "");

    // Redirect
    const GURL intermediate_url = reflect_referrer_cross_origin_redirect_url();
    NavigateToURLAndWaitForRedirects(
        contents(tor_browser), url(intermediate_url, onion_url()), dest_url);
    EXPECT_EQ(last_referrer(dest_url), "");
    EXPECT_EQ(last_origin(dest_url), "");
  }
  {
    // POST
    const GURL dest_url = reflect_referrer_cross_origin_url();
    NavigateToURLAndWaitForRedirects(contents(tor_browser),
                                     url(dest_url, onion_post_url()), dest_url);
    EXPECT_EQ(last_referrer(dest_url), "");
    EXPECT_EQ(last_origin(dest_url), "null");

    // Redirect
    const GURL intermediate_url = reflect_referrer_cross_origin_redirect_url();
    NavigateToURLAndWaitForRedirects(contents(tor_browser),
                                     url(intermediate_url, onion_post_url()),
                                     dest_url);
    EXPECT_EQ(last_referrer(dest_url), "");
    EXPECT_EQ(last_origin(dest_url), "null");
  }

  NavigateToURLAndWaitForRedirects(contents(tor_browser), images_url(),
                                   images_url());

  // Same-origin sub-requests
  std::string full_origin = url::Origin::Create(images_url()).GetURL().spec();
  full_origin.pop_back();  // CORS headers don't use canonical forms.
  EXPECT_EQ(last_referrer(image_url("1")), images_url().spec());
  EXPECT_EQ(last_origin(image_url("1")), "");  // nocors
  EXPECT_EQ(last_referrer(image_url("2")), images_url().spec());
  EXPECT_EQ(last_origin(image_url("2")), full_origin);
  // Redirects
  EXPECT_EQ(last_referrer(image_url("3")), images_url().spec());
  EXPECT_EQ(last_origin(image_url("3")), "");  // nocors
  EXPECT_EQ(last_referrer(image_url("4")), images_url().spec());
  EXPECT_EQ(last_origin(image_url("4")), full_origin);

  // Cross-origin sub-requests
  EXPECT_EQ(last_referrer(image_url("5")), "");
  EXPECT_EQ(last_origin(image_url("5")), "");  // nocors
  EXPECT_EQ(last_referrer(image_url("6")), "");
  EXPECT_EQ(last_origin(image_url("6")), "null");
  // Redirects
  EXPECT_EQ(last_referrer(image_url("7")), "");
  EXPECT_EQ(last_origin(image_url("7")), "");  // nocors
  EXPECT_EQ(last_referrer(image_url("8")), "");
  EXPECT_EQ(last_origin(image_url("8")), "null");
}

IN_PROC_BROWSER_TEST_F(BraveSiteHacksNetworkDelegateBrowserTest,
                       OnionAncestorOrigins) {
  net::ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(true);
  tor::TorNavigationThrottle::SetSkipWaitForTorConnectedForTesting(true);
  BrowserWindowInterface* tor_browser =
      TorProfileManager::SwitchToTorProfile(GetProfile());

  // Same-origin .onion iframes
  {
    const GURL inner_url = onion_iframe_inner_url();
    const GURL same_origin_test_url = url(inner_url, onion_iframe_outer_url());
    NavigateToURLAndWaitForRedirects(
        contents(tor_browser), same_origin_test_url, same_origin_test_url);
    EXPECT_EQ(last_referrer(inner_url), same_origin_test_url.spec());

    content::RenderFrameHost* inner_frame =
        ChildFrameAt(contents(tor_browser)->GetPrimaryMainFrame(), 0);
    std::string real_value =
        content::EvalJs(inner_frame, "getAncestors()").ExtractString();
    std::string onion_origin =
        url::Origin::Create(onion_iframe_outer_url()).GetURL().spec();
    onion_origin.pop_back();  // remove trailing slash
    EXPECT_EQ(real_value, "[" + onion_origin + "]");
  }

  // Cross-origin .onion outer iframe
  {
    const GURL inner_url = iframe_inner_url();
    const GURL cross_origin_test_url = url(inner_url, onion_iframe_outer_url());
    NavigateToURLAndWaitForRedirects(
        contents(tor_browser), cross_origin_test_url, cross_origin_test_url);
    EXPECT_EQ(last_referrer(inner_url), "");

    content::RenderFrameHost* inner_frame =
        ChildFrameAt(contents(tor_browser)->GetPrimaryMainFrame(), 0);
    std::string real_value =
        content::EvalJs(inner_frame, "getAncestors()").ExtractString();
    EXPECT_EQ(real_value, "[\"null\"]");
  }

  // Cross-origin .onion inner iframe
  {
    const GURL inner_url = onion_iframe_inner_url();
    const GURL cross_origin_test_url = url(inner_url, iframe_outer_url());
    NavigateToURLAndWaitForRedirects(
        contents(tor_browser), cross_origin_test_url, cross_origin_test_url);
    std::string iframe_origin =
        url::Origin::Create(iframe_outer_url()).GetURL().spec();
    EXPECT_EQ(last_referrer(inner_url), iframe_origin);

    content::RenderFrameHost* inner_frame =
        ChildFrameAt(contents(tor_browser)->GetPrimaryMainFrame(), 0);
    std::string real_value =
        content::EvalJs(inner_frame, "getAncestors()").ExtractString();
    iframe_origin.pop_back();  // remove trailing slash
    EXPECT_EQ(real_value, "[" + iframe_origin + "]");
  }
}
#endif
