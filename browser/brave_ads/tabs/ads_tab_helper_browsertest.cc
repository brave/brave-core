/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_ads/tabs/ads_tab_helper.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/check.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/notreached.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/gmock_callback_support.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_ads/ads_service_factory.h"
#include "brave/components/brave_ads/content/browser/order_fetcher_feature.h"
#include "brave/components/brave_ads/content/browser/test/mock_order_extractor.h"
#include "brave/components/brave_ads/content/common/mojom/order_extractor.mojom.h"
#include "brave/components/brave_ads/core/browser/service/ads_service_callback.h"
#include "brave/components/brave_ads/core/browser/service/test/ads_service_mock.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/constants/brave_paths.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_source.h"
#include "chrome/browser/sessions/session_restore_test_helper.h"
#include "chrome/browser/sessions/session_restore_test_utils.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/platform_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/autofill/content/browser/content_autofill_driver.h"
#include "components/autofill/content/browser/test_autofill_manager_injector.h"
#include "components/autofill/core/browser/foundations/browser_autofill_manager.h"
#include "components/autofill/core/browser/foundations/test_autofill_manager_waiter.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/session_id.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/media_player_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "content/public/test/test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/service_manager/public/cpp/interface_provider.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"
#include "url/url_constants.h"

// pnpm test brave_browser_tests --filter=BraveAds*

namespace brave_ads {

namespace {

constexpr std::string_view kHostName = "brave.com";

// `kHostName` is HSTS-preloaded, so a plain-HTTP navigation to it hangs.
// `.test` is never HSTS-preloaded.
constexpr std::string_view kNonCryptographicHostName = "brave.test";

constexpr char kHandleRequestUrlPath[] = "/handle_request";
constexpr char kHttpStatusCodeQueryKey[] = "http_status_code";

constexpr char kMultiPageApplicationWebpage[] =
    "/brave_ads/multi_page_application.html";
constexpr char kMultiPageApplicationWebpageTextContent[] =
    "Welcome to Your Adventure\n\nEmbark on a journey of learning and "
    "discovery. Each step you take brings you closer to mastering new skills "
    "and achieving your goals.\n\nExplore new programming "
    "languages\nContribute to open-source projects\nDevelop innovative "
    "applications\n\"The only limit to our realization of tomorrow is our "
    "doubts of today.\" - Franklin D. Roosevelt\nTask\tStatus\nLearn "
    "Rust\tCompleted\nContribute to a GitHub repository\tIn Progress\nBuild a "
    "mobile app\tPending";

constexpr char kSinglePageApplicationWebpage[] =
    "/brave_ads/single_page_application.html";
constexpr char kSinglePageApplicationClickSelector[] =
    "[data-navigation-type='same_document']";
constexpr char kSinglePageApplicationSameDocumentPath[] =
    "/brave_ads/same_document";

constexpr char kAutoplayVideoWebpage[] = "/brave_ads/autoplay_video.html";
constexpr char kVideoWebpage[] = "/brave_ads/video.html";
constexpr char kVideoJavascriptDocumentQuerySelector[] = "video";

constexpr char kCreditCardFieldFocusWebpage[] =
    "/brave_ads/credit_card_field_focus.html";
constexpr char kCreditCardFieldFocusElementId[] = "cc-number";

constexpr char kOrderConfirmationWebpage[] =
    "/brave_ads/order_confirmation.html";

MATCHER_P(FileName, filename, "") {
  return arg.ExtractFileName() == filename;
}

// Exposes a forms-seen waiter so a test can focus a real credit card field
// only once Autofill has finished classifying it.
class TestAutofillManager final : public autofill::BrowserAutofillManager {
 public:
  explicit TestAutofillManager(autofill::ContentAutofillDriver* driver)
      : autofill::BrowserAutofillManager(driver) {}

  void WaitForFormsSeen() { ASSERT_TRUE(forms_seen_waiter_.Wait()); }

 private:
  autofill::TestAutofillManagerWaiter forms_seen_waiter_{
      *this,
      {autofill::AutofillManagerEvent::kFormsSeen}};
};

class MediaWaiter final : public content::WebContentsObserver {
 public:
  explicit MediaWaiter(content::WebContents* const web_contents)
      : content::WebContentsObserver(web_contents) {}

  void WaitForMediaStartedPlaying() {
    ASSERT_TRUE(media_started_playing_.Wait());
  }

  void WaitForMediaDestroyed() { ASSERT_TRUE(media_destroyed_.Wait()); }

  void WaitForMediaSessionCreated() {
    ASSERT_TRUE(media_session_created_.Wait());
  }

  void WaitForMediaMutedStatusChanged() {
    if (muted_status_changed_count_ > 0U) {
      --muted_status_changed_count_;
      return;
    }
    base::test::TestFuture<void> test_future;
    muted_status_changed_callback_ = test_future.GetCallback();
    ASSERT_TRUE(test_future.Wait());
  }

  // content::WebContentsObserver:
  void MediaStartedPlaying(const MediaPlayerInfo& /*video_type*/,
                           const content::MediaPlayerId& id) override {
    id_ = id;
    media_started_playing_.SetValue();
  }

  void MediaDestroyed(const content::MediaPlayerId& id) override {
    EXPECT_EQ(id, id_);
    media_destroyed_.SetValue();
  }

  void MediaSessionCreated(
      content::MediaSession* const /*media_session*/) override {
    media_session_created_.SetValue();
  }

  void MediaMutedStatusChanged(const content::MediaPlayerId& /*id*/,
                               bool /*muted*/) override {
    if (muted_status_changed_callback_) {
      std::move(muted_status_changed_callback_).Run();
    } else {
      ++muted_status_changed_count_;
    }
  }

 private:
  std::optional<content::MediaPlayerId> id_;

  base::test::TestFuture<void> media_started_playing_;
  base::test::TestFuture<void> media_destroyed_;
  base::test::TestFuture<void> media_session_created_;

  size_t muted_status_changed_count_ = 0;
  base::OnceClosure muted_status_changed_callback_;
};

std::unique_ptr<KeyedService> CreateAdsService(
    content::BrowserContext* const /*context*/) {
  return std::make_unique<AdsServiceMock>();
}

void OnWillCreateBrowserContextServices(
    content::BrowserContext* const context) {
  AdsServiceFactory::GetInstance()->SetTestingFactory(
      context, base::BindRepeating(&CreateAdsService));
}

std::unique_ptr<net::test_server::HttpResponse> HandleHttpStatusCodeQueryKey(
    const std::string& value) {
  auto http_response = std::make_unique<net::test_server::BasicHttpResponse>();

  int http_status_code_as_int;
  EXPECT_TRUE(base::StringToInt(value, &http_status_code_as_int));
  std::optional<net::HttpStatusCode> http_status_code =
      net::TryToGetHttpStatusCode(http_status_code_as_int);
  EXPECT_TRUE(http_status_code);
  http_response->set_code(*http_status_code);

  http_response->set_content_type("text/html");
  const std::string http_status_code_page = absl::StrFormat(
      R"(
            <html>
              <head>
                <title>
                  HTTP Status Code
                </title>
              </head>
              <body>
                %d (%s)
              </body>
            </html>)",
      *http_status_code, http_response->reason());
  http_response->set_content(http_status_code_page);

  return http_response;
}

std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
    const net::test_server::HttpRequest& http_request) {
  const GURL url = http_request.GetURL();
  if (url.path() != kHandleRequestUrlPath) {
    // Do not handle the request.
    return nullptr;
  }

  // Handle request.
  base::StringPairs key_value_pairs;
  base::SplitStringIntoKeyValuePairs(url.query(), '=', '&', &key_value_pairs);

  for (const auto& [key, value] : key_value_pairs) {
    if (key == kHttpStatusCodeQueryKey) {
      return HandleHttpStatusCodeQueryKey(value);
    }
  }

  NOTREACHED() << "Query key not found. Unable to handle the request.";
}

base::FilePath GetTestDataDir() {
  const base::ScopedAllowBlockingForTesting scoped_allow_blocking;
  return base::PathService::CheckedGet(brave::DIR_TEST_DATA);
}

}  // namespace

// Tests match `is_visible` on `::testing::_` rather than a specific value, to
// avoid flakiness from the browser itself becoming inactive.

class BraveAdsTabHelperTest : public PlatformBrowserTest {
 public:
  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();

    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");
    InitEmbeddedTestServer();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    PlatformBrowserTest::SetUpCommandLine(command_line);

    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    PlatformBrowserTest::SetUpInProcessBrowserTestFixture();

    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();

    callback_list_subscription_ =
        BrowserContextDependencyManager::GetInstance()
            ->RegisterCreateServicesCallbackForTesting(
                base::BindRepeating(&OnWillCreateBrowserContextServices));
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();

    PlatformBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  AdsServiceMock& GetAdsServiceMock() {
    AdsService* ads_service = AdsServiceFactory::GetForProfile(GetProfile());
    CHECK(ads_service);
    return *static_cast<AdsServiceMock*>(ads_service);
  }

  Profile* GetProfile() { return chrome_test_utils::GetProfile(this); }

  PrefService* GetPrefs() { return GetProfile()->GetPrefs(); }

  void InitEmbeddedTestServer() {
    const base::FilePath test_data_dir = GetTestDataDir();

    test_server_.ServeFilesFromDirectory(test_data_dir);
    test_server_.RegisterRequestHandler(base::BindRepeating(&HandleRequest));
    test_server_handle_ = test_server_.StartAndReturnHandle();
    EXPECT_TRUE(test_server_handle_);

    // Plain HTTP, to test behavior specific to a non-cryptographic scheme.
    embedded_test_server()->ServeFilesFromDirectory(test_data_dir);
    EXPECT_TRUE(embedded_test_server()->Start());
  }

  content::WebContents* GetActiveWebContents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  int32_t TabId() {
    content::WebContents* const web_contents = GetActiveWebContents();
    EXPECT_TRUE(web_contents);

    return sessions::SessionTabHelper::IdForTab(web_contents).id();
  }

