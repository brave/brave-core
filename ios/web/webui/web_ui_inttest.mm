// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/test/ios/wait_util.h"
#include "brave/ios/web/test/grit/test_resources.h"
#include "brave/ios/web/webui/brave_web_ui_ios_data_source.h"
#include "ios/components/webui/web_ui_url_constants.h"
#include "ios/web/navigation/navigation_context_impl.h"
#include "ios/web/public/navigation/navigation_manager.h"
#include "ios/web/public/test/fakes/fake_web_client.h"
#include "ios/web/public/test/navigation_test_util.h"
#include "ios/web/public/test/web_test_with_web_state.h"
#include "ios/web/public/test/web_view_content_test_util.h"
#include "ios/web/public/test/web_view_interaction_test_util.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "ios/web/public/webui/web_ui_ios_controller_factory.h"
#include "ios/web/public/webui/web_ui_ios_data_source.h"
#include "ios/web/test/test_url_constants.h"
#include "ios/web/web_state/web_state_impl.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/scheme_host_port.h"

using base::test::ios::kWaitForPageLoadTimeout;
using base::test::ios::WaitUntilConditionOrTimeout;
using web::test::WaitForWebViewContainingText;
using web::test::WaitForWebViewContainingTextInFrame;

namespace web {

namespace {

// Hostname for test WebUI page.
const char kTestWebUIURLHost[] = "testwebui";
const char kTestWebUIURLHost2[] = "testwebui2";
// Serves its page with the Content-Security-Policy header.
const char kTestWebUIURLHostCsp[] = "testwebui-csp";

// Whether the page's CSP lets script eval strings.
NSString* const kEvalProbe = @"(() => { try { eval('1'); return 'allowed'; } "
                             @"catch (e) { return 'blocked'; } })()";

// Text present on the sample WebUI page.
const char kWebUIPageText[] = "WebUI page";
const char kWebUIPage2Text[] = "WebUI 2 page";

class TestWebClient : public web::FakeWebClient {
 public:
  // FakeWebClient::AddAdditionalSchemes() already registers
  // kChromeUIUntrustedScheme (see chromium_src/ios/web/public/test/fakes/
  // fake_web_client.mm); registering it again here would make
  // WKWebViewConfigurationProvider set a duplicate URL scheme handler and
  // throw.
  bool IsAppSpecificURL(const GURL& url) const override {
    return FakeWebClient::IsAppSpecificURL(url) ||
           url.SchemeIs(kChromeUIUntrustedScheme);
  }
};

// Controller for test WebUI.
class TestUI : public WebUIIOSController {
 public:
  // Constructs controller from `web_ui` and `ui_handler` which will communicate
  // with test WebUI page.
  TestUI(WebUIIOS* web_ui,
         const std::string& host,
         int resource_id,
         bool send_csp = false)
      : WebUIIOSController(web_ui, host) {
    // Need to use a BraveWebUIIOSDataSource instead of standard
    // WebUIIOSDataSource because we the test html has an iframe pointing to
    // WebUI and so we need to override the CSP
    BraveWebUIIOSDataSource* source = BraveWebUIIOSDataSource::Create(host);

    source->SetDefaultResource(resource_id);
    source->OverrideContentSecurityPolicy(
        network::mojom::CSPDirectiveName::FrameSrc,
        absl::StrFormat("frame-src %s://%s", kChromeUIUntrustedScheme,
                        kTestWebUIURLHost2));
    if (send_csp) {
      source->EnableContentSecurityPolicyHeader();
    }

    web::WebState* web_state = web_ui->GetWebState();
    web::WebUIIOSDataSource::Add(web_state->GetBrowserState(), source);
  }

  ~TestUI() override = default;
};

// Factory that creates TestUI controller.
class TestWebUIControllerFactory : public WebUIIOSControllerFactory {
 public:
  // Constructs a controller factory.
  TestWebUIControllerFactory() {}

  // WebUIIOSControllerFactory overrides.
  std::unique_ptr<WebUIIOSController> CreateWebUIIOSControllerForURL(
      WebUIIOS* web_ui,
      const GURL& url) const override {
    if (!url.SchemeIs(kTestWebUIScheme) &&
        !url.SchemeIs(kChromeUIUntrustedScheme)) {
      return nullptr;
    }
    if (url.host() == kTestWebUIURLHost) {
      return std::make_unique<TestUI>(web_ui, std::string(url.host()),
                                      IDR_WEBUI_TEST_HTML);
    }
    if (url.host() == kTestWebUIURLHostCsp) {
      return std::make_unique<TestUI>(web_ui, std::string(url.host()),
                                      IDR_WEBUI_TEST_HTML_2,
                                      /*send_csp=*/true);
    }
    DCHECK_EQ(url.host(), kTestWebUIURLHost2);
    return std::make_unique<TestUI>(web_ui, std::string(url.host()),
                                    IDR_WEBUI_TEST_HTML_2);
  }

  NSInteger GetErrorCodeForWebUIURL(const GURL& url) const override {
    if (url.SchemeIs(kTestWebUIScheme) ||
        url.SchemeIs(kChromeUIUntrustedScheme)) {
      return 0;
    }
    return NSURLErrorUnsupportedURL;
  }
};
}  // namespace

// A test fixture for verifying WebUI. This test fixture is based on
// //ios/web/webui/web_ui_inttest.mm
class WebUITest : public WebTestWithWebState {
 protected:
  WebUITest() : WebTestWithWebState(std::make_unique<TestWebClient>()) {}

