/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <memory>

#include "base/functional/callback.h"
#include "base/path_service.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_origin/buildflags/buildflags.h"
#include "brave/components/brave_search/browser/brave_search_fallback_host.h"
#include "brave/components/brave_search/browser/prefs.h"
#include "brave/components/brave_search/common/features.h"
#include "brave/components/brave_search_conversion/features.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/constants/pref_names.h"
#include "chrome/browser/extensions/extension_browsertest.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/search_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/network_session_configurator/common/network_switches.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/search_terms_data.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_rewards/core/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

using extensions::ExtensionBrowserTest;
using RequestExpectationsCallback =
    base::RepeatingCallback<void(const net::test_server::HttpRequest& request)>;

namespace {

constexpr char kEmbeddedTestServerDirectory[] = "brave-search";
constexpr char kAllowedDomain[] = "search.brave.com";
constexpr char kAllowedDomainDev[] = "search.brave.software";
constexpr char kNotAllowedDomain[] = "brave.com";
constexpr char kBraveSearchPath[] = "/bravesearch.html";
constexpr char kPageWithCookie[] = "/simple_page_with_cookie.html";
constexpr char kPageWithoutCookie[] = "/simple_page_without_cookie.html";
constexpr char kBackupSearchRedirectContent[] = R"(
<html>
<head>
<script>
window.location.href = '/real_search';
</script>
</head>
<body>
Will redirect
</body>
</html>
)";

constexpr char kBackupSearchContent[] =
    "<html><body>Actual results</body></html>";

constexpr char kScriptDefaultAPIExists[] =
    "!!(window.brave && window.brave.getCanSetDefaultSearchProvider)";
constexpr char kScriptDefaultAPIGetValue[] = R"(
  brave.getCanSetDefaultSearchProvider()
)";

#if BUILDFLAG(ENABLE_BRAVE_ADS)
constexpr char kSearchAdsHeader[] = "Brave-Search-Ads";
constexpr char kSearchAdsDisabledValue[] = "?0";
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

std::string GetChromeFetchBackupResultsAvailScript() {
  return absl::StrFormat(R"(
      new Promise(resolve => {
        setTimeout(function () {
          navigator.serviceWorker.addEventListener('message', msg => {
            if (msg.data && msg.data.result === 'INJECTED') {
              resolve(msg.data.response === '%s');
            } else if (msg.data && msg.data.result === 'FAILED') {
              resolve(false);
          }});
        }, 200)
      });
    )",
                         kBackupSearchContent);
}

std::string GetCookieFromJS(content::RenderFrameHost* frame) {
  return EvalJs(frame, "document.cookie;").ExtractString();
}

}  // namespace

class BraveSearchTest : public InProcessBrowserTest {
 public:
  BraveSearchTest() = default;

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    https_server_ = std::make_unique<net::EmbeddedTestServer>(
        net::test_server::EmbeddedTestServer::TYPE_HTTPS);
    https_server_->RegisterRequestHandler(base::BindRepeating(
        &BraveSearchTest::HandleRequest, base::Unretained(this)));

