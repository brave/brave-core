// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "base/command_line.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/test/test_timeouts.h"
#include "base/types/expected.h"
#include "brave/browser/ai_chat/ai_chat_conversation_ui_browsertest_base.h"
#include "brave/browser/ai_chat/ai_chat_notification_handler.h"
#include "brave/browser/ai_chat/ai_chat_notification_helper.h"
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_side_panel_utils.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/tools/mock_tool.h"
#include "brave/components/ai_chat/core/browser/tools/mock_tool_provider.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/browser/tools/tool_utils.h"
#include "brave/components/ai_chat/core/common/ai_chat_urls.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/application_lifetime_desktop.h"
#include "chrome/browser/notifications/notification_display_service_tester.h"
#include "chrome/browser/notifications/notification_handler.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_source.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/grit/brave_components_strings.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_switches.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/message_center/public/cpp/notification.h"

namespace ai_chat {

namespace {

// What a row of the full page's conversation list shows: the data-testid of
// its indicator in conversations_list/index.tsx, each of which ends in
// "-indicator", or one of the first two values.
constexpr std::string_view kNoRow = "no row";
constexpr std::string_view kNoIndicator = "no indicator";
constexpr std::string_view kGeneratingIndicator = "generating-indicator";
constexpr std::string_view kCompletedIndicator = "completed-indicator";
constexpr std::string_view kAwaitingUserInputIndicator =
    "awaiting-user-input-indicator";

constexpr char kPermissionToolName[] = "permission_tool";

// A JS function returning what the row of conversation $1 shows, with $2 for
// kNoRow and $3 for kNoIndicator. JsReplace turns `$$` into `$`.
constexpr char kReadRowIndicatorFunction[] = R"(
  () => {
    const row = document.querySelector(
        '[data-testid="conversation-item-' + $1 + '"]')
    if (!row) {
      return $2
    }
    return row.querySelector('[data-testid$$="-indicator"]')?.dataset.testid
        ?? $3
  }
)";

// Called with kReadRowIndicatorFunction: resolves with its result once that is
// $4, checking on each DOM change, or with whatever it is after $5 ms. Rejects
// if it throws, rather than leaving the test to time out.
constexpr char kWaitForRowIndicatorScript[] = R"(
  ((read) => new Promise((resolve, reject) => {
    const settle = () => {
      observer.disconnect()
      clearTimeout(timer)
      try {
        resolve(read())
      } catch (e) {
        reject(e)
      }
    }
    const check = () => {
      try {
        if (read() !== $4) {
          return
        }
      } catch {}
      settle()
    }
    const observer = new MutationObserver(check)
    const timer = setTimeout(settle, $5)
    observer.observe(document, { childList: true, subtree: true })
    check()
  }))
)";

// Called with kReadRowIndicatorFunction: records the row's indicator now and
// each time it changes, in window.rowIndicators, so one the row shows only
// briefly is still recorded. Returns the first value.
constexpr char kRecordRowIndicatorsScript[] = R"(
  ((read) => {
    const recorded = [read()]
    new MutationObserver(() => {
      const value = read()
      if (value !== recorded.at(-1)) {
        recorded.push(value)
      }
    }).observe(document, {
      childList: true,
      subtree: true,
      attributes: true,
      attributeFilter: ['data-testid'],
    })
    window.rowIndicators = recorded
    return recorded[0]
  })
)";

}  // namespace

