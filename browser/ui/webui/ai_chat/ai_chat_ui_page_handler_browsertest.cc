// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/ai_chat/ai_chat_ui_page_handler.h"

#include "base/check.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/test/gtest_util.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/scoped_run_loop_timeout.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/ai_chat/ai_chat_service_factory.h"
#include "brave/browser/ai_chat/tab_tracker_service_factory.h"
#include "brave/browser/ui/webui/ai_chat/ai_chat_ui.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/tab_tracker_service.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/tab_tracker.mojom.h"
#include "brave/components/constants/brave_paths.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/platform_browser_test.h"

#if BUILDFLAG(IS_ANDROID)
#include "brave/browser/ai_chat/android/pdf_text_extractor_android.h"
#else
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/ui_test_utils.h"
#endif
#include "brave/components/ai_chat/content/browser/ai_chat_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/dns/mock_host_resolver.h"
#include "pdf/buildflags.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/url_constants.h"

namespace ai_chat {

constexpr char kExpectedTextContent[] =
    "Hello from a text file.\nThis is line two.";

#if BUILDFLAG(ENABLE_PDF) || BUILDFLAG(IS_ANDROID)
constexpr char kExpectedPdfText[] = "This is the way\nI have spoken";
#endif  // BUILDFLAG(ENABLE_PDF) || BUILDFLAG(IS_ANDROID)

class AIChatUIPageHandlerBrowserTest : public PlatformBrowserTest,
                                       public mojom::TabDataObserver {
 public:
  AIChatUIPageHandlerBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}
  ~AIChatUIPageHandlerBrowserTest() override = default;

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();

    // Setup TabTrackerService Observer
    auto* tracker =
        TabTrackerServiceFactory::GetInstance()->GetForBrowserContext(
            web_contents()->GetBrowserContext());
    mojo::PendingRemote<mojom::TabDataObserver> pending_remote;
    receiver_.Bind(pending_remote.InitWithNewPipeAndPassReceiver());
    tracker->AddObserver(std::move(pending_remote));

    https_server_.ServeFilesFromDirectory(
        base::PathService::CheckedGet(brave::DIR_TEST_DATA));

    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(https_server_.Start());

    ASSERT_TRUE(NavigateToURL(web_contents(), GURL("chrome://leo-ai")));
    EXPECT_TRUE(content::WaitForLoadStop(web_contents()));

    EXPECT_FALSE(web_contents()->GetController().NeedsReload());
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    PlatformBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    PlatformBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    receiver_.reset();
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    PlatformBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  void TabDataChanged(std::vector<mojom::TabDataPtr> tabs) override {
    tabs_ = std::move(tabs);
  }

  mojom::TabDataPtr GetTabDataForFirstMatchingURL(const GURL& url) {
    auto find_tab = [&]() {
      return std::find_if(tabs_.begin(), tabs_.end(),
                          [url](const auto& tab) { return tab->url == url; });
    };

    CHECK(base::test::RunUntil([&]() { return find_tab() != tabs_.end(); }));

    auto it = find_tab();
    if (it == tabs_.end()) {
      return nullptr;
    }
    return it->Clone();
  }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  AIChatUIPageHandler* GetPageHandler(content::WebContents* web_contents) {
    auto* webui =
        static_cast<AIChatUI*>(web_contents->GetWebUI()->GetController());
    EXPECT_TRUE(webui);
    // Wait for the page handler to be created. It's created when the frontend
    // binds to the mojom::AIChatUIHandler Mojo interface, which may not happen
    // immediately after the WebUI loads. Extend the timeout from the default 1s
    // to 30s for slower CI machines (especially macOS arm64 under load).
    base::test::ScopedRunLoopTimeout timeout(FROM_HERE, base::Seconds(30));
    bool handler_ready = base::test::RunUntil(
        [&]() { return webui->page_handler_.get() != nullptr; });
    EXPECT_TRUE(handler_ready);
    return webui->page_handler_.get();
  }

  void OpenNewTab() {
    GURL url = https_server_.GetURL("example.com", "/simple.html");
    EXPECT_TRUE(content::ExecJs(
        web_contents(),
        base::StrCat({"window.open('", url.spec(), "', '_blank');"})));
    content::WaitForLoadStop(web_contents());
    EXPECT_EQ(web_contents()->GetLastCommittedURL(), url);
  }

  std::pair<base::FilePath, std::vector<uint8_t>> ReadTestPdf() {
    base::FilePath pdf_path =
        base::PathService::CheckedGet(brave::DIR_TEST_DATA)
            .AppendASCII("leo")
            .AppendASCII("dummy.pdf");
    std::optional<std::vector<uint8_t>> pdf_bytes;
    {
      base::ScopedAllowBlockingForTesting allow_blocking;
      pdf_bytes = base::ReadFileToBytes(pdf_path);
    }
    CHECK(pdf_bytes.has_value());
    return {pdf_path, std::move(*pdf_bytes)};
  }

