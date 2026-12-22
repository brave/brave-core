/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/json/json_reader.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/task/bind_post_task.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/scoped_run_loop_timeout.h"
#include "base/test/test_timeouts.h"
#include "base/values.h"
#include "brave/browser/brave_ads/ads_service_factory.h"
#include "brave/browser/brave_ads/creatives/search_result_ad/test/creative_search_result_ad_test_util.h"
#include "brave/components/brave_ads/core/browser/network/oblivious_http_feature.h"
#include "brave/components/brave_ads/core/browser/service/ads_service.h"
#include "brave/components/brave_ads/core/browser/service/test/ads_service_waiter.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ssl/cert_verifier_browser_test.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/url_loader_interceptor.h"
#include "net/base/net_errors.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "net/test/embedded_test_server/request_handler_util.h"
#include "services/network/public/cpp/data_element.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/resource_request_body.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_ads {

namespace {

constexpr std::string_view kAllowedDomain = "search.brave.com";
constexpr std::string_view kClickRedirectPath = "/a/redirect";
constexpr std::string_view kTargetDomain = "example.com";
constexpr std::string_view kTargetPath = "/simple.html";
constexpr std::string_view kSearchResultWithConversionUrlPath =
    "/brave_ads/creative_search_result_ad_with_conversion.html";
constexpr std::string_view kConversionUrlPath = "/simple_link.html";
constexpr std::string_view kSinglePageApplicationConversionUrlPath =
    "/brave_ads/single_page_application_conversion.html";
constexpr std::string_view kAdLinkId = "ad_link_1";
constexpr std::string_view kCreativeInstanceId = "data-creative-instance-id-1";
constexpr std::string_view kSecondAdLinkId = "ad_link_2";
constexpr std::string_view kSecondCreativeInstanceId =
    "data-creative-instance-id-2";
constexpr std::string_view kConversionLinkId = "conversion_link";
constexpr std::string_view kRevisitConversionLinkId = "revisit_conversion_link";
constexpr std::string_view kNonConversionLinkId = "non_conversion_link";
constexpr std::string_view kSecondConversionLinkId = "second_conversion_link";

constexpr std::string_view kRewardsSwitch = "rewards";
constexpr std::string_view kStagingEnvironmentSwitchValue = "staging=true";
constexpr std::string_view kStagingAnonymousSearchConfirmationHost =
    "search.anonymous.ads.bravesoftware.com";
constexpr std::string_view kConfirmationPathPrefix = "/v4/confirmation/";

constexpr std::string_view kTypeKey = "type";
constexpr std::string_view kCreativeInstanceIdKey = "creativeInstanceId";
constexpr std::string_view kConversionKey = "conversion";
constexpr std::string_view kConversionActionKey = "action";

constexpr std::string_view kConversionConfirmationType = "conversion";
constexpr std::string_view kClickThroughConversionAction = "click";

struct Conversion {
  std::string creative_instance_id;
  std::string action;
};

bool IsConfirmationRequest(const network::ResourceRequest& request) {
  return request.method == net::HttpRequestHeaders::kPostMethod &&
         request.url.host() == kStagingAnonymousSearchConfirmationHost &&
         request.url.path().starts_with(kConfirmationPathPrefix);
}

std::optional<Conversion> MaybeParseConversion(
    const network::ResourceRequest& request) {
  if (!request.request_body || request.request_body->elements()->empty()) {
    return std::nullopt;
  }

  const network::DataElement& element =
      request.request_body->elements()->front();
  if (element.type() != network::DataElement::Tag::kBytes) {
    return std::nullopt;
  }

  const std::optional<base::DictValue> dict = base::JSONReader::ReadDict(
      element.As<network::DataElementBytes>().AsStringView(),
      base::JSON_PARSE_RFC);
  if (!dict) {
    return std::nullopt;
  }

  if (dict->FindStr(kTypeKey) != kConversionConfirmationType) {
    return std::nullopt;
  }

  const std::optional<std::string_view> creative_instance_id =
      dict->FindStr(kCreativeInstanceIdKey);
  if (!creative_instance_id) {
    return std::nullopt;
  }

  const base::ListValue* const conversions = dict->FindList(kConversionKey);
  if (!conversions || conversions->empty() || !conversions->front().is_dict()) {
    return std::nullopt;
  }

  const std::optional<std::string_view> action =
      conversions->front().GetDict().FindStr(kConversionActionKey);
  if (!action) {
    return std::nullopt;
  }

  return Conversion{.creative_instance_id = std::string(*creative_instance_id),
                    .action = std::string(*action)};
}

}  // namespace

class BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest
    : public CertVerifierBrowserTest {
 public:
  BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest() {
    scoped_feature_list_.InitAndDisableFeature(kAdsObliviousHttpFeature);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    CertVerifierBrowserTest::SetUpCommandLine(command_line);

    command_line->AppendSwitchASCII(kRewardsSwitch,
                                    kStagingEnvironmentSwitchValue);
  }

  void SetUpOnMainThread() override {
    CertVerifierBrowserTest::SetUpOnMainThread();
    mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    https_server_.RegisterRequestHandler(base::BindRepeating(
        &BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest::
            HandleRequest,
        base::Unretained(this)));

    const base::FilePath test_data_file_path =
        base::PathService::CheckedGet(brave::DIR_TEST_DATA);
    https_server_.ServeFilesFromDirectory(test_data_file_path);
    ASSERT_TRUE(https_server_.Start());

    url_loader_interceptor_ = InterceptConversions(
        base::BindPostTaskToCurrentDefault(base::BindRepeating(
            &BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest::
                OnDidSendConversion,
            weak_factory_.GetWeakPtr())));
  }

  void TearDownOnMainThread() override {
    url_loader_interceptor_.reset();

    CertVerifierBrowserTest::TearDownOnMainThread();
  }

  std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
      const net::test_server::HttpRequest& request) {
    if (!request.GetURL().path().starts_with(kClickRedirectPath)) {
      return nullptr;
    }

    auto http_response =
        std::make_unique<net::test_server::BasicHttpResponse>();
    http_response->set_code(net::HTTP_MOVED_PERMANENTLY);
    http_response->AddCustomHeader(
        "Location", https_server_.GetURL(kTargetDomain, kTargetPath).spec());
    return http_response;
  }

  void LoadSearchResultAds(
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());

    ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(browser()));

    AdsService* ads_service =
        AdsServiceFactory::GetForProfile(browser()->GetProfile());
    ASSERT_TRUE(ads_service);
    test::AdsServiceWaiter(*ads_service).WaitForOnDidInitializeAdsService();

    browser()->GetProfile()->GetPrefs()->SetBoolean(
        prefs::kShouldShowSearchResultAdClickedInfoBar, true);

    base::StringPairs replacements;
    replacements.emplace_back(
        "REPLACE_WITH_HTTP_PORT",
        base::NumberToString(https_server_.host_port_pair().port()));
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(),
        https_server_.GetURL(
            kAllowedDomain, net::test_server::GetFilePathWithReplacements(
                                std::string(kSearchResultWithConversionUrlPath),
                                replacements))));
  }

  void LoadAndClickSearchResultAd(
      std::string_view ad_link_id,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());

    LoadSearchResultAds();

    content::WebContents* web_contents =
        chrome_test_utils::GetActiveWebContents(this);
    ASSERT_TRUE(content::ExecJs(
        web_contents, content::JsReplace("document.getElementById($1).click();",
                                         ad_link_id)));
    ASSERT_TRUE(content::WaitForLoadStop(web_contents));
    ASSERT_TRUE(base::test::RunUntil([web_contents] {
      return test::HasSearchResultAdClickedInfoBar(web_contents);
    }));
  }

  void NavigateToSinglePageApplicationConversionPage() {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(),
        https_server_.GetURL(kTargetDomain,
                             kSinglePageApplicationConversionUrlPath)));
  }

  void ClickLinkAndWaitForNavigation(
      std::string_view link_id,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());

    content::WebContents* web_contents =
        chrome_test_utils::GetActiveWebContents(this);
    content::TestNavigationObserver navigation_observer(web_contents);
    ASSERT_TRUE(content::ExecJs(
        web_contents,
        content::JsReplace("document.getElementById($1).click();", link_id)));
    navigation_observer.Wait();
    ASSERT_TRUE(navigation_observer.last_navigation_succeeded());
  }

  void ClickAndConvertSecondSearchResultAd(
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());

    LoadAndClickSearchResultAd(kSecondAdLinkId);
    NavigateToSinglePageApplicationConversionPage();
    ClickLinkAndWaitForNavigation(kSecondConversionLinkId);
  }

  void WaitForConversions(size_t count,
                          base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());

    const base::test::ScopedRunLoopTimeout run_loop_timeout(
        FROM_HERE, TestTimeouts::action_max_timeout());
    ASSERT_TRUE(base::test::RunUntil([&] {
      return conversions_.size() >= count;
    })) << "Timed out waiting for "
        << count << " conversion confirmations";
  }

  const std::vector<Conversion>& conversions() const { return conversions_; }

  net::EmbeddedTestServer& https_server() { return https_server_; }

 private:
  std::unique_ptr<content::URLLoaderInterceptor> InterceptConversions(
      base::RepeatingCallback<void(Conversion)> callback) {
    return std::make_unique<content::URLLoaderInterceptor>(base::BindRepeating(
        [](const base::RepeatingCallback<void(Conversion)>& callback,
           content::URLLoaderInterceptor::RequestParams* params) {
          if (!IsConfirmationRequest(params->url_request)) {
            return false;
          }

          std::optional<Conversion> conversion =
              MaybeParseConversion(params->url_request);
          if (!conversion) {
            ADD_FAILURE() << "Unexpected confirmation request to "
                          << params->url_request.url.spec();
            return false;
          }

          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 201 Created\nContent-Type: application/json\n\n", "{}",
              params->client.get());
          callback.Run(std::move(*conversion));
          return true;
        },
        std::move(callback)));
  }

  void OnDidSendConversion(Conversion conversion) {
    conversions_.push_back(std::move(conversion));
  }

  base::test::ScopedFeatureList scoped_feature_list_;
  net::EmbeddedTestServer https_server_{
      net::test_server::EmbeddedTestServer::TYPE_HTTPS};
  std::unique_ptr<content::URLLoaderInterceptor> url_loader_interceptor_;
  std::vector<Conversion> conversions_;
  base::WeakPtrFactory<
      BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest>
      weak_factory_{this};
};

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest,
    ConvertsClickedSearchResultAdWhenNavigatingToConversionUrl) {
  // Arrange
  LoadAndClickSearchResultAd(kAdLinkId);

  // Act
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server().GetURL(kTargetDomain, kConversionUrlPath)));

  // Assert
  ClickAndConvertSecondSearchResultAd();
  WaitForConversions(2);
  EXPECT_THAT(conversions(),
              ::testing::ElementsAre(
                  ::testing::FieldsAre(kCreativeInstanceId,
                                       kClickThroughConversionAction),
                  ::testing::FieldsAre(kSecondCreativeInstanceId,
                                       kClickThroughConversionAction)));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest,
    ConvertsClickedSearchResultAdWhenNavigatingToSinglePageApplicationConversionUrl) {
  // Arrange
  LoadAndClickSearchResultAd(kAdLinkId);
  NavigateToSinglePageApplicationConversionPage();

  // Act
  ClickLinkAndWaitForNavigation(kConversionLinkId);

  // Assert
  ClickAndConvertSecondSearchResultAd();
  WaitForConversions(2);
  EXPECT_THAT(conversions(),
              ::testing::ElementsAre(
                  ::testing::FieldsAre(kCreativeInstanceId,
                                       kClickThroughConversionAction),
                  ::testing::FieldsAre(kSecondCreativeInstanceId,
                                       kClickThroughConversionAction)));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest,
    DoesNotConvertUnclickedSearchResultAdWhenNavigatingToConversionUrl) {
  // Arrange
  LoadSearchResultAds();

  // Act
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server().GetURL(kTargetDomain, kConversionUrlPath)));

  // Assert
  ClickAndConvertSecondSearchResultAd();
  WaitForConversions(1);
  EXPECT_THAT(conversions(),
              ::testing::ElementsAre(::testing::FieldsAre(
                  kSecondCreativeInstanceId, kClickThroughConversionAction)));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest,
    DoesNotConvertClickedSearchResultAdWhenNavigatingToNonConversionUrl) {
  // Arrange
  LoadAndClickSearchResultAd(kAdLinkId);
  NavigateToSinglePageApplicationConversionPage();

  // Act
  ClickLinkAndWaitForNavigation(kNonConversionLinkId);

  // Assert
  ClickAndConvertSecondSearchResultAd();
  WaitForConversions(1);
  EXPECT_THAT(conversions(),
              ::testing::ElementsAre(::testing::FieldsAre(
                  kSecondCreativeInstanceId, kClickThroughConversionAction)));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest,
    DoesNotConvertClickedSearchResultAdAgainWhenRevisitingConversionUrl) {
  // Arrange
  LoadAndClickSearchResultAd(kAdLinkId);
  NavigateToSinglePageApplicationConversionPage();
  ClickLinkAndWaitForNavigation(kConversionLinkId);
  WaitForConversions(1);

  // Act
  ClickLinkAndWaitForNavigation(kRevisitConversionLinkId);

  // Assert
  ClickAndConvertSecondSearchResultAd();
  WaitForConversions(2);
  EXPECT_THAT(conversions(),
              ::testing::ElementsAre(
                  ::testing::FieldsAre(kCreativeInstanceId,
                                       kClickThroughConversionAction),
                  ::testing::FieldsAre(kSecondCreativeInstanceId,
                                       kClickThroughConversionAction)));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest,
    ConvertsEachClickedSearchResultAdForItsOwnConversionUrl) {
  // Arrange
  LoadAndClickSearchResultAd(kAdLinkId);
  NavigateToSinglePageApplicationConversionPage();
  ClickLinkAndWaitForNavigation(kConversionLinkId);
  WaitForConversions(1);

  // Act
  ClickAndConvertSecondSearchResultAd();

  // Assert
  WaitForConversions(2);
  EXPECT_THAT(conversions(),
              ::testing::ElementsAre(
                  ::testing::FieldsAre(kCreativeInstanceId,
                                       kClickThroughConversionAction),
                  ::testing::FieldsAre(kSecondCreativeInstanceId,
                                       kClickThroughConversionAction)));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdConversionForNonRewardsUserTest,
    ConvertsClickedSearchResultAdAgainWhenRevisitingConversionUrlAfterNavigatingAway) {
  // Arrange
  LoadAndClickSearchResultAd(kAdLinkId);
  NavigateToSinglePageApplicationConversionPage();
  ClickLinkAndWaitForNavigation(kConversionLinkId);
  WaitForConversions(1);
  ClickLinkAndWaitForNavigation(kNonConversionLinkId);

  // Act
  ClickLinkAndWaitForNavigation(kConversionLinkId);

  // Assert
  ClickAndConvertSecondSearchResultAd();
  WaitForConversions(3);
  EXPECT_THAT(conversions(),
              ::testing::ElementsAre(
                  ::testing::FieldsAre(kCreativeInstanceId,
                                       kClickThroughConversionAction),
                  ::testing::FieldsAre(kCreativeInstanceId,
                                       kClickThroughConversionAction),
                  ::testing::FieldsAre(kSecondCreativeInstanceId,
                                       kClickThroughConversionAction)));
}

}  // namespace brave_ads
