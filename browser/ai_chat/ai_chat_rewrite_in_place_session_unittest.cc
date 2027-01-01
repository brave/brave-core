// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/ai_chat_rewrite_in_place_session.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/app/brave_command_ids.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/engine/mock_engine_consumer.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "content/test/test_render_frame_host.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/dom/dom_node_id.h"
#include "third_party/blink/public/mojom/input/focus_type.mojom.h"
#include "ui/gfx/geometry/rect.h"
#include "url/gurl.h"

namespace ai_chat {

namespace {

using ::testing::_;

constexpr char kSelectedText[] = "Original text";
constexpr char16_t kSelectedText16[] = u"Original text";
constexpr blink::DOMNodeIdType kFieldId(7);
constexpr blink::DOMNodeIdType kOtherFieldId(8);

// Models the selection in the page's focused field: `Replace()` swaps it for
// new text and `Undo()` restores what the last `Replace()` swapped out.
class FakeEditor : public AIChatRewriteInPlaceSession::Editor {
 public:
  explicit FakeEditor(std::u16string& text) : text_(text) {}

  void Undo() override {
    if (history_.empty()) {
      return;
    }
    *text_ = std::move(history_.back());
    history_.pop_back();
  }

  void Replace(const std::u16string& text) override {
    history_.push_back(*text_);
    *text_ = text;
  }

 private:
  const raw_ref<std::u16string> text_;
  std::vector<std::u16string> history_;
};

EngineConsumer::GenerationResultData CompletionData(const std::string& text) {
  return EngineConsumer::GenerationResultData(
      mojom::ConversationEntryEvent::NewCompletionEvent(
          mojom::CompletionEvent::New(text)),
      /*model_key=*/std::nullopt);
}

}  // namespace

class AIChatRewriteInPlaceSessionTest : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    NavigateAndCommit(GURL("https://a.test/"));
    FocusWebContentsOnMainFrame();
    FocusElement(main_rfh(), kFieldId);
  }

  // Reports to the browser, as the renderer would, that the editable element
  // `node_id` in `frame` has focus.
  void FocusElement(content::RenderFrameHost* frame,
                    blink::DOMNodeIdType node_id) {
    static_cast<content::TestRenderFrameHost*>(frame)->FocusedElementChanged(
        /*is_editable_element=*/true, /*is_richly_editable_element=*/false,
        gfx::Rect(), blink::mojom::FocusType::kMouse, node_id);
  }

  // Reports to the browser that an element in `frame` that isn't editable has
  // focus.
  void FocusNonEditableElement(content::RenderFrameHost* frame) {
    static_cast<content::TestRenderFrameHost*>(frame)->FocusedElementChanged(
        /*is_editable_element=*/false, /*is_richly_editable_element=*/false,
        gfx::Rect(), blink::mojom::FocusType::kMouse, blink::DOMNodeIdType());
  }

  // Returns an engine that expects one rewrite and keeps its callbacks, so the
  // test can stream the response.
  std::unique_ptr<MockEngineConsumer> CreateEngine() {
    auto engine = std::make_unique<MockEngineConsumer>();
    EXPECT_CALL(*engine, GenerateRewriteSuggestion(
                             kSelectedText, mojom::ActionType::IMPROVE, _, _))
        .WillOnce([this](const std::string& text, mojom::ActionType action_type,
                         EngineConsumer::GenerationDataCallback data_callback,
                         EngineConsumer::GenerationCompletedCallback callback) {
          data_callback_ = std::move(data_callback);
          completed_callback_ = std::move(callback);
        });
    return engine;
  }

  bool CanStart() {
    return AIChatRewriteInPlaceSession::CanStart(
        *web_contents(), main_rfh()->GetWeakDocumentPtr());
  }

  // Starts rewriting the field focused in the main frame.
  void StartRewrite() {
    AIChatRewriteInPlaceSession::Start(
        *web_contents(), main_rfh()->GetWeakDocumentPtr(), kSelectedText,
        mojom::ActionType::IMPROVE, CreateEngine(), failure_.GetCallback());
    UseFakeEditor();
  }

  // Makes the running session write to `field_text_`.
  void UseFakeEditor() {
    AIChatRewriteInPlaceSession* session = GetSession();
    ASSERT_TRUE(session);
    session->SetEditorForTesting(std::make_unique<FakeEditor>(field_text_));
  }

  void ReceiveText(const std::string& text) {
    data_callback_.Run(CompletionData(text));
  }

  void Succeed() { std::move(completed_callback_).Run(CompletionData("")); }

  void Fail() {
    std::move(completed_callback_)
        .Run(base::unexpected(mojom::APIError::ConnectionIssue));
  }

  AIChatRewriteInPlaceSession* GetSession() {
    return AIChatRewriteInPlaceSession::FromWebContents(web_contents());
  }

  // Returns a cross-site child frame of the main frame.
  content::RenderFrameHost* AddChildFrame() {
    content::RenderFrameHost* child =
        content::RenderFrameHostTester::For(main_rfh())->AppendChild("child");
    return content::NavigationSimulator::NavigateAndCommitFromDocument(
        GURL("https://b.test/"), child);
  }

  std::u16string field_text_ = kSelectedText16;
  EngineConsumer::GenerationDataCallback data_callback_;
  EngineConsumer::GenerationCompletedCallback completed_callback_;
  base::test::TestFuture<mojom::APIError> failure_;
};