 protected:
  std::vector<mojom::TabDataPtr> tabs_;

 private:
  mojo::Receiver<mojom::TabDataObserver> receiver_{this};

  net::EmbeddedTestServer https_server_;
  content::ContentMockCertVerifier mock_cert_verifier_;
};

IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       WebContentsIsLoadedIfNeeded) {
  auto* ai_chat_contents = web_contents();
  ASSERT_TRUE(ai_chat_contents);
  EXPECT_EQ(ai_chat_contents->GetLastCommittedURL().scheme(),
            content::kChromeUIScheme);

  OpenNewTab();

  auto* contents_to_associate = web_contents();
  ASSERT_TRUE(contents_to_associate);

  // Set the NeedsReload flag - when the WebContents is associated we should
  // load it, clearing this flag.
  contents_to_associate->GetController().SetNeedsReload();

  auto* page_handler = GetPageHandler(ai_chat_contents);
  mojom::TabDataPtr tab_data = GetTabDataForFirstMatchingURL(
      contents_to_associate->GetLastCommittedURL());
  ASSERT_TRUE(tab_data);

  page_handler->AssociateTab(std::move(tab_data), "dont-know-dont-care");

  // Wait for the contents to finish loading and check the NeedsReload flag is
  // not set.
  EXPECT_TRUE(content::WaitForLoadStop(contents_to_associate));
  EXPECT_FALSE(contents_to_associate->GetController().NeedsReload());
}

IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       WebContentsDestroyedWhileAssociatingDoesNotCrash) {
  auto* ai_chat_contents = web_contents();
  ASSERT_TRUE(ai_chat_contents);
  EXPECT_EQ(ai_chat_contents->GetLastCommittedURL().scheme(),
            content::kChromeUIScheme);

  OpenNewTab();

  auto* contents_to_associate = web_contents();
  ASSERT_TRUE(contents_to_associate);

  // Set the NeedsReload flag so the Association doesn't happen immediately
  contents_to_associate->GetController().SetNeedsReload();

  auto* page_handler = GetPageHandler(ai_chat_contents);
  mojom::TabDataPtr tab_data = GetTabDataForFirstMatchingURL(
      contents_to_associate->GetLastCommittedURL());
  ASSERT_TRUE(tab_data);

  page_handler->AssociateTab(std::move(tab_data), "dont-know-dont-care");

  // Close the web contents while the association is in progress
  contents_to_associate->Close();
}

IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       WebUIClosedWhileAssociatingDoesNotCrash) {
  auto* ai_chat_contents = web_contents();
  ASSERT_TRUE(ai_chat_contents);
  EXPECT_EQ(ai_chat_contents->GetLastCommittedURL().scheme(),
            content::kChromeUIScheme);

  OpenNewTab();

  auto* contents_to_associate = web_contents();
  ASSERT_TRUE(contents_to_associate);

  // Set the NeedsReload flag so the Association doesn't happen immediately
  contents_to_associate->GetController().SetNeedsReload();

  auto* page_handler = GetPageHandler(ai_chat_contents);
  mojom::TabDataPtr tab_data = GetTabDataForFirstMatchingURL(
      contents_to_associate->GetLastCommittedURL());
  ASSERT_TRUE(tab_data);

  page_handler->AssociateTab(std::move(tab_data), "dont-know-dont-care");

  // Close the WebUI while the association is in progress
  ai_chat_contents->Close();
}

#if BUILDFLAG(ENABLE_PDF) || BUILDFLAG(IS_ANDROID)
IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest, ProcessPdfFile) {
  auto* page_handler = GetPageHandler(web_contents());
  ASSERT_TRUE(page_handler);

  auto [pdf_path, pdf_bytes] = ReadTestPdf();

  base::test::TestFuture<ai_chat::mojom::UploadedFilePtr> future;
  page_handler->ProcessPdfFile(pdf_bytes, "dummy.pdf", future.GetCallback());

  auto result = future.Take();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->filename, "dummy.pdf");
  EXPECT_EQ(result->type, ai_chat::mojom::UploadedFileType::kPdf);
  EXPECT_EQ(result->data, pdf_bytes);
#if BUILDFLAG(IS_ANDROID)
  if (!PdfTextExtractorAndroid::IsSupported()) {
    // Without text, the PDF itself is sent to the model.
    EXPECT_FALSE(result->extracted_text.has_value());
    return;
  }
