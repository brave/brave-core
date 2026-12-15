/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <memory>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/path_service.h"
#include "base/test/bind.h"
#include "base/test/mock_callback.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/threading/thread_restrictions.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/constants/brave_services_key.h"
#include "brave/components/translate/core/common/brave_translate_features.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "chrome/browser/translate/translate_test_utils.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/translate/translate_bubble_controller.h"
#include "chrome/browser/ui/views/translate/translate_bubble_view.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/infobar.h"
#include "components/language/core/browser/pref_names.h"
#include "components/on_device_translation/buildflags/buildflags.h"
#include "components/prefs/pref_service.h"
#include "components/translate/core/browser/translate_download_manager.h"
#include "components/translate/core/browser/translate_language_list.h"
#include "components/translate/core/browser/translate_manager.h"
#include "components/translate/core/browser/translate_script.h"
#include "components/translate/core/common/translate_util.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/network/public/cpp/network_switches.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "third_party/blink/public/common/features_generated.h"
#include "ui/base/l10n/l10n_util.h"

#if BUILDFLAG(ENABLE_ON_DEVICE_TRANSLATION)
#include "components/on_device_translation/service/test/test_util.h"
#endif

using ::testing::_;
using ::testing::MockFunction;
using ::testing::Return;

namespace translate {

namespace {
constexpr char kXhrPromiseTemplate[] = R"(
  new Promise((resolve) => {
    const xhr = new XMLHttpRequest();
    xhr.onload = () => resolve(xhr.%s);
    xhr.onerror = () => resolve(false);
    let url = '%s';
    if (%s && typeof api_key !== 'undefined') /* see kTestScript*/
      url += '&key=' + api_key;
    xhr.open('GET', url);
    xhr.send();
  })
)";
}  // namespace

class BraveTranslateBrowserTest : public InProcessBrowserTest {
 public:
  BraveTranslateBrowserTest()
      : https_server_(net::test_server::EmbeddedTestServer::TYPE_HTTPS) {
    scoped_feature_list_.InitWithFeaturesAndParameters(
        {{kUseBraveTranslateGo, {{kUpdateLanguageListParam.name, "false"}}}},
        {kBraveEnableAutoTranslate});
  }

  void SetUp() override {
    ASSERT_TRUE(https_server_.InitializeAndListen());
    InProcessBrowserTest::SetUp();
  }

