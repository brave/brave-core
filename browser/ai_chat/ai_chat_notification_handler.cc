// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/ai_chat_notification_handler.h"

#include <utility>

#include "base/functional/callback.h"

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
  // TODO(https://github.com/brave/brave-browser/issues/60355): Navigate to the
  // conversation on click.
  std::move(completed_closure).Run();
}

}  // namespace ai_chat
