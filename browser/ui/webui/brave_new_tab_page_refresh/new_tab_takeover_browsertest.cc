/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <string>
#include <string_view>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/path_service.h"
#include "base/test/gmock_callback_support.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "brave/browser/brave_ads/ads_service_factory.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/components/brave_ads/core/browser/service/ads_service.h"
#include "brave/components/brave_ads/core/browser/service/test/ads_service_mock.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/ntp_background_images/browser/features.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_service.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_service_waiter.h"
#include "brave/components/ntp_background_images/browser/switches.h"
#include "brave/components/ntp_background_images/common/pref_names.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_restore_test_helper.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/infobar.h"
#include "components/infobars/core/infobar_delegate.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_devtools_protocol_client.h"
#include "content/public/test/test_navigation_observer.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"

namespace {

std::unique_ptr<KeyedService> CreateAdsService(
    content::BrowserContext* const /*context*/) {
  return std::make_unique<brave_ads::AdsServiceMock>();
}

void OnWillCreateBrowserContextServices(
    content::BrowserContext* const context) {
  brave_ads::AdsServiceFactory::GetInstance()->SetTestingFactory(
      context, base::BindRepeating(&CreateAdsService));
}

brave_ads::mojom::NewTabPageAdInfoPtr BuildNewTabPageAd() {
  brave_ads::mojom::NewTabPageAdInfoPtr ad =
      brave_ads::mojom::NewTabPageAdInfo::New();
  ad->placement_id = "326eb47b-467b-46ab-ac1b-5f5de780b344";
  ad->creative_instance_id = "aa0b561e-9eed-4aaa-8999-5627bc6b14fd";
  ad->creative_set_id = "34ab06be-c9ed-4104-9ce0-9e639f4ad272";
  ad->campaign_id = "65933e82-6b21-440b-9956-c0f675ca7435";
  ad->advertiser_id = "496b045a-195e-441f-b439-07bac083450f";
  ad->segment = "untargeted";
  ad->target_url = GURL("https://basicattentiontoken.org");
  ad->company_name = "Image NTT Creative";
  ad->alt = "Some content";
  return ad;
}

}  // namespace

class NewTabTakeoverBrowserTest : public InProcessBrowserTest {
 public:
  NewTabTakeoverBrowserTest() {
    // Set New Tab Takeover to be displayed on every new tab for the test.
    // This is needed because there is no NTP background images data available
    // for tests, so the view counter is not incremented when trying to display
    // NTP background.
    // TODO(https://github.com/brave/brave-browser/issues/51437): Add proper
    // values for kInitialCountToNewTabTakeoverWallpaper and
    // kCountToNewTabTakeoverWallpaper once NTP background images data is
    // available for tests.
    base::FieldTrialParams parameters;
    std::vector<base::test::FeatureRefAndParams> enabled_features;
    parameters[ntp_background_images::features::
                   kInitialCountToNewTabTakeoverWallpaper.name] = "1";
    parameters[ntp_background_images::features::kCountToNewTabTakeoverWallpaper
                   .name] = "1";
    enabled_features.emplace_back(
        ntp_background_images::features::kBraveNTPNewTabTakeoverWallpaper,
        parameters);
    enabled_features.emplace_back(features::kBraveNewTabPageRefreshEnabled,
                                  base::FieldTrialParams());
    feature_list_.InitWithFeaturesAndParameters(enabled_features, {});
  }
  ~NewTabTakeoverBrowserTest() override = default;

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();

    const base::FilePath test_data_file_path =
        base::PathService::CheckedGet(brave::DIR_TEST_DATA);

    const base::FilePath component_file_path =
        test_data_file_path.AppendASCII("components")
            .AppendASCII("ntp_sponsored_images")
            .AppendASCII("new_tab_takeover")
            .AppendASCII(GetComponentDataDirectoryName());
    base::CommandLine::ForCurrentProcess()->AppendSwitchPath(
        ntp_background_images::switches::kOverrideSponsoredImagesComponentPath,
        component_file_path);

    ntp_background_images::NTPBackgroundImagesService* const
        ntp_background_images_service =
            g_brave_browser_process->ntp_background_images_service();
    ASSERT_TRUE(ntp_background_images_service);

    ntp_background_images::NTPBackgroundImagesServiceWaiter waiter(
        *ntp_background_images_service);
    ntp_background_images_service->Init();
    waiter.WaitForOnSponsoredContentDidUpdate();
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();

