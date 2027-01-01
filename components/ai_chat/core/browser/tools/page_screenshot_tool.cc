// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/core/browser/tools/page_screenshot_tool.h"

#include <utility>

#include "base/functional/bind.h"
#include "brave/components/ai_chat/core/browser/tools/tool_utils.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "build/build_config.h"

namespace ai_chat {

PageScreenshotTool::PageScreenshotTool(ConversationHandler& conversation)
    : conversation_(conversation) {}

PageScreenshotTool::~PageScreenshotTool() = default;

std::string_view PageScreenshotTool::Name() const {
  return mojom::kPageScreenshotToolName;
}

std::string_view PageScreenshotTool::Description() const {
  return "Takes screenshots of the web pages attached to this conversation "
         "and adds them to the user's message. Use this only when the page "
         "text you were given isn't enough to answer, for example when the "
         "question is about images, charts, canvas content, colors or layout, "
         "or the text seems incomplete. Don't use it when the text already "
         "answers the question. Call it at most once per answer.";
}

bool PageScreenshotTool::IsSupportedByModel(
    const mojom::Model& model,
    const ConversationCapabilitySet& conversation_capabilities) const {
  return model.vision_support &&
         Tool::IsSupportedByModel(model, conversation_capabilities);
}

bool PageScreenshotTool::SupportsConversation(
    bool is_temporary,
    bool has_untrusted_content,
    const ConversationCapabilitySet& conversation_capabilities) const {
#if BUILDFLAG(IS_IOS)
  // No content on iOS can take screenshots.
  return false;
#else
  return true;
#endif
}

void PageScreenshotTool::UseTool(const std::string& input_json,
                                 UseToolCallback callback) {
  conversation_->TakeScreenshotsForTool(
      base::BindOnce(&PageScreenshotTool::OnScreenshotsTaken,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void PageScreenshotTool::OnScreenshotsTaken(
    UseToolCallback callback,
    ConversationHandler::ToolScreenshotsResult result) {
  const char* text = kPageScreenshotToolNone;
  switch (result) {
    case ConversationHandler::ToolScreenshotsResult::kAdded:
      text = kPageScreenshotToolAdded;
      break;
    case ConversationHandler::ToolScreenshotsResult::kAddedSome:
      text = kPageScreenshotToolAddedSome;
      break;
    case ConversationHandler::ToolScreenshotsResult::kAddedSomePages:
      text = kPageScreenshotToolAddedSomePages;
      break;
    case ConversationHandler::ToolScreenshotsResult::kAlreadyAdded:
      text = kPageScreenshotToolAlreadyAdded;
      break;
    case ConversationHandler::ToolScreenshotsResult::kImageLimitReached:
      text = kPageScreenshotToolImageLimitReached;
      break;
    case ConversationHandler::ToolScreenshotsResult::kNone:
      break;
  }
  std::move(callback).Run(CreateContentBlocksForText(text), {});
}

}  // namespace ai_chat