// Tests what the full page's conversation list and the completion notification
// show for a conversation that generates in the background, i.e. with no UI
// connected to it. Its mock engine's responses stay in progress until the test
// releases them.
class AIChatGenerationStatusBrowserTest
    : public AIChatConversationUIBrowserTestBase {
 public:
  AIChatGenerationStatusBrowserTest() {
    scoped_feature_list_.InitAndEnableFeature(
        features::kAIChatCompletionNotifications);
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    AIChatConversationUIBrowserTestBase::SetUpCommandLine(command_line);
    // The tests wait on pages in background tabs, whose renderers run at a
    // lower priority. On Mac CI that timed those waits out.
    command_line->AppendSwitch(switches::kDisableRendererBackgrounding);
  }

  void SetUpOnMainThread() override {
    AIChatConversationUIBrowserTestBase::SetUpOnMainThread();
    notification_tester_ = std::make_unique<NotificationDisplayServiceTester>(
        browser()->GetProfile());
    // Count each one shown, as showing one again replaces it.
    notification_tester_->SetNotificationAddedClosure(
        base::BindLambdaForTesting([this] { ++notifications_shown_; }));
  }

  void TearDownOnMainThread() override {
    notification_tester_.reset();
    AIChatConversationUIBrowserTestBase::TearDownOnMainThread();
  }

 protected:
  std::vector<message_center::Notification> GetNotifications() {
    return notification_tester_->GetDisplayedNotificationsForType(
        NotificationHandler::Type::AI_CHAT);
  }

  // Opens the full page on a new chat in a new foreground tab and returns its
  // frame. Every other conversation in its list is then a background one.
  content::RenderFrameHost* OpenFullPageOnNewChat() {
    NavigateToConversationUI("");
    return conversation_rfh_;
  }

  // Creates a conversation with a mock engine and, with no UI connected,
  // submits a message to it. Returns the response the engine is asked for,
  // which stays in progress until it is released.
  MockGenerateCallbacks StartBackgroundGeneration() {
    CreateConversationWithMockEngine();
    auto future = SetupMockGenerateAssistantResponse();
    conversation_handler_->SubmitHumanConversationEntry("Background question",
                                                        std::nullopt);
    MockGenerateCallbacks response = future->Take();
    EXPECT_FALSE(conversation_handler_->IsAnyClientConnected());
    return response;
  }

  // Adds a tool named kPermissionToolName to the background conversation,
  // which asks for the user's permission until it is granted.
  MockTool* AddPermissionTool() {
    auto* tool_provider = conversation_handler_->AddToolProviderForTesting(
        std::make_unique<testing::NiceMock<MockToolProvider>>());
    auto* tool = tool_provider->AddToolForTesting(
        std::make_unique<testing::NiceMock<MockTool>>(kPermissionToolName));
    auto granted = std::make_shared<bool>(false);
    ON_CALL(*tool, RequiresUserInteractionBeforeHandling)
        .WillByDefault(
            [granted](const mojom::ToolUseEvent&)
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

  void RequestPermissionToolUse(MockGenerateCallbacks response) {
    ReleaseResponse(std::move(response),
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        CreateToolUseEvent(kPermissionToolName, "tool_use")));
  }

  // A WebContents ignores hidden updates until it has been shown, which may
  // not happen on bots whose window is off screen. Call this while |contents|
  // shows, and only hide contents that are out of the window.
  static void MarkShown(content::WebContents* contents) {
    contents->UpdateWebContentsVisibility(content::Visibility::VISIBLE);
  }

  void ClickNotification(std::string_view uuid) {
    notification_tester_->SimulateClick(
        NotificationHandler::Type::AI_CHAT,
        base::StrCat({kAIChatNotificationIdPrefix, uuid}), std::nullopt,
        std::nullopt);
  }

  std::string CurrentConversationUuid() {
    auto* frame = GetConversationEntriesFrame();
    return frame ? std::string(
                       ConversationUUIDFromURL(frame->GetLastCommittedURL()))
                 : std::string();
  }

  content::WebContents* OpenPanelOnConversation() {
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
    return base::test::RunUntil(
               [&] { return CurrentConversationUuid() == uuid; })
               ? panel
               : nullptr;
  }

  void ShowAndClickNotification(const std::string& uuid) {
    AIChatNotificationHelper(browser()->GetProfile())
        .ShowCompletionNotification(uuid, u"", /*needs_approval=*/false);
    ASSERT_EQ(GetNotifications().size(), 1u);
    ClickNotification(uuid);
    EXPECT_TRUE(GetNotifications().empty());
  }

  // Waits until a UI is connected to conversation |uuid|, which may have been
  // unloaded since it finished.
  bool WaitForClientConnected(std::string_view uuid) {
    return base::test::RunUntil([&] {
      ConversationHandler* handler = service_->GetConversation(uuid);
      return handler && handler->IsAnyClientConnected();
    });
  }

  // Closes the page NavigateToConversationUI() last opened and waits until the
  // background conversation has no client connected.
  void CloseConversationUI() {
    TabStripModel* tab_strip = browser()->GetTabStripModel();
    const int index = tab_strip->GetIndexOfWebContents(
        content::WebContents::FromRenderFrameHost(conversation_rfh_));
    conversation_rfh_ = nullptr;
    tab_strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !conversation_handler_->IsAnyClientConnected(); }));
  }

  // Streams |event| as part of a held response, without releasing it.
  static void SendEvent(const MockGenerateCallbacks& response,
                        mojom::ConversationEntryEventPtr event) {
    response.data_callback.Run(
        EngineConsumer::GenerationResultData(std::move(event), std::nullopt));
  }

  // Releases a held response with |event| as its last content. After a tool
  // use event the conversation runs the tool and then asks the engine for the
  // next response, so hold that one first with
  // SetupMockGenerateAssistantResponse().
  static void ReleaseResponse(MockGenerateCallbacks response,
                              mojom::ConversationEntryEventPtr event) {
    SendEvent(response, std::move(event));
    std::move(response.completed_callback)
        .Run(base::ok(
            EngineConsumer::GenerationResultData(nullptr, std::nullopt)));
  }

  // Releases a held response with a text answer, which ends the turn. With no
  // UI connected the service may then unload the conversation, so this drops
  // the pointers to its handler and engine.
  void CompleteResponse(MockGenerateCallbacks response) {
    ReleaseResponse(std::move(response),
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Background answer")));
    conversation_handler_ = nullptr;
    mock_engine_ = nullptr;
  }

  // Waits until the row of conversation |uuid| in |page|'s conversation list
  // shows |expected|, and reports what it shows if that doesn't happen.
  testing::AssertionResult WaitForRowIndicator(
      content::RenderFrameHost* page,
      std::string_view uuid,
      std::string_view expected,
      base::Location location = base::Location::Current()) {
    const std::string script = content::JsReplace(
        base::StrCat(
            {kWaitForRowIndicatorScript, "(", kReadRowIndicatorFunction, ")"}),
        uuid, kNoRow, kNoIndicator, expected,
        static_cast<int>(TestTimeouts::action_timeout().InMilliseconds()));
    auto result = content::EvalJs(page, script, eval_js_options_);
    if (!result.is_ok()) {
      return testing::AssertionFailure()
             << location.ToString() << ": " << result.ExtractError();
    }
    if (result != expected) {
      return testing::AssertionFailure()
             << location.ToString() << ": row shows '" << result.ExtractString()
             << "', expected '" << expected << "'";
    }
    return testing::AssertionSuccess();
  }

  base::test::ScopedFeatureList scoped_feature_list_;
  std::unique_ptr<NotificationDisplayServiceTester> notification_tester_;
  int notifications_shown_ = 0;
};

