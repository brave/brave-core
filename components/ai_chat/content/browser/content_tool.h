// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CONTENT_BROWSER_CONTENT_TOOL_H_
#define BRAVE_COMPONENTS_AI_CHAT_CONTENT_BROWSER_CONTENT_TOOL_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom-shared.h"
#include "content/public/browser/weak_document_ptr.h"
#include "third_party/blink/public/mojom/content_extraction/script_tools.mojom-forward.h"

namespace content {
class RenderFrameHost;
}  // namespace content

namespace ai_chat {

// Returns a ContentTool for each tool |rfh|'s document offers browser-hosted
// agents, leaving out those meant only for developer tooling.
std::vector<std::unique_ptr<Tool>> CreateContentToolsForFrame(
    content::RenderFrameHost& rfh,
    bool requires_permission = true);

// A page-defined content tool registered via the Model Context web API.
// Executes via the renderer's PageContentExtractor mojo interface.
class ContentTool : public Tool {
 public:
  // |requires_permission| false skips the per-use permission challenge, for
  // first-party pages whose tools can't affect anything outside the page.
  ContentTool(const blink::mojom::ScriptTool& script_tool,
              content::WeakDocumentPtr rfh,
              bool requires_permission = true);
  ~ContentTool() override;

  ContentTool(const ContentTool&) = delete;
  ContentTool& operator=(const ContentTool&) = delete;

  // Tool overrides:
  std::string_view Name() const override;
  std::string_view Description() const override;
  std::string_view DisplayName() const override;
  std::string_view DisplayDescription() const override;
  std::optional<base::DictValue> InputProperties() const override;
  std::optional<std::vector<std::string>> RequiredProperties() const override;
  std::variant<bool, mojom::PermissionChallengePtr>
  RequiresUserInteractionBeforeHandling(
      const mojom::ToolUseEvent& tool_use) const override;
  void UserPermissionGranted(
      const std::string& tool_use_id,
      const mojom::PermissionChallenge& challenge) override;
  void SetUserPermissionStrategy(mojom::ToolPermission permission) override;
  std::optional<std::string> GetPermissionChallengeDescription(
      const mojom::ToolUseEvent& tool_use) const override;

  void UseTool(const std::string& input_json,
               UseToolCallback callback) override;

 private:
  const bool requires_permission_;
  // The tool use the user allowed once by answering a permission challenge.
  // Other uses of this tool, even with the same arguments, are asked again.
  std::optional<std::string> granted_tool_use_id_;
  // When the permission is set to kNeverAllow the content tool will be
  // discarded so we don't need to handle it here.
  mojom::ToolPermission user_permission_strategy_ = mojom::ToolPermission::kAsk;

  content::WeakDocumentPtr rfh_;
  // As registered by the page. |name_| and |description_| are the model-facing
  // variants, host-prefixed and augmented with instructions respectively.
  std::string internal_tool_name_;
  std::string internal_tool_description_;
  std::string name_;
  std::string description_;
  std::optional<base::DictValue> input_properties_;
  std::vector<std::string> required_properties_;
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CONTENT_BROWSER_CONTENT_TOOL_H_
