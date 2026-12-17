// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_AI_CHAT_AI_CHAT_GENERATION_STATUS_BROWSERTEST_BASE_H_
#define BRAVE_BROWSER_AI_CHAT_AI_CHAT_GENERATION_STATUS_BROWSERTEST_BASE_H_

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/location.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/ai_chat/ai_chat_conversation_ui_browsertest_base.h"
#include "brave/components/ai_chat/core/browser/tools/mock_tool.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "ui/message_center/public/cpp/notification.h"

class NotificationDisplayServiceTester;

namespace base {
class CommandLine;
}

namespace content {
class WebContents;
}

namespace ai_chat {

// Base class for tests of a conversation that generates in the background, i.e.
// with no UI connected to it, and of its notifications. Its mock engine's
// responses stay in progress until the test releases them.
class AIChatGenerationStatusBrowserTestBase
    : public AIChatConversationUIBrowserTestBase {
 public:
  AIChatGenerationStatusBrowserTestBase();
  ~AIChatGenerationStatusBrowserTestBase() override;

  void SetUpCommandLine(base::CommandLine* command_line) override;
  void SetUpOnMainThread() override;
  void TearDownOnMainThread() override;

 protected:
  std::vector<message_center::Notification> GetNotifications();

  // Creates a conversation with a mock engine and, with no UI connected,
  // submits a message to it. Returns the response the engine is asked for,
  // which stays in progress until it is released.
  MockGenerateCallbacks StartBackgroundGeneration();

  // Adds a tool to the background conversation, which asks for the user's
  // permission until it is granted.
  MockTool* AddPermissionTool();

  // Releases a held response with a use of AddPermissionTool()'s tool.
  void RequestPermissionToolUse(MockGenerateCallbacks response);

  // A WebContents ignores hidden updates until it has been shown, which may
  // not happen on bots whose window is off screen. Call this while |contents|
  // shows, and only hide contents that are out of the window.
  static void MarkShown(content::WebContents* contents);

  void ClickNotification(std::string_view uuid);

  // Returns the entries frame's committed conversation UUID, or empty if none.
  std::string CurrentConversationUuid();

  // Shows the background conversation in browser()'s side panel. Returns the
  // panel's contents, or null if it didn't open.
  content::WebContents* OpenPanelOnConversation();

  // Shows a completion notification for |uuid| in browser()'s profile, asserts
  // it is the only one, clicks it, and checks that it dismisses.
  void ShowAndClickNotification(
      const std::string& uuid,
      base::Location location = base::Location::Current());

  // Streams |event| as part of a held response, without releasing it.
  static void SendEvent(const MockGenerateCallbacks& response,
                        mojom::ConversationEntryEventPtr event);

  // Releases a held response with |event| as its last content. After a tool
  // use event the conversation runs the tool and then asks the engine for the
  // next response, so hold that one first with
  // SetupMockGenerateAssistantResponse().
  static void ReleaseResponse(MockGenerateCallbacks response,
                              mojom::ConversationEntryEventPtr event);

  // Releases a held response with a text answer, which ends the turn. With no
  // UI connected the service may then unload the conversation, so this drops
  // the pointers to its handler and engine.
  void CompleteResponse(MockGenerateCallbacks response);

  base::test::ScopedFeatureList scoped_feature_list_;
  std::unique_ptr<NotificationDisplayServiceTester> notification_tester_;
  int notifications_shown_ = 0;
};

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_AI_CHAT_AI_CHAT_GENERATION_STATUS_BROWSERTEST_BASE_H_