    callback_list_subscription_ =
        BrowserContextDependencyManager::GetInstance()
            ->RegisterCreateServicesCallbackForTesting(
                base::BindRepeating(&OnWillCreateBrowserContextServices));
  }

  content::WebContents* GetActiveWebContents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  brave_ads::AdsServiceMock& GetAdsServiceMock() {
    brave_ads::AdsService* ads_service =
        brave_ads::AdsServiceFactory::GetForProfile(
            chrome_test_utils::GetProfile(this));
    CHECK(ads_service);
    return *static_cast<brave_ads::AdsServiceMock*>(ads_service);
  }

  void CloseBrowserAndRestoreSession() {
    Profile* const profile = GetProfile();
    const ScopedKeepAlive scoped_keep_alive(KeepAliveOrigin::SESSION_RESTORE,
                                            KeepAliveRestartOption::DISABLED);
    ScopedProfileKeepAlive test_profile_keep_alive(
        profile, ProfileKeepAliveOrigin::kSessionRestore);
    CloseBrowserSynchronously(browser());

    ui_test_utils::BrowserCreatedObserver browser_created_observer;
    SessionRestoreTestHelper session_restore_test_helper;
    chrome::OpenWindowWithRestoredTabs(profile);
    if (SessionRestore::IsRestoring(profile)) {
      session_restore_test_helper.Wait();
    }
    SetBrowser(browser_created_observer.Wait());
  }

  void WaitForLoadStop() {
    EXPECT_TRUE(content::WaitForLoadStop(GetActiveWebContents()));
  }

  void OpenNewTabAndWaitForLoad() {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                             GURL(chrome::kChromeUINewTabURL)));
    WaitForLoadStop();
  }

  void VerifyNewTabPageLoadedExpectation() {
    EXPECT_TRUE(content::EvalJs(GetActiveWebContents(),
                                "!!document.querySelector(`html[data-testid="
                                "'brave-new-tab-page']`)")
                    .ExtractBool());
  }

  void WaitForElement(std::string_view selector,
                      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    const std::string script = content::JsReplace(R"(
      new Promise((resolve) => {
        const isElementPresent = () => !!document.querySelector($1);
        if (isElementPresent()) {
          resolve(true);
          return;
        }
        const observer = new MutationObserver(() => {
          if (isElementPresent()) {
            observer.disconnect();
            resolve(true);
          }
        });
        observer.observe(document.body, { childList: true, subtree: true });
      })
    )",
                                                  selector);
    EXPECT_TRUE(content::EvalJs(GetActiveWebContents(), script).ExtractBool());
  }

  void WaitForNewTabTakeoverDisclosureLabel(
      base::Location location = base::Location::Current()) {
    WaitForElement(".new-tab-takeover-disclosure", location);
  }

  bool HasNewTabTakeoverDisclosureLabel() {
    return content::EvalJs(
               GetActiveWebContents(),
               "!!document.querySelector('.new-tab-takeover-disclosure')")
        .ExtractBool();
  }

  bool HasNewTabTakeoverInfoBar() {
    infobars::ContentInfoBarManager* const infobar_manager =
        infobars::ContentInfoBarManager::FromWebContents(
            GetActiveWebContents());
    CHECK(infobar_manager);
    return std::ranges::any_of(
        infobar_manager->infobars(), [](const infobars::InfoBar* infobar) {
          return infobar->delegate()->GetIdentifier() ==
                 infobars::InfoBarDelegate::NEW_TAB_TAKEOVER_INFOBAR_DELEGATE;
        });
  }

 protected:
  virtual std::string GetComponentDataDirectoryName() { return "static"; }

 private:
  base::test::ScopedFeatureList feature_list_;
  base::CallbackListSubscription callback_list_subscription_;
};

IN_PROC_BROWSER_TEST_F(NewTabTakeoverBrowserTest,
                       DisplayNewTabTakeoverOnNewTabPage) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(/*ad=*/nullptr));

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
}

IN_PROC_BROWSER_TEST_F(NewTabTakeoverBrowserTest,
                       DisplaysDisclosureLabelForStaticNewTabTakeover) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForNewTabTakeoverDisclosureLabel();
}