#endif  // BUILDFLAG(IS_ANDROID)
  ASSERT_TRUE(result->extracted_text.has_value());
  EXPECT_EQ(*result->extracted_text, kExpectedPdfText);
}

#endif  // BUILDFLAG(ENABLE_PDF) || BUILDFLAG(IS_ANDROID)

IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest, ProcessTextFile) {
  auto* page_handler = GetPageHandler(web_contents());
  ASSERT_TRUE(page_handler);

  base::FilePath txt_path;
  std::vector<uint8_t> txt_bytes;
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    txt_path = base::PathService::CheckedGet(brave::DIR_TEST_DATA)
                   .AppendASCII("leo")
                   .AppendASCII("dummy.txt");
    auto bytes = base::ReadFileToBytes(txt_path);
    ASSERT_TRUE(bytes.has_value());
    txt_bytes = std::move(*bytes);
  }

  base::test::TestFuture<ai_chat::mojom::UploadedFilePtr> future;
  page_handler->ProcessTextFile(txt_bytes, "dummy.txt", future.GetCallback());

  auto result = future.Take();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->filename, "dummy.txt");
  EXPECT_EQ(result->type, ai_chat::mojom::UploadedFileType::kText);
  EXPECT_GT(result->data.size(), 0u);
  ASSERT_TRUE(result->extracted_text.has_value());
  EXPECT_EQ(*result->extracted_text, kExpectedTextContent);
}

// Verify that HTML files are not rendered (no script execution, no external
// resource loading). The extracted text must be the raw HTML source.
IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest, ProcessHtmlFile) {
  auto* page_handler = GetPageHandler(web_contents());
  ASSERT_TRUE(page_handler);

  base::FilePath html_path;
  std::vector<uint8_t> html_bytes;
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    html_path = base::PathService::CheckedGet(brave::DIR_TEST_DATA)
                    .AppendASCII("leo")
                    .AppendASCII("dummy.html");
    auto bytes = base::ReadFileToBytes(html_path);
    ASSERT_TRUE(bytes.has_value());
    html_bytes = std::move(*bytes);
  }

  base::test::TestFuture<ai_chat::mojom::UploadedFilePtr> future;
  page_handler->ProcessTextFile(html_bytes, "dummy.html", future.GetCallback());

  auto result = future.Take();
  ASSERT_TRUE(result);
  EXPECT_EQ(result->filename, "dummy.html");
  ASSERT_TRUE(result->extracted_text.has_value());
  // Raw source must contain HTML tags — proves it was NOT rendered.
  EXPECT_TRUE(result->extracted_text->find("<p>Hello from an HTML file.</p>") !=
              std::string::npos);
  EXPECT_TRUE(result->extracted_text->find("<script>") != std::string::npos);
}

// Text files whose extensions map to MIME types Chromium doesn't render (e.g.
// text/csv, application/x-bat, application/x-powershell) should still be
// accepted, since the content is text.
IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       ProcessTextFileWithNonRenderableExtension) {
  auto* page_handler = GetPageHandler(web_contents());
  ASSERT_TRUE(page_handler);

  constexpr struct {
    const char* filename;
    const char* content;
  } kCases[] = {
      {"data.csv", "name,age\nalice,30\nbob,25"},
      {"data.tsv", "name\tage\nalice\t30"},
      {"script.bat", "@echo off\necho Hello"},
      {"script.cmd", "@echo off\r\necho Hello"},
      {"script.ps1", "Write-Host \"Hello\""},
      {"event.ics", "BEGIN:VCALENDAR\nEND:VCALENDAR"},
      {"no_extension", "plain text without an extension"},
  };

  for (const auto& test_case : kCases) {
    SCOPED_TRACE(test_case.filename);
    const std::string content = test_case.content;
    base::test::TestFuture<ai_chat::mojom::UploadedFilePtr> future;
    page_handler->ProcessTextFile(
        std::vector<uint8_t>(content.begin(), content.end()),
        test_case.filename, future.GetCallback());

    auto result = future.Take();
    ASSERT_TRUE(result);
    EXPECT_EQ(result->filename, test_case.filename);
    EXPECT_EQ(result->type, ai_chat::mojom::UploadedFileType::kText);
    ASSERT_TRUE(result->extracted_text.has_value());
    std::string expected = content;
    // innerText normalizes CRLF line endings.
    base::ReplaceSubstringsAfterOffset(&expected, 0, "\r\n", "\n");
    EXPECT_EQ(*result->extracted_text, expected);
  }
}

