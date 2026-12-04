/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/browser_context_keyed_service_factories.h"

#include "base/feature_list.h"
#include "brave/browser/brave_account/brave_account_dependent_services_factory.h"
#include "brave/browser/brave_account/brave_account_service_factory.h"
#include "brave/browser/brave_adaptive_captcha/brave_adaptive_captcha_service_factory.h"
#include "brave/browser/brave_origin/brave_origin_service_factory.h"
#include "brave/browser/brave_search/backup_results_service_factory.h"
#include "brave/browser/brave_shields/ad_block_pref_service_factory.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/debounce/debounce_service_factory.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_service_factory.h"
#include "brave/browser/misc_metrics/profile_misc_metrics_service_factory.h"
#include "brave/browser/net/storage_partition_proxy_service_factory.h"
#include "brave/browser/ntp_background/view_counter_service_factory.h"
#include "brave/browser/permissions/permission_lifetime_manager_factory.h"
#include "brave/browser/profiles/brave_renderer_updater_factory.h"
#include "brave/browser/search_engines/search_engine_provider_service_factory.h"
#include "brave/browser/search_engines/search_engine_tracker.h"
#include "brave/browser/serp_metrics/serp_metrics_service_factory.h"
#include "brave/browser/skus/skus_service_factory.h"
#include "brave/browser/sync/brave_sync_alerts_service_factory.h"
#include "brave/browser/url_sanitizer/url_sanitizer_service_factory.h"
#include "brave/browser/webcompat_reporter/webcompat_reporter_service_factory.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_account/features.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_perf_predictor/browser/named_third_party_registry_factory.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/commander/common/buildflags/buildflags.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "brave/components/request_otr/common/buildflags/buildflags.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "brave/components/traffic_control/buildflags/buildflags.h"
#include "brave/components/web_discovery/buildflags/buildflags.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/browser/ai_chat/ai_chat_service_factory.h"
#include "brave/browser/ai_chat/model_service_factory.h"
#include "brave/browser/ai_chat/ollama/ollama_service_factory.h"
#include "brave/browser/ai_chat/tab_tracker_service_factory.h"
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/browser/brave_ads/ads_service_factory.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/browser/brave_rewards/rewards_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/brave_vpn/brave_vpn_service_factory.h"
#endif

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/commands/accelerator_service_factory.h"
#include "brave/browser/ui/tabs/shared_pinned_tab_service_factory.h"
#include "brave/browser/workspaces/workspace_service_factory.h"
#include "brave/components/commands/common/features.h"
#include "chrome/browser/ui/tabs/features.h"
#else
#include "brave/browser/brave_shields/filter_list_service_factory.h"
#include "brave/browser/ntp_background/android/ntp_background_images_bridge.h"
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/browser/history_embeddings/history_embeddings_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_COMMANDER)
#include "brave/browser/ui/commander/commander_service_factory.h"
#include "brave/components/commander/common/features.h"
#endif

#if defined(TOOLKIT_VIEWS)
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_SPEEDREADER)
#include "brave/browser/speedreader/speedreader_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_REQUEST_OTR)
#include "brave/browser/request_otr/request_otr_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_WEB_DISCOVERY_NATIVE)
#include "brave/browser/web_discovery/web_discovery_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS)
#include "brave/browser/extensions/extension_malware_blocklist_enforcer_factory.h"
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
#include "brave/browser/extensions/manifest_v2/brave_extensions_manifest_v2_migrator.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/browser/brave_news/brave_news_controller_factory.h"
#endif

#if BUILDFLAG(ENABLE_PSST)
#include "brave/browser/psst/psst_log_service_factory.h"
#include "brave/browser/psst/psst_reporter_service_factory.h"
#include "brave/browser/psst/psst_settings_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/browser/containers/containers_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_TRAFFIC_CONTROL)
#include "brave/browser/traffic_control/traffic_control_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/browser/email_aliases/email_aliases_service_factory.h"
#include "brave/components/email_aliases/features.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/browser/playlist/playlist_service_factory.h"
#endif