  void SetUpOnMainThread() override {
    base::FilePath test_data_dir;
    CHECK(base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir));
    embedded_test_server()->ServeFilesFromDirectory(test_data_dir);
    CHECK(embedded_test_server()->Start());
    https_server_.RegisterRequestHandler(base::BindRepeating(
        &BraveTranslateBrowserTest::HandleRequest, base::Unretained(this)));
    https_server_.StartAcceptingConnections();

    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    ResetObserver();
  }

  void TearDownOnMainThread() override {
    language_determined_waiter_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);

    // Remap translate.brave.com requests to the https test server.
    const std::string host_port = https_server_.host_port_pair().ToString();
    command_line->AppendSwitchASCII(network::switches::kHostResolverRules,
                                    "MAP translate.brave.com:443 " + host_port +
                                        ", MAP translate.google.com:443 " +
                                        host_port);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
      const net::test_server::HttpRequest& request) {
    std::unique_ptr<net::test_server::BasicHttpResponse> http_response(
        new net::test_server::BasicHttpResponse);

    // We don't support CORS preflights on the backend.
    EXPECT_NE(request.method, net::test_server::METHOD_OPTIONS);

    EXPECT_FALSE(request.GetURL().DomainIs("translate.googleapis.com"))
        << "Found a request to google backend " << request.GetURL();

    if (request.GetURL().path() == "/translate") {
      EXPECT_NE(request.GetURL().query().find(
                    absl::StrFormat("&key=%s", BUILDFLAG(BRAVE_SERVICES_KEY))),
                std::string::npos)
          << "bad brave api key for request " << request.GetURL();
    }

    const auto response =
        backend_request_.Call(std::string(request.GetURL().path()));
    if (std::get<0>(response) == 0) {
      return nullptr;
    }

    http_response->set_code(std::get<0>(response));
    http_response->set_content_type(std::get<1>(response));
    http_response->set_content(std::get<2>(response));
    http_response->AddCustomHeader("Access-Control-Allow-Origin", "*");
    return std::move(http_response);
  }

  ChromeTranslateClient* GetChromeTranslateClient() {
    return ChromeTranslateClient::FromWebContents(
        browser()->tab_strip_model()->GetActiveWebContents());
  }

  TranslateManager* GetTranslateManager() {
    return GetChromeTranslateClient()->GetTranslateManager();
  }

  void ResetObserver() {
    language_determined_waiter_ = translate::CreateTranslateWaiter(
        browser()->tab_strip_model()->GetActiveWebContents(),
        TranslateWaiter::WaitEvent::kLanguageDetermined);
  }

  // The page script is bundled. Translation chunks are posted to our backend.
  void SetupTranslateBackendExpectations() {
    EXPECT_CALL(backend_request_, Call("/translate_a/t"))
        .WillRepeatedly(
            Return(std::make_tuple(net::HttpStatusCode::HTTP_OK,
                                   "application/json", "[\"translated\"]")));
  }

  // Waits until the active tab's source language is detected as
  // |expected_lang|. Designed to skip unwanted language-determination events
  // (e.g. the initial about:blank tab).
  void WaitUntilLanguageDetermined(const std::string& expected_lang) {
    while (GetChromeTranslateClient()->GetLanguageState().source_language() !=
           expected_lang) {
      language_determined_waiter_->Wait();
      ResetObserver();
    }
  }

  void WaitUntilPageTranslated() {
    translate::CreateTranslateWaiter(
        browser()->tab_strip_model()->GetActiveWebContents(),
        TranslateWaiter::WaitEvent::kPageTranslated)
        ->Wait();
  }

  content::EvalJsResult EvalTranslateJs(const std::string& script) {
    return content::EvalJs(browser()->tab_strip_model()->GetActiveWebContents(),
                           script, content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                           ISOLATED_WORLD_ID_TRANSLATE);
  }

  ::testing::AssertionResult HasNoBadFlagsInfobar() {
    auto* infobar_manager = infobars::ContentInfoBarManager::FromWebContents(
        browser()->tab_strip_model()->GetActiveWebContents());
    if (!infobar_manager) {
      return ::testing::AssertionFailure() << "!infobar_manager";
    }

    const auto it =
        std::ranges::find(infobar_manager->infobars(),
                          infobars::InfoBarDelegate::BAD_FLAGS_INFOBAR_DELEGATE,
                          &infobars::InfoBar::GetIdentifier);
    if (it != infobar_manager->infobars().cend()) {
      return ::testing::AssertionFailure() << "Bad flags infobar found.";
    }

    return ::testing::AssertionSuccess();
  }

  net::EmbeddedTestServer https_server_;
  MockFunction<std::tuple<net::HttpStatusCode, std::string, std::string>(
      std::string)>
      backend_request_;

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
  content::ContentMockCertVerifier mock_cert_verifier_;
  std::unique_ptr<TranslateWaiter> language_determined_waiter_;
  std::string script_;
};

IN_PROC_BROWSER_TEST_F(BraveTranslateBrowserTest, InternalTranslation) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/espanol_page.html")));
  WaitUntilLanguageDetermined("es");

  SetupTranslateBackendExpectations();

  auto* bubble = CHECK_DEREF(TranslateBubbleController::From(browser()))
                     .GetTranslateBubble();
  ASSERT_TRUE(bubble);

  // Check that the we see the translation bubble (not about the extension
  // installation).
  ASSERT_EQ(
      bubble->GetWindowTitle(),
      l10n_util::GetStringUTF16(IDS_TRANSLATE_BUBBLE_BEFORE_TRANSLATE_TITLE));

  // The bundled Mozilla script reports completion after it talks to
  // translate.brave.com/translate_a/t.
  GetTranslateManager()->TranslatePage("es", "en", true);
  WaitUntilPageTranslated();

  // Simulate a translate request to googleapis.com and check that the
  // redirections works well. Repeatedly: the page script may still translate.
  EXPECT_CALL(backend_request_, Call("/translate_a/t"))
      .WillRepeatedly(Return(std::make_tuple(
          net::HttpStatusCode::HTTP_OK, "application/json", "[\"This\"]")));
  EXPECT_EQ(
      "[\"This\"]",
      EvalTranslateJs(absl::StrFormat(
          kXhrPromiseTemplate, "response",
          "https://translate.googleapis.com/translate_a/t?query=something",
          "true")));

  // Check that we haven't tried to update the language lists.
  auto* language_list =
      TranslateDownloadManager::GetInstance()->language_list();
  language_list->RequestLanguageList();
  EXPECT_FALSE(language_list->HasOngoingLanguageListLoadingForTesting());

  // Check used urls.
  EXPECT_EQ(language_list->LanguageFetchURLForTesting().host(),
            "translate.brave.com");
  EXPECT_EQ(TranslateScript::GetTranslateScriptURL().host(),
            "translate.brave.com");

  // Check no bad flags infobar is shown (about the different translate
  // script/origin).
  EXPECT_TRUE(HasNoBadFlagsInfobar());

  // Chromium language list should be used by default.
  EXPECT_TRUE(TranslateDownloadManager::IsSupportedLanguage("ar"));
  EXPECT_TRUE(TranslateDownloadManager::IsSupportedLanguage("vi"));
}

