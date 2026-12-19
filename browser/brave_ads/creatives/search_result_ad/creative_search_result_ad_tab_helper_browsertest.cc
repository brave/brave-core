/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_ads/creatives/search_result_ad/creative_search_result_ad_tab_helper.h"

#include <memory>
#include <optional>
#include <string_view>

#include "base/path_service.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/types/optional_util.h"
#include "brave/components/brave_ads/core/browser/service/ads_service.h"
#include "brave/components/brave_ads/core/browser/service/test/ads_service_mock.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ssl/cert_verifier_browser_test.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/infobar.h"
#include "components/infobars/core/infobar_delegate.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/request_handler_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"

// pnpm test brave_browser_tests --filter=BraveAds*

namespace brave_ads {

namespace {

constexpr std::string_view kAllowedDomain = "search.brave.com";
constexpr std::string_view kNotAllowedDomain = "brave.com";
constexpr std::string_view kClickRedirectPath = "/a/redirect";
constexpr std::string_view kTargetDomain = "example.com";
constexpr std::string_view kTargetPath = "/simple.html";
constexpr char kSearchResultUrlPath[] =
    "/brave_ads/creative_search_result_ad.html";
constexpr std::string_view kSearchResultClickedUrlPath =
    "/a/"
    "redirect?click_url=https%3A%2F%2Fexample.com%2Fsimple.html&placement_id="
    "824657d0-eaed-4b80-8a42-a18c12f2977d";

// Placement IDs are defined in the `search_result_ad_sample.html` file.
constexpr auto kCreativeAdPlacementIdToIndex =
    base::MakeFixedFlatMap<std::string_view, size_t>(
        {{"824657d0-eaed-4b80-8a42-a18c12f2977d", 1},
         {"fE%22%27%2B%2A%26-._~", 2}});

bool HasSearchResultAdClickedInfoBar(content::WebContents* web_contents) {
  infobars::ContentInfoBarManager* info_bar_manager =
      infobars::ContentInfoBarManager::FromWebContents(web_contents);
  if (!info_bar_manager) {
    return false;
  }

  for (infobars::InfoBar* info_bar : info_bar_manager->infobars()) {
    if (info_bar->delegate()->GetIdentifier() ==
        infobars::InfoBarDelegate::SEARCH_RESULT_AD_CLICKED_INFOBAR_DELEGATE) {
      return true;
    }
  }
  return false;
}

class ScopedTestingAdsServiceSetter {
 public:
  explicit ScopedTestingAdsServiceSetter(AdsService* const ads_service) {
    CreativeSearchResultAdTabHelper::SetAdsServiceForTesting(ads_service);
  }

  ~ScopedTestingAdsServiceSetter() {
    CreativeSearchResultAdTabHelper::SetAdsServiceForTesting(nullptr);
  }

