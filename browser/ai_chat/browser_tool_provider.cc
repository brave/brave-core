// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/browser_tool_provider.h"

#include <memory>
#include <vector>

#include "base/check_is_test.h"
#include "base/feature_list.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/ai_chat/tools/attach_workspace_tool.h"
#include "brave/browser/ai_chat/tools/code_execution_tool.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"

#if BUILDFLAG(ENABLE_AI_CHAT_TAB_MANAGEMENT_TOOL)
#include "brave/browser/ai_chat/tools/tab_management_tool.h"
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/browser/ai_chat/tools/history_search_tool.h"
#include "brave/browser/history_embeddings/history_embeddings_utils.h"
#endif

namespace ai_chat {

BrowserToolProvider::BrowserToolProvider(Profile* profile,
                                         ConversationHandler* conversation)
    : profile_(profile) {
  CreateTools(profile, conversation);
}

BrowserToolProvider::~BrowserToolProvider() = default;

std::vector<base::WeakPtr<Tool>> BrowserToolProvider::GetTools() {
  std::vector<base::WeakPtr<Tool>> tool_ptrs;
  // Checked here rather than at creation so that changing the setting applies
  // to existing conversations from their next request.
  if (attach_workspace_tool_ &&
      profile_->GetPrefs()->GetBoolean(
          prefs::kBraveAIChatWorkspaceCreationEnabled)) {
    tool_ptrs.push_back(attach_workspace_tool_->GetWeakPtr());
  }
  if (code_execution_tool_) {
    tool_ptrs.push_back(code_execution_tool_->GetWeakPtr());
  }
#if BUILDFLAG(ENABLE_LOCAL_AI)
  if (history_search_tool_) {
    tool_ptrs.push_back(history_search_tool_->GetWeakPtr());
  }
#endif

#if BUILDFLAG(ENABLE_AI_CHAT_TAB_MANAGEMENT_TOOL)
  if (tab_management_tool_) {
    tool_ptrs.push_back(tab_management_tool_->GetWeakPtr());
  }
#endif

  return tool_ptrs;
}

#if BUILDFLAG(ENABLE_LOCAL_AI)
HistorySearchTool* BrowserToolProvider::GetHistorySearchToolForTesting() {
  CHECK_IS_TEST();
  return history_search_tool_.get();
}
#endif

void BrowserToolProvider::CreateTools(content::BrowserContext* browser_context,
                                      ConversationHandler* conversation) {
  if (base::FeatureList::IsEnabled(features::kAIChatWorkspaceTools)) {
    attach_workspace_tool_ =
        std::make_unique<AttachWorkspaceTool>(*browser_context, *conversation);
  }
  if (features::IsCodeExecutionToolEnabled()) {
    code_execution_tool_ = std::make_unique<CodeExecutionTool>(browser_context);
  }
#if BUILDFLAG(ENABLE_LOCAL_AI)
  if (history_embeddings::IsHistoryEmbeddingsEnabledForProfile(
          Profile::FromBrowserContext(browser_context))) {
    history_search_tool_ = std::make_unique<HistorySearchTool>(browser_context);
  }
#endif
#if BUILDFLAG(ENABLE_AI_CHAT_TAB_MANAGEMENT_TOOL)
  if (base::FeatureList::IsEnabled(features::kTabManagementTool)) {
    tab_management_tool_ = std::make_unique<TabManagementTool>(profile_);
  }
#endif
}

}  // namespace ai_chat
