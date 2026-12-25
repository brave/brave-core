// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_TOOLS_PAGE_SCREENSHOT_TOOL_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_TOOLS_PAGE_SCREENSHOT_TOOL_H_

#include <string>
#include <string_view>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/browser/types.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom-forward.h"

namespace ai_chat {

// What the tool tells the model, by ConversationHandler::ToolScreenshotsResult.
inline constexpr char kPageScreenshotToolAdded[] =
    "Screenshots of the attached pages were added to the user's message. "
    "Look at them there to answer.";
inline constexpr char kPageScreenshotToolAddedSome[] =
    "Screenshots of the attached pages were added to the user's message, "
    "from the top of each page down. The rest of the page was left out to "
    "stay within the image limit. Look at them there to answer.";
inline constexpr char kPageScreenshotToolAddedSomePages[] =
    "Screenshots of some of the attached pages were added to the user's "
    "message. The other pages were left out to stay within the image limit. "
    "Look at them there to answer.";
inline constexpr char kPageScreenshotToolAlreadyAdded[] =
    "Screenshots of the attached pages are already in the user's message.";
inline constexpr char kPageScreenshotToolImageLimitReached[] =
    "No screenshots were taken: the conversation has no room for more "
    "images.";
inline constexpr char kPageScreenshotToolNone[] =
    "No screenshots could be taken of the attached pages.";

// Lets the model take screenshots of the attached pages when their text isn't
// enough to answer, e.g. for charts, images or layout. The screenshots join the
// user's message, as automatic ones do, since tool results can't hold images.
// Only offered to vision models, and by AssociatedContentManager only while it
// has a page to take screenshots of.
class PageScreenshotTool : public Tool {
 public:
  // |conversation| owns this tool (via its AssociatedContentManager), so
  // outlives it.
  explicit PageScreenshotTool(ConversationHandler& conversation);
  ~PageScreenshotTool() override;

  PageScreenshotTool(const PageScreenshotTool&) = delete;
  PageScreenshotTool& operator=(const PageScreenshotTool&) = delete;

  // Tool:
  std::string_view Name() const override;
  std::string_view Description() const override;
  bool IsSupportedByModel(const mojom::Model& model,
                          const ConversationCapabilitySet&
                              conversation_capabilities) const override;
  bool SupportsConversation(bool is_temporary,
                            bool has_untrusted_content,
                            const ConversationCapabilitySet&
                                conversation_capabilities) const override;
  void UseTool(const std::string& input_json,
               UseToolCallback callback) override;

 private:
  void OnScreenshotsTaken(UseToolCallback callback,
                          ConversationHandler::ToolScreenshotsResult result);

  const raw_ref<ConversationHandler> conversation_;

  base::WeakPtrFactory<PageScreenshotTool> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_TOOLS_PAGE_SCREENSHOT_TOOL_H_
