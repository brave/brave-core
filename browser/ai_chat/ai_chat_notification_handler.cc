// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/ai_chat_notification_handler.h"

#include <utility>

#include "base/functional/callback_helpers.h"
#include "base/strings/string_util.h"
#include "base/uuid.h"
#include "brave/browser/ai_chat/ai_chat_notification_helper.h"
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_side_panel_utils.h"
#include "brave/components/ai_chat/core/common/ai_chat_urls.h"
#include "chrome/browser/notifications/notification_display_service.h"
#include "chrome/browser/notifications/notification_display_service_factory.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"

namespace ai_chat {

AIChatNotificationHandler::AIChatNotificationHandler() = default;

AIChatNotificationHandler::~AIChatNotificationHandler() = default;

void AIChatNotificationHandler::OnClick(
    Profile* profile,
    const GURL& origin,
    const std::string& notification_id,
    const std::optional<int>& action_index,
    const std::optional<std::u16string>& reply,
    base::OnceClosure completed_closure) {
  base::ScopedClosureRunner on_completed(std::move(completed_closure));
  const auto conversation_uuid =
      base::RemovePrefix(notification_id, kAIChatNotificationIdPrefix);
  if (!conversation_uuid ||
      !base::Uuid::ParseLowercase(*conversation_uuid).is_valid()) {
    return;
  }

  if (!FocusOpenConversation(profile, *conversation_uuid)) {
    NavigateParams params(profile, ConversationUrl(*conversation_uuid),
                          ui::PAGE_TRANSITION_LINK);
    params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
    params.window_action = NavigateParams::WindowAction::kShowWindow;
    Navigate(&params);
  }

  // A toast can survive a restart and no longer be tracked by AIChatService.
  auto* display_service =
      NotificationDisplayServiceFactory::GetForProfile(profile);
  display_service->Close(Type::AI_CHAT, notification_id);
}

}  // namespace ai_chat
