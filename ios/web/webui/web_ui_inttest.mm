// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#import <WebKit/WebKit.h>

#include <memory>
#include <optional>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/strings/sys_string_conversions.h"
#include "base/test/ios/wait_util.h"
#include "base/test/run_until.h"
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
#include "ios/web/test/fakes/crw_fake_wk_navigation_action.h"
#include "ios/web/test/test_url_constants.h"
#include "ios/web/web_state/ui/crw_web_controller.h"
#include "ios/web/web_state/web_state_impl.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/scheme_host_port.h"

using base::test::ios::kWaitForPageLoadTimeout;
using base::test::ios::WaitUntilConditionOrTimeout;
using web::test::WaitForWebViewContainingText;
using web::test::WaitForWebViewContainingTextInFrame;

// Fake `WKSecurityOrigin`.
@interface BraveWebUITestFakeWKSecurityOrigin : NSObject
@property(nonatomic, copy) NSString* protocol;
@property(nonatomic, copy) NSString* host;
@property(nonatomic, assign) NSInteger port;
@end

@implementation BraveWebUITestFakeWKSecurityOrigin
@end

// Fake `WKFrameInfo`.
@interface BraveWebUITestFakeWKFrameInfo : NSObject <NSCopying>
@property(nonatomic, assign, getter=isMainFrame) BOOL mainFrame;
@property(nonatomic, weak) WKWebView* webView;
@property(nonatomic, strong) BraveWebUITestFakeWKSecurityOrigin* securityOrigin;
@end

@implementation BraveWebUITestFakeWKFrameInfo

- (id)copyWithZone:(NSZone*)zone {
  BraveWebUITestFakeWKFrameInfo* copy =
      [[[self class] allocWithZone:zone] init];
  copy.mainFrame = self.mainFrame;
  copy.webView = self.webView;
  copy.securityOrigin = self.securityOrigin;
  return copy;
}

@end

namespace web {

namespace {

// Hostname for test WebUI page.
const char kTestWebUIURLHost[] = "testwebui";
const char kTestWebUIURLHost2[] = "testwebui2";
// A host that no page loads, for navigations the tests decide by hand.
const char kTestWebUIURLHost3[] = "testwebui3";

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
  TestUI(WebUIIOS* web_ui, const std::string& host, int resource_id)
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
    DCHECK(url.host() == kTestWebUIURLHost2 ||
           url.host() == kTestWebUIURLHost3);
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

// Registers the test WebUI factory, without loading any page.
class WebUITestBase : public WebTestWithWebState {
 protected:
  WebUITestBase() : WebTestWithWebState(std::make_unique<TestWebClient>()) {}

  void SetUp() override {
    WebTestWithWebState::SetUp();
    factory_ = std::make_unique<TestWebUIControllerFactory>();
    WebUIIOSControllerFactory::RegisterFactory(factory_.get());
  }

  void TearDown() override {
    WebUIIOSControllerFactory::DeregisterFactory(factory_.get());
    WebTestWithWebState::TearDown();
  }