// A page open before a background conversation starts gets its generation
// state as events: the spinner while it generates, then the response ready
// dot once it finishes without having been viewed.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       BackgroundConversationShowsGeneratingThenCompleted) {
  content::RenderFrameHost* page = OpenFullPageOnNewChat();

  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  EXPECT_TRUE(WaitForRowIndicator(page, uuid, kGeneratingIndicator));

  CompleteResponse(std::move(response));
  EXPECT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));
}

// Pages opened during and after generation get the state from the service's
// snapshot, and opening the conversation in one of them clears its dot.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       OpeningConversationClearsCompletedIndicator) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();

  // This page keeps its new chat open throughout, so its row for the
  // conversation only loses the dot if the service clears it.
  content::RenderFrameHost* other_page = OpenFullPageOnNewChat();
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kGeneratingIndicator));

  CompleteResponse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kCompletedIndicator));

  content::RenderFrameHost* page = OpenFullPageOnNewChat();
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));

  // Open the conversation from the list, as a click on its row does.
  ASSERT_TRUE(ClickElement(base::StrCat({"conversation-item-", uuid}), page));
  ASSERT_TRUE(WaitForClientConnected(uuid));

  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
}

// A response that finishes in the background shows one notification, with the
// conversation's title in its title and the Leo icon.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       BackgroundCompletionShowsNotification) {
  content::RenderFrameHost* page = OpenFullPageOnNewChat();

  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kGeneratingIndicator));
  EXPECT_EQ(notifications_shown_, 0);

  SendEvent(response, mojom::ConversationEntryEvent::NewConversationTitleEvent(
                          mojom::ConversationTitleEvent::New("Rivers")));
  CompleteResponse(std::move(response));
  // The service shows the notification as it sends the state that adds the
  // dot, so it is there once the dot is.
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));

  EXPECT_EQ(notifications_shown_, 1);
  const auto notifications = GetNotifications();
  ASSERT_EQ(notifications.size(), 1u);
  EXPECT_EQ(notifications[0].id(), base::StrCat({"ai_chat.", uuid}));
  EXPECT_EQ(notifications[0].title(), u"Leo AI - Rivers");
  EXPECT_EQ(notifications[0].message(),
            l10n_util::GetStringUTF16(IDS_AI_CHAT_NOTIFICATION_BODY));
  EXPECT_FALSE(notifications[0].icon().IsEmpty());
}

