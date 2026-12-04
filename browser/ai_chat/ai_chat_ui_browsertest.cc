/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <optional>
#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/path_service.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/ai_chat/ai_chat_browsertest_util.h"
#include "brave/browser/ai_chat/ai_chat_service_factory.h"
#include "brave/components/ai_chat/content/browser/ai_chat_tab_helper.h"
#include "brave/components/ai_chat/content/browser/associated_web_contents_content.h"
#include "brave/components/ai_chat/core/browser/constants.h"
#include "brave/components/ai_chat/core/browser/model_service.h"
#include "brave/components/ai_chat/core/browser/types.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/text_recognition/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/pdf/pdf_extension_test_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "chrome/browser/ui/views/side_panel/side_panel_web_ui_view.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/network/public/cpp/network_switches.h"
#include "services/screen_ai/buildflags/buildflags.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/compositor/compositor_switches.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_SCREEN_AI_BROWSERTESTS)
#include "chrome/browser/screen_ai/screen_ai_install_state.h"
#include "services/screen_ai/public/cpp/utilities.h"
#include "ui/accessibility/accessibility_features.h"
#include "ui/accessibility/ax_features.mojom-features.h"
#endif

namespace {

constexpr char kEmbeddedTestServerDirectory[] = "leo";

std::unique_ptr<net::test_server::HttpResponse> HandleSearchQuerySummaryRequest(
    const net::test_server::HttpRequest& request) {
  const GURL url = request.GetURL();
  if (url.path() != "/api/chatllm/raw_data") {
    return nullptr;
  }

  auto query = url.query();
  if (query == "key=%7Btest_key%7D") {
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_code(net::HTTP_OK);
    response->set_content_type("application/json");
    response->set_content(
        R"({"conversation": [{"query": "test query",
                                "answer": [{"text": "test summary"}]}]})");
    return response;
  } else if (query == "key=multi") {
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_code(net::HTTP_OK);
    response->set_content_type("application/json");
    response->set_content(
        R"({"conversation": [{"query": "test query",
                                "answer": [{"text": "test summary"}]},
                              {"query": "test query 2",
                                "answer": [{"text": "test summary 2"}]}]})");
    return response;
  }

  return nullptr;
}

}  // namespace

class AIChatUIBrowserTest : public InProcessBrowserTest {
 public:
  AIChatUIBrowserTest() : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");
    content::SetupCrossSiteRedirector(&https_server_);

    base::FilePath test_data_dir;
    test_data_dir = base::PathService::CheckedGet(brave::DIR_TEST_DATA);
    test_data_dir = test_data_dir.AppendASCII(kEmbeddedTestServerDirectory);
    https_server_.ServeFilesFromDirectory(test_data_dir);
    https_server_.RegisterRequestHandler(
        base::BindRepeating(&HandleSearchQuerySummaryRequest));
    https_server_.StartAcceptingConnections();

    // Set a smaller window size so we can have test data with more pages.
    BrowserWindow::FromBrowser(browser())->SetContentsSize(gfx::Size(800, 600));

    chat_tab_helper_ = ai_chat::AIChatTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
    ASSERT_TRUE(chat_tab_helper_);
    ai_chat::SetUserOptedIn(prefs(), true);
    OpenAIChatSidePanel();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);

    ASSERT_TRUE(https_server_.InitializeAndListen());
    // Add a host resolver rule to map all outgoing requests to the test server.
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        "MAP * " + https_server_.host_port_pair().ToString() +
            ",EXCLUDE localhost");

#if BUILDFLAG(ENABLE_TEXT_RECOGNITION)
    command_line->AppendSwitch(::switches::kEnablePixelOutputInTests);