  // Loads the WebUI page at `url` and waits for it to finish loading.
  void LoadWebUI(const GURL& url) {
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

  // Asks the web view's navigation delegate to decide the policy for a subframe
  // navigation to `url` started by a frame with the origin of `source_url`, and
  // waits for the decision, which is stored in `policy`. Returns false if no
  // decision was made before the run loop timed out.
  [[nodiscard]] bool DecidePolicyForSubframeNavigation(
      const GURL& url,
      const GURL& source_url,
      WKNavigationActionPolicy* policy) {
    WKWebView* web_view =
        [WebStateImpl::FromWebState(web_state())->GetWebController()
            ensureWebViewCreated];
    NSMutableURLRequest* request = [NSMutableURLRequest
        requestWithURL:[NSURL
                           URLWithString:base::SysUTF8ToNSString(url.spec())]];
    request.mainDocumentURL = web_view.URL;

    CRWFakeWKNavigationAction* action =
        [[CRWFakeWKNavigationAction alloc] init];
    action.request = request;

    BraveWebUITestFakeWKSecurityOrigin* source_origin =
        [[BraveWebUITestFakeWKSecurityOrigin alloc] init];
    source_origin.protocol = base::SysUTF8ToNSString(source_url.scheme());
    source_origin.host = base::SysUTF8ToNSString(source_url.host());
    BraveWebUITestFakeWKFrameInfo* source_frame =
        [[BraveWebUITestFakeWKFrameInfo alloc] init];
    source_frame.webView = web_view;
    source_frame.securityOrigin = source_origin;
    action.sourceFrame = (WKFrameInfo*)source_frame;

    BraveWebUITestFakeWKFrameInfo* target_frame =
        [[BraveWebUITestFakeWKFrameInfo alloc] init];
    target_frame.webView = web_view;
    action.targetFrame = (WKFrameInfo*)target_frame;

    // Heap-allocated so a late decision cannot write to a destroyed frame.
    auto decided_policy = base::MakeRefCounted<
        base::RefCountedData<std::optional<WKNavigationActionPolicy>>>();
    [web_view.navigationDelegate webView:web_view
         decidePolicyForNavigationAction:action
                             preferences:[[WKWebpagePreferences alloc] init]
                         decisionHandler:^(WKNavigationActionPolicy result,
                                           WKWebpagePreferences* preferences) {
                           decided_policy->data = result;
                         }];
    if (!base::test::RunUntil(
            [&]() { return decided_policy->data.has_value(); })) {
      return false;
    }
    *policy = decided_policy->data.value();
    return true;
  }

 private:
  std::unique_ptr<TestWebUIControllerFactory> factory_;
};

// A test fixture for verifying WebUI. This test fixture is based on
// //ios/web/webui/web_ui_inttest.mm
class WebUITest : public WebUITestBase {
 protected:
  void SetUp() override {
    WebUITestBase::SetUp();
    url::SchemeHostPort tuple(kTestWebUIScheme, kTestWebUIURLHost, 0);
    LoadWebUI(GURL(tuple.Serialize()));
  }
};

// Loads its own WebUI page as the main frame.
class WebUIUntrustedParentTest : public WebUITestBase {};

// Runs with a WebUI main frame and a subframe navigation started by the origin
// of the parameter URL.
class WebUIUntrustedFrameFromWebFrameTest
    : public WebUITest,
      public testing::WithParamInterface<const char*> {};

// Runs with a main frame that isn't WebUI, loaded at the parameter URL.
class WebUIUntrustedFrameInWebPageTest
    : public WebUITestBase,
      public testing::WithParamInterface<const char*> {};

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

// Tests that the WebUIs are kept when a navigation commits to another page of
// the main frame WebUI's origin.
TEST_F(WebUITest, WebUIsKeptOnNavigatingToWebUIPage) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  ASSERT_TRUE(
      WaitForWebViewContainingTextInFrame(web_state(), kWebUIPage2Text));
  ASSERT_EQ(2u, web_state_impl->GetWebUICountForTesting());

  std::unique_ptr<NavigationContextImpl> context =
      NavigationContextImpl::CreateNavigationContext(
          web_state(), GURL("testwebui://testwebui/other"),
          /*has_user_gesture=*/true, ui::PAGE_TRANSITION_LINK,
          /*is_renderer_initiated=*/false);
  context->SetHasCommitted(true);
  web_state_impl->OnNavigationFinished(context.get());

  EXPECT_TRUE(web_state_impl->HasWebUI());
  EXPECT_EQ(2u, web_state_impl->GetWebUICountForTesting());
}

// Tests that every WebUI is cleared when a navigation commits to a WebUI of
// another origin, which the main-frame Mojo capability isn't bound to.
TEST_F(WebUITest, WebUIsClearedOnNavigatingToAnotherWebUIOrigin) {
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

  EXPECT_FALSE(web_state_impl->HasWebUI());
  EXPECT_EQ(0u, web_state_impl->GetWebUICountForTesting());
}

// Tests that allowing a subframe navigation to a chrome-untrusted:// host that
// has no WebUI yet creates one, next to the main frame's and the child
// frame's. Upstream only creates a WebUI for main frame navigations, see the
// crw_wk_navigation_handler.mm plaster.
TEST_F(WebUITest, UntrustedSubframeNavigationCreatesWebUI) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  ASSERT_TRUE(
      WaitForWebViewContainingTextInFrame(web_state(), kWebUIPage2Text));
  ASSERT_EQ(2u, web_state_impl->GetWebUICountForTesting());

  WKNavigationActionPolicy policy = WKNavigationActionPolicyCancel;
  ASSERT_TRUE(DecidePolicyForSubframeNavigation(
      GURL(absl::StrFormat("%s://%s", kChromeUIUntrustedScheme,
                           kTestWebUIURLHost3)),
      /*source_url=*/web_state()->GetLastCommittedURL(), &policy));

