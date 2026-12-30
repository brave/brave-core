/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/callback.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/types/expected.h"
#include "brave/app/brave_command_ids.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/engine/mock_engine_consumer.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

using ::testing::_;

// Leo's rewrite in place must only edit the document the context menu was
// opened on, like upstream's editing commands.
class RewriteInPlaceBrowserTest : public InProcessBrowserTest {
 public:
  RewriteInPlaceBrowserTest() {
    // Pin features so the tests don't depend on their compiled-in defaults.
    scoped_feature_list_.InitWithFeaturesAndParameters(
        {{ai_chat::features::kAIChat,
          {{ai_chat::features::kAIChatSSE.name, "true"}}},
         {ai_chat::features::kContextMenuRewriteInPlace, {}},
         {ai_chat::features::kAIChatGlobalSidePanelEverywhere, {}}},
        {});
  }

 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    ASSERT_TRUE(embedded_test_server()->Start());
    ai_chat::SetUserOptedIn(browser()->GetProfile()->GetPrefs(), true);

    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL(
                       "a.com", "/cross_site_iframe_factory.html?a(b)")));
    ASSERT_TRUE(subframe());
    // Editing commands require the page's view to have keyboard focus.
    web_contents()->Focus();
#if !BUILDFLAG(IS_MAC)
    ASSERT_TRUE(main_frame()->GetView()->HasFocus());
#endif
    main_frame()->GetRenderWidgetHost()->Focus();
    // A renderer focuses the main frame if its page gains focus with no frame
    // focused. Wait for that so it can't undo the test's focus changes.
    main_frame()->ForEachRenderFrameHost([](content::RenderFrameHost* frame) {
      ASSERT_TRUE(
          content::ExecJs(frame, "", content::EXECUTE_SCRIPT_NO_USER_GESTURE));
    });
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  content::RenderFrameHost* main_frame() {
    return web_contents()->GetPrimaryMainFrame();
  }

  content::RenderFrameHost* subframe() {
    return content::ChildFrameAt(main_frame(), 0);
  }

  // Adds a textarea to `frame` and focuses it, which makes `frame` the focused
  // frame.
  void AddFocusedTextarea(content::RenderFrameHost* frame) {
    ASSERT_TRUE(content::ExecJs(frame, R"(
      window.textarea = document.createElement('textarea');
      textarea.style.cssText = 'position:fixed;inset:0;width:100%;height:100%';
      document.body.appendChild(textarea);
    )",
                                content::EXECUTE_SCRIPT_NO_USER_GESTURE));
    FocusTextarea(frame);
  }

  // Focuses the textarea that `AddFocusedTextarea()` added to `frame`.
  void FocusTextarea(content::RenderFrameHost* frame) {
    ASSERT_TRUE(content::ExecJs(frame, "textarea.focus()",
                                content::EXECUTE_SCRIPT_NO_USER_GESTURE));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return web_contents()->GetFocusedFrame() == frame; }));
  }

  // Types into `frame`'s focused textarea, which gives it an edit to undo.
  void TypeText(content::RenderFrameHost* frame, const std::string& text) {
    ASSERT_TRUE(content::ExecJs(
        frame,
        content::JsReplace("document.execCommand('insertText', false, $1)",
                           text),
        content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  }

  // Creates the menu that a right click on `frame`'s textarea would open, with
  // text selected.
  std::unique_ptr<TestRenderViewContextMenu> CreateMenuForTextarea(
      content::RenderFrameHost* frame) {
    content::ContextMenuParams params;
    params.is_editable = true;
    params.selection_text = u"text to rewrite";
    auto menu = std::make_unique<TestRenderViewContextMenu>(*frame, params);
    menu->Init();
    return menu;
  }

  // Runs a rewrite on `menu` and keeps the engine's response pending until
  // `StreamRewrite()` and `CompleteRewrite()` deliver it.
  void StartRewrite(TestRenderViewContextMenu& menu) {
    auto engine = std::make_unique<ai_chat::MockEngineConsumer>();
    EXPECT_CALL(*engine, GenerateRewriteSuggestion(_, _, _, _))
        .WillOnce(
            [this](
                const std::string&, ai_chat::mojom::ActionType,
                ai_chat::EngineConsumer::GenerationDataCallback data_callback,
                ai_chat::EngineConsumer::GenerationCompletedCallback
                    completed_callback) {
              data_callback_ = std::move(data_callback);
              completed_callback_ = std::move(completed_callback);
            });
    menu.SetAIEngineForTesting(std::move(engine));

    menu.ExecuteCommand(IDC_AI_CHAT_CONTEXT_SHORTEN, /*event_flags=*/0);

    ASSERT_TRUE(data_callback_);
    ASSERT_TRUE(completed_callback_);
  }

  void StreamRewrite(const std::string& text) {
    data_callback_.Run(MakeResultData(text));
  }

  void CompleteRewrite() {
    std::move(completed_callback_).Run(base::ok(MakeResultData("")));
  }

  // Returns the text in `frame`'s textarea once the frame's widget has handled
  // its input, which includes the edits that the rewrite sent.
  content::EvalJsResult GetTextareaValue(content::RenderFrameHost* frame) {
    content::RunUntilInputProcessed(frame->GetRenderWidgetHost());
    return content::EvalJs(frame, "textarea.value",
                           content::EXECUTE_SCRIPT_NO_USER_GESTURE);
  }

  // Waits until the text in `frame`'s textarea is `expected`, and returns it.
  content::EvalJsResult WaitForTextareaValue(content::RenderFrameHost* frame,
                                             const std::string& expected) {
    return content::EvalJs(frame,
                           content::JsReplace(R"(
      new Promise(resolve => {
        const check = () => {
          if (textarea.value === $1) {
            resolve(textarea.value);
          }
        };
        check();
        textarea.addEventListener('input', check);
      })
    )",
                                              expected),
                           content::EXECUTE_SCRIPT_NO_USER_GESTURE);
  }

 private:
  static ai_chat::EngineConsumer::GenerationResultData MakeResultData(
      const std::string& text) {
    return ai_chat::EngineConsumer::GenerationResultData(
        ai_chat::mojom::ConversationEntryEvent::NewCompletionEvent(
            ai_chat::mojom::CompletionEvent::New(text)),
        /*model_key=*/std::nullopt);
  }

  base::test::ScopedFeatureList scoped_feature_list_;
  ai_chat::EngineConsumer::GenerationDataCallback data_callback_;
  ai_chat::EngineConsumer::GenerationCompletedCallback completed_callback_;
};