  ScopedTestingAdsServiceSetter(const ScopedTestingAdsServiceSetter&) = delete;
  ScopedTestingAdsServiceSetter& operator=(
      const ScopedTestingAdsServiceSetter&) = delete;
};

std::optional<size_t> GetIndexByPlacementId(const std::string& placement_id) {
  return base::OptionalFromPtr(
      base::FindOrNull(kCreativeAdPlacementIdToIndex, placement_id));
}

mojom::CreativeSearchResultAdInfoPtr GenerateCreativeSearchResultAd(
    const std::string& placement_id) {
  auto mojom_creative_ad = mojom::CreativeSearchResultAdInfo::New();
  mojom_creative_ad->placement_id = placement_id;

  const auto iter =
      kCreativeAdPlacementIdToIndex.find(mojom_creative_ad->placement_id);
  if (iter == kCreativeAdPlacementIdToIndex.cend()) {
    return {};
  }
  const size_t ad_index = iter->second;

  const std::string index = base::StrCat({"-", base::NumberToString(ad_index)});
  mojom_creative_ad->creative_instance_id =
      base::StrCat({"data-creative-instance-id", index});
  mojom_creative_ad->creative_set_id =
      base::StrCat({"data-creative-set-id", index});
  mojom_creative_ad->campaign_id = base::StrCat({"data-campaign-id", index});
  mojom_creative_ad->advertiser_id =
      base::StrCat({"data-advertiser-id", index});
  mojom_creative_ad->target_url =
      GURL(base::StrCat({"https://foo.com/page", index}));
  mojom_creative_ad->headline_text =
      base::StrCat({"data-headline-text", index});
  mojom_creative_ad->description = base::StrCat({"data-description", index});
  mojom_creative_ad->value = 0.5 + static_cast<double>(ad_index);

  auto mojom_conversion = mojom::CampaignConversionInfo::New();
  mojom_conversion->thank_you_url_pattern =
      base::StrCat({"data-conversion-url-pattern-value", index});
  mojom_conversion->observation_window = base::Days(ad_index);
  mojom_creative_ad->campaign_conversion = std::move(mojom_conversion);

  return mojom_creative_ad;
}

}  // namespace

class BraveAdsCreativeSearchResultAdTabHelperTest
    : public CertVerifierBrowserTest {
 public:
  void SetUpOnMainThread() override {
    CertVerifierBrowserTest::SetUpOnMainThread();
    mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    https_server_.RegisterRequestHandler(base::BindRepeating(
        &BraveAdsCreativeSearchResultAdTabHelperTest::HandleRequest,
        base::Unretained(this)));

    const base::FilePath test_data_file_path =
        base::PathService::CheckedGet(brave::DIR_TEST_DATA);
    https_server_.ServeFilesFromDirectory(test_data_file_path);
    ASSERT_TRUE(https_server_.Start());
  }

  GURL GetURL(std::string_view domain, const std::string& path) const {
    base::StringPairs replacements;
    replacements.emplace_back(std::make_pair(
        "REPLACE_WITH_HTTP_PORT",
        base::NumberToString(https_server_.host_port_pair().port())));

    const std::string replaced_path =
        net::test_server::GetFilePathWithReplacements(path, replacements);
    return https_server_.GetURL(domain, replaced_path);
  }

  std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
      const net::test_server::HttpRequest& request) {
    const GURL url = request.GetURL();
    if (!url.path().starts_with(kClickRedirectPath)) {
      return nullptr;
    }

    const GURL target_url = https_server_.GetURL(kTargetDomain, kTargetPath);
    auto http_response =
        std::make_unique<net::test_server::BasicHttpResponse>();
    http_response->AddCustomHeader("Access-Control-Allow-Origin", "*");
    http_response->set_code(net::HTTP_MOVED_PERMANENTLY);
    http_response->AddCustomHeader("Location", target_url.spec());
    return http_response;
  }

  GURL GetSearchResultUrl() const {
    return GetURL(kAllowedDomain, kSearchResultUrlPath);
  }

  content::WebContents* LoadAndCheckSampleSearchResultAdWebPage(
      const GURL& url) {
    base::test::TestFuture<void> test_future_1;
    base::test::TestFuture<void> test_future_2;
    EXPECT_CALL(
        ads_service(),
        TriggerSearchResultAdEvent(
            ::testing::_, mojom::SearchResultAdEventType::kViewedImpression,
            ::testing::_))
        .Times(2)
        .WillRepeatedly(
            [&test_future_1, &test_future_2](
                mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
                mojom::SearchResultAdEventType /*mojom_ad_event_type*/,
                ResultCallback /*callback*/) {
              ASSERT_TRUE(mojom_creative_ad);

              EXPECT_EQ(mojom_creative_ad,
                        GenerateCreativeSearchResultAd(
                            mojom_creative_ad->placement_id));

              const std::optional<size_t> ad_index =
                  GetIndexByPlacementId(mojom_creative_ad->placement_id);

              if (ad_index == 1) {
                test_future_1.SetValue();
              } else if (ad_index == 2) {
                test_future_2.SetValue();
              }
            });

    EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

    content::WebContents* web_contents =
        chrome_test_utils::GetActiveWebContents(this);
    EXPECT_EQ(url, web_contents->GetVisibleURL());

    EXPECT_TRUE(test_future_1.Wait());
    EXPECT_TRUE(test_future_2.Wait());

    return web_contents;
  }

  net::EmbeddedTestServer& https_server() { return https_server_; }

  PrefService* GetPrefs() { return browser()->GetProfile()->GetPrefs(); }

  AdsServiceMock& ads_service() { return ads_service_mock_; }

