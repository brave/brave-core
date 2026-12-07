// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ai_chat/ai_chat_service_factory.h"

#include <memory>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "brave/browser/ai_chat/ai_chat_utils.h"
#include "brave/browser/ai_chat/browser_tool_provider_factory.h"
#include "brave/browser/ai_chat/model_service_factory.h"
#include "brave/browser/ai_chat/tab_tracker_service_factory.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/brave_tab_helpers.h"
#include "brave/browser/misc_metrics/profile_misc_metrics_service.h"
#include "brave/browser/misc_metrics/profile_misc_metrics_service_factory.h"
#include "brave/browser/skus/skus_service_factory.h"
#include "brave/components/ai_chat/content/browser/workspace_associated_content.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/workspace_data_deleter.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/channel_info.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/user_prefs/user_prefs.h"
#include "components/version_info/channel.h"
#include "content/public/browser/storage_partition.h"

#if !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)
#include "brave/browser/ai_chat/ai_chat_notification_helper.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
#include "brave/browser/ai_chat/content_agent_tool_provider_factory.h"
#include "chrome/browser/actor/actor_keyed_service_factory.h"
#endif

namespace ai_chat {

namespace {

// Finds and deletes workspaces' site data and settings in the profile.
class WorkspaceDataDeleterDelegate : public WorkspaceDataDeleter::Delegate {
 public:
  explicit WorkspaceDataDeleterDelegate(content::BrowserContext* context)
      : context_(context) {}

  // WorkspaceDataDeleter::Delegate:
  void DeleteWorkspaceData(const GURL& workspace_url) override {
    WorkspaceAssociatedContent::DeleteWorkspaceData(workspace_url, context_);
  }

  void GetStoredWorkspaceUrls(
      base::OnceCallback<void(base::flat_set<GURL>)> callback) override {
    WorkspaceAssociatedContent::GetStoredWorkspaceUrls(context_,
                                                       std::move(callback));
  }

 private:
  // The AIChatService for |context_|, which owns this, is shut down first.
  raw_ptr<content::BrowserContext> context_;
};

}  // namespace

// static
AIChatServiceFactory* AIChatServiceFactory::GetInstance() {
  static base::NoDestructor<AIChatServiceFactory> instance;
  return instance.get();
}

// static
AIChatService* AIChatServiceFactory::GetForBrowserContext(
    content::BrowserContext* context) {
  CHECK(context);
  if (!IsAllowedForContext(context) ||
      !ModelServiceFactory::GetForBrowserContext(context) ||
      !skus::SkusServiceFactory::GetForContext(context)) {
    return nullptr;
  }
  return static_cast<AIChatService*>(
      GetInstance()->GetServiceForBrowserContext(context, true));
}

AIChatServiceFactory::AIChatServiceFactory()
    : ProfileKeyedServiceFactory(
          "AIChatService",
          ProfileSelections::Builder()
              .WithRegular(ProfileSelection::kOriginalOnly)
              .Build()) {
#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
  DependsOn(actor::ActorKeyedServiceFactory::GetInstance());
#endif
  DependsOn(skus::SkusServiceFactory::GetInstance());
  DependsOn(ModelServiceFactory::GetInstance());
  DependsOn(TabTrackerServiceFactory::GetInstance());
  DependsOn(misc_metrics::ProfileMiscMetricsServiceFactory::GetInstance());
}

AIChatServiceFactory::~AIChatServiceFactory() = default;

std::unique_ptr<KeyedService>
AIChatServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  auto skus_service_getter = base::BindRepeating(
      [](content::BrowserContext* context) {
        return skus::SkusServiceFactory::GetForContext(context);
      },
      context);
  std::unique_ptr<AIChatCredentialManager> credential_manager =
      std::make_unique<AIChatCredentialManager>(
          std::move(skus_service_getter), g_browser_process->local_state());

  auto* profile_metrics =
      misc_metrics::ProfileMiscMetricsServiceFactory::GetServiceForContext(
          context);

  // Tool sets provided from this layer to conversations
  std::vector<std::unique_ptr<ToolProviderFactory>> tool_provider_factories;

#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
  // Whether the content agent's tools may be registered for this profile. Main
  // profiles are excluded until the agent's browsing is isolated from the
  // user's own storage.
  const bool content_agent_tools_allowed =
      features::IsAIChatAgentProfileEnabled() && context->IsAIChatAgent();

  // Whether the user decides, per conversation, if the content agent is used.
  // Independent of tool registration, so the choice can exist in the main
  // profile before the tools do. False in the dedicated agent profile, where
  // the content agent is the profile's purpose and is always on.
  const bool content_agent_user_selectable =
      !context->IsAIChatAgent() &&
      base::FeatureList::IsEnabled(features::kAIChatContentAgentMainProfiles);

  actor::ActorKeyedService* actor_service =
      content_agent_tools_allowed
          ? actor::ActorKeyedServiceFactory::GetActorKeyedService(context)
          : nullptr;

  if (actor_service) {
    tool_provider_factories.push_back(
        std::make_unique<ContentAgentToolProviderFactory>(
            Profile::FromBrowserContext(context), actor_service));
  }
#endif

  tool_provider_factories.push_back(
      std::make_unique<BrowserToolProviderFactory>(
          Profile::FromBrowserContext(context)));

  auto service = std::make_unique<AIChatService>(
      ModelServiceFactory::GetForBrowserContext(context),
      TabTrackerServiceFactory::GetForBrowserContext(context),
      std::move(credential_manager), user_prefs::UserPrefs::Get(context),
      profile_metrics ? profile_metrics->GetAIChatMetrics() : nullptr,
      g_browser_process->os_crypt_async(),
      context->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      version_info::GetChannelString(chrome::GetChannel()), context->GetPath(),
      std::move(tool_provider_factories));

#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
  // This configuration is not part of the AIChatService constructor because it
  // is experimental and might not always be per-profile and is not needed in
  // the AIChatService constructor.
  service->set_content_agent_tools_allowed(content_agent_tools_allowed);
  service->set_content_agent_user_selectable(content_agent_user_selectable);
#endif

  if (base::FeatureList::IsEnabled(ai_chat::features::kAIChatWorkspaceTools)) {
    service->SetWorkspaceContentRestorer(base::BindRepeating(
        [](content::BrowserContext* context, GURL url, std::string content_uuid)
            -> std::unique_ptr<AssociatedContentDelegate> {
          return WorkspaceAssociatedContent::CreateFromUrl(
              std::move(url), std::move(content_uuid), context,
              base::BindOnce(&brave::AttachPrivacySensitiveTabHelpers));
        },
        context));
    service->SetWorkspaceDataDeleter(std::make_unique<WorkspaceDataDeleter>(
        *service, std::make_unique<WorkspaceDataDeleterDelegate>(context)));
  }

#if !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)
  if (base::FeatureList::IsEnabled(features::kAIChatCompletionNotifications)) {
    service->SetNotificationDelegate(std::make_unique<AIChatNotificationHelper>(
        Profile::FromBrowserContext(context)));
  }
#endif  // !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)

  return service;
}

}  // namespace ai_chat
