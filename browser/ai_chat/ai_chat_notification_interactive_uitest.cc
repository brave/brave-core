// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <utility>

#include "base/test/run_until.h"
#include "brave/browser/ai_chat/ai_chat_generation_status_browsertest_base.h"
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_side_panel_utils.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/base_window.h"

namespace ai_chat {

// Notification clicks that depend on which window is active. Browser tests run
// in parallel, where another test's window can take activation.
class AIChatNotificationInteractiveUITest
    : public AIChatGenerationStatusBrowserTestBase {};

IN_PROC_BROWSER_TEST_F(AIChatNotificationInteractiveUITest,
                       ClickingNotificationKeepsActiveMatchingTab) {
  auto response = StartBackgroundGeneration();
  const auto uuid = conversation_handler_->get_conversation_uuid();
  NavigateToConversationUI(uuid);
  NavigateToConversationUI(uuid);
  auto* tabs = browser()->GetTabStripModel();
  auto* active = tabs->GetActiveWebContents();
  const int count = tabs->count();

  // A click may already be queued when the conversation becomes visible.
  ShowAndClickNotification(uuid);
  EXPECT_EQ(tabs->GetActiveWebContents(), active);
  EXPECT_EQ(tabs->count(), count);

  auto* other = CreateBrowser(browser()->GetProfile());
  NavigateToConversationUI(uuid, other);
  ui_test_utils::WaitUntilBrowserBecomeActive(other);
  auto* other_tabs = other->GetTabStripModel();
  auto* target = other_tabs->GetActiveWebContents();
  const int other_count = other_tabs->count();
  other_tabs->ActivateTabAt(0);
  ShowAndClickNotification(uuid);
  EXPECT_EQ(other_tabs->GetActiveWebContents(), target);
  EXPECT_EQ(other_tabs->count(), other_count);
  EXPECT_EQ(tabs->GetActiveWebContents(), active);
  EXPECT_EQ(tabs->count(), count);
  CompleteResponse(std::move(response));
}

IN_PROC_BROWSER_TEST_F(AIChatNotificationInteractiveUITest,
                       ClickingNotificationPrefersTabInAnotherWindow) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const auto uuid = conversation_handler_->get_conversation_uuid();
  auto* panel = OpenPanelOnConversation();
  ASSERT_TRUE(panel);

  auto* other = CreateBrowser(browser()->GetProfile());
  NavigateToConversationUI(uuid, other);
  auto* tabs = other->GetTabStripModel();
  auto* target = tabs->GetActiveWebContents();
  tabs->ActivateTabAt(0);
  browser()->GetWindow()->Activate();
  ui_test_utils::WaitUntilBrowserBecomeActive(browser());
  const int count = browser()->GetTabStripModel()->count();
  const int other_count = tabs->count();
  ShowAndClickNotification(uuid);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), count);
  EXPECT_EQ(tabs->count(), other_count);
  EXPECT_EQ(tabs->GetActiveWebContents(), target);
  EXPECT_EQ(GetSidePanelWebContents(browser()), panel);
  EXPECT_TRUE(
      base::test::RunUntil([&] { return other->GetWindow()->IsActive(); }));
  CompleteResponse(std::move(response));
}

IN_PROC_BROWSER_TEST_F(AIChatNotificationInteractiveUITest,
                       ClickingApprovalNotificationFocusesOpenPanel) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  auto* handler = conversation_handler_.get();
  const auto uuid = handler->get_conversation_uuid();
  EXPECT_CALL(*AddPermissionTool(), UseTool).Times(0);
  auto* panel = OpenPanelOnConversation();
  ASSERT_TRUE(panel);

  auto* other = CreateBrowser(browser()->GetProfile());
  ui_test_utils::WaitUntilBrowserBecomeActive(other);
  panel->UpdateWebContentsVisibility(content::Visibility::HIDDEN);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !handler->IsAnyClientVisible(); }));
  RequestPermissionToolUse(std::move(response));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return GetNotifications().size() == 1u; }));

  const int count = browser()->GetTabStripModel()->count();
  const int other_count = other->GetTabStripModel()->count();
  ClickNotification(uuid);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), count);
  EXPECT_EQ(other->GetTabStripModel()->count(), other_count);
  ASSERT_EQ(GetSidePanelWebContents(browser()), panel);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return browser()->GetWindow()->IsActive(); }));
  MarkShown(panel);
  ASSERT_EQ(CurrentConversationUuid(), uuid);
  EXPECT_TRUE(
      VerifyConversationFrameElementState("permission-allow-once-button"));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return handler->IsAnyClientVisible(); }));
  EXPECT_TRUE(GetNotifications().empty());
}

}  // namespace ai_chat