namespace brave {

void EnsureBrowserContextKeyedServiceFactoriesBuilt() {
  brave_adaptive_captcha::BraveAdaptiveCaptchaServiceFactory::GetInstance();
#if BUILDFLAG(ENABLE_BRAVE_ADS)
  brave_ads::AdsServiceFactory::GetInstance();
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
  brave_origin::BraveOriginServiceFactory::GetInstance();
  brave_perf_predictor::NamedThirdPartyRegistryFactory::GetInstance();
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  brave_rewards::RewardsServiceFactory::GetInstance();
#endif
  brave_shields::AdBlockPrefServiceFactory::GetInstance();
  debounce::DebounceServiceFactory::GetInstance();
  brave::URLSanitizerServiceFactory::GetInstance();
  BraveRendererUpdaterFactory::GetInstance();
  SearchEngineProviderServiceFactory::GetInstance();
  misc_metrics::ProfileMiscMetricsServiceFactory::GetInstance();
#if BUILDFLAG(ENABLE_TOR)
  TorProfileServiceFactory::GetInstance();
#endif
  SearchEngineTrackerFactory::GetInstance();
  ntp_background_images::ViewCounterServiceFactory::GetInstance();

#if BUILDFLAG(IS_ANDROID)
  brave_shields::FilterListServiceFactory::GetInstance();
  ntp_background_images::NTPBackgroundImagesBridgeFactory::GetInstance();
#endif

  webcompat_reporter::WebcompatReporterServiceFactory::GetInstance();

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
  brave_news::BraveNewsControllerFactory::GetInstance();
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  brave_wallet::BraveWalletServiceFactory::GetInstance();
#endif

#if !BUILDFLAG(IS_ANDROID)
  if (base::FeatureList::IsEnabled(commands::features::kBraveCommands)) {
    commands::AcceleratorServiceFactory::GetInstance();
  }
#endif

#if BUILDFLAG(ENABLE_COMMANDER)
  if (base::FeatureList::IsEnabled(features::kBraveCommander)) {
    commander::CommanderServiceFactory::GetInstance();
  }
#endif

  EphemeralStorageServiceFactory::GetInstance();
  PermissionLifetimeManagerFactory::GetInstance();
  skus::SkusServiceFactory::GetInstance();
#if BUILDFLAG(ENABLE_BRAVE_VPN)
  brave_vpn::BraveVpnServiceFactory::GetInstance();
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
  // Always instantiate the factory so Playlist prefs are registered, even when
  // the feature flag is off. The factory itself returns null from
  // BuildServiceInstanceForBrowserContext when the feature is disabled.
  playlist::PlaylistServiceFactory::GetInstance();
#endif
#if BUILDFLAG(ENABLE_REQUEST_OTR)
  request_otr::RequestOTRServiceFactory::GetInstance();
#endif

  BraveSyncAlertsServiceFactory::GetInstance();
  brave::StoragePartitionProxyServiceFactory::GetInstance();

#if BUILDFLAG(ENABLE_CONTAINERS)
  ContainersServiceFactory::GetInstance();
#endif

#if BUILDFLAG(ENABLE_TRAFFIC_CONTROL)
  TrafficControlServiceFactory::GetInstance();
#endif

#if !BUILDFLAG(IS_ANDROID)
  if (base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs)) {
    SharedPinnedTabServiceFactory::GetInstance();
  }
#endif

#if defined(TOOLKIT_VIEWS)
  sidebar::SidebarServiceFactory::GetInstance();
#endif

#if BUILDFLAG(ENABLE_SPEEDREADER)
  speedreader::SpeedreaderServiceFactory::GetInstance();
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
  if (ai_chat::features::IsAIChatEnabled()) {
    ai_chat::AIChatServiceFactory::GetInstance();
    ai_chat::ModelServiceFactory::GetInstance();
    ai_chat::OllamaServiceFactory::GetInstance();
    ai_chat::TabTrackerServiceFactory::GetInstance();
  }
#endif

  brave_search::BackupResultsServiceFactory::GetInstance();

#if BUILDFLAG(ENABLE_LOCAL_AI)
  history_embeddings::HistoryEmbeddingsServiceFactory::GetInstance();
#endif

#if BUILDFLAG(ENABLE_WEB_DISCOVERY_NATIVE)
  web_discovery::WebDiscoveryServiceFactory::GetInstance();
#endif

  if (brave_account::features::IsBraveAccountEnabled()) {
    brave_account::BraveAccountDependentServicesFactory::GetInstance();
    brave_account::BraveAccountServiceFactory::GetInstance();
  }

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
  if (email_aliases::features::IsEmailAliasesEnabled()) {
    email_aliases::EmailAliasesServiceFactory::GetInstance();
  }
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS)
  extensions::ExtensionMalwareBlocklistEnforcerFactory::GetInstance();
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
  extensions_mv2::ExtensionsManifestV2MigratorFactory::GetInstance();
#endif
  BraveShieldsSettingsServiceFactory::GetInstance();

#if BUILDFLAG(ENABLE_PSST)
  PsstSettingsServiceFactory::GetInstance();
  PsstReporterServiceFactory::GetInstance();
  PsstLogServiceFactory::GetInstance();
#endif  // BUILDFLAG(ENABLE_PSST)

  serp_metrics::SerpMetricsServiceFactory::GetInstance();

#if !BUILDFLAG(IS_ANDROID)
  WorkspaceServiceFactory::GetInstance();
#endif
}

}  // namespace brave