// Opening the conversation from the page closes its notification, whose title
// is just the product name when the conversation has no title.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       OpeningConversationClosesNotification) {
  content::RenderFrameHost* page = OpenFullPageOnNewChat();

  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  CompleteResponse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));

  const auto notifications = GetNotifications();
  ASSERT_EQ(notifications.size(), 1u);
  EXPECT_EQ(notifications[0].title(),
            l10n_util::GetStringUTF16(IDS_CHAT_UI_TITLE));

  ASSERT_TRUE(ClickElement(base::StrCat({"conversation-item-", uuid}), page));
  EXPECT_TRUE(base::test::RunUntil([&] { return GetNotifications().empty(); }));
  EXPECT_EQ(notifications_shown_, 1);
}

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingNotificationSelectsMatchingTab) {
  OpenFullPageOnNewChat();
  const auto first_uuid = CurrentConversationUuid();
  auto* target = OpenFullPageOnNewChat();
  const auto uuid = CurrentConversationUuid();
  ASSERT_NE(uuid, first_uuid);
  auto* tabs = browser()->GetTabStripModel();
  const int index = tabs->active_index();
  tabs->ActivateTabAt(index - 1);
  ASSERT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(),
            target->GetLastCommittedURL());

  const int count = tabs->count();
  ShowAndClickNotification(uuid);
  EXPECT_EQ(tabs->count(), count);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetPrimaryMainFrame(), target);
}

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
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

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingNotificationIgnoresAnotherProfile) {
  OpenFullPageOnNewChat();
  const auto uuid = CurrentConversationUuid();
  auto* tabs = browser()->GetTabStripModel();
  tabs->ActivateTabAt(0);

  auto* manager = g_browser_process->profile_manager();
  auto& profile = profiles::testing::CreateProfileSync(
      manager, manager->user_data_dir().AppendASCII("OtherProfile"));
  auto* other = CreateBrowser(&profile);
  auto* other_tabs = other->GetTabStripModel();
  const int count = other_tabs->count();
  base::test::TestFuture<void> completed;
  AIChatNotificationHandler().OnClick(
      &profile, GURL(), base::StrCat({kAIChatNotificationIdPrefix, uuid}),
      std::nullopt, std::nullopt, completed.GetCallback());
  EXPECT_TRUE(completed.IsReady());
  EXPECT_EQ(tabs->active_index(), 0);
  ASSERT_EQ(other_tabs->count(), count + 1);
  EXPECT_EQ(other_tabs->GetActiveWebContents()->GetVisibleURL(),
            ConversationUrl(uuid));
}

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingNotificationIgnoresStaleConversation) {
  auto response = StartBackgroundGeneration();
  const auto uuid = conversation_handler_->get_conversation_uuid();
  NavigateToConversationUI(uuid);
  // Change the route before the page has rebound its conversation.
  ASSERT_TRUE(content::ExecJs(
      conversation_rfh_,
      "history.replaceState(null, '', '/11111111-1111-4111-8111-111111111111')",
      eval_js_options_));
  ASSERT_EQ(CurrentConversationUuid(), uuid);
  auto* tabs = browser()->GetTabStripModel();
  const int count = tabs->count();
  ShowAndClickNotification(uuid);
  EXPECT_EQ(tabs->count(), count + 1);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetVisibleURL(),
            ConversationUrl(uuid));
  CompleteResponse(std::move(response));
}

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingNotificationSkipsPanelCoveredByHistory) {
  auto response = StartBackgroundGeneration();
  auto* handler = conversation_handler_.get();
  const auto uuid = handler->get_conversation_uuid();
  ASSERT_TRUE(OpenPanelOnConversation());
  ASSERT_TRUE(ClickElement("conversation-history-menu-item"));
  ASSERT_TRUE(VerifyElementState("conversations-list"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !handler->IsAnyClientVisible(); }));
  CompleteResponse(std::move(response));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return GetNotifications().size() == 1u; }));

  auto* tabs = browser()->GetTabStripModel();
  const int count = tabs->count();
  ClickNotification(uuid);
  ASSERT_EQ(tabs->count(), count + 1);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetVisibleURL(),
            ConversationUrl(uuid));
  EXPECT_TRUE(VerifyElementState("conversations-list"));
  EXPECT_TRUE(GetNotifications().empty());
}

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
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

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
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

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingNotificationRestoresDiscardedTab) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const auto uuid = conversation_handler_->get_conversation_uuid();
  NavigateToConversationUI(uuid);
  auto* tabs = browser()->GetTabStripModel();
  auto* target = tabs->GetActiveTab();
  auto* page = OpenFullPageOnNewChat();
  auto* lifecycle =
      resource_coordinator::TabLifecycleUnitSource::GetTabLifecycleUnitExternal(
          target->GetContents());
  ASSERT_TRUE(lifecycle);
  ASSERT_TRUE(
      lifecycle->DiscardTab(::mojom::LifecycleUnitDiscardReason::URGENT));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !conversation_handler_->IsAnyClientConnected(); }));
  CompleteResponse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));
  ASSERT_EQ(GetNotifications().size(), 1u);

  const int count = tabs->count();
  ClickNotification(uuid);
  EXPECT_EQ(tabs->count(), count);
  EXPECT_EQ(tabs->GetActiveTab(), target);
  EXPECT_TRUE(WaitForRowIndicator(page, uuid, kNoIndicator));
  EXPECT_TRUE(GetNotifications().empty());
}

