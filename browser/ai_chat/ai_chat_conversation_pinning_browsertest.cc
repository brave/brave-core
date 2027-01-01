// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <optional>
#include <string>
#include <string_view>
#include <tuple>

#include "base/command_line.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/test/test_timeouts.h"
#include "brave/browser/ai_chat/ai_chat_conversation_ui_browsertest_base.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/test_utils.h"
#include "components/grit/brave_components_strings.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/common/content_switches.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"

namespace ai_chat {

namespace {

// Where the full page's conversation list shows a conversation: the
// data-testid of its section in conversations_list/index.tsx, or one of the
// first two values.
constexpr std::string_view kNoRow = "no row";
constexpr std::string_view kNoSection = "no section";
constexpr std::string_view kPinnedSection = "pinned-conversations";
constexpr std::string_view kRecentsSection = "recent-conversations";

constexpr std::string_view kClicked = "clicked";
constexpr std::string_view kNoMenuItem = "no menu item";

constexpr std::string_view kTitleEditorFocused = "title editor focused";
constexpr std::string_view kTitleEditorNotFocused = "title editor not focused";

// A JS function returning $2 when the focused element is the title editor in
// the row of conversation $1, and otherwise $3 with what is focused instead.
constexpr char kReadTitleEditorFocusFunction[] = R"(
  () => {
    const row = document.querySelector(
        '[data-testid="conversation-item-' + $1 + '"]')
    const focused = document.activeElement
    if (row && focused?.tagName === 'INPUT' && row.contains(focused)) {
      return $2
    }
    const focusedRow =
        focused?.closest('[data-testid^="conversation-item-"]')
    const where = !focusedRow ? 'outside the rows'
        : focusedRow === row ? 'in the row' : 'in another row'
    const aside = document.querySelector('aside')
    return $3 + ' (focused: ' + (focused?.tagName ?? 'none') + ' ' + where
        + ', editor: ' + (row?.querySelector('input') ? 'present' : 'missing')
        + ', document focused: ' + document.hasFocus()
        + ', viewport: ' + innerWidth + 'x' + innerHeight
        + ', sidebar: ' + (aside ? getComputedStyle(aside).visibility : 'none')
        + ')'
  }
)";

// A JS function returning where the list shows conversation $1, with $2 for
// kNoRow and $3 for kNoSection.
constexpr char kReadRowSectionFunction[] = R"(
  () => {
    const row = document.querySelector(
        '[data-testid="conversation-item-' + $1 + '"]')
    if (!row) {
      return $2
    }
    return row.closest('section[data-testid]')?.dataset.testid ?? $3
  }
)";

// A JS function clicking the menu item labelled $2 in the row of conversation
// $1, or in the conversation's own menu when $1 is empty. Returns $3 once it
// has clicked one, and $4 while there is none.
constexpr char kClickMenuItemFunction[] = R"(
  () => {
    const rowSelector = '[data-testid^="conversation-item-"]'
    const scope = $1
        ? document.querySelector('[data-testid="conversation-item-' + $1 + '"]')
        : document
    const item = [...(scope?.querySelectorAll('leo-menu-item') ?? [])].find(
        (i) => i.textContent.trim() === $2 && ($1 || !i.closest(rowSelector)))
    if (!item) {
      return $4
    }
    item.click()
    return $3
  }
)";

// Called with a JS function: resolves with its result once that is $1, or
// with its result after $2 ms. It is called on each DOM change, and when $3
// (it has no side effects) also on each focus change and again at the timeout.
constexpr char kWaitForResultScript[] = R"(
  ((read) => new Promise((resolve) => {
    let result
    const focusEvents = $3 ? ['focusin', 'focusout'] : []
    const settle = (readAgain) => {
      observer.disconnect()
      for (const type of focusEvents) {
        document.removeEventListener(type, check, true)
      }
      clearTimeout(timer)
      if (readAgain) {
        result = read()
      }
      resolve(result)
    }
    const check = () => {
      result = read()
      if (result === $1) {
        settle(false)
      }
    }
    const observer = new MutationObserver(check)
    const timer = setTimeout(() => settle($3), $2)
    observer.observe(document, { childList: true, subtree: true })
    for (const type of focusEvents) {
      document.addEventListener(type, check, true)
    }
    check()
  }))
)";

}  // namespace