IN_PROC_BROWSER_TEST_F(BraveTranslateBrowserTest, NoAutoTranslate) {
  // Set auto translate from es to en.
  GetChromeTranslateClient()
      ->GetTranslatePrefs()
      ->AddLanguagePairToAlwaysTranslateList("es", "en");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/espanol_page.html")));
  WaitUntilLanguageDetermined("es");

  auto* bubble = CHECK_DEREF(TranslateBubbleController::From(browser()))
                     .GetTranslateBubble();
  ASSERT_TRUE(bubble);

  // Check that the we see BEFORE translation bubble (not in-progress bubble).
  ASSERT_EQ(
      bubble->GetWindowTitle(),
      l10n_util::GetStringUTF16(IDS_TRANSLATE_BUBBLE_BEFORE_TRANSLATE_TITLE));
}

class BraveTranslateBrowserGoogleRedirectTest
    : public BraveTranslateBrowserTest {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    BraveTranslateBrowserTest::SetUpCommandLine(command_line);
    const std::string host_port = https_server_.host_port_pair().ToString();
    // Add translate.google.com redirection to the https test server.
    command_line->AppendSwitchASCII(network::switches::kHostResolverRules,
                                    "MAP translate.brave.com:443 " + host_port +
                                        ", MAP translate.google.com:443 " +
                                        host_port);
  }
};

IN_PROC_BROWSER_TEST_F(BraveTranslateBrowserGoogleRedirectTest,
                       JsRedirectionsSelectivity) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/espanol_page.html")));
  WaitUntilLanguageDetermined("es");

  SetupTranslateBackendExpectations();
  GetTranslateManager()->TranslatePage("es", "en", true);
  WaitUntilPageTranslated();

  static constexpr char kTestURL[] =
      "https://translate.google.com/something.svg";
  static constexpr char kTestSvg[] = R"(
    <svg xmlns="http://www.w3.org/2000/svg" width="300" height="300"></svg>
  )";

  EXPECT_CALL(backend_request_, Call("/something.svg"))
      .WillRepeatedly(Return(std::make_tuple(net::HttpStatusCode::HTTP_OK,
                                             "image/svg+xml", kTestSvg)));

  const auto do_xhr_and_get_final_url =
      absl::StrFormat(kXhrPromiseTemplate, "responseURL", kTestURL, "false");

  // Check that a page request is unaffected by the js redirections.
  EXPECT_EQ(kTestURL, content::EvalJs(
                          browser()->tab_strip_model()->GetActiveWebContents(),
                          do_xhr_and_get_final_url));

  // Check that the same page request from translate world will be redirected.
  EXPECT_EQ("https://translate.brave.com/something.svg",
            EvalTranslateJs(do_xhr_and_get_final_url));

  static constexpr char kLoadImageTemplate[] = R"(
    new Promise((resolve) => {
      let p = new Image();
      p.onload = () => resolve(true);
      p.onerror = () => resolve(false);
      p.src = '%s';
    });
  )";

  const auto load_image = absl::StrFormat(kLoadImageTemplate, kTestURL);

  // Check that the image is loaded in the main world correctly.
  EXPECT_EQ(true, content::EvalJs(
                      browser()->tab_strip_model()->GetActiveWebContents(),
                      load_image));
  ::testing::Mock::VerifyAndClearExpectations(&backend_request_);

  // Check that an image request will blocked by CSP in translate world (because
  // that are not held by js redirections).
  EXPECT_CALL(backend_request_, Call(_)).Times(0);
  EXPECT_EQ(false, EvalTranslateJs(load_image));
}