// Clicking the notification opens the conversation in a new tab, which clears
// its dot and closes the notification.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingNotificationOpensConversation) {
  content::RenderFrameHost* page = OpenFullPageOnNewChat();

  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  CompleteResponse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));
  ASSERT_EQ(GetNotifications().size(), 1u);

  TabStripModel* tab_strip = browser()->GetTabStripModel();
  const int tab_count = tab_strip->count();
  ClickNotification(uuid);
  ASSERT_TRUE(WaitForClientConnected(uuid));
  EXPECT_EQ(tab_strip->count(), tab_count + 1);
  EXPECT_EQ(tab_strip->GetActiveWebContents()->GetLastCommittedURL(),
            ConversationUrl(uuid));

  EXPECT_TRUE(WaitForRowIndicator(page, uuid, kNoIndicator));
  EXPECT_TRUE(base::test::RunUntil([&] { return GetNotifications().empty(); }));
}

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingNotificationWithNoWindowOpensOne) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  CompleteResponse(std::move(response));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return GetNotifications().size() == 1u; }));
  NavigateToConversationUI(uuid);
  ASSERT_TRUE(base::test::RunUntil([&] { return GetNotifications().empty(); }));

  // Keep the browser process and profile alive with all windows closed.
  Profile* profile = browser()->GetProfile();
  ScopedKeepAlive keep_alive(KeepAliveOrigin::NOTIFICATION,
                             KeepAliveRestartOption::DISABLED);
  ScopedProfileKeepAlive profile_keep_alive(
      profile, ProfileKeepAliveOrigin::kBrowserWindow);
  ui_test_utils::BrowserDestroyedObserver destroyed_observer(browser());
  conversation_rfh_ = nullptr;
  chrome::CloseAllBrowsersWithProfile(profile);
  destroyed_observer.Wait();
  ASSERT_EQ(ProfileBrowserCollection::GetForProfile(profile)->GetSize(), 0u);

  // Model an OS toast that survived a restart without the service's state.
  AIChatNotificationHelper(profile).ShowCompletionNotification(
      uuid, u"", /*needs_approval=*/false);
  ASSERT_EQ(GetNotifications().size(), 1u);

  ui_test_utils::BrowserCreatedObserver created_observer;
  ClickNotification(uuid);
  BrowserWindowInterface* new_browser = created_observer.Wait();
  ASSERT_TRUE(new_browser);
  ASSERT_TRUE(WaitForClientConnected(uuid));
  EXPECT_EQ(new_browser->GetTabStripModel()
                ->GetActiveWebContents()
                ->GetLastCommittedURL(),
            ConversationUrl(uuid));
  EXPECT_TRUE(base::test::RunUntil([&] { return GetNotifications().empty(); }));
}

// Clicking the approval notification opens the conversation on its permission
// challenge, which clears the warning and closes the notification.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ClickingApprovalNotificationOpensConversation) {
  content::RenderFrameHost* page = OpenFullPageOnNewChat();

  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  MockTool* tool = AddPermissionTool();
  EXPECT_CALL(*tool, UseTool).Times(0);
  RequestPermissionToolUse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kAwaitingUserInputIndicator));
  ASSERT_EQ(GetNotifications().size(), 1u);

  ClickNotification(uuid);
  ASSERT_TRUE(WaitForClientConnected(uuid));
  content::WebContents* opened =
      browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(opened->GetLastCommittedURL(), ConversationUrl(uuid));
  conversation_rfh_ = opened->GetPrimaryMainFrame();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return GetConversationEntriesFrame() != nullptr; }));
  EXPECT_TRUE(
      VerifyConversationFrameElementState("permission-allow-once-button"));

  EXPECT_TRUE(WaitForRowIndicator(page, uuid, kNoIndicator));
  EXPECT_TRUE(base::test::RunUntil([&] { return GetNotifications().empty(); }));
}

IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       NoNotificationWhenViewedAsItFinishes) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();

  content::RenderFrameHost* other_page = OpenFullPageOnNewChat();
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kGeneratingIndicator));

  NavigateToConversationUI(uuid);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return conversation_handler_->IsAnyClientConnected(); }));

  CompleteResponse(std::move(response));
  // The other page's spinner goes once the service has decided the response
  // finished while viewed, which is when it would show a notification.
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
  EXPECT_EQ(notifications_shown_, 0);
  EXPECT_TRUE(GetNotifications().empty());
}

// A background conversation that stops on a tool's permission challenge shows
// the warning rather than the dot, and a notification asking for approval.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       PermissionRequestShowsAwaitingIndicator) {
  content::RenderFrameHost* page = OpenFullPageOnNewChat();

  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  MockTool* tool = AddPermissionTool();
  EXPECT_CALL(*tool, UseTool).Times(0);
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kGeneratingIndicator));

  RequestPermissionToolUse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kAwaitingUserInputIndicator));

  const auto notifications = GetNotifications();
  ASSERT_EQ(notifications.size(), 1u);
  EXPECT_EQ(notifications[0].title(),
            l10n_util::GetStringUTF16(IDS_CHAT_UI_TITLE));
  EXPECT_EQ(
      notifications[0].message(),
      l10n_util::GetStringUTF16(IDS_AI_CHAT_NOTIFICATION_BODY_NEEDS_APPROVAL));
}

// Approving the challenge from the conversation brings the spinner back while
// the tool runs and the response continues, and the dot once that finishes with
// the conversation no longer open.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ApprovingPermissionShowsGeneratingThenCompleted) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  MockTool* tool = AddPermissionTool();

  // This page keeps its new chat open throughout.
  content::RenderFrameHost* other_page = OpenFullPageOnNewChat();
  RequestPermissionToolUse(std::move(response));
  ASSERT_TRUE(
      WaitForRowIndicator(other_page, uuid, kAwaitingUserInputIndicator));

  NavigateToConversationUI(uuid);
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));

  Tool::UseToolCallback use_tool;
  EXPECT_CALL(*tool, UseTool)
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        use_tool = std::move(callback);
      }));
  ASSERT_TRUE(
      VerifyConversationFrameElementState("permission-allow-once-button"));
  EXPECT_TRUE(VerifyConversationFrameElementBackground(
      "progress-bubble-status", "--leo-color-yellow-40"));
  ASSERT_TRUE(ClickElement("permission-allow-once-button",
                           GetConversationEntriesFrame()));
  ASSERT_TRUE(base::test::RunUntil([&] { return !use_tool.is_null(); }));
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kGeneratingIndicator));

  // Leave while the tool runs, then let it and the response finish.
  CloseConversationUI();
  auto future = SetupMockGenerateAssistantResponse();
  std::move(use_tool).Run(CreateContentBlocksForText("Tool result"), {});
  MockGenerateCallbacks next_response = future->Take();
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kGeneratingIndicator));

  CompleteResponse(std::move(next_response));
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kCompletedIndicator));
  const auto notifications = GetNotifications();
  ASSERT_EQ(notifications.size(), 1u);
  EXPECT_EQ(notifications[0].message(),
            l10n_util::GetStringUTF16(IDS_AI_CHAT_NOTIFICATION_BODY));
}

// Leaving a conversation without answering its challenge brings the warning
// back, but not once its task has been stopped.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       StoppingTaskClearsAwaitingIndicator) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();
  MockTool* tool = AddPermissionTool();
  EXPECT_CALL(*tool, UseTool).Times(0);

  content::RenderFrameHost* other_page = OpenFullPageOnNewChat();
  RequestPermissionToolUse(std::move(response));
  ASSERT_TRUE(
      WaitForRowIndicator(other_page, uuid, kAwaitingUserInputIndicator));

  NavigateToConversationUI(uuid);
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
  CloseConversationUI();
  ASSERT_TRUE(
      WaitForRowIndicator(other_page, uuid, kAwaitingUserInputIndicator));

  NavigateToConversationUI(uuid);
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
  // The page only shows a stop control for content agent tasks, so call what
  // it calls.
  conversation_handler_->StopTask();
  CloseConversationUI();

  // Finish another background response. The service sends its dot after
  // anything it sent when the stopped conversation was left, so once the dot
  // shows, the stopped conversation's row is up to date.
  MockGenerateCallbacks other_response = StartBackgroundGeneration();
  const std::string other_uuid = conversation_handler_->get_conversation_uuid();
  CompleteResponse(std::move(other_response));
  ASSERT_TRUE(WaitForRowIndicator(other_page, other_uuid, kCompletedIndicator));
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
}