// Binary content should be rejected, whatever its extension.
IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       ProcessTextFileRejectsBinaryContent) {
  auto* page_handler = GetPageHandler(web_contents());
  ASSERT_TRUE(page_handler);

  // Zip local file header magic followed by NUL bytes.
  const std::vector<uint8_t> binary_bytes = {'P',  'K',  0x03, 0x04, 0x14,
                                             0x00, 0x00, 0x00, 0x08, 0x00};
  for (const char* filename : {"archive.zip", "fake.txt", "fake.csv"}) {
    SCOPED_TRACE(filename);
    base::test::TestFuture<ai_chat::mojom::UploadedFilePtr> future;
    page_handler->ProcessTextFile(binary_bytes, filename, future.GetCallback());
    EXPECT_FALSE(future.Take());
  }
}

// Text files over the size limit should be rejected.
IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       ProcessTextFileRejectsOversizedFile) {
  auto* page_handler = GetPageHandler(web_contents());
  ASSERT_TRUE(page_handler);

  const std::vector<uint8_t> text_bytes(
      ai_chat::mojom::MAX_TEXT_FILE_SIZE_BYTES + 1, 'a');
  base::test::TestFuture<ai_chat::mojom::UploadedFilePtr> future;
  page_handler->ProcessTextFile(text_bytes, "big.txt", future.GetCallback());
  EXPECT_FALSE(future.Take());
}

#if !BUILDFLAG(IS_ANDROID)
IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       DoesNotShareProcessWithTopChromeWebUI) {
  const auto leo_process_id =
      web_contents()->GetPrimaryMainFrame()->GetProcess()->GetID();
  ASSERT_TRUE(
      NavigateToURL(web_contents(), GURL("chrome://wallet-panel.top-chrome")));
  EXPECT_NE(leo_process_id,
            web_contents()->GetPrimaryMainFrame()->GetProcess()->GetID());
}

#endif  // !BUILDFLAG(IS_ANDROID)

IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerBrowserTest,
                       AssociateURLDoesNotCrashShutdown) {
  auto* ai_chat_contents = web_contents();
  ASSERT_TRUE(ai_chat_contents);
  EXPECT_EQ(ai_chat_contents->GetLastCommittedURL().scheme(),
            content::kChromeUIScheme);

  OpenNewTab();

  auto* contents_to_associate = web_contents();
  ASSERT_TRUE(contents_to_associate);

  auto* page_handler = GetPageHandler(ai_chat_contents);
  auto* service = AIChatServiceFactory::GetForBrowserContext(GetProfile());
  auto* conversation = service->CreateConversation();

  page_handler->AssociateUrlContent(GURL("https://example.com"), "Example",
                                    conversation->get_conversation_uuid());
  EXPECT_EQ(
      conversation->associated_content_manager()->GetAssociatedContent().size(),
      1u);

  // Note: We could crash while the profile is destroyed because
  // `AssociatedUrlContent` (which is owned by `AssociatedContentManager` <==
  // `ConversationHandler` <== `AIChatService`) holds a
  // std::unique_ptr<content::WebContents>, which needs to be destroyed before
  // the profile destructor is called. This test is essentially checking that
  // its destroyed during the profile shutdown phase, rather than destruction.
}

#if !BUILDFLAG(IS_ANDROID)

// Minimal mojom::ChatUI implementation to capture OnNewDefaultConversation.
class FakeChatUI : public mojom::ChatUI {
 public:
  void OnNewDefaultConversation(std::optional<int32_t> content_id) override {
    last_content_id_ = content_id;
    call_count_++;
  }
  void OnChildFrameBound(
      mojo::PendingReceiver<mojom::ParentUIFrame> receiver) override {}
  void OnDisplayModeChanged(bool is_standalone) override {}

  std::optional<int32_t> last_content_id_;
  int call_count_ = 0;
};

// Minimal mojom::ConversationUI implementation that ignores all events.
class FakeConversationUI : public mojom::ConversationUI {
 public:
  void OnConversationHistoryUpdate(
      const mojom::ConversationTurnPtr entry) override {}
  void OnAPIRequestInProgress(bool in_progress) override {}
  void OnAPIResponseError(mojom::APIError api_error,
                          mojom::APIErrorDetailsPtr details) override {}
  void OnTaskStateChanged(mojom::TaskState task_state) override {}
  void OnModelDataChanged(const std::string& conversation_model_key,
                          const std::string& default_model_key,
                          std::vector<mojom::ModelPtr> all_models) override {}
  void OnAssociatedContentInfoChanged(
      std::vector<mojom::AssociatedContentPtr> associated_content) override {}
  void OnContentToolsChanged(const std::string& content_uuid,
                             std::vector<mojom::ToolInfoPtr> tools) override {}
  void OnVisionModelSwitchChanged(
      const std::optional<std::string>& model_key) override {}
  void OnContentAgentChanged(bool is_content_agent_chosen,
                             const std::vector<mojom::ConversationCapability>&
                                 capabilities_enabled) override {}
  void OnConversationThreadRemoved(const std::string& thread_uuid) override {}
  void OnConversationDeleted() override {}
};