#endif
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  content::WebContents* GetActiveWebContents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  void NavigateURL(const GURL& url, bool wait_for_loaded = true) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    if (wait_for_loaded) {
      ASSERT_TRUE(WaitForLoadStop(GetActiveWebContents()));
    }
  }

  void OpenAIChatSidePanel() {
    auto* side_panel_ui = SidePanelUI::From(browser());
    side_panel_ui->Show(SidePanelEntryId::kChatUI);
    auto* side_panel_web_contents = GetSidePanelWebContents();
    ASSERT_TRUE(side_panel_web_contents);
    content::WaitForLoadStop(side_panel_web_contents);
  }

  // Returns the `WebContents` backing whichever side panel entry is
  // currently attached to the window, or null if the side panel isn't
  // showing one (e.g. the entry is cached but not the active one).
  content::WebContents* GetSidePanelWebContents() {
    auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
    auto* side_panel = browser_view->side_panel();
    auto* view =
        side_panel->GetViewByID(SidePanelWebUIView::kSidePanelWebViewId);
    if (!view) {
      return nullptr;
    }
    return static_cast<views::WebView*>(view)->web_contents();
  }

  ai_chat::ModelService* GetModelService() {
    return ai_chat::GetModelServiceForBrowserTest(browser());
  }

  void FetchPageContent(const base::Location& location,
                        std::string_view expected_text) {
    SCOPED_TRACE(testing::Message() << location.ToString());
    base::test::TestFuture<ai_chat::PageContent> future;
    chat_tab_helper_->web_contents_content().GetContent(future.GetCallback());
    const ai_chat::PageContent content = future.Take();
    EXPECT_EQ(content.content_type, ai_chat::mojom::ContentType::PageContent);
    EXPECT_EQ(content.content, expected_text);
  }

  void FetchSearchQuerySummary(
      const base::Location& location,
      const std::optional<std::vector<ai_chat::SearchQuerySummary>>&
          expected_search_query_summary) {
    SCOPED_TRACE(testing::Message() << location.ToString());

    base::test::TestFuture<
        std::optional<std::vector<ai_chat::SearchQuerySummary>>>
        future;
    chat_tab_helper_->web_contents_content().GetStagedEntriesFromContent(
        future.GetCallback<
            const std::optional<std::vector<ai_chat::SearchQuerySummary>>&>());
    EXPECT_EQ(future.Take(), expected_search_query_summary);
  }

  bool HasPendingGetContentRequest() {
    return !!chat_tab_helper_->web_contents_content()
                 .pending_get_page_content_callback_;
  }

  std::optional<std::vector<ai_chat::mojom::UploadedFilePtr>>
  GetScreenshotsSync() {
    base::test::TestFuture<
        std::optional<std::vector<ai_chat::mojom::UploadedFilePtr>>>
        future;
    chat_tab_helper_->web_contents_content().GetScreenshots(
        future.GetCallback());
    return future.Take();
  }

 protected:
  net::test_server::EmbeddedTestServer https_server_;
  raw_ptr<ai_chat::AIChatTabHelper, DanglingUntriaged> chat_tab_helper_ =
      nullptr;

 private:
  content::ContentMockCertVerifier mock_cert_verifier_;
};

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest, PrintPreviewDisabled) {
  prefs()->SetBoolean(prefs::kPrintPreviewDisabled, true);

  NavigateURL(https_server_.GetURL("docs.google.com", "/long_canvas.html"),
              false);
  FetchPageContent(FROM_HERE, "");
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest, FetchSearchQuerySummary_NoMetaTag) {
  // Test when meta tag is not present, should return null result.
  NavigateURL(https_server_.GetURL("search.brave.com", "/search?q=query"));
  FetchSearchQuerySummary(FROM_HERE, std::nullopt);
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest, FetchPageContentPDF) {
  constexpr char kExpectedText[] = "This is the way\nI have spoken";
  NavigateURL(https_server_.GetURL("a.com", "/dummy.pdf"));
  ASSERT_TRUE(
      pdf_extension_test_util::EnsurePDFHasLoaded(GetActiveWebContents()));
  FetchPageContent(FROM_HERE, kExpectedText);

  NavigateURL(https_server_.GetURL("a.com", "/empty_pdf.pdf"));
  ASSERT_TRUE(
      pdf_extension_test_util::EnsurePDFHasLoaded(GetActiveWebContents()));
  FetchPageContent(FROM_HERE, "");

  // Test pdf tab loaded in background.
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), https_server_.GetURL("a.com", "/dummy.pdf"),
      ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ASSERT_EQ(2, browser()->tab_strip_model()->count());

  browser()->tab_strip_model()->ActivateTabAt(1);
  EXPECT_EQ(1, browser()->tab_strip_model()->active_index());
  ASSERT_TRUE(
      pdf_extension_test_util::EnsurePDFHasLoaded(GetActiveWebContents()));
  // It needs update because it was created for tab 0 at setup
  chat_tab_helper_ = ai_chat::AIChatTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(chat_tab_helper_);
  FetchPageContent(FROM_HERE, kExpectedText);
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest,
                       FetchSearchQuerySummary_NotBraveSearchSERP) {
  // Test non-brave search SERP URL, should return null result.
  NavigateURL(https_server_.GetURL("brave.com", "/search?q=query"));
  ASSERT_TRUE(content::ExecJs(GetActiveWebContents()->GetPrimaryMainFrame(),
                              "var meta = document.createElement('meta');"
                              "meta.name = 'summarizer-key';"
                              "meta.content = '{test_key}';"
                              "document.head.appendChild(meta);"));
  FetchSearchQuerySummary(FROM_HERE, std::nullopt);
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest,
                       FetchSearchQuerySummary_EmptyMetaTag) {
  // Test empty summarizer-key meta tag, should return null result.
  NavigateURL(https_server_.GetURL("search.brave.com", "/search?q=query"));
  ASSERT_TRUE(content::ExecJs(GetActiveWebContents()->GetPrimaryMainFrame(),
                              "var meta = document.createElement('meta');"
                              "meta.name = 'summarizer-key';"
                              "meta.content = '';"
                              "document.head.appendChild(meta);"));
  FetchSearchQuerySummary(FROM_HERE, std::nullopt);
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest,
                       FetchSearchQuerySummary_DynamicMetaTag_SingleQuery) {
  // Test when summarizer-key meta tag is dynamically inserted, should return
  // the search query summary from the mock response.
  NavigateURL(https_server_.GetURL("search.brave.com", "/search?q=query"));
  ASSERT_TRUE(content::ExecJs(GetActiveWebContents()->GetPrimaryMainFrame(),
                              "var meta = document.createElement('meta');"
                              "meta.name = 'summarizer-key';"
                              "meta.content = '{test_key}';"
                              "document.head.appendChild(meta);"));
  FetchSearchQuerySummary(FROM_HERE, std::vector<ai_chat::SearchQuerySummary>(
                                         {{"test query", "test summary"}}));

  ASSERT_TRUE(content::ExecJs(GetActiveWebContents()->GetPrimaryMainFrame(),
                              "document.querySelector('meta[name=summarizer-"
                              "key').content = 'multi';"));
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest,
                       FetchSearchQuerySummary_DynamicMetaTag_MultiQuery) {
  // Test when summarizer-key meta tag is dynamically inserted, should return
  // the search query summary from the mock response.
  NavigateURL(https_server_.GetURL("search.brave.com", "/search?q=query"));
  ASSERT_TRUE(content::ExecJs(GetActiveWebContents()->GetPrimaryMainFrame(),
                              "var meta = document.createElement('meta');"
                              "meta.name = 'summarizer-key';"
                              "meta.content = 'multi';"
                              "document.head.appendChild(meta);"));

  FetchSearchQuerySummary(FROM_HERE, std::vector<ai_chat::SearchQuerySummary>(
                                         {{"test query", "test summary"},
                                          {"test query 2", "test summary 2"}}));
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest, PdfScreenshot) {
  NavigateURL(https_server_.GetURL("a.com", "/text_in_image.pdf"));
  ASSERT_TRUE(
      pdf_extension_test_util::EnsurePDFHasLoaded(GetActiveWebContents()));

  auto result = GetScreenshotsSync();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->size(), 4u);
  EXPECT_TRUE(std::ranges::any_of(
      result.value(), [](const auto& entry) { return !entry->data.empty(); }));
}

IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest, WebContentsShouldBeFocused) {
  auto* side_panel_ui = SidePanelUI::From(browser());
  side_panel_ui->Show(SidePanelEntryId::kChatUI);
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* side_panel = browser_view->side_panel();
  auto* ai_chat_side_panel = static_cast<views::WebView*>(
      side_panel->GetViewByID(SidePanelWebUIView::kSidePanelWebViewId));
  ASSERT_TRUE(ai_chat_side_panel);

  auto* side_panel_web_contents = ai_chat_side_panel->web_contents();
  ASSERT_TRUE(side_panel_web_contents);

  const auto has_focus = content::EvalJs(
      side_panel_web_contents->GetPrimaryMainFrame(), "document.hasFocus()");
  EXPECT_TRUE(has_focus.ExtractBool());
}

// `SetUpOnMainThread()` already opened the AI Chat side panel; its
// `WebContentsObserver` helper should have told `ModelService` it's visible.
IN_PROC_BROWSER_TEST_F(AIChatUIBrowserTest,
                       SidePanelVisibleIncrementsRemoteModelsSurfaceCount) {
  auto* model_service = GetModelService();
  ASSERT_TRUE(model_service);

  ASSERT_TRUE(base::test::RunUntil([&] {
    return model_service->GetRemoteModelsVisibleSurfaceCountForTesting() == 1u;
  }));
}