  EXPECT_EQ(WKNavigationActionPolicyAllow, policy);
  EXPECT_EQ(3u, web_state_impl->GetWebUICountForTesting());
}

// Tests that a chrome-untrusted:// page embedding another chrome-untrusted://
// host is allowed to, like a chrome:// page is.
TEST_F(WebUIUntrustedParentTest, UntrustedSubframeNavigationCreatesWebUI) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  LoadWebUI(GURL(absl::StrFormat("%s://%s/", kChromeUIUntrustedScheme,
                                 kTestWebUIURLHost)));
  ASSERT_TRUE(web_state_impl->HasWebUI());
  const size_t web_ui_count = web_state_impl->GetWebUICountForTesting();

  WKNavigationActionPolicy policy = WKNavigationActionPolicyCancel;
  ASSERT_TRUE(DecidePolicyForSubframeNavigation(
      GURL(absl::StrFormat("%s://%s", kChromeUIUntrustedScheme,
                           kTestWebUIURLHost3)),
      /*source_url=*/web_state()->GetLastCommittedURL(), &policy));

  EXPECT_EQ(WKNavigationActionPolicyAllow, policy);
  EXPECT_EQ(web_ui_count + 1, web_state_impl->GetWebUICountForTesting());
}

// Tests that a page that isn't WebUI can't open a chrome-untrusted:// frame.
TEST_P(WebUIUntrustedFrameInWebPageTest, UntrustedSubframeIsBlocked) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  const GURL parent_url(GetParam());
  const GURL frame_url(
      absl::StrFormat("%s://%s", kChromeUIUntrustedScheme, kTestWebUIURLHost3));

  // A real iframe gets no WebUI.
  LoadHtml([NSString stringWithFormat:@"<iframe src=\"%s\"></iframe>",
                                      frame_url.spec().c_str()],
           parent_url);
  ASSERT_EQ(parent_url, web_state()->GetLastCommittedURL());
  EXPECT_FALSE(web_state_impl->HasWebUI());

  // Give the WebState a WebUI and have a WebUI origin start the navigation, so
  // that the main document is the only reason left to cancel it.
  web_state_impl->CreateWebUI(GURL(absl::StrFormat(
      "%s://%s", kChromeUIUntrustedScheme, kTestWebUIURLHost2)));
  ASSERT_EQ(1u, web_state_impl->GetWebUICountForTesting());

  WKNavigationActionPolicy policy = WKNavigationActionPolicyAllow;
  ASSERT_TRUE(DecidePolicyForSubframeNavigation(
      frame_url,
      /*source_url=*/
      GURL(absl::StrFormat("%s://%s", kChromeUIUntrustedScheme,
                           kTestWebUIURLHost2)),
      &policy));

  EXPECT_EQ(WKNavigationActionPolicyCancel, policy);
  EXPECT_EQ(1u, web_state_impl->GetWebUICountForTesting());
}

INSTANTIATE_TEST_SUITE_P(All,
                         WebUIUntrustedFrameInWebPageTest,
                         testing::Values("https://example.com/",
                                         "http://example.com/",
                                         "file:///parent.html",
                                         "data:text/html,parent",
                                         "about:blank"));

// Tests that a web frame nested in a WebUI page can't open a
// chrome-untrusted:// frame, whether or not the host already has a WebUI.
TEST_P(WebUIUntrustedFrameFromWebFrameTest, UntrustedSubframeIsBlocked) {
  auto* web_state_impl = WebStateImpl::FromWebState(web_state());
  ASSERT_TRUE(
      WaitForWebViewContainingTextInFrame(web_state(), kWebUIPage2Text));
  ASSERT_EQ(2u, web_state_impl->GetWebUICountForTesting());

  for (const char* host : {kTestWebUIURLHost2, kTestWebUIURLHost3}) {
    SCOPED_TRACE(host);
    WKNavigationActionPolicy policy = WKNavigationActionPolicyAllow;
    ASSERT_TRUE(DecidePolicyForSubframeNavigation(
        GURL(absl::StrFormat("%s://%s", kChromeUIUntrustedScheme, host)),
        /*source_url=*/GURL(GetParam()), &policy));

    EXPECT_EQ(WKNavigationActionPolicyCancel, policy);
    EXPECT_EQ(2u, web_state_impl->GetWebUICountForTesting());
  }
}

// The empty URL stands for an opaque origin, which data: and sandboxed frames
// have.
INSTANTIATE_TEST_SUITE_P(All,
                         WebUIUntrustedFrameFromWebFrameTest,
                         testing::Values("https://example.com/",
                                         "http://example.com/",
                                         "file:///frame.html",
                                         ""));

}  // namespace web