IN_PROC_BROWSER_TEST_F(NewTabTakeoverBrowserTest,
                       RepositionsCTAAfterViewportResize) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForElement(".sponsored-logo");
  WaitForNewTabTakeoverDisclosureLabel();

  content::TestDevToolsProtocolClient client;
  client.AttachToWebContents(GetActiveWebContents());

  base::ScopedClosureRunner detach_client(
      base::BindOnce(&content::TestDevToolsProtocolClient::DetachProtocolClient,
                     base::Unretained(&client)));

  auto resize_and_wait = [&](int width, bool beside_widgets) {
    base::DictValue params;
    params.Set("width", width);
    params.Set("height", 900);
    params.Set("deviceScaleFactor", 1);
    params.Set("mobile", false);

    ASSERT_TRUE(client.SendCommandSync("Emulation.setDeviceMetricsOverride",
                                       std::move(params)));

    ASSERT_EQ(true, content::EvalJs(GetActiveWebContents(),
                                    content::JsReplace(R"(
          new Promise((resolve) => {
            const main = document.querySelector('main');
            const caption = document.querySelector('.caption-container');
            const logo = document.querySelector('.sponsored-logo');
            const widgets = document.querySelector('.widget-container');

            if (!main || !caption || !logo || !widgets) {
              resolve(false);
              return;
            }

            function checkPosition() {
              if (widgets.children.length !== 3 ||
                  window.innerWidth !== $1) {
                return;
              }

              const cta = logo.getBoundingClientRect();
              const cards = widgets.getBoundingClientRect();

              if (!cta.width || !cards.height) {
                return;
              }

              const correctlyPositioned = $2
                  ? cta.right <= cards.left &&
                    cta.bottom > cards.top
                  : cta.bottom <= cards.top &&
                    cta.right > cards.left;

              if (correctlyPositioned) {
                resizeObserver.disconnect();
                mutationObserver.disconnect();
                window.removeEventListener('resize', checkPosition);
                resolve(true);
              }
            }

            const resizeObserver = new ResizeObserver(checkPosition);
            resizeObserver.observe(main);
            resizeObserver.observe(caption);
            resizeObserver.observe(widgets);
            resizeObserver.observe(logo);

            const mutationObserver = new MutationObserver(checkPosition);
            mutationObserver.observe(caption, {
              attributes: true,
              attributeFilter: ['style']
            });
            mutationObserver.observe(widgets, {
              childList: true
            });

            window.addEventListener('resize', checkPosition);

            checkPosition();
          })
        )",
                                                       width, beside_widgets)))
        << "Viewport width: " << width;
  };

  ASSERT_NO_FATAL_FAILURE(resize_and_wait(1400, false));
  ASSERT_NO_FATAL_FAILURE(resize_and_wait(2800, true));
  ASSERT_NO_FATAL_FAILURE(resize_and_wait(1400, false));
  ASSERT_NO_FATAL_FAILURE(resize_and_wait(2800, true));
}

IN_PROC_BROWSER_TEST_F(
    NewTabTakeoverBrowserTest,
    DecrementsRemainingDisplayCountWhenDisclosureTooltipIsAutoDisplayed) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  PrefService* const prefs = GetProfile()->GetPrefs();
  const int initial_count =
      prefs->GetInteger(ntp_background_images::prefs::
                            kNewTabTakeoverInfobarRemainingDisplayCount);

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForNewTabTakeoverDisclosureLabel();

  ASSERT_TRUE(base::test::RunUntil([&] {
    return prefs->GetInteger(ntp_background_images::prefs::
                                 kNewTabTakeoverInfobarRemainingDisplayCount) <
           initial_count;
  }));
}

IN_PROC_BROWSER_TEST_F(NewTabTakeoverBrowserTest,
                       DoesNotDisplayInfobarForNewTabTakeover) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForNewTabTakeoverDisclosureLabel();

  EXPECT_FALSE(HasNewTabTakeoverInfoBar());
}

IN_PROC_BROWSER_TEST_F(
    NewTabTakeoverBrowserTest,
    SuppressesDisclosureTooltipAutoDisplayWhenLearnMoreIsClicked) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForNewTabTakeoverDisclosureLabel();

  ASSERT_TRUE(content::ExecJs(
      GetActiveWebContents(),
      "document.querySelector('.new-tab-takeover-disclosure-tooltip a')"
      ".click()"));

  PrefService* const prefs = GetProfile()->GetPrefs();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return prefs->GetInteger(ntp_background_images::prefs::
                                 kNewTabTakeoverInfobarRemainingDisplayCount) ==
           0;
  }));
}

IN_PROC_BROWSER_TEST_F(NewTabTakeoverBrowserTest,
                       NavigatesCurrentTabWhenDisclosureLearnMoreIsClicked) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForNewTabTakeoverDisclosureLabel();

  const int tab_count = browser()->GetTabStripModel()->count();
  const GURL learn_more_url(
      content::EvalJs(
          GetActiveWebContents(),
          "document.querySelector('.new-tab-takeover-disclosure-tooltip a')"
          ".href")
          .ExtractString());
  EXPECT_TRUE(learn_more_url.is_valid());
  content::TestNavigationObserver navigation_observer(learn_more_url);
  navigation_observer.WatchExistingWebContents();

  ASSERT_TRUE(content::ExecJs(
      GetActiveWebContents(),
      "document.querySelector('.new-tab-takeover-disclosure-tooltip a')"
      ".click()"));
  navigation_observer.Wait();

  EXPECT_EQ(tab_count, browser()->GetTabStripModel()->count());
  EXPECT_EQ(learn_more_url, GetActiveWebContents()->GetLastCommittedURL());
}

