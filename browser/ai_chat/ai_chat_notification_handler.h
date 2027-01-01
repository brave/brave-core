// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_AI_CHAT_AI_CHAT_NOTIFICATION_HANDLER_H_
#define BRAVE_BROWSER_AI_CHAT_AI_CHAT_NOTIFICATION_HANDLER_H_

#include <optional>
#include <string>

#include "base/functional/callback_forward.h"
#include "chrome/browser/notifications/notification_handler.h"

class GURL;
class Profile;

namespace ai_chat {

class AIChatNotificationHandler : public NotificationHandler {
 public:
  AIChatNotificationHandler();
  AIChatNotificationHandler(const AIChatNotificationHandler&) = delete;
  AIChatNotificationHandler& operator=(const AIChatNotificationHandler&) =
      delete;
  ~AIChatNotificationHandler() override;

  // NotificationHandler:
  void OnClick(Profile* profile,
               const GURL& origin,
               const std::string& notification_id,
               const std::optional<int>& action_index,
               const std::optional<std::u16string>& reply,
               base::OnceClosure completed_closure) override;
};

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_AI_CHAT_AI_CHAT_NOTIFICATION_HANDLER_H_