// Tests that the page handler fires OnNewDefaultConversation on tab switches
// and navigations when the global side panel feature is enabled.
class AIChatGlobalSidePanelPageHandlerBrowserTest
    : public InProcessBrowserTest {
 public:
  AIChatGlobalSidePanelPageHandlerBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {
    scoped_feature_list_.InitAndEnableFeature(
        ai_chat::features::kAIChatGlobalSidePanelEverywhere);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    https_server_.ServeFilesFromDirectory(
        base::PathService::CheckedGet(brave::DIR_TEST_DATA));
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(https_server_.Start());

    // Navigate the initial tab to an associatable (HTTPS) page.
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), https_server_.GetURL("a.test", "/simple.html")));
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
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  // Creates an AIChatUIPageHandler simulating the global side panel: |context|
  // is the tab whose content is "shown" in the panel, and the browser's tab
  // strip model is passed so the handler receives tab-switch notifications.
  std::unique_ptr<AIChatUIPageHandler> CreateGlobalPanelHandler(
      content::WebContents* context) {
    mojo::PendingReceiver<mojom::AIChatUIHandler> receiver;
    return std::make_unique<AIChatUIPageHandler>(
        context, context,
        Profile::FromBrowserContext(context->GetBrowserContext()),
        std::move(receiver), browser()->tab_strip_model());
  }

  // Binds a FakeChatUI to the handler. Waits for the synchronous SetChatUI
  // callback before returning. The FakeChatUI is owned by this fixture.
  FakeChatUI* BindFakeChatUI(AIChatUIPageHandler* handler) {
    fake_chat_ui_ = std::make_unique<FakeChatUI>();
    mojo::PendingRemote<mojom::ChatUI> pending_remote;
    fake_chat_ui_receiver_ = std::make_unique<mojo::Receiver<mojom::ChatUI>>(
        fake_chat_ui_.get(), pending_remote.InitWithNewPipeAndPassReceiver());
    base::test::TestFuture<bool> future;
    handler->SetChatUI(std::move(pending_remote), future.GetCallback());
    EXPECT_TRUE(future.Wait());
    return fake_chat_ui_.get();
  }

 protected:
  net::EmbeddedTestServer https_server_;

 private:
  content::ContentMockCertVerifier mock_cert_verifier_;
  base::test::ScopedFeatureList scoped_feature_list_;
  std::unique_ptr<FakeChatUI> fake_chat_ui_;
  std::unique_ptr<mojo::Receiver<mojom::ChatUI>> fake_chat_ui_receiver_;
};

// Switching to a different tab should notify the frontend with the new tab's
// content_id so it can detach the old content and attach the new tab's content.
IN_PROC_BROWSER_TEST_F(AIChatGlobalSidePanelPageHandlerBrowserTest,
                       TabSwitchNotifiesFrontend) {
  auto* tab_strip = browser()->tab_strip_model();
  auto* tab1_contents = tab_strip->GetActiveWebContents();
  ASSERT_TRUE(tab1_contents);

  auto handler = CreateGlobalPanelHandler(tab1_contents);
  auto* fake_ui = BindFakeChatUI(handler.get());

  // SetChatUI immediately queues a NotifyNewDefaultConversation call.
  ASSERT_TRUE(base::test::RunUntil([&] { return fake_ui->call_count_ >= 1; }));
  auto tab1_content_id = fake_ui->last_content_id_;
  EXPECT_TRUE(tab1_content_id.has_value())
      << "HTTPS tab should have an associatable content_id";

  // Open a second HTTPS tab in the background so it is fully loaded at an
  // HTTPS URL before we switch to it. Opening as a foreground tab starts the
  // tab blank, which causes OnTabStripModelChanged to see a non-associatable
  // URL and skip observation — the subsequent navigation then goes unnoticed.
  GURL url2 = https_server_.GetURL("b.test", "/simple.html");
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), url2, ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ASSERT_EQ(tab_strip->count(), 2);
  // Explicitly wait for the background tab to finish loading.
  content::WaitForLoadStop(tab_strip->GetWebContentsAt(1));

  // Now switch to tab 2; the handler sees an already-loaded HTTPS page.
  int count_before = fake_ui->call_count_;
  tab_strip->ActivateTabAt(1);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return fake_ui->call_count_ > count_before; }));
  auto tab2_content_id = fake_ui->last_content_id_;
  EXPECT_TRUE(tab2_content_id.has_value())
      << "Switching to a loaded HTTPS tab should produce a non-null content_id";
  EXPECT_NE(tab1_content_id, tab2_content_id);

  // Switch back to tab 1 — original content_id should be restored.
  count_before = fake_ui->call_count_;
  tab_strip->ActivateTabAt(0);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return fake_ui->call_count_ > count_before; }));
  EXPECT_EQ(fake_ui->last_content_id_, tab1_content_id);
}

