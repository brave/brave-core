// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/ai_chat_generation_status_browsertest_base.h"

#include <optional>
#include <utility>
#include <variant>

#include "base/command_line.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/types/expected.h"
#include "brave/browser/ai_chat/ai_chat_notification_helper.h"
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_side_panel_utils.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/tools/mock_tool_provider.h"
#include "brave/components/ai_chat/core/common/ai_chat_urls.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "chrome/browser/notifications/notification_display_service_tester.h"
#include "chrome/browser/notifications/notification_handler.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_switches.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ai_chat {

namespace {

constexpr char kPermissionToolName[] = "permission_tool";

}  // namespace

AIChatGenerationStatusBrowserTestBase::AIChatGenerationStatusBrowserTestBase() {
  scoped_feature_list_.InitAndEnableFeature(
      features::kAIChatCompletionNotifications);
}

AIChatGenerationStatusBrowserTestBase::
    ~AIChatGenerationStatusBrowserTestBase() = default;

void AIChatGenerationStatusBrowserTestBase::SetUpCommandLine(
    base::CommandLine* command_line) {
  AIChatConversationUIBrowserTestBase::SetUpCommandLine(command_line);
  // The tests wait on pages in background tabs, whose renderers run at a
  // lower priority. On Mac CI that timed those waits out.
  command_line->AppendSwitch(switches::kDisableRendererBackgrounding);
}

void AIChatGenerationStatusBrowserTestBase::SetUpOnMainThread() {
  AIChatConversationUIBrowserTestBase::SetUpOnMainThread();
  notification_tester_ = std::make_unique<NotificationDisplayServiceTester>(
      browser()->GetProfile());
  // Count each one shown, as showing one again replaces it.
  notification_tester_->SetNotificationAddedClosure(
      base::BindLambdaForTesting([this] { ++notifications_shown_; }));
}

void AIChatGenerationStatusBrowserTestBase::TearDownOnMainThread() {
  notification_tester_.reset();
  AIChatConversationUIBrowserTestBase::TearDownOnMainThread();
}

std::vector<message_center::Notification>
AIChatGenerationStatusBrowserTestBase::GetNotifications() {
  return notification_tester_->GetDisplayedNotificationsForType(
      NotificationHandler::Type::AI_CHAT);
}

MockGenerateCallbacks
AIChatGenerationStatusBrowserTestBase::StartBackgroundGeneration() {
  CreateConversationWithMockEngine();
  auto future = SetupMockGenerateAssistantResponse();
  conversation_handler_->SubmitHumanConversationEntry("Background question",
                                                      std::nullopt);
  MockGenerateCallbacks response = future->Take();
  EXPECT_FALSE(conversation_handler_->IsAnyClientConnected());
  return response;
}

MockTool* AIChatGenerationStatusBrowserTestBase::AddPermissionTool() {
  auto* tool_provider = conversation_handler_->AddToolProviderForTesting(
      std::make_unique<testing::NiceMock<MockToolProvider>>());
  auto* tool = tool_provider->AddToolForTesting(
      std::make_unique<testing::NiceMock<MockTool>>(kPermissionToolName));
  auto granted = std::make_shared<bool>(false);
  ON_CALL(*tool, RequiresUserInteractionBeforeHandling)
      .WillByDefault([granted](const mojom::ToolUseEvent&)
                         -> std::variant<bool, mojom::PermissionChallengePtr> {
        if (*granted) {
          return false;
        }
        return mojom::PermissionChallenge::New();
      });
  ON_CALL(*tool, UserPermissionGranted).WillByDefault([granted](auto&&...) {
    *granted = true;
  });
  return tool;
}

void AIChatGenerationStatusBrowserTestBase::RequestPermissionToolUse(
    MockGenerateCallbacks response) {
  ReleaseResponse(std::move(response),
                  mojom::ConversationEntryEvent::NewToolUseEvent(
                      CreateToolUseEvent(kPermissionToolName, "tool_use")));
}

// static
void AIChatGenerationStatusBrowserTestBase::MarkShown(
    content::WebContents* contents) {
  contents->UpdateWebContentsVisibility(content::Visibility::VISIBLE);
}

void AIChatGenerationStatusBrowserTestBase::ClickNotification(
    std::string_view uuid) {
  notification_tester_->SimulateClick(
      NotificationHandler::Type::AI_CHAT,
      base::StrCat({kAIChatNotificationIdPrefix, uuid}), std::nullopt,
      std::nullopt);
}

std::string AIChatGenerationStatusBrowserTestBase::CurrentConversationUuid() {
  auto* frame = GetConversationEntriesFrame();
  return frame ? std::string(
                     ConversationUUIDFromURL(frame->GetLastCommittedURL()))
               : std::string();
}

content::WebContents*
AIChatGenerationStatusBrowserTestBase::OpenPanelOnConversation() {
  const auto& uuid = conversation_handler_->get_conversation_uuid();
  OpenConversationInSidePanel(browser()->GetProfile(), uuid);
  auto* panel = GetSidePanelWebContents(browser());
  if (!panel) {
    return nullptr;
  }
  MarkShown(panel);
  if (!base::test::RunUntil(
          [&] { return conversation_handler_->IsAnyClientVisible(); })) {
    return nullptr;
  }
  conversation_rfh_ = panel->GetPrimaryMainFrame();
  return base::test::RunUntil([&] { return CurrentConversationUuid() == uuid; })
             ? panel
             : nullptr;
}

void AIChatGenerationStatusBrowserTestBase::ShowAndClickNotification(
    const std::string& uuid,
    base::Location location) {
  SCOPED_TRACE(location.ToString());
  AIChatNotificationHelper(browser()->GetProfile())
      .ShowCompletionNotification(uuid, u"", /*needs_approval=*/false);
  ASSERT_EQ(GetNotifications().size(), 1u);
  ClickNotification(uuid);
  EXPECT_TRUE(GetNotifications().empty());
}

// static
void AIChatGenerationStatusBrowserTestBase::SendEvent(
    const MockGenerateCallbacks& response,
    mojom::ConversationEntryEventPtr event) {
  response.data_callback.Run(
      EngineConsumer::GenerationResultData(std::move(event), std::nullopt));
}

// static
void AIChatGenerationStatusBrowserTestBase::ReleaseResponse(
    MockGenerateCallbacks response,
    mojom::ConversationEntryEventPtr event) {
  SendEvent(response, std::move(event));
  std::move(response.completed_callback)
      .Run(base::ok(
          EngineConsumer::GenerationResultData(nullptr, std::nullopt)));
}

void AIChatGenerationStatusBrowserTestBase::CompleteResponse(
    MockGenerateCallbacks response) {
  ReleaseResponse(std::move(response),
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("Background answer")));
  conversation_handler_ = nullptr;
  mock_engine_ = nullptr;
}

}  // namespace ai_chat