 private:
  net::EmbeddedTestServer https_server_{
      net::test_server::EmbeddedTestServer::TYPE_HTTPS};
  AdsServiceMock ads_service_mock_;
};

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       NotAllowedDomain) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent).Times(0);

  const GURL url = GetURL(kNotAllowedDomain, kSearchResultUrlPath);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* web_contents =
      chrome_test_utils::GetActiveWebContents(this);
  EXPECT_EQ(url, web_contents->GetVisibleURL());
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       BrokenSearchAdMetadata) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent).Times(0);

  const GURL url =
      GetURL(kAllowedDomain, "/brave_ads/invalid_creative_search_result_ad");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* web_contents =
      chrome_test_utils::GetActiveWebContents(this);
  EXPECT_EQ(url, web_contents->GetVisibleURL());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdTabHelperTest,
    DoesNotTriggerSearchResultAdEventWhenSponsoredAdsDisabled) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());
  GetPrefs()->SetBoolean(prefs::kSponsoredEnabled, false);

  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent).Times(0);

  const GURL url = GetSearchResultUrl();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* web_contents =
      chrome_test_utils::GetActiveWebContents(this);
  EXPECT_EQ(url, web_contents->GetVisibleURL());
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       IncognitoBrowser) {
  const GURL url = GetURL(kAllowedDomain, kSearchResultUrlPath);
  BrowserWindowInterface* incognito_browser =
      OpenURLOffTheRecord(browser()->GetProfile(), url);
  // Off the record, no tab helper is created.
  EXPECT_FALSE(CreativeSearchResultAdTabHelper::MaybeCreate(
      *incognito_browser->GetActiveTabInterface()));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(incognito_browser, url));
  content::WebContents* web_contents =
      incognito_browser->GetActiveTabInterface()->GetContents();
  EXPECT_EQ(url, web_contents->GetVisibleURL());

  content::CreateAndLoadWebContentsObserver observer;
  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_2').click();"));
  observer.Wait();
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdClickedWithInvalidCreativeAd) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  content::WebContents* web_contents =
      LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& /*placement_id*/,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(/*mojom_creative_ad=*/{});
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce(
          [&test_future](mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
                         mojom::SearchResultAdEventType mojom_ad_event_type,
                         ResultCallback /*callback*/) {
            EXPECT_FALSE(mojom_creative_ad);
            EXPECT_EQ(mojom_ad_event_type,
                      mojom::SearchResultAdEventType::kClicked);
            test_future.SetValue();
          });

  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_1').click();"));
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdOpenedInSameTab) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  content::WebContents* web_contents =
      LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback /*callback*/) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);

        // We clicked on the first ad in `search_result_ad_sample.html`.
        EXPECT_EQ(1U, GetIndexByPlacementId(mojom_creative_ad->placement_id));

        EXPECT_EQ(mojom_creative_ad, GenerateCreativeSearchResultAd(
                                         mojom_creative_ad->placement_id));
        test_future.SetValue();
      });

  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_1').click();"));
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdOpenedInNewTab) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  content::WebContents* web_contents =
      LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback /*callback*/) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);

        // We clicked on the second ad in `search_result_ad_sample.html`.
        EXPECT_EQ(2U, GetIndexByPlacementId(mojom_creative_ad->placement_id));

        // VerifyCreativeAdMetadataExpectations(
        //     mojom_creative_ad, mojom_creative_ad->placement_id, ad_index);
        EXPECT_EQ(mojom_creative_ad, GenerateCreativeSearchResultAd(
                                         mojom_creative_ad->placement_id));
        test_future.SetValue();
      });

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_2').click();"));
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdOpenedInNewTabByRightClick) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback /*callback*/) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);

        // We clicked on the first ad in `search_result_ad_sample.html`.
        EXPECT_EQ(1U, GetIndexByPlacementId(mojom_creative_ad->placement_id));

        // VerifyCreativeAdMetadataExpectations(
        //     mojom_creative_ad, mojom_creative_ad->placement_id, ad_index);
        EXPECT_EQ(mojom_creative_ad, GenerateCreativeSearchResultAd(
                                         mojom_creative_ad->placement_id));
        test_future.SetValue();
      });

  const GURL url =
      https_server().GetURL(kAllowedDomain, kSearchResultClickedUrlPath);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), url, ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));

  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdOpenedInNewWindow) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback /*callback*/) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);

        // We clicked on the first ad in `search_result_ad_sample.html`.
        EXPECT_EQ(1U, GetIndexByPlacementId(mojom_creative_ad->placement_id));

        // VerifyCreativeAdMetadataExpectations(
        //     mojom_creative_ad, mojom_creative_ad->placement_id, ad_index);
        EXPECT_EQ(mojom_creative_ad, GenerateCreativeSearchResultAd(
                                         mojom_creative_ad->placement_id));
        test_future.SetValue();
      });

  const GURL url =
      https_server().GetURL(kAllowedDomain, kSearchResultClickedUrlPath);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), url, ui::mojom::WindowOpenDisposition::kNewWindow,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));

  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdClickedInfoBarShown) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  content::WebContents* web_contents =
      LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback callback) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);
        std::move(callback).Run(true);
        test_future.SetValue();
      });

  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_1').click();"));
  EXPECT_TRUE(test_future.Wait());
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  EXPECT_TRUE(HasSearchResultAdClickedInfoBar(web_contents));
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdClickedInfoBarSurvivesClientRedirect) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  content::WebContents* web_contents =
      LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback callback) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);
        std::move(callback).Run(true);
        test_future.SetValue();
      });

  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_1').click();"));
  EXPECT_TRUE(test_future.Wait());
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  EXPECT_TRUE(HasSearchResultAdClickedInfoBar(web_contents));

  content::TestNavigationObserver client_redirect_observer(web_contents);
  ASSERT_TRUE(content::ExecJs(
      web_contents,
      base::StrCat({"window.location.replace('",
                    GetURL(kTargetDomain, "/simple_link.html").spec(), "');"}),
      content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  client_redirect_observer.Wait();
  ASSERT_TRUE(client_redirect_observer.last_navigation_succeeded());

  EXPECT_TRUE(HasSearchResultAdClickedInfoBar(web_contents));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsCreativeSearchResultAdTabHelperTest,
    SearchResultAdClickedInfoBarSurvivesSameDocumentNavigation) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  content::WebContents* web_contents =
      LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback callback) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);
        std::move(callback).Run(true);
        test_future.SetValue();
      });

  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_1').click();"));
  EXPECT_TRUE(test_future.Wait());
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  EXPECT_TRUE(HasSearchResultAdClickedInfoBar(web_contents));

  content::TestNavigationObserver same_document_observer(web_contents);
  ASSERT_TRUE(
      content::ExecJs(web_contents, "history.pushState(null, '', '#foo');"));
  same_document_observer.Wait();
  ASSERT_TRUE(same_document_observer.last_navigation_succeeded());

  EXPECT_TRUE(HasSearchResultAdClickedInfoBar(web_contents));
}