// Navigating the active tab to a new page should notify the frontend so it can
// detach the old page's content and attach the new page's content.
IN_PROC_BROWSER_TEST_F(AIChatGlobalSidePanelPageHandlerBrowserTest,
                       NavigationNotifiesFrontend) {
  auto* tab_contents = browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(tab_contents);

  auto handler = CreateGlobalPanelHandler(tab_contents);
  auto* fake_ui = BindFakeChatUI(handler.get());

  // Wait for the initial notification from SetChatUI.
  ASSERT_TRUE(base::test::RunUntil([&] { return fake_ui->call_count_ >= 1; }));
  auto initial_content_id = fake_ui->last_content_id_;
  EXPECT_TRUE(initial_content_id.has_value());
  int initial_count = fake_ui->call_count_;

  // Navigate the tab to a new page.
  GURL url2 = https_server_.GetURL("b.test", "/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url2));

  // Navigation should trigger a new OnNewDefaultConversation call.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return fake_ui->call_count_ > initial_count; }));
  EXPECT_TRUE(fake_ui->last_content_id_.has_value());
  // Each navigation gets a fresh content_id derived from the navigation ID.
  EXPECT_NE(fake_ui->last_content_id_, initial_content_id);
}

// Switching to a chrome:// tab should notify the frontend with a null
// content_id: chrome:// pages are not associatable content.
IN_PROC_BROWSER_TEST_F(AIChatGlobalSidePanelPageHandlerBrowserTest,
                       ChromePageTabSwitchHasNullContentId) {
  auto* tab_strip = browser()->tab_strip_model();
  auto* tab1_contents = tab_strip->GetActiveWebContents();
  ASSERT_TRUE(tab1_contents);

  auto handler = CreateGlobalPanelHandler(tab1_contents);
  auto* fake_ui = BindFakeChatUI(handler.get());

  // Wait for the initial notification from SetChatUI.
  ASSERT_TRUE(base::test::RunUntil([&] { return fake_ui->call_count_ >= 1; }));
  EXPECT_TRUE(fake_ui->last_content_id_.has_value())
      << "HTTPS tab should have an associatable content_id";

  // Open a chrome:// tab in the background so it is fully loaded before we
  // switch to it. Opening as a foreground tab causes the same blank-tab issue
  // as in TabSwitchNotifiesFrontend.
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("chrome://version"),
      ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ASSERT_EQ(tab_strip->count(), 2);
  content::WaitForLoadStop(tab_strip->GetWebContentsAt(1));

  // Switch to the chrome:// tab.
  int count_before = fake_ui->call_count_;
  tab_strip->ActivateTabAt(1);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return fake_ui->call_count_ > count_before; }));

  EXPECT_FALSE(fake_ui->last_content_id_.has_value())
      << "chrome:// tab should produce a null content_id";
}

// Navigating the active tab to a chrome:// page should notify the frontend
// with a null content_id.
IN_PROC_BROWSER_TEST_F(AIChatGlobalSidePanelPageHandlerBrowserTest,
                       ChromePageNavigationHasNullContentId) {
  auto* tab_contents = browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(tab_contents);

  auto handler = CreateGlobalPanelHandler(tab_contents);
  auto* fake_ui = BindFakeChatUI(handler.get());

  // Wait for the initial notification from SetChatUI.
  ASSERT_TRUE(base::test::RunUntil([&] { return fake_ui->call_count_ >= 1; }));
  EXPECT_TRUE(fake_ui->last_content_id_.has_value());
  int initial_count = fake_ui->call_count_;

  // Navigate to a chrome:// page.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("chrome://version")));

  // Navigation should trigger a new OnNewDefaultConversation with null
  // content_id, since chrome:// is not an associatable scheme.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return fake_ui->call_count_ > initial_count; }));
  EXPECT_FALSE(fake_ui->last_content_id_.has_value())
      << "chrome:// navigation should produce a null content_id";
}