    base::FilePath test_data_dir;
    base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir);
    test_data_dir = test_data_dir.AppendASCII(kEmbeddedTestServerDirectory);
    https_server_->ServeFilesFromDirectory(test_data_dir);

    ASSERT_TRUE(https_server_->Start());
    GURL url = https_server()->GetURL("google.com", "/search");
    brave_search::BraveSearchFallbackHost::SetBackupProviderForTest(url);

    // Force default search engine to Google.
    // Some tests will fail if Brave is default.
    // Wait for the service to load first to ensure keyword lookup succeeds.
    auto* template_url_service =
        TemplateURLServiceFactory::GetForProfile(browser()->GetProfile());
    search_test_utils::WaitForTemplateURLServiceToLoad(template_url_service);
    TemplateURL* google = template_url_service->GetTemplateURLForKeyword(u":g");
    ASSERT_TRUE(google) << "Google search engine not found by keyword :g";
    template_url_service->SetUserSelectedDefaultSearchProvider(google);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
  }

  std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
      const net::test_server::HttpRequest& request) {
    if (request_expectations_callback_) {
      request_expectations_callback_.Run(request);
    }

    GURL url = request.GetURL();
    std::string_view path = url.path();

    if (path == "/" || path == "/sw.js" || path == kBraveSearchPath ||
        path == kPageWithCookie || path == kPageWithoutCookie ||
        path == "/search_provider_opensearch.xml") {
      return nullptr;
    }

    auto http_response =
        std::make_unique<net::test_server::BasicHttpResponse>();
    if (base::StrCat({url.path(), "?", url.query()}) ==
        "/search?q=test&start=10&hl=en&gl=us&safe=active") {
      auto cookie_header_it =
          request.headers.find(net::HttpRequestHeaders::kCookie);
      fallback_sets_cookie_ = cookie_header_it != request.headers.end();
      http_response->set_code(net::HTTP_OK);
      http_response->set_content_type("text/html");
      http_response->set_content(kBackupSearchRedirectContent);
      return http_response;
    }
    if (url.path() == "/real_search") {
      http_response->set_code(net::HTTP_OK);
      http_response->set_content_type("text/html");
      http_response->set_content(kBackupSearchContent);
      return http_response;
    }
    http_response->set_code(net::HTTP_NOT_FOUND);
    return http_response;
  }

  net::EmbeddedTestServer* https_server() { return https_server_.get(); }

  void SetRequestExpectationsCallback(RequestExpectationsCallback callback) {
    request_expectations_callback_ = std::move(callback);
  }

  bool GetFallbackSetsCookie() { return fallback_sets_cookie_; }

 protected:
  base::test::ScopedFeatureList feature_list_;

 private:
  RequestExpectationsCallback request_expectations_callback_;
  content::ContentMockCertVerifier mock_cert_verifier_;
  std::unique_ptr<net::EmbeddedTestServer> https_server_;
  bool fallback_sets_cookie_ = true;
};

class BraveSearchTestDisabled : public BraveSearchTest {
 public:
  BraveSearchTestDisabled() {
    feature_list_.InitAndDisableFeature(
        brave_search::features::kBraveSearchDefaultAPIFeature);
  }
};

class BraveSearchTestEnabled : public BraveSearchTest {
 public:
  BraveSearchTestEnabled() {
    feature_list_.InitAndEnableFeatureWithParameters(
        brave_search::features::kBraveSearchDefaultAPIFeature,
        {{brave_search::features::kBraveSearchDefaultAPIDailyLimitName, "3"},
         {brave_search::features::kBraveSearchDefaultAPITotalLimitName, "10"}});
  }
};

IN_PROC_BROWSER_TEST_F(BraveSearchTest, CheckForAFunction) {
  GURL url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);

  auto result_first =
      EvalJs(contents, GetChromeFetchBackupResultsAvailScript());
  EXPECT_EQ(base::Value(true), result_first);
}

IN_PROC_BROWSER_TEST_F(BraveSearchTest, CheckForAFunctionDev) {
  GURL url = https_server()->GetURL(kAllowedDomainDev, kBraveSearchPath);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);

  auto result_first =
      EvalJs(contents, GetChromeFetchBackupResultsAvailScript());
  EXPECT_EQ(base::Value(true), result_first);
}

IN_PROC_BROWSER_TEST_F(BraveSearchTest, CheckForAnUndefinedFunction) {
  GURL url = https_server()->GetURL(kNotAllowedDomain, kBraveSearchPath);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);

  auto result_first =
      EvalJs(contents, GetChromeFetchBackupResultsAvailScript());
  EXPECT_EQ(base::Value(false), result_first);
}