  bool WaitForActiveWebContentsToLoad() {
    content::WebContents* const web_contents = GetActiveWebContents();
    EXPECT_TRUE(web_contents);

    web_contents->GetController().LoadIfNecessary();

    return content::WaitForLoadStop(web_contents);
  }

  void CloseActiveWebContents() {
    content::WebContents* const web_contents = GetActiveWebContents();
    chrome::CloseWebContents(browser(), web_contents, /*add_to_history=*/false);
  }

  void NavigateToRelativeURL(std::string_view relative_url,
                             bool has_user_gesture) {
    content::WebContents* const web_contents = GetActiveWebContents();
    EXPECT_TRUE(web_contents);

    const GURL url = test_server_.GetURL(kHostName, relative_url);

    const content::NavigationController::LoadURLParams params(url);
    if (has_user_gesture) {
      return content::NavigateToURLBlockUntilNavigationsComplete(
          web_contents, url, /*number_of_navigations=*/1,
          /*ignore_uncommitted_navigations=*/true);
    }

    EXPECT_TRUE(NavigateToURLFromRendererWithoutUserGesture(web_contents, url));
  }

  void NavigateToRelativeHttpURL(std::string_view relative_url) {
    content::WebContents* const web_contents = GetActiveWebContents();
    EXPECT_TRUE(web_contents);

    const GURL url =
        embedded_test_server()->GetURL(kNonCryptographicHostName, relative_url);
    content::NavigateToURLBlockUntilNavigationsComplete(
        web_contents, url, /*number_of_navigations=*/1,
        /*ignore_uncommitted_navigations=*/true);
  }

  void SimulateHttpStatusCodePage(int http_status_code) {
    const std::string relative_url =
        absl::StrFormat("%s?%s=%d", kHandleRequestUrlPath,
                        kHttpStatusCodeQueryKey, http_status_code);
    NavigateToRelativeURL(relative_url, /*has_user_gesture=*/true);
  }

  ::testing::AssertionResult ExecuteJavaScript(const std::string& javascript,
                                               bool has_user_gesture) {
    content::WebContents* const web_contents = GetActiveWebContents();
    return content::ExecJs(web_contents, javascript,
                           has_user_gesture
                               ? content::EXECUTE_SCRIPT_DEFAULT_OPTIONS
                               : content::EXECUTE_SCRIPT_NO_USER_GESTURE);
  }

  void GoBack() {
    content::WebContents* const web_contents = GetActiveWebContents();
    EXPECT_TRUE(web_contents);

    content::NavigationController& navigation_controller =
        web_contents->GetController();
    EXPECT_TRUE(navigation_controller.CanGoBack());
    navigation_controller.GoBack();
  }

  void GoForward() {
    content::WebContents* const web_contents = GetActiveWebContents();
    EXPECT_TRUE(web_contents);

    content::NavigationController& navigation_controller =
        web_contents->GetController();
    EXPECT_TRUE(navigation_controller.CanGoForward());
    navigation_controller.GoForward();
  }

  void Reload() {
    content::WebContents* const web_contents = GetActiveWebContents();
    EXPECT_TRUE(web_contents);

    web_contents->GetController().Reload(content::ReloadType::NORMAL,
                                         /*check_for_repost=*/false);
  }

  void SimulateClick(const std::string& selector, bool has_user_gesture) {
    const std::string javascript = base::ReplaceStringPlaceholders(
        R"(document.querySelector("$1").click();)", {selector}, nullptr);
    ASSERT_TRUE(ExecuteJavaScript(javascript, has_user_gesture));
  }

  void StartVideoPlayback(const std::string& selector) {
    const std::string javascript = base::ReplaceStringPlaceholders(
        R"(document.querySelector("$1")?.play();)", {selector}, nullptr);

    // Video elements must be executed with a user gesture.
    ASSERT_TRUE(ExecuteJavaScript(javascript, /*has_user_gesture=*/true));
  }

  void PauseVideoPlayback(const std::string& selector) {
    const std::string javascript = base::ReplaceStringPlaceholders(
        R"(document.querySelector("$1")?.pause();)", {selector}, nullptr);
    ASSERT_TRUE(ExecuteJavaScript(javascript, /*has_user_gesture=*/true));
  }

  void MuteVideoAudio(const std::string& selector) {
    const std::string javascript = base::ReplaceStringPlaceholders(
        R"(document.querySelector("$1").muted = true;)", {selector}, nullptr);
    ASSERT_TRUE(ExecuteJavaScript(javascript, /*has_user_gesture=*/true));
  }

  void UnmuteVideoAudio(const std::string& selector) {
    const std::string javascript = base::ReplaceStringPlaceholders(
        R"(document.querySelector("$1").muted = false;)", {selector}, nullptr);
    ASSERT_TRUE(ExecuteJavaScript(javascript, /*has_user_gesture=*/true));
  }

  void RestoreBrowser(Profile* const profile) {
    CHECK(profile);

    ui_test_utils::BrowserCreatedObserver browser_created_observer;
    SessionRestoreTestHelper session_restore_test_helper;
    chrome::OpenWindowWithRestoredTabs(profile);
    if (SessionRestore::IsRestoring(profile)) {
      session_restore_test_helper.Wait();
    }

    SetBrowser(browser_created_observer.Wait());
  }

  std::vector<GURL> RedirectChainExpectation(
      std::string_view relative_url) const {
    const GURL url = test_server_.GetURL(kHostName, relative_url);
    return {url};
  }

  TestAutofillManager* GetAutofillManager() {
    return autofill_manager_injector_[GetActiveWebContents()];
  }

  // Intercepts the mojo interface the tab helper uses to ask the page's
  // renderer for an order, so a test can assert whether it was ever called.
  test::MockOrderExtractor& BindMockOrderExtractor() {
    mock_order_extractor_ = std::make_unique<test::MockOrderExtractor>();

    service_manager::InterfaceProvider::TestApi test_api(
        GetActiveWebContents()->GetPrimaryMainFrame()->GetRemoteInterfaces());
    test_api.SetBinderForName(
        mojom::OrderExtractor::Name_,
        base::BindRepeating(&test::MockOrderExtractor::Bind,
                            base::Unretained(mock_order_extractor_.get())));

    return *mock_order_extractor_;
  }

 protected:
  base::test::ScopedFeatureList scoped_feature_list_;

 private:
  content::ContentMockCertVerifier mock_cert_verifier_;

  base::CallbackListSubscription callback_list_subscription_;

  net::EmbeddedTestServer test_server_{
      net::test_server::EmbeddedTestServer::TYPE_HTTPS};
  net::test_server::EmbeddedTestServerHandle test_server_handle_;

  std::unique_ptr<test::MockOrderExtractor> mock_order_extractor_;

  autofill::TestAutofillManagerInjector<TestAutofillManager>
      autofill_manager_injector_;
};