// A new conversation started while the active tab is a chrome:// page should
// have no associated content.
IN_PROC_BROWSER_TEST_F(AIChatGlobalSidePanelPageHandlerBrowserTest,
                       NewConversationOnChromePageHasNoAssociatedContent) {
  auto* tab_contents = browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(tab_contents);

  auto handler = CreateGlobalPanelHandler(tab_contents);
  auto* fake_ui = BindFakeChatUI(handler.get());

  // Wait for the initial notification and navigate to chrome://.
  ASSERT_TRUE(base::test::RunUntil([&] { return fake_ui->call_count_ >= 1; }));
  int initial_count = fake_ui->call_count_;
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("chrome://version")));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return fake_ui->call_count_ > initial_count; }));
  ASSERT_FALSE(fake_ui->last_content_id_.has_value());

  // Start a new conversation while on the chrome:// page.
  FakeConversationUI fake_conversation_ui;
  mojo::Receiver<mojom::ConversationUI> conversation_ui_receiver(
      &fake_conversation_ui);
  mojo::Remote<mojom::ConversationHandler> conversation;
  handler->NewConversation(conversation.BindNewPipeAndPassReceiver(),
                           conversation_ui_receiver.BindNewPipeAndPassRemote(),
                           /*workspace_url=*/std::nullopt);

  // The new conversation should not be associated with any content.
  base::test::TestFuture<std::vector<mojom::AssociatedContentPtr>>
      content_future;
  conversation->GetAssociatedContentInfo(content_future.GetCallback());
  EXPECT_TRUE(content_future.Take().empty())
      << "New conversation on chrome:// page should have no associated content";
}