// Tests pinning conversations from the full page's conversation list and from
// a conversation's own menu.
class AIChatConversationPinningBrowserTest
    : public AIChatConversationUIBrowserTestBase {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    AIChatConversationUIBrowserTestBase::SetUpCommandLine(command_line);
    // The tests read pages in background tabs, whose renderers run at a lower
    // priority. On Mac CI that times waits on them out.
    command_line->AppendSwitch(switches::kDisableRendererBackgrounding);
  }

 protected:
  std::string CreateConversationWithContent() {
    ConversationHandler* handler = service_->CreateConversation();
    handler->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
    return handler->get_conversation_uuid();
  }

  content::RenderFrameHost* OpenFullPageOnNewChat() {
    NavigateToConversationUI("");
    return conversation_rfh_;
  }

  // Runs |read_function|, a JS function with its arguments already replaced,
  // in |page| until it returns |expected|, and reports what it returned if
  // that doesn't happen.
  testing::AssertionResult WaitForResult(content::RenderFrameHost* page,
                                         std::string_view read_function,
                                         std::string_view expected,
                                         bool side_effect_free,
                                         const base::Location& location) {
    const std::string script = base::StrCat(
        {content::JsReplace(
             kWaitForResultScript, expected,
             static_cast<int>(TestTimeouts::action_timeout().InMilliseconds()),
             side_effect_free),
         "(", read_function, ")"});
    auto result = content::EvalJs(page, script, eval_js_options_);
    if (!result.is_ok()) {
      return testing::AssertionFailure()
             << location.ToString() << ": " << result.ExtractError();
    }
    if (result != expected) {
      return testing::AssertionFailure()
             << location.ToString() << ": got '" << result.ExtractString()
             << "', expected '" << expected << "'";
    }
    return testing::AssertionSuccess();
  }

  // Waits until |page|'s conversation list shows conversation |uuid| in
  // |expected|.
  testing::AssertionResult WaitForRowSection(
      content::RenderFrameHost* page,
      std::string_view uuid,
      std::string_view expected,
      base::Location location = base::Location::Current()) {
    return WaitForResult(
        page,
        content::JsReplace(kReadRowSectionFunction, uuid, kNoRow, kNoSection),
        expected, /*side_effect_free=*/true, location);
  }

  // Clicks the menu item with the string |message_id| in the row of
  // conversation |uuid|, or in the open conversation's own menu when |uuid| is
  // std::nullopt, once |page| shows it.
  testing::AssertionResult ClickMenuItem(
      content::RenderFrameHost* page,
      std::optional<std::string_view> uuid,
      int message_id,
      base::Location location = base::Location::Current()) {
    const std::string click_function = content::JsReplace(
        kClickMenuItemFunction, uuid.value_or(""),
        l10n_util::GetStringUTF8(message_id), kClicked, kNoMenuItem);
    // Clicks once, as soon as the item is rendered.
    return WaitForResult(page, click_function, kClicked,
                         /*side_effect_free=*/false, location);
  }
};

// Pinning from a row's menu moves the conversation to the Pinned section, in
// this page's list and in every other open one, with the rest under Recents.
IN_PROC_BROWSER_TEST_F(AIChatConversationPinningBrowserTest,
                       PinFromRowMenu_MovesConversationToPinnedInEveryPage) {
  const std::string pinned_uuid = CreateConversationWithContent();
  const std::string other_uuid = CreateConversationWithContent();
  content::RenderFrameHost* other_page = OpenFullPageOnNewChat();
  content::RenderFrameHost* page = OpenFullPageOnNewChat();
  ASSERT_TRUE(WaitForRowSection(page, pinned_uuid, kNoSection));

  ASSERT_TRUE(
      ClickMenuItem(page, pinned_uuid, IDS_CHAT_UI_MENU_PIN_CONVERSATION));

  EXPECT_TRUE(WaitForRowSection(page, pinned_uuid, kPinnedSection));
  EXPECT_TRUE(WaitForRowSection(page, other_uuid, kRecentsSection));
  EXPECT_TRUE(WaitForRowSection(other_page, pinned_uuid, kPinnedSection));
}

// Unpinning from the open conversation's own menu returns it to the list, which
// has no sections once nothing is pinned.
IN_PROC_BROWSER_TEST_F(AIChatConversationPinningBrowserTest,
                       UnpinFromConversationMenu_RemovesSections) {
  const std::string uuid = CreateConversationWithContent();
  CreateConversationWithContent();
  service_->SetConversationPinned(uuid, true);
  NavigateToConversationUI(uuid);
  content::RenderFrameHost* page = conversation_rfh_;
  ASSERT_TRUE(WaitForRowSection(page, uuid, kPinnedSection));

  ASSERT_TRUE(
      ClickMenuItem(page, std::nullopt, IDS_CHAT_UI_MENU_UNPIN_CONVERSATION));

  EXPECT_TRUE(WaitForRowSection(page, uuid, kNoSection));
}

// Renaming from the open conversation's own menu expands the collapsed
// section the conversation is in and focuses its title editor, leaving the
// other section collapsed.
IN_PROC_BROWSER_TEST_F(AIChatConversationPinningBrowserTest,
                       RenameFromConversationMenu_ExpandsCollapsedSection) {
  const std::string pinned_uuid = CreateConversationWithContent();
  const std::string recent_uuid = CreateConversationWithContent();
  service_->SetConversationPinned(pinned_uuid, true);

  for (const auto& [uuid, section, other_section] :
       {std::tuple(pinned_uuid, kPinnedSection, kRecentsSection),
        std::tuple(recent_uuid, kRecentsSection, kPinnedSection)}) {
    SCOPED_TRACE(testing::Message() << "section: " << section);
    NavigateToConversationUI(uuid);
    content::RenderFrameHost* page = conversation_rfh_;
    ASSERT_TRUE(WaitForRowSection(page, uuid, section));
    for (std::string_view id : {section, other_section}) {
      ASSERT_TRUE(ClickElement(base::StrCat({id, "-toggle"}), page));
    }
    ASSERT_TRUE(WaitForRowSection(page, uuid, kNoRow));

    ASSERT_TRUE(ClickMenuItem(page, std::nullopt,
                              IDS_CHAT_UI_MENU_RENAME_CONVERSATION));

    EXPECT_TRUE(WaitForRowSection(page, uuid, section));
    EXPECT_TRUE(WaitForResult(
        page,
        content::JsReplace(kReadTitleEditorFocusFunction, uuid,
                           kTitleEditorFocused, kTitleEditorNotFocused),
        kTitleEditorFocused, /*side_effect_free=*/true, FROM_HERE));
    EXPECT_EQ(content::EvalJs(
                  page, content::JsReplace(
                            "document.querySelector('[data-testid=\"' + $1 + "
                            "'-toggle\"]').getAttribute('aria-expanded')",
                            other_section)),
              "false");
  }
}

}  // namespace ai_chat