class BraveAdsTabHelperPinnedRetryDelayTest : public BraveAdsTabHelperTest {
 public:
  BraveAdsTabHelperPinnedRetryDelayTest() {
    scoped_feature_list_.InitAndEnableFeatureWithParameters(
        kOrderFetcherFeature, {{"order_fetch_retry_initial_delay", "100ms"}});
  }
};

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, NotifyTabDidChange) {
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyTabDidChange(TabId(),
                         RedirectChainExpectation(kMultiPageApplicationWebpage),
                         /*is_new_navigation=*/true, /*is_restoring=*/false,
                         /*is_visible=*/::testing::_))
      .Times(::testing::AtLeast(1));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidChangeIfTabWasRestored) {
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidChange)
      .Times(::testing::AnyNumber());

  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyTabDidChange(TabId(),
                         RedirectChainExpectation(kMultiPageApplicationWebpage),
                         /*is_new_navigation=*/true, /*is_restoring=*/false,
                         /*is_visible=*/::testing::_))
      .Times(::testing::AtLeast(1));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);

  // Must occur before the browser is closed.
  Profile* const profile = GetProfile();
  AdsServiceMock& ads_service_mock = GetAdsServiceMock();

  const ScopedKeepAlive scoped_keep_alive(KeepAliveOrigin::SESSION_RESTORE,
                                          KeepAliveRestartOption::DISABLED);
  const ScopedProfileKeepAlive scoped_profile_keep_alive(
      profile, ProfileKeepAliveOrigin::kSessionRestore);
  CloseBrowserSynchronously(browser());

  // We do not know the tab id until the tab is restored, so we match on
  // `::testing::_`.
  EXPECT_CALL(ads_service_mock,
              NotifyTabDidChange(
                  /*tab_id=*/::testing::_,
                  RedirectChainExpectation(kMultiPageApplicationWebpage),
                  /*is_new_navigation=*/false, /*is_restoring=*/true,
                  /*is_visible=*/::testing::_));
  RestoreBrowser(profile);

  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidChangeForSameDocumentNavigation) {
  // Arrange
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyTabDidChange(
          TabId(), RedirectChainExpectation(kSinglePageApplicationWebpage),
          /*is_new_navigation=*/true, /*is_restoring=*/false,
          /*is_visible=*/::testing::_))
      .Times(::testing::AtLeast(1));
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Act & Assert
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyTabDidChange(
          TabId(),
          RedirectChainExpectation(kSinglePageApplicationSameDocumentPath),
          /*is_new_navigation=*/true, /*is_restoring=*/false,
          /*is_visible=*/::testing::_))
      .Times(::testing::AtLeast(1));
  SimulateClick(kSinglePageApplicationClickSelector,
                /*has_user_gesture=*/true);

  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, NotifyTabDidLoad) {
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidLoad(TabId(), net::HTTP_OK));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidLoadForHttpServerErrorResponsePage) {
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyTabDidLoad(TabId(), net::HTTP_INTERNAL_SERVER_ERROR));
  SimulateHttpStatusCodePage(net::HTTP_INTERNAL_SERVER_ERROR);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidLoadForHttpClientErrorResponsePage) {
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyTabDidLoad(TabId(), net::HTTP_NOT_FOUND));
  SimulateHttpStatusCodePage(net::HTTP_NOT_FOUND);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidLoadForHttpRedirectionResponsePage) {
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyTabDidLoad(TabId(), net::HTTP_MOVED_PERMANENTLY));
  SimulateHttpStatusCodePage(net::HTTP_MOVED_PERMANENTLY);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidLoadForHttpSuccessfulResponsePage) {
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidLoad(TabId(), net::HTTP_OK));
  SimulateHttpStatusCodePage(net::HTTP_OK);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotNotifyTabDidLoadForNetErrorPage) {
  // Port 1 is not open, so the connection is refused with no response
  // headers, producing a committed error page. Verifies that no landing
  // confirmation is recorded for network error pages.
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidLoad).Times(0);
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidFailToLoad(TabId()));
  content::NavigateToURLBlockUntilNavigationsComplete(
      GetActiveWebContents(), GURL("http://brave.com:1/"),
      /*number_of_navigations=*/1,
      /*ignore_uncommitted_navigations=*/true);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidLoadForSameDocumentNavigation) {
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);

  // A same-document navigation has no response headers and is not an error
  // page, so it should fall back to reporting HTTP OK.
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidLoad(TabId(), net::HTTP_OK));
  SimulateClick(kSinglePageApplicationClickSelector,
                /*has_user_gesture=*/true);

  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifyTabTextContentDidChangeForRewardsUserWithNotificationAdsEnabled) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, true);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, true);

  base::RunLoop run_loop;
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyTabTextContentDidChange(
          TabId(), RedirectChainExpectation(kMultiPageApplicationWebpage),
          kMultiPageApplicationWebpageTextContent))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotNotifyTabTextContentDidChangeForNonRewardsUser) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, false);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange).Times(0);
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoNotNotifyTabTextContentDidChangeForNonRewardsUserWithNotificationAdsDisabled) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, false);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, false);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange).Times(0);
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoNotNotifyTabTextContentDidChangeForRewardsUserWithNotificationAdsDisabled) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, true);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, false);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange).Times(0);
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotNotifyTabTextContentDidChangeIfTabWasRestored) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, true);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, true);

  base::RunLoop run_loop;
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange)
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  run_loop.Run();
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Must occur before the browser is closed.
  Profile* const profile = GetProfile();
  AdsServiceMock& ads_service_mock = GetAdsServiceMock();

  const ScopedKeepAlive scoped_keep_alive(KeepAliveOrigin::SESSION_RESTORE,
                                          KeepAliveRestartOption::DISABLED);
  const ScopedProfileKeepAlive scoped_profile_keep_alive(
      profile, ProfileKeepAliveOrigin::kSessionRestore);
  CloseBrowserSynchronously(browser());

  // We should not notify about changes to the tab's text content, as the
  // session will be restored and the tab will reload.
  EXPECT_CALL(ads_service_mock, NotifyTabTextContentDidChange).Times(0);
  RestoreBrowser(profile);

  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoNotNotifyTabTextContentDidChangeForPreviouslyCommittedNavigation) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, true);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, true);

  base::RunLoop run_loop;
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange)
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  run_loop.Run();
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange).Times(0);
  GoBack();
  GoForward();
  Reload();

  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoNotNotifyTabTextContentDidChangeForHttpClientErrorResponsePage) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, true);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, true);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange).Times(0);
  SimulateHttpStatusCodePage(net::HTTP_NOT_FOUND);
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoNotNotifyTabTextContentDidChangeForHttpServerErrorResponsePage) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, true);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, true);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange).Times(0);
  SimulateHttpStatusCodePage(net::HTTP_INTERNAL_SERVER_ERROR);
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoNotNotifyTabTextContentDidChangeForSameDocumentNavigation) {
  GetPrefs()->SetBoolean(brave_rewards::prefs::kEnabled, true);
  GetPrefs()->SetBoolean(prefs::kNotificationsEnabled, true);

  base::RunLoop run_loop;
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange)
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  run_loop.Run();
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabTextContentDidChange).Times(0);
  SimulateClick(kSinglePageApplicationClickSelector,
                /*has_user_gesture=*/true);

  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidStartPlayingMediaForAutoplayVideo) {
  GetPrefs()->SetBoolean(::prefs::kAutoplayAllowed, true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStartPlayingMedia);
  NavigateToRelativeURL(kAutoplayVideoWebpage, /*has_user_gesture=*/true);

  waiter.WaitForMediaStartedPlaying();
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoNotNotifyTabDidStartPlayingMediaForAutoplayVideoIfDisallowed) {
  GetPrefs()->SetBoolean(::prefs::kAutoplayAllowed, false);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStartPlayingMedia).Times(0);
  NavigateToRelativeURL(kAutoplayVideoWebpage, /*has_user_gesture=*/true);

  waiter.WaitForMediaSessionCreated();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidStopPlayingMediaForAutoplayVideo) {
  GetPrefs()->SetBoolean(::prefs::kAutoplayAllowed, true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStartPlayingMedia);
  NavigateToRelativeURL(kAutoplayVideoWebpage, /*has_user_gesture=*/true);

  waiter.WaitForMediaStartedPlaying();

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStopPlayingMedia);
  PauseVideoPlayback(kVideoJavascriptDocumentQuerySelector);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, NotifyTabDidStartPlayingMedia) {
  NavigateToRelativeURL(kVideoWebpage, /*has_user_gesture=*/true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStartPlayingMedia);
  StartVideoPlayback(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaStartedPlaying();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, NotifyTabDidStopPlayingMedia) {
  NavigateToRelativeURL(kVideoWebpage, /*has_user_gesture=*/true);

  StartVideoPlayback(kVideoJavascriptDocumentQuerySelector);

  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStopPlayingMedia);
  PauseVideoPlayback(kVideoJavascriptDocumentQuerySelector);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotNotifyTabDidStartPlayingMediaForMutedVideo) {
  // Arrange
  NavigateToRelativeURL(kVideoWebpage, /*has_user_gesture=*/true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  MuteVideoAudio(kVideoJavascriptDocumentQuerySelector);

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStartPlayingMedia).Times(0);
  StartVideoPlayback(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaStartedPlaying();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidStartPlayingMediaWhenVideoIsUnmuted) {
  // Arrange
  NavigateToRelativeURL(kVideoWebpage, /*has_user_gesture=*/true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  MuteVideoAudio(kVideoJavascriptDocumentQuerySelector);
  StartVideoPlayback(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaStartedPlaying();

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStartPlayingMedia);
  UnmuteVideoAudio(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaMutedStatusChanged();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidStopPlayingMediaWhenVideoIsMuted) {
  // Arrange
  NavigateToRelativeURL(kVideoWebpage, /*has_user_gesture=*/true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  StartVideoPlayback(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaStartedPlaying();

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStopPlayingMedia);
  MuteVideoAudio(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaMutedStatusChanged();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotNotifyTabDidStopPlayingMediaForMutedVideo) {
  // Arrange
  NavigateToRelativeURL(kVideoWebpage, /*has_user_gesture=*/true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  MuteVideoAudio(kVideoJavascriptDocumentQuerySelector);
  StartVideoPlayback(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaStartedPlaying();

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStopPlayingMedia).Times(0);
  PauseVideoPlayback(kVideoJavascriptDocumentQuerySelector);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyTabDidStopPlayingMediaWhenVideoIsRemuted) {
  // Arrange
  NavigateToRelativeURL(kVideoWebpage, /*has_user_gesture=*/true);

  content::WebContents* const web_contents = GetActiveWebContents();
  MediaWaiter waiter(web_contents);

  StartVideoPlayback(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaStartedPlaying();

  MuteVideoAudio(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaMutedStatusChanged();

  UnmuteVideoAudio(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaMutedStatusChanged();

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(), NotifyTabDidStopPlayingMedia);
  MuteVideoAudio(kVideoJavascriptDocumentQuerySelector);
  waiter.WaitForMediaMutedStatusChanged();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, NotifyDidCloseTab) {
  EXPECT_CALL(GetAdsServiceMock(), NotifyDidCloseTab);
  CloseActiveWebContents();
}

// Discarding a tab destroys its contents, which the ads service sees as the tab
// closing.
IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, NotifyDidCloseTabWhenDiscarded) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  TabStripModel* const tab_strip_model = browser()->GetTabStripModel();
  content::WebContents* const web_contents =
      tab_strip_model->GetWebContentsAt(tab_strip_model->count() - 1);
  const int32_t tab_id =
      sessions::SessionTabHelper::IdForTab(web_contents).id();

  EXPECT_CALL(GetAdsServiceMock(), NotifyDidCloseTab(tab_id));
  content::WebContentsDestroyedWatcher destroyed_watcher(web_contents);
  auto* const lifecycle_unit =
      resource_coordinator::TabLifecycleUnitSource::GetTabLifecycleUnitExternal(
          web_contents);
  ASSERT_TRUE(lifecycle_unit);
  ASSERT_TRUE(
      lifecycle_unit->DiscardTab(::mojom::LifecycleUnitDiscardReason::URGENT));
  destroyed_watcher.Wait();
  // The other tabs are reported as closed when the browser shuts down.
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, NotifyUserGestureEventTriggered) {
  EXPECT_CALL(GetAdsServiceMock(), NotifyUserGestureEventTriggered)
      .Times(::testing::AtLeast(1));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotNotifyUserGestureEventTriggered) {
  EXPECT_CALL(GetAdsServiceMock(), NotifyUserGestureEventTriggered).Times(0);
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/false);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotNotifyUserGestureEventTriggeredIfTabWasRestored) {
  EXPECT_CALL(GetAdsServiceMock(), NotifyUserGestureEventTriggered)
      .Times(::testing::AtLeast(1));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Must occur before the browser is closed.
  Profile* const profile = GetProfile();
  AdsServiceMock& ads_service_mock = GetAdsServiceMock();

  const ScopedKeepAlive scoped_keep_alive(KeepAliveOrigin::SESSION_RESTORE,
                                          KeepAliveRestartOption::DISABLED);
  const ScopedProfileKeepAlive scoped_profile_keep_alive(
      profile, ProfileKeepAliveOrigin::kSessionRestore);
  CloseBrowserSynchronously(browser());

  EXPECT_CALL(ads_service_mock, NotifyUserGestureEventTriggered).Times(0);
  RestoreBrowser(profile);

  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest, MaybeGetOrderPatterns) {
  // Unlike `NotifyTabTextContentDidChange`, order extraction is not gated
  // behind Brave Rewards or notification ads, so no prefs are set here.
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .Times(::testing::AtLeast(1));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoesNotFetchOrderWhenNeitherFieldIsRequested) {
  // Arrange
  MaybeGetOrderPatternsCallback maybe_get_order_patterns_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&maybe_get_order_patterns_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        maybe_get_order_patterns_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(maybe_get_order_patterns_callback);

  // Bound only after `NavigateToRelativeURL` has committed, so the interception
  // covers whichever frame `FetchOrderCallback` would actually reach.
  test::MockOrderExtractor& order_extractor = BindMockOrderExtractor();
  EXPECT_CALL(order_extractor, ExtractOrder).Times(0);

  // Act
  std::move(maybe_get_order_patterns_callback)
      .Run(mojom::OrderExtractionPatternsInfo::New());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifiesOrderExtractionHasResolvedWhenNoRequestingCampaignHasUsablePatterns) {
  // Arrange
  MaybeGetOrderPatternsCallback maybe_get_order_patterns_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&maybe_get_order_patterns_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        maybe_get_order_patterns_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(maybe_get_order_patterns_callback);

  // Bound only after `NavigateToRelativeURL` has committed, so the interception
  // covers whichever frame a fetch would actually reach.
  test::MockOrderExtractor& order_extractor = BindMockOrderExtractor();
  EXPECT_CALL(order_extractor, ExtractOrder).Times(0);

  // Act & Assert
  // A campaign requested extraction, but `should_extract` is false because
  // its patterns turned out unusable; the campaign still must not be left
  // waiting on a fetch that will now never be attempted.
  base::test::TestFuture<void> notified_test_future;
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*id_extraction_campaign_ids=*/
          std::vector<std::string>({"a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"}),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/false,
          /*id=*/std::optional<std::string>(std::nullopt),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&notified_test_future] { notified_test_future.SetValue(); });

  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = false;
  mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"};
  std::move(maybe_get_order_patterns_callback)
      .Run(std::move(mojom_order_extraction_patterns));
  EXPECT_TRUE(notified_test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotDispatchFetchForOrderPatternsResolvedAfterNavigation) {
  // Arrange
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);
  mojom::OrderExtractionPatternsInfoPtr mojom_order_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_patterns->should_extract_id = true;
  std::move(first_page_callback).Run(std::move(mojom_order_patterns));

  // Confirms the task runner has pumped enough for the discarded patterns to
  // have run and replied, had the staleness guard not caught them first.
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&test_future] { test_future.SetValue(); });
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotDispatchFetchForOrderPatternsResolvedAfterReload) {
  // Arrange
  // A reload keeps the same URL, so this exercises the request ID guard
  // rather than the separate check for a navigation to a different page.
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // A reload is not itself a new navigation, so it never dispatches its own
  // order extraction patterns request.
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns).Times(0);
  Reload();
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());

  // Act & Assert
  // The reload bumped the request ID, so the first page's now-stale callback
  // resolving late must be discarded rather than acted on.
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);
  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = true;
  std::move(first_page_callback)
      .Run(std::move(mojom_order_extraction_patterns));
}