IN_PROC_BROWSER_TEST_F(BraveSearchTestEnabled, DefaultAPIVisibleKnownHost) {
  // Opensearch providers are only allowed in the root of a site,
  // See SearchEngineTabHelper::GenerateKeywordFromNavigationEntry.
  GURL url = https_server()->GetURL(kAllowedDomain, "/");
  auto* template_url_service =
      TemplateURLServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);
  EXPECT_EQ(url, contents->GetURL());
  EXPECT_EQ(true, content::EvalJs(contents, kScriptDefaultAPIExists));

  // Wait for a TemplateURL matching the allowed domain to exist and be eligible
  // to be made default. This ensures the opensearch XML has been fetched and
  // processed (or the built-in entry is ready) before calling the JS API.
  // We check in C++ to avoid calling getCanSetDefaultSearchProvider()
  // repeatedly, which has side effects (it records each call against a
  // rate limit, causing subsequent calls to return false).
  ASSERT_TRUE(base::test::RunUntil([&]() {
    for (const TemplateURL* t_url : template_url_service->GetTemplateURLs()) {
      if (t_url->url_ref().GetHost(SearchTermsData()) == kAllowedDomain &&
          template_url_service->CanMakeDefault(t_url)) {
        return true;
      }
    }
    return false;
  })) << "Timeout waiting for a TemplateURL for "
      << kAllowedDomain << " that can be made default";

  // Now call the JS API exactly once. The preconditions are met so this
  // should return true.
  EXPECT_EQ(true, content::EvalJs(contents, kScriptDefaultAPIGetValue));
}

IN_PROC_BROWSER_TEST_F(BraveSearchTestEnabled, DefaultAPIHiddenUnknownHost) {
  // Opensearch providers are only allowed in the root of a site,
  // See SearchEngineTabHelper::GenerateKeywordFromNavigationEntry.
  GURL url = https_server()->GetURL(kNotAllowedDomain, "/");
  search_test_utils::WaitForTemplateURLServiceToLoad(
      TemplateURLServiceFactory::GetForProfile(browser()->GetProfile()));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);
  EXPECT_EQ(url, contents->GetURL());
  EXPECT_EQ(false, content::EvalJs(contents, kScriptDefaultAPIExists));
}

IN_PROC_BROWSER_TEST_F(BraveSearchTestEnabled,
                       DISABLED_DefaultAPIFalseNoOpenSearch) {
  // Opensearch providers are only allowed in the root of a site,
  // See SearchEngineTabHelper::GenerateKeywordFromNavigationEntry.
  GURL url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  search_test_utils::WaitForTemplateURLServiceToLoad(
      TemplateURLServiceFactory::GetForProfile(browser()->GetProfile()));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);
  EXPECT_EQ(url, contents->GetURL());
  EXPECT_EQ(true, content::EvalJs(contents, kScriptDefaultAPIExists));
  EXPECT_EQ(false, content::EvalJs(contents, kScriptDefaultAPIGetValue));
}

IN_PROC_BROWSER_TEST_F(BraveSearchTestEnabled, DefaultAPIFalsePrivateWindow) {
  // Opensearch providers are only allowed in the root of a site,
  // See SearchEngineTabHelper::GenerateKeywordFromNavigationEntry.
  GURL url = https_server()->GetURL(kAllowedDomain, "/");
  BrowserWindowInterface* private_browser = CreateIncognitoBrowser(nullptr);
  search_test_utils::WaitForTemplateURLServiceToLoad(
      TemplateURLServiceFactory::GetForProfile(private_browser->GetProfile()));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(private_browser, url));
  content::WebContents* contents =
      private_browser->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);
  EXPECT_EQ(url, contents->GetURL());
  EXPECT_EQ(true, content::EvalJs(contents, kScriptDefaultAPIExists));
  EXPECT_EQ(false, content::EvalJs(contents, kScriptDefaultAPIGetValue));
}

IN_PROC_BROWSER_TEST_F(BraveSearchTestDisabled, DefaultAPIInvisibleKnownHost) {
  // Opensearch providers are only allowed in the root of a site,
  // See SearchEngineTabHelper::GenerateKeywordFromNavigationEntry.
  GURL url = https_server()->GetURL(kAllowedDomain, "/");
  search_test_utils::WaitForTemplateURLServiceToLoad(
      TemplateURLServiceFactory::GetForProfile(browser()->GetProfile()));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);
  EXPECT_EQ(url, contents->GetURL());
  EXPECT_EQ(false, content::EvalJs(contents, kScriptDefaultAPIExists));
}

