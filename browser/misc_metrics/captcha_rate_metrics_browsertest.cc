/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha_rate_metrics.h"

#include <memory>
#include <string_view>

#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/misc_metrics/captcha_metrics_test_utils.h"
#include "brave/browser/misc_metrics/process_misc_metrics.h"
#include "brave/components/misc_metrics/features.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/page_load_metrics/browser/page_load_metrics_test_waiter.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace misc_metrics {

namespace {

using net::test_server::BasicHttpResponse;
using net::test_server::HttpRequest;
using net::test_server::HttpResponse;
using TimingField = page_load_metrics::PageLoadMetricsTestWaiter::TimingField;

// Paths that match Chromium's captcha URL patterns. Chrome test data does not
// include these, so serve a small HTML document instead of 404.
std::unique_ptr<HttpResponse> HandleCaptchaPath(const HttpRequest& request) {
  if (!base::StartsWith(request.relative_url, "/recaptcha/")) {
    return nullptr;
  }

  auto response = std::make_unique<BasicHttpResponse>();
  response->set_code(net::HTTP_OK);
  response->set_content_type("text/html");
  response->set_content("<html><body>captcha</body></html>");
  return response;
}

}  // namespace

class CaptchaInteractiveRateMetricsBrowserTest
    : public PlatformBrowserTest,
      public testing::WithParamInterface<CaptchaInteractiveRateConfig> {
 public:
  CaptchaInteractiveRateMetricsBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kCaptchaMetricsCollection);
  }

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();

    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_https_test_server().SetCertHostnames(
        {"www.google.com", "example.com"});
    embedded_https_test_server().RegisterRequestHandler(
        base::BindRepeating(&HandleCaptchaPath));
    ASSERT_TRUE(embedded_https_test_server().Start());
    ASSERT_TRUE(
        g_brave_browser_process->process_misc_metrics()->captcha_metrics());
    LoadCaptchaInteractiveRateTestConfiguration(
        chrome_test_utils::GetProfile(this), GetParam());
  }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  GURL GetURL(std::string_view host, std::string_view path) {
    return embedded_https_test_server().GetURL(host, path);
  }

  void NavigateAndWaitForLoad(const GURL& url) {
    page_load_metrics::PageLoadMetricsTestWaiter waiter(
        web_contents(), "captcha-rate-metrics-waiter");
    waiter.AddPageExpectation(TimingField::kLoadEvent);
    ASSERT_TRUE(content::NavigateToURL(web_contents(), url));
    waiter.Wait();
  }

  GURL GoogleCaptchaUrl() {
    return GetURL("www.google.com", "/recaptcha/api2/anchor");
  }

  int GetInteractiveRateCount(std::string_view key) {
    return GetCaptchaInteractiveRateCount(*g_browser_process->local_state(),
                                          GetParam(), key);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_P(CaptchaInteractiveRateMetricsBrowserTest,
                       RecordsInteractiveRatePageLoads) {
  const int page_loads_before =
      GetInteractiveRateCount(kCaptchaInteractiveRateDictValuePageLoadKey);
  NavigateAndWaitForLoad(GetURL("example.com", "/simple.html"));

  EXPECT_EQ(
      GetInteractiveRateCount(kCaptchaInteractiveRateDictValuePageLoadKey),
      page_loads_before + 1);
  EXPECT_EQ(
      GetInteractiveRateCount(kCaptchaInteractiveRateDictValueUserActivatedKey),
      0);
}

IN_PROC_BROWSER_TEST_P(CaptchaInteractiveRateMetricsBrowserTest,
                       RecordsInteractiveRateUserActivatedCaptcha) {
  const int page_loads_before =
      GetInteractiveRateCount(kCaptchaInteractiveRateDictValuePageLoadKey);
  NavigateAndWaitForLoad(GoogleCaptchaUrl());
  ASSERT_TRUE(content::ExecJs(web_contents(), "true"));

  EXPECT_EQ(
      GetInteractiveRateCount(kCaptchaInteractiveRateDictValuePageLoadKey),
      page_loads_before + 1);
  EXPECT_EQ(
      GetInteractiveRateCount(kCaptchaInteractiveRateDictValueUserActivatedKey),
      1);
}

INSTANTIATE_TEST_SUITE_P(
    ,
    CaptchaInteractiveRateMetricsBrowserTest,
    testing::Values(CaptchaInteractiveRateConfig::kBaseline),
    [](const testing::TestParamInfo<CaptchaInteractiveRateConfig>& info) {
      return CaptchaInteractiveRateTestConfigName(info.param);
    });

}  // namespace misc_metrics