IN_PROC_BROWSER_TEST_F(NewTabTakeoverBrowserTest,
                       NotDisplayNewTabTakeoverOnRestoredNewTabPage) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });
  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(/*ad=*/nullptr));
  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();

  brave_ads::AdsServiceMock& ads_service_mock = GetAdsServiceMock();
  EXPECT_CALL(ads_service_mock, MaybeServeNewTabPageAd).Times(0);

  CloseBrowserAndRestoreSession();

  WaitForLoadStop();
  VerifyNewTabPageLoadedExpectation();
  testing::Mock::VerifyAndClearExpectations(&ads_service_mock);

  EXPECT_CALL(ads_service_mock, MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(/*ad=*/nullptr));
  chrome::Reload(browser(), ui::mojom::WindowOpenDisposition::kCurrentTab);
  WaitForLoadStop();
  VerifyNewTabPageLoadedExpectation();
}

class DynamicNewTabTakeoverBrowserTest : public NewTabTakeoverBrowserTest {
 protected:
  std::string GetComponentDataDirectoryName() override { return "dynamic"; }
};

IN_PROC_BROWSER_TEST_F(DynamicNewTabTakeoverBrowserTest,
                       DisplaysDisclosureLabelForDynamicNewTabTakeover) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForNewTabTakeoverDisclosureLabel();
}

class ProductCampaignNewTabTakeoverBrowserTest
    : public NewTabTakeoverBrowserTest {
 protected:
  std::string GetComponentDataDirectoryName() override {
    return "product_campaign";
  }
};

IN_PROC_BROWSER_TEST_F(
    ProductCampaignNewTabTakeoverBrowserTest,
    DoesNotDisplayDisclosureForProductCampaignNewTabTakeover) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  PrefService* const prefs = GetProfile()->GetPrefs();
  const int initial_display_count =
      prefs->GetInteger(ntp_background_images::prefs::
                            kNewTabTakeoverInfobarRemainingDisplayCount);

  OpenNewTabAndWaitForLoad();
  VerifyNewTabPageLoadedExpectation();
  WaitForElement(".sponsored-logo");

  EXPECT_FALSE(HasNewTabTakeoverDisclosureLabel());
  EXPECT_EQ(initial_display_count,
            prefs->GetInteger(ntp_background_images::prefs::
                                  kNewTabTakeoverInfobarRemainingDisplayCount));
}

class NewTabTakeoverForLegacyNewTabPageBrowserTest
    : public NewTabTakeoverBrowserTest {
 public:
  NewTabTakeoverForLegacyNewTabPageBrowserTest() {
    new_tab_page_refresh_feature_list_.InitAndDisableFeature(
        features::kBraveNewTabPageRefreshEnabled);
  }

 private:
  base::test::ScopedFeatureList new_tab_page_refresh_feature_list_;
};

IN_PROC_BROWSER_TEST_F(NewTabTakeoverForLegacyNewTabPageBrowserTest,
                       DisplaysInfobarForNewTabTakeover) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  OpenNewTabAndWaitForLoad();

  EXPECT_TRUE(base::test::RunUntil([&] { return HasNewTabTakeoverInfoBar(); }));
}

IN_PROC_BROWSER_TEST_F(NewTabTakeoverForLegacyNewTabPageBrowserTest,
                       DecrementsRemainingDisplayCountWhenInfobarIsDisplayed) {
  ON_CALL(GetAdsServiceMock(), GetStatementOfAccounts(::testing::_))
      .WillByDefault([](brave_ads::GetStatementOfAccountsCallback callback) {
        std::move(callback).Run(/*mojom_statement=*/nullptr);
      });

  EXPECT_CALL(GetAdsServiceMock(), MaybeServeNewTabPageAd)
      .WillOnce(base::test::RunOnceCallback<0>(BuildNewTabPageAd()));

  PrefService* const prefs = GetProfile()->GetPrefs();
  const int initial_count =
      prefs->GetInteger(ntp_background_images::prefs::
                            kNewTabTakeoverInfobarRemainingDisplayCount);

  OpenNewTabAndWaitForLoad();
  ASSERT_TRUE(base::test::RunUntil([&] { return HasNewTabTakeoverInfoBar(); }));

  EXPECT_EQ(initial_count - 1,
            prefs->GetInteger(ntp_background_images::prefs::
                                  kNewTabTakeoverInfobarRemainingDisplayCount));
}
