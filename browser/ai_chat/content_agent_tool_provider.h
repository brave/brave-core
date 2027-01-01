// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_AI_CHAT_CONTENT_AGENT_TOOL_PROVIDER_H_
#define BRAVE_BROWSER_AI_CHAT_CONTENT_AGENT_TOOL_PROVIDER_H_

#include <string>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/ai_chat/content_agent_task_provider.h"
#include "brave/browser/ai_chat/content_agent_tool_provider_factory.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/browser/tools/tool_provider.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/actor/actor_task.h"
#include "chrome/browser/actor/tools/tool_result.h"
#include "components/optimization_guide/content/browser/page_content_proto_provider.h"

namespace actor::ui {
class ActorUiStateManagerInterface;
}  // namespace actor::ui

namespace ai_chat {

// Provides content agent tools to conversations, manages the lifecycle of
// those tools, and provides the actor tasks for the tools to act on as well as
// interfacing with the actor service to execute the actions, deciding
// which tabs to act on.
class ContentAgentToolProvider : public ToolProvider,
                                 public ContentAgentTaskProvider {
 public:
  ContentAgentToolProvider(
      Profile* profile,
      actor::ActorKeyedService* actor_service,
      actor::ui::ActorUiStateManagerInterface& ui_state_manager);

  ~ContentAgentToolProvider() override;

  ContentAgentToolProvider(const ContentAgentToolProvider&) = delete;
  ContentAgentToolProvider& operator=(const ContentAgentToolProvider&) = delete;

  // ToolProvider implementation
  std::vector<base::WeakPtr<Tool>> GetTools() override;
  void OnGenerationCompleteWithNoToolsToHandle() override;
  void PauseAllTasks() override;
  void ResumeAllTasks() override;
  void StopAllTasks() override;
  bool IsPausedByUser() override;

  // ContentAgentTaskProvider implementation
  actor::TaskId GetTaskId() override;
  void GetOrCreateTabHandleForTask(
      base::OnceCallback<void(tabs::TabHandle)> callback) override;
  void ExecuteActions(optimization_guide::proto::Actions actions,
                      Tool::UseToolCallback callback) override;

  // Upstream doesn't implicitly grant a navigate target's origin anymore, and
  // our tasks have no delegate to confirm new origins, so grant it explicitly.
  static void GrantNavigateOrigins(optimization_guide::proto::Actions& actions);

  tabs::TabHandle GetTaskTabHandleForTesting() const {
    return task_tab_handle_;
  }

  Tool* AddToolForTesting(std::unique_ptr<Tool> tool) {
    tools_.push_back(std::move(tool));
    return tools_.back().get();
  }

 private:
  friend class BrowserToolsTest;
  friend class ContentAgentToolProviderTest;
  friend class ContentAgentToolProviderBrowserTest;

  void OnActorTaskStateChanged(actor::ActorTask& task);

  void CreateTools();

#if BUILDFLAG(ENABLE_CONTAINERS)
  // Returns the id of this conversation's temporary container, creating it on
  // first use. Empty in the AI browsing profile, or if containers are
  // unavailable for the profile.
  const std::string& GetOrCreateContainerId();
#endif  // BUILDFLAG(ENABLE_CONTAINERS)

  void TabAddedToTask(base::OnceCallback<void(tabs::TabHandle)> callback,
                      actor::mojom::ActionResultPtr result);
  void OnActionsFinished(
      Tool::UseToolCallback callback,
      std::vector<actor::ToolResultWithLatencyInfo> action_results,
      actor::TabObservationStrategy observation_strategy);
  void ReceivedAnnotatedPageContent(
      Tool::UseToolCallback callback,
      optimization_guide::AIPageContentResultOrError result);

  // Browser-specific tools owned by this provider.
  // Note: if it becomes an advantage to refer directly to a specific tool,
  // then there's no need for a vector - we can simply store each tool in its
  // own member.
  std::vector<std::unique_ptr<Tool>> tools_;

  actor::TaskId task_id_;
  tabs::TabHandle task_tab_handle_;
#if BUILDFLAG(ENABLE_CONTAINERS)
  // Isolates the agent's browsing in a main profile from the user's own
  // storage. Created lazily, so that conversations which never open a task tab
  // don't create one.
  std::string container_id_;
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
  raw_ptr<actor::ActorKeyedService> actor_service_ = nullptr;
  raw_ptr<Profile> profile_ = nullptr;
  raw_ref<actor::ui::ActorUiStateManagerInterface> ui_state_manager_;
  base::CallbackListSubscription actor_task_state_changed_subscription_;

  base::WeakPtrFactory<ContentAgentToolProvider> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_BROWSER_AI_CHAT_CONTENT_AGENT_TOOL_PROVIDER_H_
