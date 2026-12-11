/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <optional>

#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "brave/app/brave_command_ids.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"

// The context menu's Force Paste must only paste into the document the menu was
// opened on, like upstream's Paste and Paste and Match Style.
class ForcePasteBrowserTest : public InProcessBrowserTest {
 public:
  static constexpr char kClipboardText[] = "text copied from another app";

 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    ASSERT_TRUE(embedded_test_server()->Start());
    clipboard_.emplace();
    clipboard_->SetText(kClipboardText);

    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL(
                       "a.com", "/cross_site_iframe_factory.html?a(b)")));
    ASSERT_TRUE(subframe());
    main_frame()->GetRenderWidgetHost()->Focus();
    // A renderer focuses the main frame if its page gains focus with no frame
    // focused. Wait for that so it can't undo the test's focus changes.
    main_frame()->ForEachRenderFrameHost([](content::RenderFrameHost* frame) {
      ASSERT_TRUE(
          content::ExecJs(frame, "", content::EXECUTE_SCRIPT_NO_USER_GESTURE));
    });
  }

  void TearDownOnMainThread() override {
    clipboard_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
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
      textarea.focus();
    )",
                                content::EXECUTE_SCRIPT_NO_USER_GESTURE));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return web_contents()->GetFocusedFrame() == frame; }));
  }

  // Creates the menu that a right click on `frame`'s textarea would open.
  std::unique_ptr<TestRenderViewContextMenu> CreateMenuForTextarea(
      content::RenderFrameHost* frame) {
    content::ContextMenuParams params;
    params.is_editable = true;
    auto menu = std::make_unique<TestRenderViewContextMenu>(*frame, params);
    menu->Init();
    return menu;
  }

  // Returns the text in `frame`'s textarea once the frame's widget has handled
  // its input, which includes the paste.
  content::EvalJsResult GetPastedText(content::RenderFrameHost* frame) {
    // Force Paste reads the clipboard asynchronously, so let that finish.
    base::RunLoop().RunUntilIdle();
    content::RunUntilInputProcessed(frame->GetRenderWidgetHost());
    return content::EvalJs(frame, "textarea.value",
                           content::EXECUTE_SCRIPT_NO_USER_GESTURE);
  }

 private:
  std::optional<content::BrowserTestClipboardScope> clipboard_;
};

IN_PROC_BROWSER_TEST_F(ForcePasteBrowserTest, PastesIntoSourceFrame) {
  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(subframe()));
  std::unique_ptr<TestRenderViewContextMenu> menu =
      CreateMenuForTextarea(subframe());

  menu->ExecuteCommand(IDC_CONTENT_CONTEXT_FORCE_PASTE, /*event_flags=*/0);

  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(subframe(), "textarea.value",
                           content::EXECUTE_SCRIPT_NO_USER_GESTURE) ==
           kClipboardText;
  }));
}

IN_PROC_BROWSER_TEST_F(ForcePasteBrowserTest,
                       DroppedWhenParentTakesFocusFromSourceSubframe) {
  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(subframe()));
  std::unique_ptr<TestRenderViewContextMenu> menu =
      CreateMenuForTextarea(subframe());

  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(main_frame()));

  menu->ExecuteCommand(IDC_CONTENT_CONTEXT_FORCE_PASTE, /*event_flags=*/0);

  EXPECT_EQ("", GetPastedText(main_frame()));
  EXPECT_EQ("", GetPastedText(subframe()));
}

IN_PROC_BROWSER_TEST_F(ForcePasteBrowserTest,
                       DroppedWhenSourceSubframeTakesFocusFromMainFrame) {
  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(main_frame()));
  std::unique_ptr<TestRenderViewContextMenu> menu =
      CreateMenuForTextarea(main_frame());

  ASSERT_NO_FATAL_FAILURE(AddFocusedTextarea(subframe()));

  menu->ExecuteCommand(IDC_CONTENT_CONTEXT_FORCE_PASTE, /*event_flags=*/0);

  EXPECT_EQ("", GetPastedText(main_frame()));
  EXPECT_EQ("", GetPastedText(subframe()));
}