// A background tool loop keeps the spinner from the response that asks for
// tools, through each tool and the response after them, and only shows the dot
// and its notification once that last response ends the turn.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       ToolLoopShowsGeneratingUntilItEnds) {
  content::RenderFrameHost* page = OpenFullPageOnNewChat();
  MockGenerateCallbacks response = StartBackgroundGeneration();
  const std::string uuid = conversation_handler_->get_conversation_uuid();

  // Two tools that run without asking the user, each held until released.
  auto* provider = conversation_handler_->AddToolProviderForTesting(
      std::make_unique<testing::NiceMock<MockToolProvider>>());
  auto add_held_tool = [&](const std::string& name,
                           base::test::TestFuture<Tool::UseToolCallback>& use) {
    auto* tool = provider->AddToolForTesting(
        std::make_unique<testing::NiceMock<MockTool>>(name, name));
    EXPECT_CALL(*tool, UseTool)
        .WillOnce(testing::WithArg<1>([&use](Tool::UseToolCallback callback) {
          use.SetValue(std::move(callback));
        }));
  };
  base::test::TestFuture<Tool::UseToolCallback> tool_a_use;
  base::test::TestFuture<Tool::UseToolCallback> tool_b_use;
  add_held_tool("tool_a", tool_a_use);
  add_held_tool("tool_b", tool_b_use);

  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kGeneratingIndicator));
  ASSERT_EQ(kGeneratingIndicator,
            content::EvalJs(page,
                            content::JsReplace(
                                base::StrCat({kRecordRowIndicatorsScript, "(",
                                              kReadRowIndicatorFunction, ")"}),
                                uuid, kNoRow, kNoIndicator),
                            eval_js_options_));

  // The response asks for both tools, so the conversation runs one, then the
  // other, then asks for the next response.
  SendEvent(response, mojom::ConversationEntryEvent::NewToolUseEvent(
                          CreateToolUseEvent("tool_a", "tool_a_id")));
  ReleaseResponse(std::move(response),
                  mojom::ConversationEntryEvent::NewToolUseEvent(
                      CreateToolUseEvent("tool_b", "tool_b_id")));
  tool_a_use.Take().Run(CreateContentBlocksForText("tool_a result"), {});
  auto post_tool_generation = SetupMockGenerateAssistantResponse();
  tool_b_use.Take().Run(CreateContentBlocksForText("tool_b result"), {});
  MockGenerateCallbacks post_tool_response = post_tool_generation->Take();
  // Notifications are shown synchronously, so any step that looked finished
  // has shown one by now.
  EXPECT_EQ(notifications_shown_, 0);

  CompleteResponse(std::move(post_tool_response));
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));
  EXPECT_EQ(notifications_shown_, 1);

  // The page gets the service's state changes in order, so anything shown
  // between the loop's steps was recorded before the dot.
  EXPECT_EQ(content::ListValueOf(kGeneratingIndicator, kCompletedIndicator),
            content::EvalJs(page, "window.rowIndicators", eval_js_options_));
}

// A full page left open on the conversation in a background tab stays
// connected but doesn't count as viewing it: the conversation finishes with the
// dot and one notification, and activating that tab again clears both.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       HiddenFullPageDoesNotViewConversation) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  ConversationHandler* handler = conversation_handler_;
  const std::string uuid = handler->get_conversation_uuid();

  NavigateToConversationUI(uuid);
  content::WebContents* conversation_contents =
      content::WebContents::FromRenderFrameHost(conversation_rfh_);
  MarkShown(conversation_contents);
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return handler->IsAnyClientVisible(); }));

  // Opening another tab hides the conversation's tab.
  content::RenderFrameHost* other_page = OpenFullPageOnNewChat();
  conversation_contents->UpdateWebContentsVisibility(
      content::Visibility::HIDDEN);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !handler->IsAnyClientVisible(); }));
  EXPECT_TRUE(handler->IsAnyClientConnected());
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kGeneratingIndicator));

  CompleteResponse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kCompletedIndicator));
  EXPECT_EQ(notifications_shown_, 1);
  const auto notifications = GetNotifications();
  ASSERT_EQ(notifications.size(), 1u);
  EXPECT_EQ(notifications[0].id(), base::StrCat({"ai_chat.", uuid}));

  const int count = tabs->count();
  ClickNotification(uuid);
  EXPECT_EQ(tabs->count(), count);
  ASSERT_EQ(tabs->GetActiveWebContents(), conversation_contents);
  conversation_contents->UpdateWebContentsVisibility(
      content::Visibility::VISIBLE);
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
  EXPECT_TRUE(GetNotifications().empty());
  EXPECT_EQ(notifications_shown_, 1);
}