// Switching the side panel to a different entry caches the AI Chat
// `WebContents` alive rather than destroying it
// (`SidePanelEntry::CacheView()`), so `~AIChatUI()` doesn't run and can't be
// relied on to signal "no longer visible" -- only `OnVisibilityChanged()`
// does. This is the scenario Phase 3's visibility-based (not
// construction/destruction-based) design exists for.
IN_PROC_BROWSER_TEST_F(
    AIChatUIBrowserTest,
    SwitchingSidePanelEntryHidesSurfaceWithoutDestroyingWebContents) {
  auto* model_service = GetModelService();
  ASSERT_TRUE(model_service);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return model_service->GetRemoteModelsVisibleSurfaceCountForTesting() == 1u;
  }));

  content::WebContents* ai_chat_web_contents = GetSidePanelWebContents();
  ASSERT_TRUE(ai_chat_web_contents);

  auto* side_panel_ui = SidePanelUI::From(browser());
  // The outgoing entry stays attached, and its WebContents stays visible,
  // until the incoming entry's content proxy is ready. Bookmarks does not
  // become ready on the Mac bot before this wait times out.
  side_panel_ui->SetNoDelaysForTesting(true);
  side_panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return model_service->GetRemoteModelsVisibleSurfaceCountForTesting() == 0u;
  }));

  // Still alive and still backed by the same AIChatUI: calling into it below
  // doesn't crash, and it reports itself as hidden rather than gone.
  EXPECT_TRUE(ai_chat_web_contents->GetWebUI());
  EXPECT_EQ(ai_chat_web_contents->GetVisibility(), content::Visibility::HIDDEN);

  // Switching back re-shows the cached `WebContents` -- it is not
  // reconstructed -- and the surface count goes back up.
  side_panel_ui->Show(SidePanelEntryId::kChatUI);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return model_service->GetRemoteModelsVisibleSurfaceCountForTesting() == 1u;
  }));
  EXPECT_EQ(GetSidePanelWebContents(), ai_chat_web_contents);
}