#if BUILDFLAG(ENABLE_ON_DEVICE_TRANSLATION)
// With a TranslateKit language pack, the bundled Mozilla script translates on
// device through the Translator API. Chromium's mock TranslateKit translates
// to the content of dict.dat followed by the input.
class BraveTranslateOnDeviceBrowserTest : public BraveTranslateBrowserTest {
 public:
  BraveTranslateOnDeviceBrowserTest() {
    feature_list_.InitAndEnableFeature(blink::features::kTranslationAPI);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    BraveTranslateBrowserTest::SetUpCommandLine(command_line);
    base::ScopedAllowBlockingForTesting allow_blocking;
    CHECK(packages_dir_.CreateUniqueTempDir());
    CHECK(base::WriteFile(packages_dir_.GetPath().AppendASCII("dict.dat"),
                          "es: "));
    command_line->AppendSwitchPath("translate-kit-binary-path",
                                   on_device_translation::GetMockLibraryPath());
    command_line->AppendSwitchASCII(
        "translate-kit-packages",
        "en,es," + packages_dir_.GetPath().AsUTF8Unsafe());
  }

 private:
  base::test::ScopedFeatureList feature_list_;
  base::ScopedTempDir packages_dir_;
};

IN_PROC_BROWSER_TEST_F(BraveTranslateOnDeviceBrowserTest, TranslateOnDevice) {
  // Chromium hides installed packs for other languages.
  browser()->GetProfile()->GetPrefs()->SetString(
      language::prefs::kAcceptLanguages, "en,es");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(),
      embedded_test_server()->GetURL("/translate/english_page.html")));
  WaitUntilLanguageDetermined("en");

  // Nothing goes to the translate backend.
  EXPECT_CALL(backend_request_, Call(_)).Times(0);
  GetTranslateManager()->TranslatePage("en", "es", true);
  WaitUntilPageTranslated();

  // The inline elements of a block go in one request and come back in place.
  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  const auto inner_html = [&](std::string_view id) {
    return content::EvalJs(
               web_contents,
               absl::StrFormat("document.getElementById('%s').innerHTML", id))
        .ExtractString();
  };
  EXPECT_TRUE(base::test::RunUntil([&] {
    return inner_html("link") ==
           "es: Click <a href=\"/simple.html\">here</a> to read more.";
  })) << inner_html("link");
  EXPECT_TRUE(inner_html("text").starts_with("es: No kidding!"))
      << inner_html("text");
  EXPECT_NE(inner_html("text").find("<b>sure</b>"), std::string::npos)
      << inner_html("text");
}
// A page like a Wikipedia article: links, nested inline elements, <br>,
// &nbsp; and references. Every block is translated on device, no marker
// shows up as text, and the inline elements stay.
IN_PROC_BROWSER_TEST_F(BraveTranslateOnDeviceBrowserTest,
                       TranslateArticleOnDevice) {
  browser()->GetProfile()->GetPrefs()->SetString(
      language::prefs::kAcceptLanguages, "en,es");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(),
      embedded_test_server()->GetURL("/translate/english_article.html")));
  WaitUntilLanguageDetermined("en");
  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  constexpr char kCountElements[] =
      "[...document.querySelectorAll('a[href], b, i, br, sup')]"
      ".map((e) => e.tagName).join()";
  const std::string elements =
      content::EvalJs(web_contents, kCountElements).ExtractString();

  EXPECT_CALL(backend_request_, Call(_)).Times(0);
  GetTranslateManager()->TranslatePage("en", "es", true);
  WaitUntilPageTranslated();

  // The mock prefixes each translated block with "es: ".
  constexpr char kAllTranslated[] =
      "['title', 'article', 'recent', 'projects'].every((id) =>"
      "  document.getElementById(id).textContent.trim().startsWith('es: ') ||"
      "  [...document.getElementById(id).children].every((li) =>"
      "    li.textContent.trim().startsWith('es: ')))";
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(web_contents, kAllTranslated).ExtractBool();
  })) << content::EvalJs(web_contents, "document.body.innerHTML");
  EXPECT_EQ(false, content::EvalJs(web_contents,
                                   "/[<>]/.test(document.body.innerText)"))
      << content::EvalJs(web_contents, "document.body.innerText");
  EXPECT_EQ(elements,
            content::EvalJs(web_contents, kCountElements).ExtractString());
  EXPECT_EQ("Brian Eaton",
            content::EvalJs(web_contents,
                            "document.querySelector('#article b a')"
                            ".textContent.replace('es: ', '').trim()"));
}

#endif  // BUILDFLAG(ENABLE_ON_DEVICE_TRANSLATION)

}  // namespace translate