// Promotion is disabled in origin build.
#if !BUILDFLAG(IS_BRAVE_ORIGIN_BRANDED)
class BraveSearchTestEnabledWithPromotion : public BraveSearchTest {
 public:
  BraveSearchTestEnabledWithPromotion() {
    feature_list_.InitWithFeaturesAndParameters(
        {{brave_search::features::kBraveSearchDefaultAPIFeature,
          {{brave_search::features::kBraveSearchDefaultAPIDailyLimitName, "3"},
           {brave_search::features::kBraveSearchDefaultAPITotalLimitName,
            "10"}}},
         {brave_search_conversion::features::kNTP, {}}},
        {});
  }
};

IN_PROC_BROWSER_TEST_F(BraveSearchTestEnabledWithPromotion,
                       DefaultAPICanAlwaysSetDefaultWithMakeDefaultQuery) {
  auto* profile = browser()->GetProfile();
  auto* prefs = profile->GetPrefs();
  auto* template_url_service =
      TemplateURLServiceFactory::GetForProfile(profile);
  search_test_utils::WaitForTemplateURLServiceToLoad(template_url_service);

  // Exhaust the total ask limit so getCanSetDefaultSearchProvider() only
  // returns true if the browser process sets `can_always_set_default_`.
  const int max_total_limit =
      brave_search::features::kBraveSearchDefaultAPITotalLimit.Get();
  prefs->SetInteger(brave_search::prefs::kTotalAsked, max_total_limit);

  GURL url = https_server()->GetURL(kAllowedDomain, "/?action=makeDefault");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);
  EXPECT_EQ(url, contents->GetLastCommittedURL());
  EXPECT_EQ(true, content::EvalJs(contents, kScriptDefaultAPIExists));

  ASSERT_TRUE(base::test::RunUntil([&]() {
    return std::ranges::any_of(
        template_url_service->GetTemplateURLs(), [&](const TemplateURL* t_url) {
          return t_url->url_ref().GetHost(SearchTermsData()) ==
                     kAllowedDomain &&
                 template_url_service->CanMakeDefault(t_url);
        });
  })) << "Timeout waiting for a TemplateURL for "
      << kAllowedDomain << " that can be made default";

  EXPECT_EQ(true, content::EvalJs(contents, kScriptDefaultAPIGetValue));
}

#endif  // !BUILDFLAG(IS_BRAVE_ORIGIN_BRANDED)