// A renderer-internal synchronous commit can trigger a second, benign firing
// of this signal per real navigation; its handler is an idempotent erase.
IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifiesOrderExtractionWillNotResolveWhenNavigatingAwayBeforePatternsReceived) {
  // Arrange: the patterns response never arrives for this page.
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // Act & Assert: nothing has resolved to flush, so the invalidation signal
  // fires instead.
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);
  base::test::TestFuture<void> notified_test_future;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve(TabId()))
      .Times(::testing::AtLeast(1))
      .WillRepeatedly([&notified_test_future] {
        if (!notified_test_future.IsReady()) {
          notified_test_future.SetValue();
        }
      });
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(notified_test_future.Wait());
}

// The synthetic self-commit must not erase the sequence number the target
// page's own conversion check just allocated for itself.
IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotNotifyOrderExtractionWillNotResolveOnTheSyntheticSelfCommit) {
  // Arrange: the patterns response never arrives for this page.
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // Act
  // `true` for each `NotifyOrderExtractionWillNotResolve` call, in the
  // literal order the mock observed them relative to `NotifyTabDidChange`.
  std::vector<bool> call_order;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve(TabId()))
      .WillOnce([&call_order] {
        call_order.push_back(/*is_will_not_resolve=*/true);
      });
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyTabDidChange(
          TabId(), RedirectChainExpectation(kSinglePageApplicationWebpage),
          /*is_new_navigation=*/true, /*is_restoring=*/false,
          /*is_visible=*/::testing::_))
      .Times(::testing::AtLeast(1))
      .WillRepeatedly([&call_order] {
        call_order.push_back(/*is_will_not_resolve=*/false);
      });
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());

  // Assert
  // No `WillNotResolve` after the first `TabDidChange` erases the
  // conversion check it just started.
  EXPECT_THAT(call_order, ::testing::ElementsAre(true, false, false))
      << "observed order: " << testing::PrintToString(call_order);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifiesOrderExtractionWillNotResolveOnBack) {
  // Arrange
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);

  // Act & Assert: a back navigation leaves the page, so it abandons any
  // outstanding extraction for it, the same as a forward cross-page one.
  base::RunLoop run_loop;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve(TabId()))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  GoBack();
  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifiesOrderExtractionWillNotResolveOnForward) {
  // Arrange

  // The back navigation settles, and any call it caused is cleared, before
  // `GoForward`, so only its own call is asserted on.
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  GoBack();
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Act & Assert: a forward navigation leaves the page, so it abandons any
  // outstanding extraction for it, the same as a back cross-page one.
  base::RunLoop run_loop;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve(TabId()))
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  GoForward();
  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoesNotAbandonExtractionForAnUncommittedNavigation) {
  // Arrange
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);

  content::WebContents* const web_contents = GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  const GURL cancelled_url =
      RedirectChainExpectation(kSinglePageApplicationWebpage).back();
  content::TestNavigationManager navigation_manager(web_contents,
                                                    cancelled_url);

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve)
      .Times(0);
  web_contents->GetController().LoadURL(cancelled_url, content::Referrer(),
                                        ui::PAGE_TRANSITION_LINK,
                                        /*extra_headers=*/std::string());
  ASSERT_TRUE(navigation_manager.WaitForRequestStart());
  web_contents->Stop();
  ASSERT_TRUE(navigation_manager.WaitForNavigationFinished());
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotNotifyOrderExtractionWillNotResolveWhenTheExistingFlushFiresOnNavigatingAway) {
  // Arrange
  mojom::OrderExtractionSelectorInfoPtr mojom_selector =
      mojom::OrderExtractionSelectorInfo::New();
  mojom_selector->selector = "h1";
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // Act & Assert: the fetch is in flight for this page, so the existing
  // flush reports it, not the new signal.
  base::test::TestFuture<void> flushed_test_future;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved)
      .WillOnce([&flushed_test_future] { flushed_test_future.SetValue(); });
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve)
      .Times(::testing::AtMost(1));
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());

  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = true;
  mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->id->selectors.push_back(
      std::move(mojom_selector));
  std::move(first_page_callback)
      .Run(std::move(mojom_order_extraction_patterns));
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(flushed_test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotNotifyOrderExtractionWillNotResolveWhenExtractionAlreadyResolved) {
  // Arrange: resolves immediately, since the requesting campaign's own
  // patterns turned out unusable.
  MaybeGetOrderPatternsCallback maybe_get_order_patterns_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&maybe_get_order_patterns_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        maybe_get_order_patterns_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(maybe_get_order_patterns_callback);

  base::test::TestFuture<void> resolved_test_future;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved)
      .WillOnce([&resolved_test_future] { resolved_test_future.SetValue(); });
  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = false;
  mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"};
  std::move(maybe_get_order_patterns_callback)
      .Run(std::move(mojom_order_extraction_patterns));
  EXPECT_TRUE(resolved_test_future.Wait());
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Act & Assert: this page's extraction already resolved, so navigating
  // away has nothing left to flush.
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve)
      .Times(::testing::AtMost(1));
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifiesOrderExtractionWillNotResolveOnReload) {
  // Arrange: the patterns response never arrives for the first load.
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // Act & Assert: an identical URL does not guarantee an identical order, so
  // a reload before this page's own extraction resolves invalidates it.
  base::test::TestFuture<void> notified_test_future;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve(TabId()))
      .WillOnce([&notified_test_future] { notified_test_future.SetValue(); });
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  Reload();
  EXPECT_TRUE(notified_test_future.Wait());
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifiesOrderExtractionWillNotResolveOnSameDocumentNavigation) {
  // Arrange: the patterns response never arrives for the first load.
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kSinglePageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // Act & Assert: a same-document navigation that commits a different URL
  // leaves this page, so it invalidates the same as any other navigation.
  base::test::TestFuture<void> notified_test_future;
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionWillNotResolve(TabId()))
      .WillOnce([&notified_test_future] { notified_test_future.SetValue(); });
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  SimulateClick(kSinglePageApplicationClickSelector,
                /*has_user_gesture=*/true);
  EXPECT_TRUE(notified_test_future.Wait());
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifiesOrderExtractionHasResolvedWithWhateverFoundWhenNavigatingAwayWhileFetchInFlight) {
  // Arrange
  // Matches real text on the first page, so these patterns dispatch a genuine
  // extraction request to the renderer rather than retrying.
  mojom::OrderExtractionSelectorInfoPtr mojom_selector =
      mojom::OrderExtractionSelectorInfo::New();
  mojom_selector->selector = "h1";
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // Act & Assert
  // Navigating away before the fetch's reply arrives flushes the attempt
  // with whatever it found, rather than discarding it unreported.
  base::test::TestFuture<void> flushed_test_future;
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyOrderExtractionHasResolved(
                  TabId(),
                  RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
                  /*id_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*value_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*id_requested=*/true,
                  /*id=*/std::optional<std::string>(std::nullopt),
                  /*value_requested=*/false,
                  /*value=*/std::optional<std::string>(std::nullopt),
                  /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&flushed_test_future] { flushed_test_future.SetValue(); });
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());

  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = true;
  mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->id->selectors.push_back(
      std::move(mojom_selector));
  // Navigates away immediately, before the dispatched fetch's reply can
  // arrive, so it is the navigation itself abandoning the fetch under test.
  std::move(first_page_callback)
      .Run(std::move(mojom_order_extraction_patterns));
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(flushed_test_future.Wait());

  // The abandoned fetch's own late reply must not notify a second time.
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);

  // Confirms the task runner has pumped enough for the abandoned fetch to
  // have resolved and replied, had it not been dropped on navigation.
  base::RunLoop run_loop;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotNotifyOrderExtractionHasResolvedOnASelfCommitWhileFetchInFlight) {
  // Arrange: a selector matching real text on the page dispatches a genuine
  // extraction request to the renderer rather than retrying.
  mojom::OrderExtractionSelectorInfoPtr mojom_selector =
      mojom::OrderExtractionSelectorInfo::New();
  mojom_selector->selector = "h1";
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  // Act
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);

  // The re-request the self-commit triggers is the sync point, and it runs
  // after the notifications, so a premature flush would already have fired.
  base::test::TestFuture<void> requested_test_future;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&requested_test_future] { requested_test_future.SetValue(); });

  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = true;
  mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->id->selectors.push_back(
      std::move(mojom_selector));
  // Rewrites the URL immediately, before the dispatched fetch's reply can
  // arrive, so it is the self-commit itself under test.
  std::move(first_page_callback)
      .Run(std::move(mojom_order_extraction_patterns));
  ASSERT_TRUE(ExecuteJavaScript("history.replaceState({}, '', location.href);",
                                /*has_user_gesture=*/true));

  // Assert
  EXPECT_TRUE(requested_test_future.Wait());
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifiesOrderExtractionHasResolvedWithWhateverFoundWhenNavigatingBackWhileFetchInFlight) {
  // Arrange
  // Reach a second, distinct page first, so going back from it is a genuine
  // back/forward navigation rather than a no-op on a single-page history.
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);

  mojom::OrderExtractionSelectorInfoPtr mojom_selector =
      mojom::OrderExtractionSelectorInfo::New();
  mojom_selector->selector = "h1";
  MaybeGetOrderPatternsCallback second_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kSinglePageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&second_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        second_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(second_page_callback);

  // Act & Assert
  // Going back before the fetch's reply arrives flushes the attempt with
  // whatever it found, the same as a genuine forward navigation or a tab
  // close does, even though back/forward is not itself a new navigation.
  base::test::TestFuture<void> flushed_test_future;
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kSinglePageApplicationWebpage).back(),
          /*id_extraction_campaign_ids=*/std::vector<std::string>(),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/true,
          /*id=*/std::optional<std::string>(std::nullopt),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&flushed_test_future] { flushed_test_future.SetValue(); });
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());

  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = true;
  mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->id->selectors.push_back(
      std::move(mojom_selector));
  // Goes back immediately, before the dispatched fetch's reply can arrive,
  // so it is the back navigation itself abandoning the fetch under test.
  std::move(second_page_callback)
      .Run(std::move(mojom_order_extraction_patterns));
  GoBack();
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
  EXPECT_TRUE(flushed_test_future.Wait());

  // The abandoned fetch's own late reply must not notify a second time.
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());
  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);

  // Confirms the task runner has pumped enough for the abandoned fetch to
  // have resolved and replied, had it not been dropped on navigation. A
  // genuine navigation is required to re-trigger extraction at all; the
  // browser's own forward button is session-history navigation, same as
  // back, and would not call `MaybeGetOrderPatterns` to confirm against.
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&test_future] { test_future.SetValue(); });
  NavigateToRelativeURL(kSinglePageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifiesOrderExtractionHasResolvedWithWhateverFoundWhenTabClosesWhileFetchInFlight) {
  // Arrange
  mojom::OrderExtractionSelectorInfoPtr mojom_selector =
      mojom::OrderExtractionSelectorInfo::New();
  mojom_selector->selector = "h1";
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(
      GetAdsServiceMock(),
      MaybeGetOrderPatterns(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*detected_language=*/::testing::_, /*callback=*/::testing::_))
      .WillOnce([&first_page_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        first_page_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);

  mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->should_extract_id = true;
  mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  mojom_order_extraction_patterns->id->selectors.push_back(
      std::move(mojom_selector));
  std::move(first_page_callback)
      .Run(std::move(mojom_order_extraction_patterns));

  // Act & Assert
  // Closing the tab before the fetch's reply arrives flushes the attempt
  // with whatever it found, rather than discarding it unreported.
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyOrderExtractionHasResolved(
                  TabId(),
                  RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
                  /*id_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*value_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*id_requested=*/true,
                  /*id=*/std::optional<std::string>(std::nullopt),
                  /*value_requested=*/false,
                  /*value=*/std::optional<std::string>(std::nullopt),
                  /*currency=*/std::optional<std::string>(std::nullopt)));
  EXPECT_CALL(GetAdsServiceMock(), NotifyDidCloseTab);
  CloseActiveWebContents();
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       CallMaybeGetOrderPatternsIfTabWasRestored) {
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Must occur before the browser is closed.
  Profile* const profile = GetProfile();
  AdsServiceMock& ads_service_mock = GetAdsServiceMock();

  const ScopedKeepAlive scoped_keep_alive(KeepAliveOrigin::SESSION_RESTORE,
                                          KeepAliveRestartOption::DISABLED);
  const ScopedProfileKeepAlive scoped_profile_keep_alive(
      profile, ProfileKeepAliveOrigin::kSessionRestore);
  CloseBrowserSynchronously(browser());

  // Unlike text content notification, order extraction is not skipped on
  // restore, since the pre-restore in-memory cache is gone by then.
  base::RunLoop run_loop;
  EXPECT_CALL(ads_service_mock, MaybeGetOrderPatterns)
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  RestoreBrowser(profile);

  // A restored tab is lazy, navigation commits immediately but the page loads
  // later, so `run_loop.Run()` must follow the load wait.
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());

  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotCallMaybeGetOrderPatternsForHttpErrorResponsePage) {
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns).Times(0);
  SimulateHttpStatusCodePage(net::HTTP_NOT_FOUND);
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotCallMaybeGetOrderPatternsForNonCryptographicPage) {
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns).Times(0);
  NavigateToRelativeHttpURL(kMultiPageApplicationWebpage);
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       NotifyOrderIdAndValueExtractedForRequestedFieldsOnly) {
  // Arrange
  // Act & Assert: no `value.selectors`, so every attempt finds nothing.
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()) + 1)
      .WillRepeatedly([](/*tab_id=*/int32_t, /*url=*/const GURL&,
                         /*detected_language=*/std::optional<std::string>,
                         MaybeGetOrderPatternsCallback callback) {
        auto mojom_order_extraction_patterns =
            mojom::OrderExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->value =
            mojom::OrderValueExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->should_extract_value = true;
        std::move(callback).Run(std::move(mojom_order_extraction_patterns));
      });
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyOrderExtractionHasResolved(
                  TabId(),
                  RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
                  /*id_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*value_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*id_requested=*/false,
                  /*id=*/std::optional<std::string>(std::nullopt),
                  /*value_requested=*/true,
                  /*value=*/std::optional<std::string>(std::nullopt),
                  /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&test_future] { test_future.SetValue(); });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       RetriesOrderPatternsExtractionUntilFound) {
  // Arrange
  // No `id.selectors`, so the first attempt finds nothing on this fixture
  // page, which has no matching text either.
  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_patterns->should_extract_id = true;

  mojom::OrderExtractionSelectorInfoPtr mojom_selector =
      mojom::OrderExtractionSelectorInfo::New();
  mojom_selector->selector = "h1";
  mojom::OrderExtractionPatternsInfoPtr second_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  second_mojom_order_extraction_patterns->should_extract_id = true;
  second_mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  second_mojom_order_extraction_patterns->id->validation_pattern = "^ORD-\\d+$";
  second_mojom_order_extraction_patterns->id->selectors.push_back(
      std::move(mojom_selector));

  // Act & Assert
  ::testing::InSequence in_sequence;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce(base::test::RunOnceCallback<3>(
          std::move(first_mojom_order_patterns)));
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce(base::test::RunOnceCallback<3>(
          std::move(second_mojom_order_extraction_patterns)));
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(), RedirectChainExpectation(kOrderConfirmationWebpage).back(),
          /*id_extraction_campaign_ids=*/std::vector<std::string>(),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/true,
          /*id=*/std::optional<std::string>("ORD-48219"),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&test_future] { test_future.SetValue(); });
  NavigateToRelativeURL(kOrderConfirmationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       GivesUpOrderPatternsExtractionAfterMaxRetries) {
  // Arrange
  // Returns patterns with no selectors/regexes on every call, so extraction
  // never finds anything on this fixture page.
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      // The initial attempt plus every retry the real production default
      // allows before giving up.
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()) + 1)
      .WillRepeatedly([](/*tab_id=*/int32_t, /*url=*/const GURL&,
                         /*detected_language=*/std::optional<std::string>,
                         MaybeGetOrderPatternsCallback callback) {
        auto mojom_order_extraction_patterns =
            mojom::OrderExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->should_extract_id = true;
        mojom_order_extraction_patterns->should_extract_value = true;
        std::move(callback).Run(std::move(mojom_order_extraction_patterns));
      });

  base::test::TestFuture<void> test_future;

  // Act & Assert
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyOrderExtractionHasResolved(
                  TabId(),
                  RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
                  /*id_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*value_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*id_requested=*/true,
                  /*id=*/std::optional<std::string>(std::nullopt),
                  /*value_requested=*/true,
                  /*value=*/std::optional<std::string>(std::nullopt),
                  /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&test_future] { test_future.SetValue(); });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoesNotDowngradeOrderIdResolvedOnAnEarlierRetry) {
  // Arrange
  // The first attempt finds the order ID but not the value, so it retries.
  mojom::OrderExtractionSelectorInfoPtr mojom_selector =
      mojom::OrderExtractionSelectorInfo::New();
  mojom_selector->selector = "h1";
  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->should_extract_id = true;
  first_mojom_order_extraction_patterns->should_extract_value = true;
  first_mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->id->validation_pattern =
      "^Welcome to Your Adventure$";
  first_mojom_order_extraction_patterns->id->selectors.push_back(
      std::move(mojom_selector));

  // Act & Assert
  ::testing::InSequence in_sequence;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce(base::test::RunOnceCallback<3>(
          std::move(first_mojom_order_extraction_patterns)));
  // Every retry has no `id.selectors`, simulating a page that no longer
  // exposes the ID element, and still finds no value.
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()))
      .WillRepeatedly([](/*tab_id=*/int32_t, /*url=*/const GURL&,
                         /*detected_language=*/std::optional<std::string>,
                         MaybeGetOrderPatternsCallback callback) {
        auto mojom_order_extraction_patterns =
            mojom::OrderExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->should_extract_id = true;
        mojom_order_extraction_patterns->should_extract_value = true;
        std::move(callback).Run(std::move(mojom_order_extraction_patterns));
      });
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*id_extraction_campaign_ids=*/std::vector<std::string>(),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/true,
          /*id=*/std::optional<std::string>("Welcome to Your Adventure"),
          /*value_requested=*/true,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&test_future] { test_future.SetValue(); });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DiscardsRetainedIdWhenANewCampaignJoinsWhileValueIsStillUnresolved) {
  // Arrange
  // The first attempt resolves and validates an ID for `campaign-a`; a
  // value is also requested but never found, so every attempt retries.
  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->should_extract_id = true;
  first_mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->id->validation_pattern = "^ORD-\\d+$";
  first_mojom_order_extraction_patterns->should_extract_value = true;
  first_mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "campaign-a"};

  // The automatic load-time request fires during navigation itself, so it is
  // only captured here, not answered yet, to defer the resulting extraction
  // attempt until that navigation has committed.
  MaybeGetOrderPatternsCallback maybe_get_order_patterns_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&maybe_get_order_patterns_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        maybe_get_order_patterns_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(maybe_get_order_patterns_callback);

  // Bound only after `NavigateToRelativeURL` has committed, so the interception
  // covers whichever frame `FetchOrderCallback` would actually reach.
  //
  // `campaign-b` newly joins on every retry; none finds anything new, so
  // the retained ID must not carry over to it.
  test::MockOrderExtractor& order_extractor = BindMockOrderExtractor();
  EXPECT_CALL(order_extractor, ExtractOrder)
      .WillOnce([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                   mojom::OrderExtractor::ExtractOrderCallback callback) {
        mojom::ExtractedOrderInfoPtr mojom_extracted_order =
            mojom::ExtractedOrderInfo::New();
        mojom_extracted_order->id = "ORD-48219";
        std::move(callback).Run(std::move(mojom_extracted_order));
      })
      .WillRepeatedly([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                         mojom::OrderExtractor::ExtractOrderCallback callback) {
        std::move(callback).Run(mojom::ExtractedOrderInfo::New());
      });

  // Act & Assert
  ::testing::InSequence in_sequence;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()))
      .WillRepeatedly([](/*tab_id=*/int32_t, /*url=*/const GURL&,
                         /*detected_language=*/std::optional<std::string>,
                         MaybeGetOrderPatternsCallback callback) {
        auto mojom_order_extraction_patterns =
            mojom::OrderExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->should_extract_id = true;
        mojom_order_extraction_patterns->should_extract_value = true;
        mojom_order_extraction_patterns->id_extraction_campaign_ids = {
            "campaign-a", "campaign-b"};
        std::move(callback).Run(std::move(mojom_order_extraction_patterns));
      });
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyOrderExtractionHasResolved(
                  TabId(),
                  RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
                  /*id_extraction_campaign_ids=*/
                  std::vector<std::string>{"campaign-a", "campaign-b"},
                  /*value_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*id_requested=*/true,
                  /*id=*/std::optional<std::string>(std::nullopt),
                  /*value_requested=*/true,
                  /*value=*/std::optional<std::string>(std::nullopt),
                  /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&test_future] { test_future.SetValue(); });
  std::move(maybe_get_order_patterns_callback)
      .Run(std::move(first_mojom_order_extraction_patterns));
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DiscardsRetainedValueAndCurrencyWhenANewCampaignJoinsWhileIdIsStillUnresolved) {
  // Arrange
  // The first attempt resolves a value and currency for `campaign-a`; an ID
  // is also requested but never found, so every attempt retries.
  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->should_extract_id = true;
  first_mojom_order_extraction_patterns->should_extract_value = true;
  first_mojom_order_extraction_patterns->value =
      mojom::OrderValueExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->value_extraction_campaign_ids = {
      "campaign-a"};

  // The automatic load-time request fires during navigation itself, so it is
  // only captured here, not answered yet, to defer the resulting extraction
  // attempt until that navigation has committed.
  MaybeGetOrderPatternsCallback maybe_get_order_patterns_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&maybe_get_order_patterns_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        maybe_get_order_patterns_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(maybe_get_order_patterns_callback);

  // Bound only after `NavigateToRelativeURL` has committed, so the interception
  // covers whichever frame `FetchOrderCallback` would actually reach.
  //
  // `campaign-b` newly joins on every retry; none finds anything new, so
  // the retained value and currency must not carry over to it.
  test::MockOrderExtractor& order_extractor = BindMockOrderExtractor();
  EXPECT_CALL(order_extractor, ExtractOrder)
      .WillOnce([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                   mojom::OrderExtractor::ExtractOrderCallback callback) {
        mojom::ExtractedOrderInfoPtr mojom_extracted_order =
            mojom::ExtractedOrderInfo::New();
        mojom_extracted_order->value = "29.99";
        mojom_extracted_order->currency = "USD";
        std::move(callback).Run(std::move(mojom_extracted_order));
      })
      .WillRepeatedly([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                         mojom::OrderExtractor::ExtractOrderCallback callback) {
        std::move(callback).Run(mojom::ExtractedOrderInfo::New());
      });

  // Act & Assert
  ::testing::InSequence in_sequence;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()))
      .WillRepeatedly([](/*tab_id=*/int32_t, /*url=*/const GURL&,
                         /*detected_language=*/std::optional<std::string>,
                         MaybeGetOrderPatternsCallback callback) {
        auto mojom_order_extraction_patterns =
            mojom::OrderExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->should_extract_id = true;
        mojom_order_extraction_patterns->should_extract_value = true;
        mojom_order_extraction_patterns->value_extraction_campaign_ids = {
            "campaign-a", "campaign-b"};
        std::move(callback).Run(std::move(mojom_order_extraction_patterns));
      });
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyOrderExtractionHasResolved(
                  TabId(),
                  RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
                  /*id_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*value_extraction_campaign_ids=*/
                  std::vector<std::string>{"campaign-a", "campaign-b"},
                  /*id_requested=*/true,
                  /*id=*/std::optional<std::string>(std::nullopt),
                  /*value_requested=*/true,
                  /*value=*/std::optional<std::string>(std::nullopt),
                  /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&test_future] { test_future.SetValue(); });
  std::move(maybe_get_order_patterns_callback)
      .Run(std::move(first_mojom_order_extraction_patterns));
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    RetainsResolvedIdWhenTheRequestingCampaignSetOnlyNarrows) {
  // Arrange
  // The first attempt resolves and validates an ID requested by two
  // campaigns; a value is also requested but never found, so every attempt
  // retries.
  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->should_extract_id = true;
  first_mojom_order_extraction_patterns->id =
      mojom::OrderIdExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->id->validation_pattern = "^ORD-\\d+$";
  first_mojom_order_extraction_patterns->should_extract_value = true;
  first_mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "campaign-a", "campaign-b"};

  // The automatic load-time request fires during navigation itself, so it is
  // only captured here, not answered yet, to defer the resulting extraction
  // attempt until that navigation has committed.
  MaybeGetOrderPatternsCallback maybe_get_order_patterns_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&maybe_get_order_patterns_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        maybe_get_order_patterns_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(maybe_get_order_patterns_callback);

  // Bound only after `NavigateToRelativeURL` has committed, so the interception
  // covers whichever frame `FetchOrderCallback` would actually reach.
  //
  // No new campaign joins on any retry; `campaign-b` merely stops
  // requesting, so the already-resolved ID stays valid for `campaign-a`.
  test::MockOrderExtractor& order_extractor = BindMockOrderExtractor();
  EXPECT_CALL(order_extractor, ExtractOrder)
      .WillOnce([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                   mojom::OrderExtractor::ExtractOrderCallback callback) {
        mojom::ExtractedOrderInfoPtr mojom_extracted_order =
            mojom::ExtractedOrderInfo::New();
        mojom_extracted_order->id = "ORD-48219";
        std::move(callback).Run(std::move(mojom_extracted_order));
      })
      .WillRepeatedly([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                         mojom::OrderExtractor::ExtractOrderCallback callback) {
        std::move(callback).Run(mojom::ExtractedOrderInfo::New());
      });

  // Act & Assert
  ::testing::InSequence in_sequence;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()))
      .WillRepeatedly([](/*tab_id=*/int32_t, /*url=*/const GURL&,
                         /*detected_language=*/std::optional<std::string>,
                         MaybeGetOrderPatternsCallback callback) {
        auto mojom_order_extraction_patterns =
            mojom::OrderExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->should_extract_id = true;
        mojom_order_extraction_patterns->should_extract_value = true;
        mojom_order_extraction_patterns->id_extraction_campaign_ids = {
            "campaign-a"};
        std::move(callback).Run(std::move(mojom_order_extraction_patterns));
      });
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
          /*id_extraction_campaign_ids=*/std::vector<std::string>{"campaign-a"},
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/true,
          /*id=*/std::optional<std::string>("ORD-48219"),
          /*value_requested=*/true,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&test_future] { test_future.SetValue(); });
  std::move(maybe_get_order_patterns_callback)
      .Run(std::move(first_mojom_order_extraction_patterns));
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    RetainsResolvedValueAndCurrencyWhenTheRequestingCampaignSetOnlyNarrows) {
  // Arrange
  // The first attempt resolves a value and currency requested by two
  // campaigns; an ID is also requested but never found, so every attempt
  // retries.
  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->should_extract_id = true;
  first_mojom_order_extraction_patterns->should_extract_value = true;
  first_mojom_order_extraction_patterns->value =
      mojom::OrderValueExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->value_extraction_campaign_ids = {
      "campaign-a", "campaign-b"};

  // The automatic load-time request fires during navigation itself, so it is
  // only captured here, not answered yet, to defer the resulting extraction
  // attempt until that navigation has committed.
  MaybeGetOrderPatternsCallback maybe_get_order_patterns_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&maybe_get_order_patterns_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        maybe_get_order_patterns_callback = std::move(callback);
      });
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(maybe_get_order_patterns_callback);

  // Bound only after `NavigateToRelativeURL` has committed, so the interception
  // covers whichever frame `FetchOrderCallback` would actually reach.
  //
  // No new campaign joins on any retry; `campaign-b` merely stops
  // requesting, so the already-resolved value and currency stay valid for
  // `campaign-a`.
  test::MockOrderExtractor& order_extractor = BindMockOrderExtractor();
  EXPECT_CALL(order_extractor, ExtractOrder)
      .WillOnce([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                   mojom::OrderExtractor::ExtractOrderCallback callback) {
        mojom::ExtractedOrderInfoPtr mojom_extracted_order =
            mojom::ExtractedOrderInfo::New();
        mojom_extracted_order->value = "29.99";
        mojom_extracted_order->currency = "USD";
        std::move(callback).Run(std::move(mojom_extracted_order));
      })
      .WillRepeatedly([](mojom::OrderPatternsInfoPtr /*mojom_order_patterns*/,
                         mojom::OrderExtractor::ExtractOrderCallback callback) {
        std::move(callback).Run(mojom::ExtractedOrderInfo::New());
      });

  // Act & Assert
  ::testing::InSequence in_sequence;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()))
      .WillRepeatedly([](/*tab_id=*/int32_t, /*url=*/const GURL&,
                         /*detected_language=*/std::optional<std::string>,
                         MaybeGetOrderPatternsCallback callback) {
        auto mojom_order_extraction_patterns =
            mojom::OrderExtractionPatternsInfo::New();
        mojom_order_extraction_patterns->should_extract_id = true;
        mojom_order_extraction_patterns->should_extract_value = true;
        mojom_order_extraction_patterns->value_extraction_campaign_ids = {
            "campaign-a"};
        std::move(callback).Run(std::move(mojom_order_extraction_patterns));
      });
  base::test::TestFuture<void> test_future;
  EXPECT_CALL(GetAdsServiceMock(),
              NotifyOrderExtractionHasResolved(
                  TabId(),
                  RedirectChainExpectation(kMultiPageApplicationWebpage).back(),
                  /*id_extraction_campaign_ids=*/std::vector<std::string>(),
                  /*value_extraction_campaign_ids=*/
                  std::vector<std::string>{"campaign-a"},
                  /*id_requested=*/true,
                  /*id=*/std::optional<std::string>(std::nullopt),
                  /*value_requested=*/true,
                  /*value=*/std::optional<std::string>("29.99"),
                  /*currency=*/std::optional<std::string>("USD")))
      .WillOnce([&test_future] { test_future.SetValue(); });
  std::move(maybe_get_order_patterns_callback)
      .Run(std::move(first_mojom_order_extraction_patterns));
  EXPECT_TRUE(test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    RetriggersOrderPatternsExtractionOnCreditCardFieldFocus) {
  // Arrange
  // The load-time attempt already sets the per-page guard synchronously, so it
  // is in place before the simulated credit card field focus.
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  NavigateToRelativeURL(kCreditCardFieldFocusWebpage,
                        /*has_user_gesture=*/true);
  GetAutofillManager()->WaitForFormsSeen();
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Act & Assert
  base::RunLoop run_loop;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce(base::test::RunOnceClosure(run_loop.QuitClosure()));
  content::SimulateMouseClickOrTapElementWithId(GetActiveWebContents(),
                                                kCreditCardFieldFocusElementId);
  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    RetriesOrderExtractionOnCreditCardFieldFocusAfterLoadTimeRetriesExhausted) {
  // Arrange: exhaust the load-time round's retry budget on a page with no
  // matching selectors, so the focus round can prove it has its own.
  base::test::TestFuture<void> load_round_test_future;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()) + 1)
      .WillRepeatedly(
          ::testing::WithArg<3>([](MaybeGetOrderPatternsCallback callback) {
            auto mojom_order_patterns =
                mojom::OrderExtractionPatternsInfo::New();
            mojom_order_patterns->should_extract_id = true;
            std::move(callback).Run(std::move(mojom_order_patterns));
          }));
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kCreditCardFieldFocusWebpage).front(),
          /*id_extraction_campaign_ids=*/std::vector<std::string>(),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/true,
          /*id=*/std::optional<std::string>(std::nullopt),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce(
          base::test::RunOnceClosure(load_round_test_future.GetCallback()));
  NavigateToRelativeURL(kCreditCardFieldFocusWebpage,
                        /*has_user_gesture=*/true);
  EXPECT_TRUE(load_round_test_future.Wait());
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  GetAutofillManager()->WaitForFormsSeen();

  // Act & Assert: the focus-triggered round gets its own retry budget, not
  // the load-time round's exhausted one.
  base::test::TestFuture<void> focus_round_test_future;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(static_cast<int>(kOrderFetchMaxRetries.Get()) + 1)
      .WillRepeatedly(
          ::testing::WithArg<3>([](MaybeGetOrderPatternsCallback callback) {
            auto mojom_order_patterns =
                mojom::OrderExtractionPatternsInfo::New();
            mojom_order_patterns->should_extract_id = true;
            std::move(callback).Run(std::move(mojom_order_patterns));
          }));
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kCreditCardFieldFocusWebpage).front(),
          /*id_extraction_campaign_ids=*/std::vector<std::string>(),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/true,
          /*id=*/std::optional<std::string>(std::nullopt),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce(
          base::test::RunOnceClosure(focus_round_test_future.GetCallback()));
  content::SimulateMouseClickOrTapElementWithId(GetActiveWebContents(),
                                                kCreditCardFieldFocusElementId);
  EXPECT_TRUE(focus_round_test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperPinnedRetryDelayTest,
                       CancelsPendingRetryTimerOnNavigationToIneligiblePage) {
  // Arrange: defer the first page's response so its retry is confirmed
  // pending under full test control, not racing the real round trip.
  MaybeGetOrderPatternsCallback first_page_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce(::testing::WithArg<3>(
          [&first_page_callback](MaybeGetOrderPatternsCallback callback) {
            first_page_callback = std::move(callback);
          }));
  NavigateToRelativeURL(kMultiPageApplicationWebpage,
                        /*has_user_gesture=*/true);
  ASSERT_TRUE(first_page_callback);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Bound against the page's now-settled render frame, so the interception
  // covers whichever frame `FetchOrderCallback` would actually reach.
  test::MockOrderExtractor& order_extractor = BindMockOrderExtractor();

  // No order id found, so the first attempt schedules a retry.
  base::test::TestFuture<void> retry_scheduled_test_future;
  EXPECT_CALL(order_extractor, ExtractOrder)
      .WillOnce(::testing::WithArg<1>(
          [&retry_scheduled_test_future](
              mojom::OrderExtractor::ExtractOrderCallback callback) {
            std::move(callback).Run(mojom::ExtractedOrderInfo::New());
            retry_scheduled_test_future.SetValue();
          }));
  mojom::OrderExtractionPatternsInfoPtr mojom_order_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  mojom_order_patterns->should_extract_id = true;
  std::move(first_page_callback).Run(std::move(mojom_order_patterns));
  EXPECT_TRUE(retry_scheduled_test_future.Wait());

  // Queued after the mock's reply, so waiting on it confirms the retry is
  // scheduled before navigating away.
  base::test::TestFuture<void> mojo_reply_delivered_test_future;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, mojo_reply_delivered_test_future.GetCallback());
  EXPECT_TRUE(mojo_reply_delivered_test_future.Wait());
  ::testing::Mock::VerifyAndClearExpectations(&order_extractor);

  // Falls back to this for any later call, since gmock matches the most
  // recently declared expectation first, with no gap in between.
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns).Times(0);

  // Act: navigate to a page order extraction is never allowed for, while
  // the first page's retry timer is still pending.
  SimulateHttpStatusCodePage(net::HTTP_NOT_FOUND);

  // Assert: wait past the pinned delay so a cancelled retry would already
  // have fired; the MaybeGetOrderPatterns Times(0) expectation covers it.
  base::test::TestFuture<void> delay_elapsed_test_future;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, delay_elapsed_test_future.GetCallback(),
      base::Milliseconds(500));
  EXPECT_TRUE(delay_elapsed_test_future.Wait(
      base::RunLoop::Type::kNestableTasksAllowed));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    DoesNotNotifyOrderExtractionHasResolvedTwiceWhenCreditCardFieldFocusRetryStillHasNoUsablePatterns) {
  // Arrange
  MaybeGetOrderPatternsCallback load_time_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&load_time_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        load_time_callback = std::move(callback);
      });
  NavigateToRelativeURL(kCreditCardFieldFocusWebpage,
                        /*has_user_gesture=*/true);
  GetAutofillManager()->WaitForFormsSeen();
  ASSERT_TRUE(load_time_callback);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // The load-time attempt resolves with a requesting campaign whose patterns
  // are unusable; this notifies resolved once, immediately.
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kCreditCardFieldFocusWebpage).back(),
          /*id_extraction_campaign_ids=*/
          std::vector<std::string>({"a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"}),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/false,
          /*id=*/std::optional<std::string>(std::nullopt),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .Times(1);
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());

  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->should_extract_id = false;
  first_mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"};
  std::move(load_time_callback)
      .Run(std::move(first_mojom_order_extraction_patterns));
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Act & Assert
  // A credit card field focus retry finds the same campaign's patterns
  // still unusable; the earlier notify already resolved this page, so it
  // must not fire again.
  MaybeGetOrderPatternsCallback retry_callback;
  base::test::TestFuture<void> retry_requested_test_future;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&retry_callback, &retry_requested_test_future](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        retry_callback = std::move(callback);
        retry_requested_test_future.SetValue();
      });
  content::SimulateMouseClickOrTapElementWithId(GetActiveWebContents(),
                                                kCreditCardFieldFocusElementId);
  ASSERT_TRUE(retry_requested_test_future.Wait());
  ASSERT_TRUE(retry_callback);

  EXPECT_CALL(GetAdsServiceMock(), NotifyOrderExtractionHasResolved).Times(0);

  mojom::OrderExtractionPatternsInfoPtr retry_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  retry_mojom_order_extraction_patterns->should_extract_id = false;
  retry_mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"};
  std::move(retry_callback)
      .Run(std::move(retry_mojom_order_extraction_patterns));
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    NotifiesOrderExtractionHasResolvedAgainWhenANewlyEligibleCampaignHasNoUsablePatterns) {
  // Arrange
  MaybeGetOrderPatternsCallback load_time_callback;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&load_time_callback](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        load_time_callback = std::move(callback);
      });
  NavigateToRelativeURL(kCreditCardFieldFocusWebpage,
                        /*has_user_gesture=*/true);
  GetAutofillManager()->WaitForFormsSeen();
  ASSERT_TRUE(load_time_callback);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // The load-time attempt resolves with one requesting campaign whose
  // patterns are unusable; this notifies resolved once, immediately.
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kCreditCardFieldFocusWebpage).back(),
          /*id_extraction_campaign_ids=*/
          std::vector<std::string>({"a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"}),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/false,
          /*id=*/std::optional<std::string>(std::nullopt),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .Times(1);
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());

  mojom::OrderExtractionPatternsInfoPtr first_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  first_mojom_order_extraction_patterns->should_extract_id = false;
  first_mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e"};
  std::move(load_time_callback)
      .Run(std::move(first_mojom_order_extraction_patterns));
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Act & Assert
  // A credit card field focus retry finds a second, newly eligible campaign
  // also has no usable patterns; this page already resolved once, but the
  // newly eligible campaign must still be notified rather than folded into
  // the earlier, narrower resolution.
  MaybeGetOrderPatternsCallback retry_callback;
  base::test::TestFuture<void> retry_requested_test_future;
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .WillOnce([&retry_callback, &retry_requested_test_future](
                    /*tab_id=*/int32_t, /*url=*/const GURL&,
                    /*detected_language=*/std::optional<std::string>,
                    MaybeGetOrderPatternsCallback callback) {
        retry_callback = std::move(callback);
        retry_requested_test_future.SetValue();
      });
  content::SimulateMouseClickOrTapElementWithId(GetActiveWebContents(),
                                                kCreditCardFieldFocusElementId);
  ASSERT_TRUE(retry_requested_test_future.Wait());
  ASSERT_TRUE(retry_callback);

  base::test::TestFuture<void> second_notify_test_future;
  EXPECT_CALL(
      GetAdsServiceMock(),
      NotifyOrderExtractionHasResolved(
          TabId(),
          RedirectChainExpectation(kCreditCardFieldFocusWebpage).back(),
          /*id_extraction_campaign_ids=*/
          std::vector<std::string>({"a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e",
                                    "f1e2d3c4-5b6a-4978-8c7d-9e0f1a2b3c4d"}),
          /*value_extraction_campaign_ids=*/std::vector<std::string>(),
          /*id_requested=*/false,
          /*id=*/std::optional<std::string>(std::nullopt),
          /*value_requested=*/false,
          /*value=*/std::optional<std::string>(std::nullopt),
          /*currency=*/std::optional<std::string>(std::nullopt)))
      .WillOnce([&second_notify_test_future] {
        second_notify_test_future.SetValue();
      });

  mojom::OrderExtractionPatternsInfoPtr retry_mojom_order_extraction_patterns =
      mojom::OrderExtractionPatternsInfo::New();
  retry_mojom_order_extraction_patterns->should_extract_id = false;
  retry_mojom_order_extraction_patterns->id_extraction_campaign_ids = {
      "a9f33f29-7c1e-4b3f-9f0e-2e6a7b8c9d0e",
      "f1e2d3c4-5b6a-4978-8c7d-9e0f1a2b3c4d"};
  std::move(retry_callback)
      .Run(std::move(retry_mojom_order_extraction_patterns));
  EXPECT_TRUE(second_notify_test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(
    BraveAdsTabHelperTest,
    RetriggersOrderPatternsExtractionOnCreditCardFieldFocusAfterRestore) {
  // Arrange
  EXPECT_CALL(GetAdsServiceMock(), MaybeGetOrderPatterns)
      .Times(::testing::AnyNumber());
  NavigateToRelativeURL(kCreditCardFieldFocusWebpage,
                        /*has_user_gesture=*/true);
  ::testing::Mock::VerifyAndClearExpectations(&GetAdsServiceMock());

  // Must occur before the browser is closed.
  Profile* const profile = GetProfile();
  AdsServiceMock& ads_service_mock = GetAdsServiceMock();

  const ScopedKeepAlive scoped_keep_alive(KeepAliveOrigin::SESSION_RESTORE,
                                          KeepAliveRestartOption::DISABLED);
  const ScopedProfileKeepAlive scoped_profile_keep_alive(
      profile, ProfileKeepAliveOrigin::kSessionRestore);
  CloseBrowserSynchronously(browser());

  base::test::TestFuture<void> load_test_future;
  EXPECT_CALL(ads_service_mock, MaybeGetOrderPatterns)
      .WillOnce([&load_test_future] { load_test_future.SetValue(); });
  RestoreBrowser(profile);
  EXPECT_TRUE(WaitForActiveWebContentsToLoad());
  EXPECT_TRUE(load_test_future.Wait());
  ::testing::Mock::VerifyAndClearExpectations(&ads_service_mock);

  GetAutofillManager()->WaitForFormsSeen();

  // Unlike a plain navigation, restoring a browser does not clear paint holding
  // on its own, so the simulated click could otherwise be dropped.
  content::SimulateEndOfPaintHoldingOnPrimaryMainFrame(GetActiveWebContents());

  // Act & Assert: credit card field focus still triggers order extraction
  // after `was_restored_` is cleared, since `is_order_extraction_allowed_`
  // persists for the rest of the page's lifetime.
  base::test::TestFuture<void> focus_test_future;
  EXPECT_CALL(ads_service_mock, MaybeGetOrderPatterns)
      .WillOnce([&focus_test_future] { focus_test_future.SetValue(); });
  content::SimulateMouseClickOrTapElementWithId(GetActiveWebContents(),
                                                kCreditCardFieldFocusElementId);
  EXPECT_TRUE(focus_test_future.Wait());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       CreativeAdsServiceForRegularBrowser) {
  content::WebContents* const web_contents = GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  AdsTabHelper* const ads_tab_helper =
      AdsTabHelper::From(tabs::TabInterface::GetFromContents(web_contents));
  ASSERT_TRUE(ads_tab_helper);

  EXPECT_TRUE(ads_tab_helper->ads_service());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotCreativeAdsServiceForIncognitoBrowser) {
  BrowserWindowInterface* const browser = CreateIncognitoBrowser();

  content::WebContents* const web_contents =
      browser->GetActiveTabInterface()->GetContents();
  ASSERT_TRUE(web_contents);

  AdsTabHelper* const ads_tab_helper =
      AdsTabHelper::From(tabs::TabInterface::GetFromContents(web_contents));
  ASSERT_TRUE(ads_tab_helper);

  EXPECT_FALSE(ads_tab_helper->ads_service());
}

IN_PROC_BROWSER_TEST_F(BraveAdsTabHelperTest,
                       DoNotCreativeAdsServiceForGuestBrowser) {
  BrowserWindowInterface* const browser = CreateGuestBrowser();

  content::WebContents* const web_contents =
      browser->GetActiveTabInterface()->GetContents();
  ASSERT_TRUE(web_contents);

  AdsTabHelper* const ads_tab_helper =
      AdsTabHelper::From(tabs::TabInterface::GetFromContents(web_contents));
  ASSERT_TRUE(ads_tab_helper);

  EXPECT_FALSE(ads_tab_helper->ads_service());
}

}  // namespace brave_ads
