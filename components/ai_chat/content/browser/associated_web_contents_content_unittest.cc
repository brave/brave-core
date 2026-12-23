// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/content/browser/associated_web_contents_content.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/gmock_callback_support.h"
#include "base/test/mock_callback.h"
#include "base/test/test_future.h"
#include "brave/components/ai_chat/content/browser/ai_chat_tab_helper.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/screenshot/content/pdf_utils.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/favicon/core/test/mock_favicon_service.h"
#include "components/pdf/common/constants.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/reload_type.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "content/public/test/web_contents_tester.h"
#include "content/test/test_web_contents.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "pdf/buildflags.h"
#include "services/service_manager/public/cpp/interface_provider.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "third_party/blink/public/common/tokens/tokens.h"
#include "third_party/blink/public/mojom/content_extraction/ai_page_content.mojom.h"
#include "third_party/blink/public/mojom/content_extraction/script_tools.mojom.h"

#if BUILDFLAG(ENABLE_PDF)
#include "components/pdf/browser/pdf_document_helper.h"
#endif  // BUILDFLAG(ENABLE_PDF)

using ::testing::_;
using ::testing::NiceMock;

namespace ai_chat {

class MockPrintPreviewExtractor
    : public AssociatedWebContentsContent::PrintPreviewExtractionDelegate {
 public:
  MockPrintPreviewExtractor() = default;
  ~MockPrintPreviewExtractor() override = default;

  MOCK_METHOD(void, CaptureImages, (CaptureImagesCallback), (override));
};

namespace {

std::unique_ptr<AssociatedWebContentsContent::PrintPreviewExtractionDelegate>
CreateMockPrintPreviewExtractor(content::WebContents* web_contents) {
  return std::make_unique<MockPrintPreviewExtractor>();
}

}  // namespace

class MockPageContentFetcher
    : public AssociatedWebContentsContent::PageContentFetcherDelegate {
 public:
  MockPageContentFetcher() = default;
  ~MockPageContentFetcher() override = default;

  MOCK_METHOD(void,
              FetchPageContent,
              (std::string_view,
               AssociatedWebContentsContent::FetchPageContentCallback),
              (override));
  MOCK_METHOD(void,
              GetSearchSummarizerKey,
              (mojom::PageContentExtractor::GetSearchSummarizerKeyCallback),
              (override));
  MOCK_METHOD(void,
              GetOpenAIChatButtonNonce,
              (mojom::PageContentExtractor::GetOpenAIChatButtonNonceCallback),
              (override));
};

class FakeAIPageContentAgent : public blink::mojom::AIPageContentAgent {
 public:
  FakeAIPageContentAgent() = default;
  ~FakeAIPageContentAgent() override = default;

  void GetAIPageContent(blink::mojom::AIPageContentOptionsPtr options,
                        GetAIPageContentCallback callback) override {
    std::move(callback).Run(std::move(response_));
  }

  void GetImageBytes(int32_t dom_node_id,
                     const blink::DocumentToken& document_token,
                     GetImageBytesCallback callback) override {
    std::move(callback).Run(/*result=*/nullptr);
  }

  void SetResponse(blink::mojom::AIPageContentPtr response) {
    response_ = std::move(response);
  }

  void Bind(mojo::ScopedMessagePipeHandle handle) {
    if (receiver_.is_bound()) {
      receiver_.reset();
    }
    receiver_.Bind(mojo::PendingReceiver<blink::mojom::AIPageContentAgent>(
        std::move(handle)));
  }