IN_PROC_BROWSER_TEST_F(BraveAdsCreativeSearchResultAdTabHelperTest,
                       SearchResultAdClickedInfoBarDismissedOnNavigatingAway) {
  ScopedTestingAdsServiceSetter scoped_setter(&ads_service());

  content::WebContents* web_contents =
      LoadAndCheckSampleSearchResultAdWebPage(GetSearchResultUrl());

  EXPECT_CALL(ads_service(), MaybeGetSearchResultAd)
      .WillOnce([](const std::string& placement_id,
                   MaybeGetSearchResultAdCallback callback) {
        std::move(callback).Run(GenerateCreativeSearchResultAd(placement_id));
      });

  base::test::TestFuture<void> test_future;
  EXPECT_CALL(ads_service(), TriggerSearchResultAdEvent)
      .WillOnce([&test_future](
                    mojom::CreativeSearchResultAdInfoPtr,
                    mojom::SearchResultAdEventType mojom_ad_event_type,
                    ResultCallback callback) {
        EXPECT_EQ(mojom_ad_event_type,
                  mojom::SearchResultAdEventType::kClicked);
        std::move(callback).Run(true);
        test_future.SetValue();
      });

  EXPECT_TRUE(content::ExecJs(web_contents,
                              "document.getElementById('ad_link_1').click();"));
  EXPECT_TRUE(test_future.Wait());
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  EXPECT_TRUE(HasSearchResultAdClickedInfoBar(web_contents));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GetURL(kTargetDomain, "/simple_link.html")));

  EXPECT_FALSE(HasSearchResultAdClickedInfoBar(web_contents));
}

}  // namespace brave_ads
