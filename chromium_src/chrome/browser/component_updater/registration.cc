/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "chrome/browser/component_updater/registration.h"

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/brave_global_features.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_user_agent/browser/brave_user_agent_component_installer.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/extension_malware_blocklist/browser/extension_malware_blocklist_component_installer.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/ofac_regions/ofac_regions_component_installer.h"
#include "brave/components/p3a/component_installer.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "brave/components/query_filter/browser/query_filter_component_installer.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/component_updater/component_updater_utils.h"
#include "chrome/browser/global_features.h"
#include "extensions/buildflags/buildflags.h"

#if BUILDFLAG(ENABLE_PSST)
#include "brave/components/psst/core/browser/psst_component_installer.h"
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/web_mcp/core/browser/web_mcp_component_installer.h"
#include "third_party/blink/public/common/features.h"
#endif

#if BUILDFLAG(IS_ANDROID)
#include "chrome/browser/component_updater/zxcvbn_data_component_installer.h"
#endif  // BUILDFLAG(IS_ANDROID)

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/wallet_data_files_installer.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include <optional>
#include <string>

#include "base/containers/flat_set.h"
#include "brave/components/local_ai/core/local_models_updater.h"
#include "brave/components/local_ai/core/on_device_speech_models_component_installer.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#endif

namespace component_updater {

namespace {

#if BUILDFLAG(ENABLE_LOCAL_AI)
// Base names of the profiles that still exist. Profiles deleted in an earlier
// session are gone from storage by the time components are registered.
std::optional<base::flat_set<std::string>> GetProfileNames() {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager) {
    return std::nullopt;
  }
  base::flat_set<std::string> names;
  for (const ProfileAttributesEntry* entry :
       profile_manager->GetProfileAttributesStorage()
           .GetAllProfilesAttributes()) {
    names.insert(entry->GetPath().BaseName().AsUTF8Unsafe());
  }
  return names;
}
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

void RegisterBraveComponentsForUpdate() {
  ComponentUpdateService* cus = g_browser_process->component_updater();
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  brave_wallet::WalletDataFilesInstaller::GetInstance()
      .MaybeRegisterWalletDataFilesComponent(cus,
                                             g_browser_process->local_state());
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
#if BUILDFLAG(ENABLE_PSST)
  psst::RegisterPsstComponent(cus);
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
  // Only fetch WebMCP tool scripts when AI Chat is enabled and the WebMCP
  // feature is enabled. Note: this is the process-wide feature/policy state,
  // not per-profile as components are shared across all profiles.
  if (ai_chat::features::IsAIChatEnabled() &&
      base::FeatureList::IsEnabled(blink::features::kWebMCP)) {
    web_mcp::RegisterWebMcpComponent(cus);
  }
#endif
  p3a::MaybeToggleP3AComponent(cus, g_brave_browser_process->p3a_service());
#if BUILDFLAG(IS_ANDROID)
  // Currently behind !BUILDFLAG(IS_ANDROID) in upstream.
  RegisterZxcvbnDataComponent(cus);
#endif  // BUILDFLAG(IS_ANDROID)
  brave_user_agent::RegisterBraveUserAgentComponent(cus);
#if BUILDFLAG(ENABLE_EXTENSIONS)
  extension_malware_blocklist::RegisterExtensionMalwareBlocklistComponent(
      cus, g_browser_process->GetFeatures()
               ->brave_global_features()
               ->extension_malware_blocklist());
#endif  // BUILDFLAG(ENABLE_EXTENSIONS)
#if BUILDFLAG(ENABLE_LOCAL_AI)
  local_ai::ManageLocalModelsComponentRegistration(
      cus, g_browser_process->local_state(), GetProfileNames());
  local_ai::ManageOnDeviceSpeechModelsComponentRegistration(
      cus, g_browser_process->local_state());
#endif
  RegisterQueryFilterComponent(cus);
  ofac_regions::RegisterOfacRegionsComponent(cus);
}

}  // namespace

}  // namespace component_updater

#include <chrome/browser/component_updater/registration.cc>