#if BUILDFLAG(ENABLE_SCREEN_AI_BROWSERTESTS) && !BUILDFLAG(USE_FAKE_SCREEN_AI)

// Tests PDF OCR extraction for image-only PDFs via screen_ai searchify.
// Uses PDFDocumentHelper::GetPageText() which returns OCR'd text after
// searchify processes the PDF pages.
class AIChatPDFOCRBrowserTest : public InProcessBrowserTest {
 public:
  AIChatPDFOCRBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {
    feature_list_.InitWithFeatures({::features::kScreenAITestMode,
                                    ax::mojom::features::kScreenAIOCREnabled},
                                   {});
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    screen_ai::ScreenAIInstallState::GetInstance()->SetComponentFolder(
        screen_ai::GetComponentBinaryPathForTests().DirName());

    base::FilePath test_data_dir =
        base::PathService::CheckedGet(brave::DIR_TEST_DATA);
    https_server_.ServeFilesFromDirectory(
        test_data_dir.AppendASCII(kEmbeddedTestServerDirectory));
    https_server_.StartAcceptingConnections();

    // Serve upstream test data (e.g., pdf/accessibility/*.pdf)
    embedded_test_server()->ServeFilesFromSourceDirectory("chrome/test/data");
    ASSERT_TRUE(embedded_test_server()->Start());

    chat_tab_helper_ = ai_chat::AIChatTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
    ASSERT_TRUE(chat_tab_helper_);
    ai_chat::SetUserOptedIn(prefs(), true);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    ASSERT_TRUE(https_server_.InitializeAndListen());
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  content::WebContents* GetActiveWebContents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  void NavigateURL(const GURL& url) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    ASSERT_TRUE(WaitForLoadStop(GetActiveWebContents()));
  }