 private:
  blink::mojom::AIPageContentPtr response_;
  mojo::Receiver<blink::mojom::AIPageContentAgent> receiver_{this};
};

blink::mojom::AIPageContentPtr CreateAIPageContentWithText(
    const std::string& text) {
  auto content = blink::mojom::AIPageContent::New();
  auto root = blink::mojom::AIPageContentNode::New();
  auto root_attrs = blink::mojom::AIPageContentAttributes::New();
  root_attrs->attribute_type = blink::mojom::AIPageContentAttributeType::kRoot;
  root->content_attributes = std::move(root_attrs);

  auto text_node = blink::mojom::AIPageContentNode::New();
  auto text_attrs = blink::mojom::AIPageContentAttributes::New();
  text_attrs->attribute_type = blink::mojom::AIPageContentAttributeType::kText;
  auto text_style = blink::mojom::AIPageContentTextStyle::New();
  auto text_info = blink::mojom::AIPageContentTextInfo::New();
  text_info->text_content = text;
  text_info->text_style = std::move(text_style);
  text_attrs->text_info = std::move(text_info);
  text_node->content_attributes = std::move(text_attrs);

  root->children_nodes.push_back(std::move(text_node));
  content->root_node = std::move(root);
  auto frame_data = blink::mojom::AIPageContentFrameData::New();
  frame_data->frame_interaction_info =
      blink::mojom::AIPageContentFrameInteractionInfo::New();
  content->frame_data = std::move(frame_data);
  return content;
}

// Builds an AIPageContent response carrying the supplied set of script tools.
blink::mojom::AIPageContentPtr CreateAIPageContentWithScriptTools(
    std::vector<blink::mojom::ScriptToolPtr> script_tools) {
  auto content = CreateAIPageContentWithText("");
  content->frame_data->script_tools = std::move(script_tools);
  return content;
}

blink::mojom::ScriptToolPtr MakeScriptTool(
    const std::string& name,
    const std::string& description,
    std::optional<std::string> input_schema = std::nullopt) {
  auto tool = blink::mojom::ScriptTool::New();
  tool->name = name;
  tool->natural_language_properties =
      blink::mojom::NaturalLanguageProperties::New();
  tool->natural_language_properties->description = description;
  tool->natural_language_properties->input_schema = std::move(input_schema);
  return tool;
}

class MockAssociatedContentObserver
    : public AssociatedContentDelegate::Observer {
 public:
  MockAssociatedContentObserver() = default;
  ~MockAssociatedContentObserver() override = default;

  MOCK_METHOD(void, OnRequestArchive, (AssociatedContentDelegate*), (override));
  MOCK_METHOD(void, OnNewPage, (AssociatedContentDelegate*), (override));
};

class AssociatedWebContentsContentUnitTest
    : public content::RenderViewHostTestHarness,
      public testing::WithParamInterface<bool> {
 public:
  AssociatedWebContentsContentUnitTest() {
    is_print_preview_supported_ = GetParam();
  }

  ~AssociatedWebContentsContentUnitTest() override = default;

  void SetUp() override {
    content::RenderViewHostTestHarness::SetUp();
    favicon::ContentFaviconDriver::CreateForWebContents(web_contents(),
                                                        &favicon_service_);
    ON_CALL(tab_, GetContents()).WillByDefault(testing::Return(web_contents()));
    tab_helper_ = std::make_unique<AIChatTabHelper>(
        tab_, is_print_preview_supported_
                  ? base::BindRepeating(&CreateMockPrintPreviewExtractor)
                  : AIChatTabHelper::PrintPreviewExtractionDelegateFactory());
    web_contents_content_ = &tab_helper_->web_contents_content();

    web_contents_content_->SetPageContentFetcherDelegateForTesting(
        std::make_unique<MockPageContentFetcher>());
    page_content_fetcher_ = static_cast<MockPageContentFetcher*>(
        web_contents_content_->GetPageContentFetcherDelegateForTesting());
    print_preview_extractor_ = static_cast<MockPrintPreviewExtractor*>(
        web_contents_content_->GetPrintPreviewExtractionDelegateForTesting());
    // Verify the implementation doesn't somehow create an object for
    // PrintPreviewExtractor
    if (!is_print_preview_supported_) {
      EXPECT_EQ(print_preview_extractor_, nullptr);
    }
    observer_ = std::make_unique<NiceMock<MockAssociatedContentObserver>>();
    web_contents_content_->AddObserver(observer_.get());
  }

  void TearDown() override {
    web_contents_content_->RemoveObserver(observer_.get());
    web_contents_content_ = nullptr;
    tab_helper_.reset();

    content::RenderViewHostTestHarness::TearDown();
  }

  void NavigateTo(GURL url,
                  bool keep_loading = false,
                  bool is_same_page = false,
                  std::string title = "") {
    if (title.empty()) {
      title = base::StrCat({url.host(), url.path()});
    }
    std::unique_ptr<content::NavigationSimulator> simulator =
        content::NavigationSimulator::CreateRendererInitiated(url, main_rfh());

    simulator->SetKeepLoading(keep_loading);

    if (is_same_page) {
      simulator->CommitSameDocument();
    } else {
      simulator->Commit();
    }
    SimulateTitleChange(base::UTF8ToUTF16(title));
    EXPECT_EQ(web_contents()->GetLastCommittedURL(), url);
  }

  void SimulateTitleChange(const std::u16string& title) {
    web_contents()->UpdateTitleForEntry(controller().GetLastCommittedEntry(),
                                        title);
  }

  void SimulateLoadFinished() {
    web_contents_content_->DidFinishLoad(main_rfh(),
                                         web_contents()->GetLastCommittedURL());
  }

  void GetPageContent(
      AssociatedWebContentsContent::FetchPageContentCallback callback,
      std::string_view invalidation_token) {
    web_contents_content_->GetPageContent(std::move(callback),
                                          invalidation_token);
  }

  void GetScreenshots(
      mojom::ConversationHandler::GetScreenshotsCallback callback) {
    web_contents_content_->GetScreenshots(std::move(callback));
  }

  void GetContentTools(
      AssociatedContentDelegate::GetContentToolsCallback callback) {
    web_contents_content_->GetContentTools(std::move(callback));
  }

  void TitleWasSet(content::NavigationEntry* entry) {
    web_contents_content_->TitleWasSet(entry);
  }

  content::TestWebContents* test_web_contents() {
    return static_cast<content::TestWebContents*>(web_contents());
  }

  void ExpectPageContent(
      base::test::TestFuture<std::string, bool, std::string>& future,
      const std::string& expected_content,
      bool expected_is_video = false) {
    auto [content, is_video, invalidation_token] = future.Get();
    EXPECT_EQ(content, expected_content);
    EXPECT_EQ(is_video, expected_is_video);
    EXPECT_TRUE(invalidation_token.empty());
  }

  FakeAIPageContentAgent* SetUpFakeAIPageContentAgent() {
    content::RenderFrameHostTester::For(main_rfh())
        ->InitializeRenderFrameIfNeeded();
    test_api_ = std::make_unique<service_manager::InterfaceProvider::TestApi>(
        main_rfh()->GetRemoteInterfaces());
    fake_agent_ = std::make_unique<FakeAIPageContentAgent>();
    test_api_->SetBinderForName(
        blink::mojom::AIPageContentAgent::Name_,
        base::BindRepeating(&FakeAIPageContentAgent::Bind,
                            base::Unretained(fake_agent_.get())));
    return fake_agent_.get();
  }

 protected:
  NiceMock<favicon::MockFaviconService> favicon_service_;
  tabs::MockTabInterface tab_;
  std::unique_ptr<AIChatTabHelper> tab_helper_;
  std::unique_ptr<NiceMock<MockAssociatedContentObserver>> observer_;
  raw_ptr<AssociatedWebContentsContent> web_contents_content_;
  raw_ptr<MockPrintPreviewExtractor, DanglingUntriaged>
      print_preview_extractor_;
  raw_ptr<MockPageContentFetcher, DanglingUntriaged> page_content_fetcher_;
  bool is_print_preview_supported_ = true;
  std::unique_ptr<service_manager::InterfaceProvider::TestApi> test_api_;
  std::unique_ptr<FakeAIPageContentAgent> fake_agent_;
};

INSTANTIATE_TEST_SUITE_P(
    ,
    AssociatedWebContentsContentUnitTest,
    ::testing::Bool(),
    [](const testing::TestParamInfo<
        AssociatedWebContentsContentUnitTest::ParamType>& info) {
      return absl::StrFormat("PrintPreview_%s",
                             info.param ? "Enabled" : "Disabled");
    });

TEST_P(AssociatedWebContentsContentUnitTest, OnNewPage) {
  EXPECT_CALL(*observer_, OnRequestArchive).Times(3);
  NavigateTo(GURL("https://www.brave.com"));
  NavigateTo(GURL("https://www.brave.com/1"));
  NavigateTo(GURL("https://www.brave.com/2"));

  // Going back should notify navigated
  EXPECT_CALL(*observer_, OnRequestArchive).Times(1);
  content::NavigationSimulator::GoBack(web_contents());

  // Same with going forward
  EXPECT_CALL(*observer_, OnRequestArchive).Times(1);
  content::NavigationSimulator::GoForward(web_contents());

  // Same-document navigation should not call OnNewPage if page title is the
  // same
  EXPECT_CALL(*observer_, OnRequestArchive).Times(0);
  NavigateTo(GURL("https://www.brave.com/2/3"), false, true, "www.brave.com/2");
  testing::Mock::VerifyAndClearExpectations(&observer_);
  // ...unless the page title changes before the next navigation.
  EXPECT_CALL(*observer_, OnRequestArchive).Times(1);
  SimulateTitleChange(u"New Title");
  testing::Mock::VerifyAndClearExpectations(&observer_);
  // Back same-document navigation doesn't get a different title event
  // so let's check it's still detected as a new page if the navigation
  // results in a title difference.
  EXPECT_CALL(*observer_, OnRequestArchive).Times(1);
  content::NavigationSimulator::GoBack(web_contents());
  testing::Mock::VerifyAndClearExpectations(&observer_);

  // Title changes after different-document navigation should not
  // trigger OnNewPage.
  EXPECT_CALL(*observer_, OnRequestArchive(_)).Times(1);
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://www.brave.com/3"));
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_CALL(*observer_, OnRequestArchive(_)).Times(0);
  SimulateTitleChange(u"Another New Title");
  testing::Mock::VerifyAndClearExpectations(&observer_);
}

TEST_P(AssociatedWebContentsContentUnitTest, Reload_KeepsContentAssociated) {
  NavigateTo(GURL("https://www.brave.com"));
  const std::string uuid = web_contents_content_->uuid();

  // A reload is the same logical page, so it is neither archived nor treated
  // as a new page.
  EXPECT_CALL(*observer_, OnRequestArchive).Times(0);
  EXPECT_CALL(*observer_, OnNewPage).Times(0);
  content::NavigationSimulator::Reload(web_contents());
  testing::Mock::VerifyAndClearExpectations(observer_.get());

  // The reload reuses the navigation entry, so the content id is unchanged.
  EXPECT_EQ(uuid, web_contents_content_->uuid());
  EXPECT_EQ(controller().GetLastCommittedEntry()->GetUniqueID(),
            web_contents_content_->content_id());
  EXPECT_EQ(GURL("https://www.brave.com"), web_contents_content_->url());
}

TEST_P(AssociatedWebContentsContentUnitTest,
       Reload_RedirectIsTreatedAsANewPage) {
  NavigateTo(GURL("https://www.brave.com"));
  const std::string uuid = web_contents_content_->uuid();

  // A reload that redirects elsewhere lands on a different page, so it is
  // archived and re-identified like any other navigation.
  EXPECT_CALL(*observer_, OnRequestArchive).Times(1);
  auto simulator = content::NavigationSimulator::CreateBrowserInitiated(
      GURL("https://www.brave.com"), web_contents());
  simulator->SetReloadType(content::ReloadType::NORMAL);
  simulator->Start();
  simulator->Redirect(GURL("https://www.example.com/login"));
  simulator->Commit();
  testing::Mock::VerifyAndClearExpectations(observer_.get());

  EXPECT_NE(uuid, web_contents_content_->uuid());
  EXPECT_EQ(GURL("https://www.example.com/login"),
            web_contents_content_->url());
}

TEST_P(AssociatedWebContentsContentUnitTest,
       Reload_NavigatingToSameUrlIsNotAReload) {
  NavigateTo(GURL("https://www.brave.com"));

  // Navigating to the URL the tab is already on is a new page, not a reload.
  EXPECT_CALL(*observer_, OnRequestArchive).Times(1);
  NavigateTo(GURL("https://www.brave.com"));
}

TEST_P(AssociatedWebContentsContentUnitTest,
       Reload_BrowserInitiatedNavigationToSameUrlKeepsContentIdInSync) {
  NavigateTo(GURL("https://www.brave.com"));

  // A browser-initiated navigation to the current URL is converted to a
  // reload, and Chromium reassigns the committed entry's unique id at commit
  // time, so the content must not keep its previous id.
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://www.brave.com"));
  EXPECT_EQ(controller().GetLastCommittedEntry()->GetUniqueID(),
            web_contents_content_->content_id());
}

TEST_P(AssociatedWebContentsContentUnitTest, GetPageContent_HasContent) {
  constexpr char kExpectedText[] = "This is the way.";
  // Add whitespace to ensure it's trimmed
  constexpr char kSuppliedText[] = "   \n    This is the way.   \n  ";
  // A url that doesn't by itself trigger print preview extraction.
  NavigateTo(GURL("https://www.brave.com"));
  EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
      .WillOnce(base::test::RunOnceCallback<1>(kSuppliedText, false, ""));
  // Note: No need to mock CaptureImages since print preview hosts
  // are not triggered when regular content is available
  base::MockCallback<AssociatedWebContentsContent::FetchPageContentCallback>
      callback;
  EXPECT_CALL(callback, Run(kExpectedText, false, ""));
  GetPageContent(callback.Get(), "");
}

TEST_P(AssociatedWebContentsContentUnitTest, GetPageContent_VideoContent) {
  // A url that doesn't by itself trigger print preview extraction.
  NavigateTo(GURL("https://www.brave.com"));
  EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
      .WillOnce(base::test::RunOnceCallback<1>("", true, ""));
  // Note: No need to mock CaptureImages since print preview hosts
  // are not triggered for video content
  base::MockCallback<AssociatedWebContentsContent::FetchPageContentCallback>
      callback;
  EXPECT_CALL(callback, Run("", true, ""));
  GetPageContent(callback.Get(), "");
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_PrintPreviewTriggeringURL) {
  // A url that triggers print preview extraction - should return empty content
  // to allow autoscreenshots mechanism to handle server-side OCR
  for (const auto& host : screenshot::kPrintPreviewRetrievalHosts) {
    NavigateTo(GURL(base::StrCat({"https://", host})));
    if (is_print_preview_supported_) {
      // PrintPreview returns empty content to trigger autoscreenshots
      EXPECT_CALL(*page_content_fetcher_, FetchPageContent).Times(0);
    } else {
      EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
          .WillOnce(base::test::RunOnceCallback<1>("", false, ""));
    }
    // Expect empty content which will trigger autoscreenshots in real
    // usage. Use TestFuture to wait for the async AIPageContentAgent
    // fallback that triggers when fetcher returns empty on loaded pages.
    base::test::TestFuture<std::string, bool, std::string> future;
    GetPageContent(future.GetCallback(), "");
    ExpectPageContent(future, "");
  }
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_PrintPreviewTriggeringURLFailed) {
  // A url that does by itself trigger print preview extraction.
  NavigateTo(GURL("https://docs.google.com"));
  // Don't fallback to regular fetch on failed print preview extraction.
  if (print_preview_extractor_) {
    EXPECT_CALL(*page_content_fetcher_, FetchPageContent).Times(0);
    // Print preview now returns empty content directly
  } else {
    EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
        .WillOnce(base::test::RunOnceCallback<1>("", false, ""));
  }
  base::test::TestFuture<std::string, bool, std::string> future;
  GetPageContent(future.GetCallback(), "");
  ExpectPageContent(future, "");
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_PrintPreviewTriggeringUrlWaitForLoad) {
  // A url that does by itself trigger print preview extraction.
  NavigateTo(GURL("https://docs.google.com"), /*keep_loading=*/true);
  base::MockCallback<AssociatedWebContentsContent::FetchPageContentCallback>
      callback;
  // Not epecting callback to be run until page load.
  EXPECT_CALL(callback, Run).Times(0);
  if (is_print_preview_supported_) {
    // Nothing should be called until page load
    EXPECT_CALL(*page_content_fetcher_, FetchPageContent).Times(0);
    // No CaptureImages calls expected until page loads
    GetPageContent(callback.Get(), "");
    testing::Mock::VerifyAndClearExpectations(&page_content_fetcher_);
    testing::Mock::VerifyAndClearExpectations(&print_preview_extractor_);
    testing::Mock::VerifyAndClearExpectations(&callback);

    // Simulate page load should trigger check again and, even with
    // empty content, callback should run.
    EXPECT_CALL(callback, Run("", false, ""));
    EXPECT_CALL(*page_content_fetcher_, FetchPageContent).Times(0);
    // Print preview now returns empty content directly
    SimulateLoadFinished();

    testing::Mock::VerifyAndClearExpectations(&page_content_fetcher_);
    testing::Mock::VerifyAndClearExpectations(&print_preview_extractor_);
    testing::Mock::VerifyAndClearExpectations(&callback);
  } else {
    // FetchPageContent will not wait for page load. Let's test that
    // the re-try will wait for page load. Use TestFuture since the
    // AIPageContentAgent fallback is async after page load.
    EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
        .WillRepeatedly(
            base::test::RunOnceCallbackRepeatedly<1>("", false, ""));
    base::test::TestFuture<std::string, bool, std::string> future;
    GetPageContent(future.GetCallback(), "");

    // Simulate page load should trigger check again and, even with
    // empty content, callback should run after fallback completes.
    SimulateLoadFinished();
    ExpectPageContent(future, "");

    testing::Mock::VerifyAndClearExpectations(&page_content_fetcher_);
  }
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_ClearPendingCallbackOnNavigation) {
  const GURL initial_url =
      GURL(is_print_preview_supported_ ? "https://docs.google.com"
                                       : "https://www.example.com");
  for (const bool is_same_document : {false, true}) {
    SCOPED_TRACE(testing::Message() << "Same document: " << is_same_document);
    NavigateTo(initial_url,
               /*keep_loading=*/true);
    base::MockCallback<AssociatedWebContentsContent::FetchPageContentCallback>
        callback;
    EXPECT_CALL(callback, Run).Times(0);
    if (!is_print_preview_supported_) {
      EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
          .WillOnce(base::test::RunOnceCallback<1>("", false, ""));
    }
    GetPageContent(callback.Get(), "");
    testing::Mock::VerifyAndClearExpectations(&callback);

    // Navigatng should result in our pending callback being run with no content
    // and no content extraction initiated.
    EXPECT_CALL(*page_content_fetcher_, FetchPageContent).Times(0);
    // No CaptureImages calls expected during navigation
    EXPECT_CALL(callback, Run("", false, ""));
    NavigateTo(initial_url.Resolve("/2"), /*keep_loading=*/true,
               is_same_document);
    testing::Mock::VerifyAndClearExpectations(&callback);
    testing::Mock::VerifyAndClearExpectations(&page_content_fetcher_);
    if (is_print_preview_supported_) {
      testing::Mock::VerifyAndClearExpectations(&print_preview_extractor_);
    }
  }
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_NoFallbackWhenNotPDF) {
  NavigateTo(GURL("https://www.brave.com"));
#if BUILDFLAG(ENABLE_PDF)
  ASSERT_FALSE(pdf::PDFDocumentHelper::MaybeGetForWebContents(*web_contents()));
#endif  // BUILDFLAG(ENABLE_PDF)

  content::WebContentsTester::For(web_contents())
      ->SetMainFrameMimeType("text/html");

  EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
      .WillOnce(base::test::RunOnceCallback<1>("HTML content", false, ""));

  base::test::TestFuture<std::string, bool, std::string> future;
  GetPageContent(future.GetCallback(), "");

  ExpectPageContent(future, "HTML content");

  testing::Mock::VerifyAndClearExpectations(&page_content_fetcher_);
}

// Tests for GetScreenshots method decision logic
TEST_P(AssociatedWebContentsContentUnitTest, GetScreenshots_PrintPreviewHost) {
  // Test that print preview hosts use CaptureImages when delegate is available
  NavigateTo(GURL("https://docs.google.com/document"));

  base::test::TestFuture<std::optional<std::vector<mojom::UploadedFilePtr>>>
      future;

  if (is_print_preview_supported_) {
    // Should use print preview extraction
    EXPECT_CALL(*print_preview_extractor_, CaptureImages)
        .WillOnce(base::test::RunOnceCallback<0>(
            base::expected<std::vector<std::vector<uint8_t>>, std::string>(
                std::vector<std::vector<uint8_t>>{{0x89, 0x50, 0x4E, 0x47}})));
  }

  GetScreenshots(future.GetCallback());

  auto result = future.Take();
  if (is_print_preview_supported_) {
    // Should receive screenshots when print preview is supported
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(result->empty());
  } else {
    // When print preview is not supported, should return empty result
    EXPECT_FALSE(result.has_value());
  }
}

TEST_P(AssociatedWebContentsContentUnitTest, GetScreenshots_RegularHost) {
  // Test that regular hosts use FullScreenshotter (we can't easily mock this)
  NavigateTo(GURL("https://www.example.com"));

  base::test::TestFuture<std::optional<std::vector<mojom::UploadedFilePtr>>>
      future;

  if (is_print_preview_supported_) {
    // Print preview extractor should NOT be called for regular hosts
    EXPECT_CALL(*print_preview_extractor_, CaptureImages).Times(0);
  }

  // Note: We can't easily mock FullScreenshotter since it's created internally,
  // but we can verify that CaptureImages is not called on the print preview
  // extractor
  GetScreenshots(future.GetCallback());

  // The result should be provided by FullScreenshotter
  auto result = future.Take();
  // We can't predict the exact result since FullScreenshotter behavior
  // depends on the actual rendering, but we can verify the call completed
}

TEST_P(AssociatedWebContentsContentUnitTest, GetScreenshots_MultipleHosts) {
  // Test all print preview hosts
  for (const auto& host : screenshot::kPrintPreviewRetrievalHosts) {
    SCOPED_TRACE(testing::Message() << "Testing host: " << host);
    NavigateTo(GURL(base::StrCat({"https://", host, "/document"})));

    base::test::TestFuture<std::optional<std::vector<mojom::UploadedFilePtr>>>
        future;

    if (is_print_preview_supported_) {
      // Should use print preview extraction for all print preview hosts
      EXPECT_CALL(*print_preview_extractor_, CaptureImages)
          .WillOnce(base::test::RunOnceCallback<0>(
              base::expected<std::vector<std::vector<uint8_t>>, std::string>(
                  std::vector<std::vector<uint8_t>>{
                      {0x89, 0x50, 0x4E, 0x47}})));
    }

    GetScreenshots(future.GetCallback());

    auto result = future.Take();
    if (is_print_preview_supported_) {
      ASSERT_TRUE(result.has_value());
      EXPECT_FALSE(result->empty());
    } else {
      EXPECT_FALSE(result.has_value());
    }

    if (is_print_preview_supported_) {
      testing::Mock::VerifyAndClearExpectations(&print_preview_extractor_);
    }
  }
}

TEST_P(AssociatedWebContentsContentUnitTest, GetScreenshots_PrintPreviewError) {
  // Test error handling when print preview extraction fails
  NavigateTo(GURL("https://docs.google.com/document"));

  base::test::TestFuture<std::optional<std::vector<mojom::UploadedFilePtr>>>
      future;

  if (is_print_preview_supported_) {
    // Simulate print preview extraction error
    EXPECT_CALL(*print_preview_extractor_, CaptureImages)
        .WillOnce(base::test::RunOnceCallback<0>(
            base::unexpected<std::string>("Print preview extraction failed")));
  }

  GetScreenshots(future.GetCallback());

  auto result = future.Take();
  // Should return empty result on error or when not supported
  EXPECT_FALSE(result.has_value());
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_FallbackExtractsContent) {
  // When the primary fetcher returns empty on a loaded page, the
  // AIPageContentAgent fallback should extract text from the page.
  auto* agent = SetUpFakeAIPageContentAgent();
  agent->SetResponse(CreateAIPageContentWithText("Fallback content"));

  NavigateTo(GURL("https://www.example.com"));
  EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
      .WillOnce(base::test::RunOnceCallback<1>("", false, ""));

  base::test::TestFuture<std::string, bool, std::string> future;
  GetPageContent(future.GetCallback(), "");
  ExpectPageContent(future, "Fallback content");
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_FallbackReturnsEmptyWhenAgentFails) {
  // When both the primary fetcher and AIPageContentAgent return empty,
  // the callback should receive empty content.
  auto* agent = SetUpFakeAIPageContentAgent();
  agent->SetResponse(nullptr);

  NavigateTo(GURL("https://www.example.com"));
  EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
      .WillOnce(base::test::RunOnceCallback<1>("", false, ""));

  base::test::TestFuture<std::string, bool, std::string> future;
  GetPageContent(future.GetCallback(), "");
  ExpectPageContent(future, "");
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_NoFallbackForVideo) {
  // Video content should not trigger the AIPageContentAgent fallback
  // even when the content string is empty.
  NavigateTo(GURL("https://www.example.com"));
  EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
      .WillOnce(base::test::RunOnceCallback<1>("", true, ""));

  base::MockCallback<AssociatedWebContentsContent::FetchPageContentCallback>
      callback;
  EXPECT_CALL(callback, Run("", true, ""));
  GetPageContent(callback.Get(), "");
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetPageContent_FallbackHandlesNonLiveFrame) {
  // When the main frame is not live, the fallback should return empty
  // without crashing.
  NavigateTo(GURL("https://www.example.com"));
  EXPECT_CALL(*page_content_fetcher_, FetchPageContent)
      .WillOnce(base::test::RunOnceCallback<1>("", false, ""));

  // Mark the renderer as crashed so IsRenderFrameLive() returns false.
  content::WebContentsTester::For(web_contents())
      ->SetIsCrashed(base::TERMINATION_STATUS_PROCESS_CRASHED, 0);

  base::test::TestFuture<std::string, bool, std::string> future;
  GetPageContent(future.GetCallback(), "");
  ExpectPageContent(future, "");
}

// Tests for the WebMCP script-tool plumbing. AssociatedWebContentsContent
// asks blink's AIPageContentAgent for the page's set of script tools and
// converts each entry into a ScriptTool. Behaviour is gated on the
// enable-webmcp-testing flag end-to-end, but at the brave layer the contract
// is just: "given a populated AIPageContent response, expose one Tool per
// entry in frame_data->script_tools". These tests fake that response.
TEST_P(AssociatedWebContentsContentUnitTest,
       GetContentTools_ReturnsToolsFromFrameData) {
  auto* agent = SetUpFakeAIPageContentAgent();
  std::vector<blink::mojom::ScriptToolPtr> script_tools;
  script_tools.push_back(MakeScriptTool("search", "Search the page"));
  script_tools.push_back(
      MakeScriptTool("summarize", "Summarize the article",
                     R"({"type":"object","properties":{}})"));
  agent->SetResponse(
      CreateAIPageContentWithScriptTools(std::move(script_tools)));

  NavigateTo(GURL("https://www.example.com"));

  base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> future;
  GetContentTools(future.GetCallback());
  auto tools = future.Take();
  // ScriptTool prefixes names with "web_" and the sanitized host
  // ("https://www.example.com" → "www_example_com") and embeds the host plus
  // the page-provided description in the description so the LLM has the
  // website-attribution context. Only the host is used (not the full path) to
  // keep the name within Bedrock's 64-char tool-name limit.
  ASSERT_EQ(2u, tools.size());
  EXPECT_EQ(tools[0]->Name(), "web_www_example_com_search");
  EXPECT_NE(std::string(tools[0]->Description()).find("Search the page"),
            std::string::npos);
  EXPECT_EQ(tools[1]->Name(), "web_www_example_com_summarize");
  EXPECT_NE(std::string(tools[1]->Description()).find("Summarize the article"),
            std::string::npos);
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetContentTools_NoToolsWhenFrameDataEmpty) {
  auto* agent = SetUpFakeAIPageContentAgent();
  // CreateAIPageContentWithText leaves script_tools empty.
  agent->SetResponse(CreateAIPageContentWithText("hello"));

  NavigateTo(GURL("https://www.example.com"));

  base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> future;
  GetContentTools(future.GetCallback());
  EXPECT_TRUE(future.Take().empty());
}

TEST_P(AssociatedWebContentsContentUnitTest, GetContentTools_NullResponse) {
  // If the renderer drops the call (no model context, feature disabled, etc.)
  // the WrapCallbackWithDefaultInvokeIfNotRun helper delivers a null result
  // and the callback must still fire with an empty list.
  auto* agent = SetUpFakeAIPageContentAgent();
  agent->SetResponse(nullptr);

  NavigateTo(GURL("https://www.example.com"));

  base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> future;
  GetContentTools(future.GetCallback());
  EXPECT_TRUE(future.Take().empty());
}

TEST_P(AssociatedWebContentsContentUnitTest,
       GetContentTools_DroppedConnectionReturnsEmpty) {
  // When the renderer goes away, the agent's interface request is dropped and
  // GetAIPageContent never responds. The WrapCallbackWithDefaultInvokeIfNotRun
  // helper must still deliver a null result so the callback fires with an empty
  // list rather than hanging.
  NavigateTo(GURL("https://www.example.com"));
  content::WebContentsTester::For(web_contents())
      ->SetIsCrashed(base::TERMINATION_STATUS_PROCESS_CRASHED, 0);

  base::test::TestFuture<std::vector<std::unique_ptr<Tool>>> future;
  GetContentTools(future.GetCallback());
  EXPECT_TRUE(future.Take().empty());
}

#if BUILDFLAG(ENABLE_PDF)
TEST_P(AssociatedWebContentsContentUnitTest, GetScreenshots_PDFContent) {
  // Test that PDF content uses print preview extraction
  NavigateTo(GURL("https://example.com/document.pdf"));

  // Set the main frame MIME type to PDF
  content::WebContentsTester::For(web_contents())
      ->SetMainFrameMimeType(pdf::kPDFMimeType);

  base::test::TestFuture<std::optional<std::vector<mojom::UploadedFilePtr>>>
      future;

  if (is_print_preview_supported_) {
    // Should use print preview extraction for PDFs even on non-print-preview
    // hosts
    EXPECT_CALL(*print_preview_extractor_, CaptureImages)
        .WillOnce(base::test::RunOnceCallback<0>(
            base::expected<std::vector<std::vector<uint8_t>>, std::string>(
                std::vector<std::vector<uint8_t>>{{0x25, 0x50, 0x44, 0x46}})));
  }

  GetScreenshots(future.GetCallback());

  auto result = future.Take();
  if (is_print_preview_supported_) {
    // When print preview is supported, should receive screenshots from print
    // preview extraction
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(result->empty());
  }
  // When print preview is not supported, PDFs fall back to FullScreenshotter
  // We can't predict the exact FullScreenshotter result, but the call should
  // complete
}
#endif  // BUILDFLAG(ENABLE_PDF)

}  // namespace ai_chat