TEST_F(AIChatRewriteInPlaceSessionTest, WritesEachChunkWhileFieldFocused) {
  StartRewrite();

  ReceiveText("Better");
  EXPECT_EQ(field_text_, u"Better");
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better text");

  Succeed();
  EXPECT_EQ(field_text_, u"Better text");
  EXPECT_FALSE(GetSession());
  EXPECT_FALSE(failure_.IsReady());
}

TEST_F(AIChatRewriteInPlaceSessionTest, RestoresOriginalTextOnFailure) {
  StartRewrite();
  ReceiveText("Bet");

  Fail();
  EXPECT_EQ(field_text_, kSelectedText16);
  EXPECT_EQ(failure_.Get(), mojom::APIError::ConnectionIssue);
  EXPECT_FALSE(GetSession());
}

TEST_F(AIChatRewriteInPlaceSessionTest, CannotStartWithoutEditableFocus) {
  EXPECT_TRUE(CanStart());

  FocusNonEditableElement(main_rfh());
  EXPECT_FALSE(CanStart());
}

TEST_F(AIChatRewriteInPlaceSessionTest, CannotStartWhenAnotherFrameFocused) {
  content::RenderFrameHost* child = AddChildFrame();
  FocusWebContentsOnFrame(child);
  FocusElement(child, kOtherFieldId);

  EXPECT_FALSE(CanStart());
}

TEST_F(AIChatRewriteInPlaceSessionTest, StopsWhenFocusMovesToChildFrame) {
  content::RenderFrameHost* child = AddChildFrame();
  StartRewrite();
  ReceiveText("Better");

  // Only the frame's focus changes, so no element focus change reaches the
  // browser before the next chunk.
  FocusWebContentsOnFrame(child);
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better");
  EXPECT_FALSE(GetSession());
}

TEST_F(AIChatRewriteInPlaceSessionTest, StopsWhenFocusMovesToAnotherElement) {
  StartRewrite();
  ReceiveText("Better");

  FocusElement(main_rfh(), kOtherFieldId);
  EXPECT_FALSE(GetSession());
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better");
}

TEST_F(AIChatRewriteInPlaceSessionTest, StopsWhenMainFrameNavigates) {
  StartRewrite();
  ReceiveText("Better");

  NavigateAndCommit(GURL("https://b.test/"));
  EXPECT_FALSE(GetSession());
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better");
}

TEST_F(AIChatRewriteInPlaceSessionTest, KeepsWritingWhenChildFrameNavigates) {
  content::RenderFrameHost* child = AddChildFrame();
  StartRewrite();
  ReceiveText("Better");

  content::NavigationSimulator::NavigateAndCommitFromDocument(
      GURL("https://c.test/"), child);
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better text");
  EXPECT_TRUE(GetSession());
}

TEST_F(AIChatRewriteInPlaceSessionTest,
       KeepsWritingAfterSameDocumentNavigation) {
  StartRewrite();
  ReceiveText("Better");

  content::NavigationSimulator::CreateRendererInitiated(
      GURL("https://a.test/#section"), main_rfh())
      ->CommitSameDocument();
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better text");
  EXPECT_TRUE(GetSession());
}

TEST_F(AIChatRewriteInPlaceSessionTest, SkipsUndoOnFailureWhenFieldNotFocused) {
  content::RenderFrameHost* child = AddChildFrame();
  StartRewrite();
  ReceiveText("Better");

  FocusWebContentsOnFrame(child);
  Fail();
  // The partial rewrite stays, and no error is shown.
  EXPECT_EQ(field_text_, u"Better");
  EXPECT_FALSE(failure_.IsReady());
  EXPECT_FALSE(GetSession());
}

