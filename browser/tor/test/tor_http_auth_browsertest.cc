// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/string_split.h"
#include "base/values.h"
#include "brave/browser/tor/tor_profile_manager.h"
#include "brave/components/tor/tor_navigation_throttle.h"
#include "brave/net/proxy_resolution/proxy_config_service_tor.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/network_service_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace {

constexpr char kPagePath[] = "/page.html";
constexpr char kAuthPath[] = "/auth";

// Sends user name and password with XMLHttpRequest.open(), as a page can, to
// start any auth scheme the server offers, and resolves with the response.
constexpr char kAuthScript[] = R"(
  new Promise(resolve => {
    const xhr = new XMLHttpRequest();
    xhr.open('GET', $1, true, 'user', 'password');
    xhr.onload = () => resolve(xhr.responseText);
    xhr.onerror = () => resolve('error');
    xhr.send();
  })
)";

// Challenges with NTLM and Basic, and answers an authorized request with the
// scheme of its Authorization header, so the page learns which scheme the
// browser chose.
std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
    const net::test_server::HttpRequest& request) {
  auto response = std::make_unique<net::test_server::BasicHttpResponse>();
  response->set_content_type("text/html");
  if (request.relative_url == kPagePath) {
    response->set_content("<html><body></body></html>");
    return response;
  }
  if (request.relative_url != kAuthPath) {
    return nullptr;
  }
  response->AddCustomHeader("Cache-Control", "no-store");
  const auto authorization =
      request.headers.find(net::HttpRequestHeaders::kAuthorization);
  if (authorization == request.headers.end()) {
    response->set_code(net::HTTP_UNAUTHORIZED);
    response->AddCustomHeader("WWW-Authenticate", "NTLM");
    response->AddCustomHeader("WWW-Authenticate", "Basic realm=\"test\"");
    return response;
  }
  response->set_code(net::HTTP_OK);
  response->set_content(base::SplitStringPiece(authorization->second, " ",
                                               base::TRIM_WHITESPACE,
                                               base::SPLIT_WANT_NONEMPTY)
                            .front());
  return response;
}

}  // namespace

class TorHttpAuthBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    https_server_.RegisterRequestHandler(base::BindRepeating(&HandleRequest));
    ASSERT_TRUE(https_server_.Start());
    net::ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(true);
    tor::TorNavigationThrottle::SetSkipWaitForTorConnectedForTesting(true);
  }

  void TearDownOnMainThread() override {
    tor::TorNavigationThrottle::SetSkipWaitForTorConnectedForTesting(false);
    net::ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(false);
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  // Returns the auth scheme `browser_window` answers the challenge with.
  std::string GetAuthScheme(
      BrowserWindowInterface* browser_window,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    const GURL page_url = https_server_.GetURL("a.test", kPagePath);
    EXPECT_TRUE(ui_test_utils::NavigateToURL(browser_window, page_url));
    content::WebContents* web_contents =
        browser_window->GetTabStripModel()->GetActiveWebContents();
    return content::EvalJs(web_contents,
                           content::JsReplace(kAuthScript, kAuthPath))
        .ExtractString();
  }

  BrowserWindowInterface* OpenTorWindow() {
    return TorProfileManager::SwitchToTorProfile(browser()->GetProfile());
  }

  net::EmbeddedTestServer https_server_{net::EmbeddedTestServer::TYPE_HTTPS};
};

IN_PROC_BROWSER_TEST_F(TorHttpAuthBrowserTest, NormalWindowUsesNtlm) {
  EXPECT_EQ("NTLM", GetAuthScheme(browser()));
}

IN_PROC_BROWSER_TEST_F(TorHttpAuthBrowserTest, TorWindowUsesBasic) {
  EXPECT_EQ("Basic", GetAuthScheme(OpenTorWindow()));
}

IN_PROC_BROWSER_TEST_F(TorHttpAuthBrowserTest,
                       TorWindowUsesBasicWhenPolicyAllowsAllSchemes) {
  BrowserWindowInterface* tor_browser = OpenTorWindow();

  base::ListValue patterns;
  patterns.Append("*");
  g_browser_process->local_state()->SetList(
      prefs::kAllHttpAuthSchemesAllowedForOrigins, std::move(patterns));
  content::FlushNetworkServiceInstanceForTesting();

  EXPECT_EQ("NTLM", GetAuthScheme(browser()));
  EXPECT_EQ("Basic", GetAuthScheme(tor_browser));
}