  void TearDownOnMainThread() override {
    weak_ptr_factory_.InvalidateWeakPtrs();
    chat_tab_helper_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

  // Polls GetContent() until `expected_text` is returned (OCR may be slow).
  // Uses async callbacks delivered by RunUntil's message loop to avoid
  // nested RunLoop DCHECKs.
  void FetchPageContentWaitForOCR(const base::Location& location,
                                  std::string_view expected_text) {
    SCOPED_TRACE(testing::Message() << location.ToString());
    ASSERT_TRUE(
        pdf_extension_test_util::EnsurePDFHasLoaded(GetActiveWebContents()));

    // Drop state left over from an earlier call. Without this, a reply to a
    // fetch that already timed out could land in the middle of this one,
    // clearing `fetch_in_flight_` and reporting stale content as this call's
    // result.
    weak_ptr_factory_.InvalidateWeakPtrs();
    page_content_.reset();

    FetchPageContent();
    ASSERT_TRUE(base::test::RunUntil([&]() {
      if (fetch_in_flight_) {
        return false;
      }
      if (page_content_ == expected_text) {
        return true;
      }
      // OCR may not be done for all pages yet, retry.
      FetchPageContent();
      return false;
    })) << "Timed out waiting for OCR text, last page content: "
        << page_content_.value_or("<none>");
  }

 protected:
  base::test::ScopedFeatureList feature_list_;
  net::test_server::EmbeddedTestServer https_server_;
  raw_ptr<ai_chat::AIChatTabHelper> chat_tab_helper_ = nullptr;

 private:
  // Starts a GetContent() fetch. The reply is bound weakly, so a reply to a
  // fetch this helper already abandoned is dropped instead of clearing
  // `fetch_in_flight_` and reporting stale content.
  void FetchPageContent() {
    fetch_in_flight_ = true;
    chat_tab_helper_->web_contents_content().GetContent(
        base::BindOnce(&AIChatPDFOCRBrowserTest::OnPageContent,
                       weak_ptr_factory_.GetWeakPtr()));
  }

  void OnPageContent(ai_chat::PageContent content) {
    page_content_.emplace(std::move(content.content));
    fetch_in_flight_ = false;
  }

  content::ContentMockCertVerifier mock_cert_verifier_;

  // Whether a GetContent() reply is still outstanding. Tracked separately from
  // `page_content_` so that the last content stays available for the timeout
  // message instead of being cleared by the retry that precedes it.
  bool fetch_in_flight_ = false;

  // Content of the last completed GetContent() call, unset until the first one
  // completes.
  std::optional<std::string> page_content_;

  base::WeakPtrFactory<AIChatPDFOCRBrowserTest> weak_ptr_factory_{this};
};

// Disabled on Mac due to upstream searchify issue (crbug.com/406839385).
#if BUILDFLAG(IS_MAC)
#define MAYBE_SinglePageImagePDF DISABLED_SinglePageImagePDF
#else
#define MAYBE_SinglePageImagePDF SinglePageImagePDF
#endif
IN_PROC_BROWSER_TEST_F(AIChatPDFOCRBrowserTest, MAYBE_SinglePageImagePDF) {
  NavigateURL(embedded_test_server()->GetURL(
      "/pdf/accessibility/hello-world-in-image.pdf"));
  FetchPageContentWaitForOCR(FROM_HERE, "Hello, world!");
}

// Disabled on Mac due to upstream searchify issue (crbug.com/406839385).
#if BUILDFLAG(IS_MAC)
#define MAYBE_MultiPageImagePDF DISABLED_MultiPageImagePDF
#else
#define MAYBE_MultiPageImagePDF MultiPageImagePDF
#endif
IN_PROC_BROWSER_TEST_F(AIChatPDFOCRBrowserTest, MAYBE_MultiPageImagePDF) {
  NavigateURL(embedded_test_server()->GetURL(
      "/pdf/accessibility/inaccessible-text-in-three-page.pdf"));
  FetchPageContentWaitForOCR(FROM_HERE,
                             "Hello, world!\n"
                             "Paragraph 1 on Page 2Paragraph 2 on Page 2\n"
                             "Paragraph 1 on Page 3Paragraph 2 on Page 3");
}

// Disabled on Mac due to upstream searchify issue (crbug.com/406839385).
#if BUILDFLAG(IS_MAC)
#define MAYBE_SinglePageImagePDFWithBlank DISABLED_SinglePageImagePDFWithBlank
#else
#define MAYBE_SinglePageImagePDFWithBlank SinglePageImagePDFWithBlank
#endif
IN_PROC_BROWSER_TEST_F(AIChatPDFOCRBrowserTest,
                       MAYBE_SinglePageImagePDFWithBlank) {
  NavigateURL(
      https_server_.GetURL("a.com", "/hello-world-in-image-has-blank.pdf"));
  FetchPageContentWaitForOCR(FROM_HERE, "Hello, world!");
}

// Disabled on Mac due to upstream searchify issue (crbug.com/406839385).
#if BUILDFLAG(IS_MAC)
#define MAYBE_MultiPageImagePDFWithBlank DISABLED_MultiPageImagePDFWithBlank
#else
#define MAYBE_MultiPageImagePDFWithBlank MultiPageImagePDFWithBlank
#endif
IN_PROC_BROWSER_TEST_F(AIChatPDFOCRBrowserTest,
                       MAYBE_MultiPageImagePDFWithBlank) {
  NavigateURL(https_server_.GetURL(
      "a.com", "/inaccessible-text-in-three-page-has-blank.pdf"));
  FetchPageContentWaitForOCR(FROM_HERE,
                             "Hello, world!\n"
                             "\n"
                             "Paragraph 1 on Page 2Paragraph 2 on Page 2\n"
                             "\n"
                             "Paragraph 1 on Page 3Paragraph 2 on Page 3");
}

#endif  // BUILDFLAG(ENABLE_SCREEN_AI_BROWSERTESTS) &&
        // !BUILDFLAG(USE_FAKE_SCREEN_AI)