IN_PROC_BROWSER_TEST_F(RewriteInPlaceBrowserTest, RewritesSourceFrame) {
  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(main_frame()));
  std::unique_ptr<TestRenderViewContextMenu> menu =
      CreateMenuForTextarea(main_frame());

  ASSERT_NO_FATAL_FAILURE(StartRewrite(*menu));
  StreamRewrite("ab");
  // The second chunk undoes the first and replaces it with the whole text.
  StreamRewrite("cd");
  CompleteRewrite();

  ASSERT_EQ("abcd", WaitForTextareaValue(main_frame(), "abcd"));
}

IN_PROC_BROWSER_TEST_F(RewriteInPlaceBrowserTest,
                       NotStartedWhenSubframeTakesFocusFromSourceFrame) {
  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(main_frame()));
  std::unique_ptr<TestRenderViewContextMenu> menu =
      CreateMenuForTextarea(main_frame());

  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(subframe()));

  // The command isn't a rewrite in place anymore, so it must not ask the engine
  // for one.
  auto engine = std::make_unique<ai_chat::MockEngineConsumer>();
  EXPECT_CALL(*engine, GenerateRewriteSuggestion(_, _, _, _)).Times(0);
  menu->SetAIEngineForTesting(std::move(engine));
  menu->ExecuteCommand(IDC_AI_CHAT_CONTEXT_SHORTEN, /*event_flags=*/0);

  EXPECT_EQ("", GetTextareaValue(main_frame()));
  EXPECT_EQ("", GetTextareaValue(subframe()));
}

IN_PROC_BROWSER_TEST_F(RewriteInPlaceBrowserTest,
                       DroppedWhenSubframeTakesFocusFromSourceFrameMidStream) {
  // The subframe has an edit that the rewrite's undo would revert if it went
  // there.
  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(subframe()));
  ASSERT_NO_FATAL_FAILURE(TypeText(subframe(), "typed"));
  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(main_frame()));
  std::unique_ptr<TestRenderViewContextMenu> menu =
      CreateMenuForTextarea(main_frame());

  ASSERT_NO_FATAL_FAILURE(StartRewrite(*menu));
  StreamRewrite("ab");
  ASSERT_EQ("ab", WaitForTextareaValue(main_frame(), "ab"));

  ASSERT_NO_FATAL_FAILURE(FocusTextarea(subframe()));
  StreamRewrite("cd");
  // Returning focus doesn't resume the rewrite: it missed a chunk, and the
  // document may have changed meanwhile.
  ASSERT_NO_FATAL_FAILURE(FocusTextarea(main_frame()));
  StreamRewrite("ef");
  CompleteRewrite();

  EXPECT_EQ("typed", GetTextareaValue(subframe()));
  EXPECT_EQ("ab", GetTextareaValue(main_frame()));
}
