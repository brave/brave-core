/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/synchronization/lock.h"
#include "base/thread_annotations.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/url_loader_interceptor.h"
#include "net/base/isolation_info.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/network/public/cpp/network_switches.h"
#include "services/network/public/cpp/resource_request.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_manager.h"
#include "brave/components/tor/tor_navigation_throttle.h"
#include "brave/net/proxy_resolution/proxy_config_service_tor.h"
#endif

namespace {

constexpr char kWellKnownPath[] = "/.well-known/webauthn";
constexpr char kETag[] = "\"visitor-id\"";
constexpr char kRpId[] = "b.test";
constexpr char kSiteA[] = "https://a.test";
constexpr char kSiteC[] = "https://c.test";

enum class WindowType {
  kRegular,
  kPrivate,
#if BUILDFLAG(ENABLE_TOR)
  kTor,
#endif
};

constexpr WindowType kWindowTypes[] = {
    WindowType::kRegular,
    WindowType::kPrivate,
#if BUILDFLAG(ENABLE_TOR)
    WindowType::kTor,
#endif
};

std::string WindowTypeName(const testing::TestParamInfo<WindowType>& info) {
  switch (info.param) {
    case WindowType::kRegular:
      return "Regular";
    case WindowType::kPrivate:
      return "Private";
#if BUILDFLAG(ENABLE_TOR)
    case WindowType::kTor:
      return "Tor";
#endif
  }
}

}  // namespace

// A WebAuthn call with an RP ID the page does not own fetches
// /.well-known/webauthn from the RP ID's site. That fetch must be isolated by
// the page's top-level site, which picks both the HTTP cache partition and the
// Tor circuit. Otherwise the RP ID's site can link visits to unrelated sites.
class RelatedOriginRequestBrowserTest
    : public InProcessBrowserTest,
      public testing::WithParamInterface<WindowType> {
 protected:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    ASSERT_TRUE(https_server_.InitializeAndListen());
    // The fetch always goes to port 443, so map it to the server's port.
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        base::StrCat({"MAP * ", https_server_.host_port_pair().ToString()}));
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    https_server_.RegisterRequestHandler(
        base::BindRepeating(&RelatedOriginRequestBrowserTest::HandleRequest,
                            base::Unretained(this)));
    https_server_.AddDefaultHandlers(GetChromeTestDataDir());
    https_server_.StartAcceptingConnections();

    window_ = OpenWindow();
    ASSERT_TRUE(window_);
    interceptor_ =
        std::make_unique<content::URLLoaderInterceptor>(base::BindRepeating(
            &RelatedOriginRequestBrowserTest::RecordTopFrameOrigin,
            base::Unretained(this)));
  }

  void TearDownOnMainThread() override {
    interceptor_.reset();
    window_ = nullptr;
#if BUILDFLAG(ENABLE_TOR)
    // Process-wide, so leave them as a fresh browser would have them.
    net::ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(false);
    tor::TorNavigationThrottle::SetSkipWaitForTorConnectedForTesting(false);
#endif
    InProcessBrowserTest::TearDownOnMainThread();
  }

  // Loads a page of `site` and returns its main frame.
  content::RenderFrameHost* LoadPage(
      const std::string& site,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_TRUE(ui_test_utils::NavigateToURL(
        window_, GURL(base::StrCat({site, "/empty.html"}))));
    return window_->GetTabStripModel()
        ->GetActiveWebContents()
        ->GetPrimaryMainFrame();
  }

  // Makes a WebAuthn call for `kRpId` in `frame`. The response lists no
  // origins, so the call fails once the fetch is done, without any prompt.
  void RequestRelatedOrigin(
      content::RenderFrameHost* frame,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_EQ("SecurityError",
              content::EvalJs(frame,
                              content::JsReplace(
                                  R"(navigator.credentials.get({publicKey: {
                                       challenge: new Uint8Array(32),
                                       rpId: $1,
                                     }}).then(() => 'success', e => e.name))",
                                  kRpId),
                              content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  }

  // The top-level origin given to each fetch, or "none" if it was not set.
  std::vector<std::string> top_frame_origins() {
    base::AutoLock auto_lock(lock_);
    return top_frame_origins_;
  }

  // The If-None-Match header of each fetch, or "none" if it had none.
  std::vector<std::string> etags_received() {
    base::AutoLock auto_lock(lock_);
    return etags_received_;
  }

 private:
  BrowserWindowInterface* OpenWindow() {
    switch (GetParam()) {
      case WindowType::kRegular:
        return browser();
      case WindowType::kPrivate:
        return CreateIncognitoBrowser();
#if BUILDFLAG(ENABLE_TOR)
      case WindowType::kTor:
        net::ProxyConfigServiceTor::SetBypassTorProxyConfigForTesting(true);
        tor::TorNavigationThrottle::SetSkipWaitForTorConnectedForTesting(true);
        return TorProfileManager::SwitchToTorProfile(browser()->GetProfile());
#endif
    }
  }

  // Only observes: returning false lets the request go to the server.
  bool RecordTopFrameOrigin(
      content::URLLoaderInterceptor::RequestParams* params) {
    const network::ResourceRequest& request = params->url_request;
    if (request.url.path() != kWellKnownPath) {
      return false;
    }
    std::optional<url::Origin> origin;
    if (request.trusted_params) {
      origin = request.trusted_params->isolation_info.top_frame_origin();
    }
    base::AutoLock auto_lock(lock_);
    top_frame_origins_.push_back(origin ? origin->Serialize() : "none");
    return false;
  }

  std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
      const net::test_server::HttpRequest& request) {
    if (request.GetURL().path() != kWellKnownPath) {
      return nullptr;
    }
    {
      const auto etag = request.headers.find("If-None-Match");
      base::AutoLock auto_lock(lock_);
      etags_received_.push_back(etag == request.headers.end() ? "none"
                                                              : etag->second);
    }
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_code(net::HTTP_OK);
    response->set_content_type("application/json");
    response->set_content(R"({"origins": []})");
    // Cached, but checked with the server on every use.
    response->AddCustomHeader("Cache-Control", "no-cache");
    response->AddCustomHeader("ETag", kETag);
    return response;
  }

  base::Lock lock_;
  std::vector<std::string> top_frame_origins_ GUARDED_BY(lock_);
  std::vector<std::string> etags_received_ GUARDED_BY(lock_);
  std::unique_ptr<content::URLLoaderInterceptor> interceptor_;
  raw_ptr<BrowserWindowInterface> window_ = nullptr;
  // Declared after the state its handler uses, so the server shuts down
  // before that state is destroyed.
  net::EmbeddedTestServer https_server_{net::EmbeddedTestServer::TYPE_HTTPS};
};