// The same for the side panel. Showing another entry in it keeps the
// conversation's contents loaded but out of the window, so they are hidden
// while still connected; showing the conversation again brings them back.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       HiddenSidePanelDoesNotViewConversation) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  ConversationHandler* handler = conversation_handler_;
  const std::string uuid = handler->get_conversation_uuid();
  content::RenderFrameHost* page = OpenFullPageOnNewChat();

  OpenConversationInSidePanel(browser()->GetProfile(), uuid);
  content::WebContents* side_panel_contents =
      GetSidePanelWebContents(browser());
  ASSERT_TRUE(side_panel_contents);
  base::WeakPtr<content::WebContents> side_panel =
      side_panel_contents->GetWeakPtr();
  MarkShown(side_panel.get());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return handler->IsAnyClientVisible(); }));

  SidePanelUI* side_panel_ui = SidePanelUI::From(browser());
  side_panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return GetSidePanelWebContents(browser()) != side_panel.get(); }));
  ASSERT_TRUE(side_panel);
  side_panel->UpdateWebContentsVisibility(content::Visibility::HIDDEN);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !handler->IsAnyClientVisible(); }));
  EXPECT_TRUE(handler->IsAnyClientConnected());

  CompleteResponse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(page, uuid, kCompletedIndicator));
  EXPECT_EQ(notifications_shown_, 1);
  EXPECT_EQ(GetNotifications().size(), 1u);

  side_panel_ui->Show(SidePanelEntryId::kChatUI);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return side_panel && GetSidePanelWebContents(browser()) == side_panel.get();
  }));
  side_panel->UpdateWebContentsVisibility(content::Visibility::VISIBLE);
  EXPECT_TRUE(WaitForRowIndicator(page, uuid, kNoIndicator));
  EXPECT_TRUE(GetNotifications().empty());
  EXPECT_EQ(notifications_shown_, 1);
}

// Switching away from a conversation's tab without answering its challenge
// brings the warning back while the page stays connected, and switching back
// clears it again. A challenge that arrives while viewed shows no notification.
IN_PROC_BROWSER_TEST_F(AIChatGenerationStatusBrowserTest,
                       HidingUnansweredChallengeShowsAwaitingIndicator) {
  MockGenerateCallbacks response = StartBackgroundGeneration();
  ConversationHandler* handler = conversation_handler_;
  const std::string uuid = handler->get_conversation_uuid();
  MockTool* tool = AddPermissionTool();
  EXPECT_CALL(*tool, UseTool).Times(0);

  content::RenderFrameHost* other_page = OpenFullPageOnNewChat();
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kGeneratingIndicator));
  TabStripModel* tab_strip = browser()->GetTabStripModel();
  const int other_tab = tab_strip->GetIndexOfWebContents(
      content::WebContents::FromRenderFrameHost(other_page));

  NavigateToConversationUI(uuid);
  content::WebContents* conversation_contents =
      content::WebContents::FromRenderFrameHost(conversation_rfh_);
  MarkShown(conversation_contents);
  const int conversation_tab = tab_strip->active_index();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return handler->IsAnyClientVisible(); }));

  // The ring goes once the service has decided the response stopped on the
  // challenge while viewed.
  RequestPermissionToolUse(std::move(response));
  ASSERT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
  ASSERT_TRUE(
      VerifyConversationFrameElementState("permission-allow-once-button"));

  tab_strip->ActivateTabAt(other_tab);
  conversation_contents->UpdateWebContentsVisibility(
      content::Visibility::HIDDEN);
  EXPECT_TRUE(
      WaitForRowIndicator(other_page, uuid, kAwaitingUserInputIndicator));
  EXPECT_TRUE(handler->IsAnyClientConnected());

  tab_strip->ActivateTabAt(conversation_tab);
  conversation_contents->UpdateWebContentsVisibility(
      content::Visibility::VISIBLE);
  EXPECT_TRUE(WaitForRowIndicator(other_page, uuid, kNoIndicator));
  EXPECT_EQ(notifications_shown_, 0);
}

}  // namespace ai_chat