#if BUILDFLAG(ENABLE_BRAVE_ADS)
IN_PROC_BROWSER_TEST_F(BraveSearchTest,
                       SearchAdsHeaderWhenRewardsEnabledAndConnected) {
  base::RunLoop run_loop;
  SetRequestExpectationsCallback(base::BindRepeating(
      [](base::OnceClosure loop_closure,
         const net::test_server::HttpRequest& request) {
        const GURL url = request.GetURL();
        EXPECT_TRUE(request.headers.contains(kSearchAdsHeader));
        EXPECT_EQ(kSearchAdsDisabledValue,
                  request.headers.at(kSearchAdsHeader));
        if (request.GetURL().path() == kBraveSearchPath) {
          std::move(loop_closure).Run();
        }
      },
      run_loop.QuitClosure()));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs->SetString(brave_rewards::prefs::kExternalWalletType, "connected");

  const GURL url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveSearchTest, SearchAdsHeaderWhenRewardsDisabled) {
  base::RunLoop run_loop;
  SetRequestExpectationsCallback(base::BindRepeating(
      [](base::OnceClosure loop_closure,
         const net::test_server::HttpRequest& request) {
        const GURL url = request.GetURL();
        EXPECT_FALSE(request.headers.contains(kSearchAdsHeader));
        if (request.GetURL().path() == kBraveSearchPath) {
          std::move(loop_closure).Run();
        }
      },
      run_loop.QuitClosure()));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(brave_rewards::prefs::kEnabled, false);

  const GURL url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveSearchTest, SearchAdsHeaderForNotAllowedDomain) {
  base::RunLoop run_loop;
  SetRequestExpectationsCallback(base::BindRepeating(
      [](base::OnceClosure loop_closure,
         const net::test_server::HttpRequest& request) {
        const GURL url = request.GetURL();
        EXPECT_FALSE(request.headers.contains(kSearchAdsHeader));
        if (request.GetURL().path() == kBraveSearchPath) {
          std::move(loop_closure).Run();
        }
      },
      run_loop.QuitClosure()));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs->SetString(brave_rewards::prefs::kExternalWalletType, "connected");

  const GURL url = https_server()->GetURL(kNotAllowedDomain, kBraveSearchPath);
  EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveSearchTest, SearchAdsHeaderForFetchRequest) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs->SetString(brave_rewards::prefs::kExternalWalletType, "connected");

  GURL url = https_server()->GetURL(kAllowedDomain, "/");
  EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  base::RunLoop run_loop;
  SetRequestExpectationsCallback(base::BindRepeating(
      [](base::OnceClosure loop_closure,
         const net::test_server::HttpRequest& request) {
        EXPECT_TRUE(request.headers.contains(kSearchAdsHeader));
        EXPECT_EQ(kSearchAdsDisabledValue,
                  request.headers.at(kSearchAdsHeader));
        if (request.GetURL().path() == kBraveSearchPath) {
          std::move(loop_closure).Run();
        }
      },
      run_loop.QuitClosure()));

  url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  const std::string fetch_request = base::StrCat({"fetch('", url.spec(), "')"});

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(web_contents, fetch_request));

  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveSearchTest, FetchRequestForNonBraveSearchTab) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(brave_rewards::prefs::kEnabled, true);
  prefs->SetString(brave_rewards::prefs::kExternalWalletType, "connected");

  GURL url = https_server()->GetURL(kNotAllowedDomain, "/");
  EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  base::RunLoop run_loop;
  SetRequestExpectationsCallback(base::BindRepeating(
      [](base::OnceClosure loop_closure,
         const net::test_server::HttpRequest& request) {
        EXPECT_FALSE(request.headers.contains(kSearchAdsHeader));
        if (request.GetURL().path() == kBraveSearchPath) {
          std::move(loop_closure).Run();
        }
      },
      run_loop.QuitClosure()));

  url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  const std::string fetch_request =
      std::string("fetch('") + url.spec() + "', {mode: 'no-cors'})";

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(web_contents, fetch_request));

  run_loop.Run();
}

IN_PROC_BROWSER_TEST_F(BraveSearchTest, SearchAdsHeaderForIncognitoBrowser) {
  base::RunLoop run_loop;
  SetRequestExpectationsCallback(base::BindRepeating(
      [](base::OnceClosure loop_closure,
         const net::test_server::HttpRequest& request) {
        EXPECT_FALSE(request.headers.contains(kSearchAdsHeader));
        if (request.GetURL().path() == kBraveSearchPath) {
          std::move(loop_closure).Run();
        }
      },
      run_loop.QuitClosure()));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(brave_rewards::prefs::kEnabled, false);
  prefs->SetString(brave_rewards::prefs::kExternalWalletType, "connected");

  const GURL url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  OpenURLOffTheRecord(browser()->GetProfile(), url);

  run_loop.Run();
}
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

IN_PROC_BROWSER_TEST_F(BraveSearchTest, CheckNoCookieForFallback) {
  // Sets cookie for the search backup provider domain
  GURL url_cookie = https_server()->GetURL("a.com", kPageWithCookie);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url_cookie));
  content::WebContents* contents_cookie =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents_cookie);
  EXPECT_EQ("test_cookie=test",
            GetCookieFromJS(contents_cookie->GetPrimaryMainFrame()));

  // Checks that the search backup provider domain has the cookie
  GURL url_no_cookie = https_server()->GetURL("a.com", kPageWithoutCookie);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url_no_cookie));
  content::WebContents* contents_no_cookie =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents_no_cookie);
  EXPECT_EQ("test_cookie=test",
            GetCookieFromJS(contents_no_cookie->GetPrimaryMainFrame()));

  // Triggers search fallback for allowed domain and save whether it has cookie
  // from HttpResponse
  GURL url = https_server()->GetURL(kAllowedDomain, kBraveSearchPath);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(contents);

  // Wait for the search fallback been executed
  auto result_first =
      EvalJs(contents, GetChromeFetchBackupResultsAvailScript());
  EXPECT_EQ(base::Value(true), result_first);

  // Check if the search fallback call has any cookie
  ASSERT_FALSE(GetFallbackSetsCookie());
}