// Subclass of AIChatUIPageHandlerBrowserTest that disables the global side
// panel feature so the page handler uses the tab-associated (non-global) path
// — i.e. conversations_are_content_associated_ is true and
// BindRelatedConversation/NewConversation reuse the tab's content_id-bound
// conversation via GetOrCreateConversationHandlerForContent.
class AIChatUIPageHandlerTabPanelBrowserTest
    : public AIChatUIPageHandlerBrowserTest {
 public:
  AIChatUIPageHandlerTabPanelBrowserTest() {
    scoped_feature_list_.InitAndDisableFeature(
        ai_chat::features::kAIChatGlobalSidePanelEverywhere);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// Subclass of AIChatUIPageHandlerTabPanelBrowserTest that additionally disables
// kPageContextEnabledInitially, to verify content is not attached when the
// flag is off (in the tab-scoped, non-global side panel path). Inherits the
// HTTPS server and cert verifier setup.
class AIChatUIPageHandlerTabPanelPageContextDisabledBrowserTest
    : public AIChatUIPageHandlerTabPanelBrowserTest {
 public:
  AIChatUIPageHandlerTabPanelPageContextDisabledBrowserTest() {
    scoped_feature_list_.InitAndDisableFeature(
        ai_chat::features::kPageContextEnabledInitially);
  }

  // Creates a handler whose active_chat_tab_helper_ is set to |context|, which
  // puts BindRelatedConversation into its content-associated else branch.
  std::unique_ptr<AIChatUIPageHandler> CreateHandlerForContents(
      content::WebContents* context) {
    mojo::PendingReceiver<mojom::AIChatUIHandler> receiver;
    return std::make_unique<AIChatUIPageHandler>(
        context, context,
        Profile::FromBrowserContext(context->GetBrowserContext()),
        std::move(receiver), browser()->tab_strip_model());
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// Regression test: when the page context menu fires Leo, the menu code calls
// AIChatService::GetOrCreateConversationHandlerForContent(content_id, ...) and
// SubmitSelectedText() *before* the side panel opens. The tab-scoped side
// panel must then bind to that same conversation, otherwise the user sees an
// empty side panel and the submitted message appears to have been dropped.
IN_PROC_BROWSER_TEST_F(AIChatUIPageHandlerTabPanelBrowserTest,
                       BindRelatedConversation_PicksUpExistingTabConversation) {
  OpenNewTab();
  auto* tab_contents = web_contents();
  ASSERT_TRUE(tab_contents);
  auto* tab_helper = AIChatTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(tab_contents));
  ASSERT_TRUE(tab_helper);

  // Mimic the context menu flow: get or create a conversation tied to the
  // tab's content_id before the side panel has opened.
  auto* service = AIChatServiceFactory::GetForBrowserContext(GetProfile());
  auto* preexisting = service->GetOrCreateConversationHandlerForContent(
      tab_helper->web_contents_content().content_id(),
      tab_helper->web_contents_content().GetWeakPtr());
  ASSERT_TRUE(preexisting);
  const std::string preexisting_uuid = preexisting->get_conversation_uuid();

  // Stand up a fresh page handler for the same tab, simulating the side panel
  // opening, and call BindRelatedConversation as the frontend does on startup.
  mojo::PendingReceiver<mojom::AIChatUIHandler> receiver;
  auto handler = std::make_unique<AIChatUIPageHandler>(
      tab_contents, tab_contents,
      Profile::FromBrowserContext(tab_contents->GetBrowserContext()),
      std::move(receiver), browser()->tab_strip_model());

  FakeConversationUI fake_conversation_ui;
  mojo::Receiver<mojom::ConversationUI> conversation_ui_receiver(
      &fake_conversation_ui);
  mojo::Remote<mojom::ConversationHandler> conversation;
  handler->BindRelatedConversation(
      conversation.BindNewPipeAndPassReceiver(),
      conversation_ui_receiver.BindNewPipeAndPassRemote());

  base::test::TestFuture<std::string> uuid_future;
  conversation->GetConversationUuid(
      uuid_future.GetCallback<const std::string&>());
  EXPECT_EQ(uuid_future.Get(), preexisting_uuid)
      << "Side panel should bind to the conversation already tied to this "
         "tab's content_id (e.g. created by the context menu), not a new one.";
}

IN_PROC_BROWSER_TEST_F(
    AIChatUIPageHandlerTabPanelPageContextDisabledBrowserTest,
    BindRelatedConversation_DoesNotAddContentWhenFlagDisabled) {
  // OpenNewTab navigates to an HTTPS URL, so CanAssociateContent would normally
  // pass — the flag check is the only thing preventing content from attaching.
  OpenNewTab();
  auto* tab_contents = web_contents();
  ASSERT_TRUE(tab_contents);

  auto handler = CreateHandlerForContents(tab_contents);

  FakeConversationUI fake_conversation_ui;
  mojo::Receiver<mojom::ConversationUI> conversation_ui_receiver(
      &fake_conversation_ui);
  mojo::Remote<mojom::ConversationHandler> conversation;
  handler->BindRelatedConversation(
      conversation.BindNewPipeAndPassReceiver(),
      conversation_ui_receiver.BindNewPipeAndPassRemote());

  base::test::TestFuture<std::vector<mojom::AssociatedContentPtr>>
      content_future;
  conversation->GetAssociatedContentInfo(content_future.GetCallback());
  EXPECT_TRUE(content_future.Take().empty())
      << "BindRelatedConversation should not add page content when "
         "kPageContextEnabledInitially is disabled";
}

// When a conversation already exists for the tab's content_id (e.g. created by
// the context menu before the side panel opened), reusing it via
// GetOrCreateConversationHandlerForContent must not attach page content if
// features::kPageContextEnabledInitially is disabled — the cached path bypasses
// MaybeAssociateContent, so this guards against any future change that might
// add content unconditionally.
IN_PROC_BROWSER_TEST_F(
    AIChatUIPageHandlerTabPanelPageContextDisabledBrowserTest,
    BindRelatedConversation_CachedConversationStaysUnattachedWhenFlagDisabled) {
  OpenNewTab();
  auto* tab_contents = web_contents();
  ASSERT_TRUE(tab_contents);
  auto* tab_helper = AIChatTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(tab_contents));
  ASSERT_TRUE(tab_helper);

  // Pre-create a conversation tied to the tab. With the flag disabled,
  // CreateConversationHandlerForContent passes nullptr to MaybeAssociateContent
  // so no content gets attached at creation time.
  auto* service = AIChatServiceFactory::GetForBrowserContext(GetProfile());
  auto* preexisting = service->GetOrCreateConversationHandlerForContent(
      tab_helper->web_contents_content().content_id(),
      tab_helper->web_contents_content().GetWeakPtr());
  ASSERT_TRUE(preexisting);
  const std::string preexisting_uuid = preexisting->get_conversation_uuid();

  auto handler = CreateHandlerForContents(tab_contents);

  FakeConversationUI fake_conversation_ui;
  mojo::Receiver<mojom::ConversationUI> conversation_ui_receiver(
      &fake_conversation_ui);
  mojo::Remote<mojom::ConversationHandler> conversation;
  handler->BindRelatedConversation(
      conversation.BindNewPipeAndPassReceiver(),
      conversation_ui_receiver.BindNewPipeAndPassRemote());

  // The bound conversation must be the cached one.
  base::test::TestFuture<std::string> uuid_future;
  conversation->GetConversationUuid(
      uuid_future.GetCallback<const std::string&>());
  EXPECT_EQ(uuid_future.Get(), preexisting_uuid);

  // And it must still have no associated content.
  base::test::TestFuture<std::vector<mojom::AssociatedContentPtr>>
      content_future;
  conversation->GetAssociatedContentInfo(content_future.GetCallback());
  EXPECT_TRUE(content_future.Take().empty())
      << "Reusing a cached tab-associated conversation must not attach page "
         "content when kPageContextEnabledInitially is disabled";
}

#endif  // !BUILDFLAG(IS_ANDROID)

}  // namespace ai_chat