  void SetUp() override {
    WebTestWithWebState::SetUp();
    factory_ = std::make_unique<TestWebUIControllerFactory>();
    WebUIIOSControllerFactory::RegisterFactory(factory_.get());

    url::SchemeHostPort tuple(kTestWebUIScheme, kTestWebUIURLHost, 0);
    GURL url(tuple.Serialize());
    test::LoadUrl(web_state(), url);

    // LoadIfNecessary is needed because the view is not created (but needed)
    // when loading the page. TODO(crbug.com/41309809): Remove this call.
    web_state()->GetNavigationManager()->LoadIfNecessary();

    ASSERT_TRUE(WaitUntilConditionOrTimeout(kWaitForPageLoadTimeout, ^{
      base::RunLoop().RunUntilIdle();
      return !web_state()->IsLoading();
    }));

    ASSERT_EQ(url.spec(), BaseUrl());
  }

  void TearDown() override {
    WebUIIOSControllerFactory::DeregisterFactory(factory_.get());
    WebTestWithWebState::TearDown();
  }

 private:
  std::unique_ptr<TestWebUIControllerFactory> factory_;
};

// Tests that a both the main web UI page and its child frame also containing
// WebUI both load correctly and that WebState is holding onto both of the
// WebUIIOS references
TEST_F(WebUITest, LoadWebUIPageWithWebUIChildFrame) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  ASSERT_TRUE(web_state_impl->HasWebUI());
  EXPECT_TRUE(WaitForWebViewContainingText(web_state(), kWebUIPageText));
  ASSERT_TRUE(web_state_impl->GetMainFrameWebUI() != nullptr);
  EXPECT_TRUE(
      WaitForWebViewContainingTextInFrame(web_state(), kWebUIPage2Text));
  size_t expected_web_ui_count = 2;
  ASSERT_EQ(web_state_impl->GetWebUICountForTesting(), expected_web_ui_count);
}

// Only a source that enables it sends a CSP header, and WebKit enforces it.
TEST_F(WebUITest, ContentSecurityPolicyOnlyWhenEnabled) {
  // The fixture's page doesn't opt in.
  EXPECT_TRUE([ExecuteJavaScript(kEvalProbe) isEqual:@"allowed"]);

  url::SchemeHostPort tuple(kTestWebUIScheme, kTestWebUIURLHostCsp, 0);
  GURL url(tuple.Serialize());
  test::LoadUrl(web_state(), url);
  web_state()->GetNavigationManager()->LoadIfNecessary();
  ASSERT_TRUE(WaitUntilConditionOrTimeout(kWaitForPageLoadTimeout,
                                          /*run_message_loop=*/true, ^{
                                            return !web_state()->IsLoading();
                                          }));
  ASSERT_EQ(url.spec(), BaseUrl());
  ASSERT_TRUE(WaitForWebViewContainingText(web_state(), kWebUIPage2Text));

  // The default policy has no 'unsafe-eval'.
  EXPECT_TRUE([ExecuteJavaScript(kEvalProbe) isEqual:@"blocked"]);
}

// Tests that every WebUI, including the ones in child frames, is cleared when a
// navigation fails before committing.
TEST_F(WebUITest, WebUIsClearedOnFailedNavigation) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  ASSERT_TRUE(
      WaitForWebViewContainingTextInFrame(web_state(), kWebUIPage2Text));
  ASSERT_EQ(2u, web_state_impl->GetWebUICountForTesting());

  std::unique_ptr<NavigationContextImpl> context =
      NavigationContextImpl::CreateNavigationContext(
          web_state(), GURL("testwebui://testwebui2"),
          /*has_user_gesture=*/true, ui::PAGE_TRANSITION_TYPED,
          /*is_renderer_initiated=*/false);
  context->SetHasCommitted(false);
  web_state_impl->OnNavigationFinished(context.get());

  EXPECT_FALSE(web_state_impl->HasWebUI());
  EXPECT_EQ(0u, web_state_impl->GetWebUICountForTesting());
}

// Tests that every WebUI is cleared when a navigation commits to a page that
// isn't WebUI.
TEST_F(WebUITest, WebUIsClearedOnNavigatingToNonWebUIPage) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  ASSERT_TRUE(
      WaitForWebViewContainingTextInFrame(web_state(), kWebUIPage2Text));
  ASSERT_EQ(2u, web_state_impl->GetWebUICountForTesting());

  std::unique_ptr<NavigationContextImpl> context =
      NavigationContextImpl::CreateNavigationContext(
          web_state(), GURL("https://example.com"),
          /*has_user_gesture=*/true, ui::PAGE_TRANSITION_LINK,
          /*is_renderer_initiated=*/false);
  context->SetHasCommitted(true);
  web_state_impl->OnNavigationFinished(context.get());

  EXPECT_FALSE(web_state_impl->HasWebUI());
  EXPECT_EQ(0u, web_state_impl->GetWebUICountForTesting());
}

// Tests that the WebUIs are kept when a navigation commits to another WebUI
// page.
TEST_F(WebUITest, WebUIsKeptOnNavigatingToWebUIPage) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  ASSERT_TRUE(
      WaitForWebViewContainingTextInFrame(web_state(), kWebUIPage2Text));
  ASSERT_EQ(2u, web_state_impl->GetWebUICountForTesting());

  std::unique_ptr<NavigationContextImpl> context =
      NavigationContextImpl::CreateNavigationContext(
          web_state(), GURL("testwebui://testwebui2"),
          /*has_user_gesture=*/true, ui::PAGE_TRANSITION_LINK,
          /*is_renderer_initiated=*/false);
  context->SetHasCommitted(true);
  web_state_impl->OnNavigationFinished(context.get());

  EXPECT_TRUE(web_state_impl->HasWebUI());
  EXPECT_EQ(2u, web_state_impl->GetWebUICountForTesting());
}

}  // namespace web