// The context menu doesn't start a rewrite while one runs in the tab, but
// `Start()` still ends the running one so that two never write into one tab.
TEST_F(AIChatRewriteInPlaceSessionTest, StartEndsRunningSession) {
  StartRewrite();
  ReceiveText("Better");
  auto first_data_callback = data_callback_;

  StartRewrite();
  first_data_callback.Run(CompletionData(" text"));
  EXPECT_EQ(field_text_, u"Better");
  ReceiveText("Best");
  EXPECT_EQ(field_text_, u"Best");
}

TEST_F(AIChatRewriteInPlaceSessionTest, DropsChunksAfterTabCloses) {
  StartRewrite();
  ReceiveText("Better");

  DeleteContents();
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better");
}

// Runs rewrite commands from a context menu. When a rewrite doesn't start in
// place, the menu takes its side panel path instead, which does nothing in
// this test because the page isn't in a tab.
class AIChatRewriteInPlaceSessionMenuTest
    : public AIChatRewriteInPlaceSessionTest {
 protected:
  // A context menu that is never shown.
  class TestContextMenu : public RenderViewContextMenu {
   public:
    using RenderViewContextMenu::RenderViewContextMenu;
    void Show() override {}
  };

  AIChatRewriteInPlaceSessionMenuTest() {
    // Pin the features the menu's in-place rewrite gate reads, so a test that
    // expects no rewrite in place can't pass only because one is off.
    scoped_feature_list_.InitWithFeaturesAndParameters(
        {{features::kAIChat, {{features::kAIChatSSE.name, "true"}}},
         {features::kContextMenuRewriteInPlace, {}}},
        {});
  }

  void SetUp() override {
    AIChatRewriteInPlaceSessionTest::SetUp();
    SetUserOptedIn(profile()->GetPrefs(), true);
  }

  // Runs the Improve command of a context menu opened on the editable node
  // `node_id` in the main frame, with `engine` for a rewrite in place.
  void RunImproveCommand(blink::DOMNodeIdType node_id,
                         std::unique_ptr<EngineConsumer> engine) {
    content::ContextMenuParams params;
    params.is_editable = true;
    params.selection_text = kSelectedText16;
    params.form_field_dom_node_id = {main_rfh()->GetWeakDocumentPtr(), node_id};
    TestContextMenu menu(*main_rfh(), params, /*is_paste_enabled=*/false,
                         /*is_paste_and_match_style_enabled=*/false);
    menu.SetAIEngineForTesting(std::move(engine));
    menu.ExecuteCommand(IDC_AI_CHAT_CONTEXT_IMPROVE, /*event_flags=*/0);
  }

  // Returns an engine that fails the test if it's asked for a rewrite.
  std::unique_ptr<MockEngineConsumer> CreateUnusedEngine() {
    auto engine = std::make_unique<MockEngineConsumer>();
    EXPECT_CALL(*engine, GenerateRewriteSuggestion).Times(0);
    return engine;
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// The rewrite goes to the element that has focus, which can differ from the
// node the menu was opened on, such as a focused child of a `contenteditable`
// element.
TEST_F(AIChatRewriteInPlaceSessionMenuTest, RewritesFocusedElement) {
  RunImproveCommand(kOtherFieldId, CreateEngine());
  UseFakeEditor();

  ReceiveText("Better");
  EXPECT_EQ(field_text_, u"Better");
  Succeed();
  EXPECT_FALSE(GetSession());
}

TEST_F(AIChatRewriteInPlaceSessionMenuTest,
       DoesNotRewriteInPlaceWithoutEditableFocus) {
  FocusNonEditableElement(main_rfh());

  RunImproveCommand(kFieldId, CreateUnusedEngine());
  EXPECT_FALSE(GetSession());
}

TEST_F(AIChatRewriteInPlaceSessionMenuTest,
       DoesNotRewriteInPlaceWhileRewriteRuns) {
  RunImproveCommand(kFieldId, CreateEngine());
  UseFakeEditor();
  ReceiveText("Better");

  RunImproveCommand(kFieldId, CreateUnusedEngine());
  ReceiveText(" text");
  EXPECT_EQ(field_text_, u"Better text");
}

}  // namespace ai_chat
