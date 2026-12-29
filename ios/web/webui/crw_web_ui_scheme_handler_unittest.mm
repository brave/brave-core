// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#import "ios/web/webui/crw_web_ui_scheme_handler.h"

#import <WebKit/WebKit.h>

#include <memory>

#include "base/strings/sys_string_conversions.h"
#include "base/test/run_until.h"
#include "ios/web/js_messaging/web_view_web_state_map.h"
#include "ios/web/public/test/fakes/fake_web_client.h"
#include "ios/web/public/test/fakes/fake_web_state.h"
#include "ios/web/public/test/web_test.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "ios/web/public/webui/web_ui_ios_controller_factory.h"
#include "net/base/apple/url_conversions.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "third_party/ocmock/OCMock/OCMock.h"
#include "url/gurl.h"

// Records whether the handler served or failed the request.
@interface BraveFakeSchemeTask : NSObject <WKURLSchemeTask>
@property(nonatomic, readwrite, copy) NSURLRequest* request;
@property(nonatomic, assign) BOOL receivedData;
@property(nonatomic, strong) NSError* error;
@end

@implementation BraveFakeSchemeTask

@synthesize request = _request;

- (void)didReceiveResponse:(NSURLResponse*)response {
}

- (void)didReceiveData:(NSData*)data {
  self.receivedData = YES;
}

- (void)didFinish {
}

- (void)didFailWithError:(NSError*)error {
  self.error = error;
}

@end

namespace web {

namespace {

// The WebUI page making the requests.
constexpr char kPageURL[] = "testwebui://testpage/";

class TestWebClient : public FakeWebClient {
 public:
  // Matches `BraveWebClient`, which treats chrome-untrusted:// as app specific.
  bool IsAppSpecificURL(const GURL& url) const override {
    return FakeWebClient::IsAppSpecificURL(url) ||
           url.SchemeIs("chrome-untrusted");
  }
};

// Registers every testwebui:// host, but only chrome-untrusted://frame.
class TestWebUIControllerFactory : public WebUIIOSControllerFactory {
 public:
  NSInteger GetErrorCodeForWebUIURL(const GURL& url) const override {
    if (url.SchemeIs("testwebui") ||
        (url.SchemeIs("chrome-untrusted") && url.host() == "frame")) {
      return 0;
    }
    return NSURLErrorUnsupportedURL;
  }

  std::unique_ptr<WebUIIOSController> CreateWebUIIOSControllerForURL(
      WebUIIOS* web_ui,
      const GURL& url) const override {
    return nullptr;
  }
};

}  // namespace

class BraveCRWWebUISchemeHandlerTest : public WebTest {
 protected:
  BraveCRWWebUISchemeHandlerTest()
      : WebTest(std::make_unique<TestWebClient>()),
        shared_loader_factory_(loader_factory_.GetSafeWeakWrapper()) {
    WebUIIOSControllerFactory::RegisterFactory(&factory_);
  }

  ~BraveCRWWebUISchemeHandlerTest() override {
    WebUIIOSControllerFactory::DeregisterFactory(&factory_);
  }

  void SetUp() override {
    WebTest::SetUp();
    web_view_ = OCMClassMock([WKWebView class]);
    OCMStub([web_view_ URL])
        .andReturn([NSURL URLWithString:base::SysUTF8ToNSString(kPageURL)]);
    web_state_.SetCurrentURL(GURL(kPageURL));
    SetAssociatedWebViewForWebState(web_view_, &web_state_);
  }

  void TearDown() override {
    ClearAssociatedWebViewForWebState(web_view_, &web_state_);
    WebTest::TearDown();
  }

  CRWWebUISchemeHandler* CreateSchemeHandler() {
    return [[CRWWebUISchemeHandler alloc]
        initWithURLLoaderFactory:shared_loader_factory_];
  }

  CRWWebUISchemeHandler* CreateHostPinnedSchemeHandler() {
    return [[CRWWebUISchemeHandler alloc]
        initWithURLLoaderFactory:shared_loader_factory_
                     allowedHost:"testpage"];
  }

  // Has the page request `url` through `handler`.
  BraveFakeSchemeTask* Request(CRWWebUISchemeHandler* handler,
                               const char* url) {
    NSMutableURLRequest* request = [NSMutableURLRequest
        requestWithURL:[NSURL URLWithString:base::SysUTF8ToNSString(url)]];
    request.mainDocumentURL =
        [NSURL URLWithString:base::SysUTF8ToNSString(kPageURL)];
    BraveFakeSchemeTask* task = [[BraveFakeSchemeTask alloc] init];
    task.request = request;

    [handler webView:web_view_ startURLSchemeTask:task];
    loader_factory_.AddResponse(GURL(url).spec(), "{}");
    EXPECT_TRUE(
        base::test::RunUntil([&] { return task.receivedData || task.error; }));
    return task;
  }

  network::TestURLLoaderFactory loader_factory_;
  scoped_refptr<network::SharedURLLoaderFactory> shared_loader_factory_;
  TestWebUIControllerFactory factory_;
  FakeWebState web_state_;
  id web_view_;
};

TEST_F(BraveCRWWebUISchemeHandlerTest, AllowsCrossHostSubResources) {
  for (CRWWebUISchemeHandler* handler :
       {CreateSchemeHandler(), CreateHostPinnedSchemeHandler()}) {
    for (const char* url : {"testwebui://image/", "testwebui://favicon2/",
                            "chrome-untrusted://frame/"}) {
      BraveFakeSchemeTask* task = Request(handler, url);
      EXPECT_TRUE(task.receivedData) << url;
      EXPECT_FALSE(task.error) << url;
    }
  }
}

TEST_F(BraveCRWWebUISchemeHandlerTest, RejectsOtherCrossHostSubResources) {
  for (CRWWebUISchemeHandler* handler :
       {CreateSchemeHandler(), CreateHostPinnedSchemeHandler()}) {
    for (const char* url :
         {"testwebui://evil.image/", "testwebui://evil.favicon2/",
          "chrome-untrusted://unregistered/"}) {
      BraveFakeSchemeTask* task = Request(handler, url);
      EXPECT_FALSE(task.receivedData) << url;
      EXPECT_EQ(NSURLErrorNoPermissionsToReadFile, task.error.code) << url;
    }
  }
}

}  // namespace web