IN_PROC_BROWSER_TEST_P(RelatedOriginRequestBrowserTest, IsolatedByPageSite) {
  content::RenderFrameHost* site_a = LoadPage(kSiteA);
  RequestRelatedOrigin(site_a);
  // The same site gets its ETag back, which shows that the cache is in use.
  RequestRelatedOrigin(site_a);
  RequestRelatedOrigin(LoadPage(kSiteC));

  EXPECT_THAT(top_frame_origins(),
              testing::ElementsAre(kSiteA, kSiteA, kSiteC));
  EXPECT_THAT(etags_received(), testing::ElementsAre("none", kETag, "none"));
}

IN_PROC_BROWSER_TEST_P(RelatedOriginRequestBrowserTest,
                       IframeIsolatedByTopLevelSite) {
  content::RenderFrameHost* main_frame = LoadPage(kSiteA);
  ASSERT_TRUE(
      content::ExecJs(main_frame, content::JsReplace(
                                      R"(new Promise(resolve => {
                           const frame = document.createElement('iframe');
                           frame.allow = 'publickey-credentials-get *';
                           frame.onload = () => resolve();
                           frame.src = $1;
                           document.body.appendChild(frame);
                         }))",
                                      base::StrCat({kSiteC, "/empty.html"}))));
  content::RenderFrameHost* iframe = content::ChildFrameAt(main_frame, 0);
  ASSERT_TRUE(iframe);
  ASSERT_EQ(kSiteC, iframe->GetLastCommittedOrigin().Serialize());

  RequestRelatedOrigin(iframe);
  EXPECT_THAT(top_frame_origins(), testing::ElementsAre(kSiteA));
}

INSTANTIATE_TEST_SUITE_P(,
                         RelatedOriginRequestBrowserTest,
                         testing::ValuesIn(kWindowTypes),
                         WindowTypeName);
