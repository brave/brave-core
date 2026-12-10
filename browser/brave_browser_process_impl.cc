/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_browser_process_impl.h"

#include <memory>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/memory/scoped_refptr.h"
#include "base/path_service.h"
#include "base/task/thread_pool.h"
#include "brave/browser/brave_origin/brave_origin_service_factory.h"
#include "brave/browser/brave_referrals/referrals_service_delegate.h"
#include "brave/browser/brave_shields/ad_block_subscription_download_manager_getter.h"
#include "brave/browser/brave_stats/buildflags.h"
#include "brave/browser/brave_stats/first_run_util.h"
#include "brave/browser/component_updater/brave_component_updater_configurator.h"
#include "brave/browser/misc_metrics/process_misc_metrics.h"
#include "brave/browser/net/brave_system_request_handler.h"
#include "brave/browser/new_user_features/new_user_features_manager_impl.h"
#include "brave/browser/profiles/brave_profile_manager.h"
#include "brave/browser/serp_metrics/serp_metrics_p3a.h"
#include "brave/common/brave_channel_info.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_component_updater/browser/brave_component_updater_delegate.h"
#include "brave/components/brave_component_updater/browser/local_data_files_service.h"
#include "brave/components/brave_origin/brave_origin_policy_manager.h"
#include "brave/components/brave_policy/ad_block_only_mode/ad_block_only_mode_policy_manager.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/ad_block_subscription_service_manager.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_stats/browser/brave_stats_updater_util.h"
#include "brave/components/brave_sync/network_time_helper.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/debounce/core/browser/debounce_component_installer.h"
#include "brave/components/debounce/core/common/features.h"
#include "brave/components/https_upgrade_exceptions/browser/https_upgrade_exceptions_service.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_service.h"
#include "brave/components/p3a/histograms_braveizer.h"
#include "brave/components/p3a/p3a_config.h"
#include "brave/components/p3a/p3a_service.h"
#include "brave/components/sponsored_content/sponsored_content_service.h"
#include "brave/components/webcompat/content/browser/webcompat_exceptions_service.h"
#include "brave/components/webcompat/core/common/features.h"
#include "brave/services/network/public/cpp/system_request_handler.h"
#include "build/build_config.h"
#include "chrome/browser/component_updater/component_updater_utils.h"
#include "chrome/browser/net/system_network_context_manager.h"
#include "chrome/browser/obsolete_system/obsolete_system.h"
#include "chrome/common/buildflags.h"
#include "chrome/common/channel_info.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/pref_names.h"
#include "components/component_updater/timer_update_scheduler.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/child_process_security_policy.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

#if BUILDFLAG(ENABLE_BRAVE_STATS_UPDATER)
#include "brave/browser/brave_stats/brave_stats_updater.h"
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
#include "chrome/browser/extensions/chrome_component_extension_resource_manager.h"
#include "chrome/browser/extensions/chrome_extensions_browser_client.h"
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/browser/brave_ads/analytics/p3a/brave_stats_helper.h"
#include "brave/components/brave_ads/browser/component_updater/resource_component.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
#include "brave/browser/ai_chat/ai_chat_agent_profile_manager.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_manager.h"
#include "brave/components/tor/brave_tor_client_updater.h"
#include "brave/components/tor/brave_tor_pluggable_transport_updater.h"
#include "brave/components/tor/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_SPEEDREADER)
#include "brave/components/speedreader/speedreader_rewriter_service.h"
#endif

#if BUILDFLAG(IS_ANDROID)
#include "chrome/browser/flags/android/chrome_feature_list.h"
#else
#include "brave/browser/search_engines/search_engine_provider_util.h"
#include "brave/browser/ui/brave_browser_command_controller.h"
#include "chrome/browser/first_run/first_run.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#endif

#if BUILDFLAG(ENABLE_REQUEST_OTR)
#include "brave/components/request_otr/browser/request_otr_component_installer.h"
#include "brave/components/request_otr/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN_V1)
#include "brave/browser/brave_vpn/vpn_connection_manager_utils.h"
#include "brave/components/brave_vpn/browser/connection/brave_vpn_connection_manager.h"
#endif

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_ANDROID)
#include "brave/browser/day_zero_browser_ui_expt/day_zero_browser_ui_expt_manager.h"
#endif

#if BUILDFLAG(IS_WIN)
#include "brave/components/windows_recall/windows_recall.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/browser/brave_wallet/wallet_data_files_installer_delegate_impl.h"
#include "brave/components/brave_wallet/browser/wallet_data_files_installer.h"
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/components/local_ai/core/local_models_updater.h"
#include "brave/components/local_ai/core/on_device_speech_models_component_installer.h"
#endif

using brave_component_updater::BraveComponent;
using ntp_background_images::NTPBackgroundImagesService;

namespace {

// Initializes callback for SystemRequestHandler
void InitSystemRequestHandlerCallback() {
  network::SystemRequestHandler::OnBeforeSystemRequestCallback
      before_system_request_callback =
          base::BindRepeating(brave::OnBeforeSystemRequest);
  network::SystemRequestHandler::GetInstance()
      ->RegisterOnBeforeSystemRequestCallback(before_system_request_callback);
}

}  // namespace

using content::BrowserThread;

BraveBrowserProcessImpl::~BraveBrowserProcessImpl() {
  // StartTearDown is skipped on early startup exits, leaving P3AService
  // observing process_misc_metrics_, which is destroyed first. Members are
  // still alive here, so tear down while the observed object is valid.
  if (p3a_service_) {
    p3a_service_->StartTeardown();
  }
  profile_manager_.reset();
}

BraveBrowserProcessImpl::BraveBrowserProcessImpl(StartupData* startup_data)
    : BrowserProcessImpl(startup_data) {
  g_browser_process = this;
  g_brave_browser_process = this;

  // Disabled on mobile platforms, see for instance issues/6176
  // Create P3A Service early to catch more histograms. The full initialization
  // should be started once browser process impl is ready.
  p3a_service();
  histogram_braveizer_ = p3a::HistogramsBraveizer::Create();

  // early initialize misc metrics
  process_misc_metrics();
}

void BraveBrowserProcessImpl::Init() {
  BrowserProcessImpl::Init();

  new_user_features_manager_ =
      std::make_unique<new_user_features::NewUserFeaturesManagerImpl>(
          CHECK_DEREF(local_state()));

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
  // ChromeComponentExtensionResourceManager's Data needs to be LazyInit'ed on
  // the UI thread (due to pdf_extension_util::AddStrings calling
  // g_browser_process->GetApplicationLocale() that has a DCHECK to that
  // regard). However, it can't be done in the ExtensionBrowserClient::Init
  // because ApplicationLocaleStorage hasn't been initialized yet and it's
  // needed by pdf_extension_util::AddStrings. ApplicationLocaleStorage gets
  // initialized at the very end of BrowserProcessImpl::Init.
  std::ignore =
      extensions_browser_client_->GetComponentExtensionResourceManager()
          ->GetTemplateReplacementsForExtension("", nullptr);
#endif

#if BUILDFLAG(ENABLE_TOR)
  pref_change_registrar_.Add(
      tor::prefs::kTorDisabled,
      base::BindRepeating(&BraveBrowserProcessImpl::OnTorEnabledChanged,
                          base::Unretained(this)));
#endif

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_ANDROID)
  day_zero_browser_ui_expt_manager_ =
      DayZeroBrowserUIExptManager::Create(profile_manager());
#endif

  InitSystemRequestHandlerCallback();

#if !BUILDFLAG(IS_ANDROID)
  if (!ObsoleteSystem::IsObsoleteNowOrSoon()) {
    // Clear to show unsupported warning infobar again even if user
    // suppressed it from previous os.
    local_state()->ClearPref(prefs::kSuppressUnsupportedOSWarning);
  }

  brave::PrepareSearchSuggestionsConfig(*local_state(),
                                        first_run::IsChromeFirstRun());
#endif
#if BUILDFLAG(IS_WIN)
  // Initializes the internal static data on start up.
  windows_recall::IsWindowsRecallDisabled(local_state());
#endif

#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
  if (ai_chat::features::IsAIChatAgentProfileEnabled()) {
    CreateAIChatAgentProfileManager();
  }
#endif

  // Lazy initialization of AdBlockOnlyModePolicyManager
  brave_policy::AdBlockOnlyModePolicyManager::GetInstance()->Init(
      local_state());

  // Initialize BraveOriginPolicyManager here so its managed prefs are merged
  // into local state before any profile's policy connector polls
  // `BraveProfilePolicyProvider::IsInitializationComplete`. Without this,
  // profile pref-store init can deadlock waiting for the gate while the gate
  // is waiting for `BuildServiceInstanceForBrowserContext` (gated on profile
  // build) to run `Init` -- manifests as "stuck on profile selection."
  auto* origin_policy_manager =
      brave_origin::BraveOriginPolicyManager::GetInstance();
  if (!origin_policy_manager->IsInitialized()) {
    origin_policy_manager->Init(
        brave_origin::BraveOriginServiceFactory::GetBrowserPolicyDefinitions(),
        brave_origin::BraveOriginServiceFactory::GetProfilePolicyDefinitions(),
        local_state());
  }
}

void BraveBrowserProcessImpl::PreMainMessageLoopRun() {
  BrowserProcessImpl::PreMainMessageLoopRun();

  // Upstream initializes network_time_tracker() at PreMainMessageLoopRun()
  // right above. We are ready to init NetworkTimeHelper now.
  brave_sync::NetworkTimeHelper::GetInstance()->SetNetworkTimeTracker(
      g_browser_process->network_time_tracker(),
      base::SingleThreadTaskRunner::GetCurrentDefault());
}

#if !BUILDFLAG(IS_ANDROID)
void BraveBrowserProcessImpl::StartTearDown() {
#if BUILDFLAG(ENABLE_BRAVE_ADS)
  brave_stats_helper_.reset();
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
#if BUILDFLAG(ENABLE_BRAVE_STATS_UPDATER)
  brave_stats_updater_.reset();
#endif
  brave_referrals_service_.reset();
  if (sponsored_content_service_) {
    // Must run before `BrowserProcessImpl::StartTearDown()` below resets
    // `metrics_services_manager_`, which owns `VariationsService`, so the
    // raw pointer to it cannot dangle.
    sponsored_content_service_->StartTearDown();
  }
  if (ntp_background_images_service_) {
    ntp_background_images_service_->StartTearDown();
  }
  if (process_misc_metrics_) {
    process_misc_metrics_->serp_metrics_p3a()->Shutdown();
  }
  if (p3a_service_) {
    p3a_service_->StartTeardown();
  }
#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
  ai_chat_agent_profile_manager_.reset();
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  // Reset WalletDataFilesInstaller to prevent dangling pointer to
  // CrxUpdateService. WalletDataFilesInstaller instance is a static
  // base::NoDestructor<> and makes use of
  // component_updater::ComponentUpdateService::Observer, so it needs to be
  // reset before the CrxUpdateService is destroyed.
  brave_wallet::WalletDataFilesInstaller::GetInstance().Reset();
#endif
#if BUILDFLAG(ENABLE_LOCAL_AI)
  // Drop the local models registrar's pointers to CrxUpdateService and
  // local_state before either is destroyed.
  local_ai::ShutdownLocalModelsComponentRegistration();
  local_ai::ShutdownOnDeviceSpeechModelsComponentRegistration();
#endif
  // Reset BraveOriginPolicyManager to prevent dangling pointer to local_state_
  brave_origin::BraveOriginPolicyManager::GetInstance()->Shutdown();
  brave_policy::AdBlockOnlyModePolicyManager::GetInstance()->Shutdown();
  brave_sync::NetworkTimeHelper::GetInstance()->Shutdown();
#if BUILDFLAG(ENABLE_TOR)
  TorProfileManager::GetInstance().Shutdown();
#endif
  BrowserProcessImpl::StartTearDown();
}

void BraveBrowserProcessImpl::PostDestroyThreads() {
  BrowserProcessImpl::PostDestroyThreads();
  // AdBlockService should outlive its own worker thread.
  ad_block_service_.reset();
}
#endif

brave_component_updater::BraveComponent::Delegate*
BraveBrowserProcessImpl::brave_component_updater_delegate() {
  if (!brave_component_updater_delegate_) {
    brave_component_updater_delegate_ = std::make_unique<
        brave_component_updater::BraveComponentUpdaterDelegate>(
        component_updater(), local_state(), GetApplicationLocale());
  }
  return brave_component_updater_delegate_.get();
}

ProfileManager* BraveBrowserProcessImpl::profile_manager() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!created_profile_manager_) {
    CreateProfileManager();
  }
  return profile_manager_.get();
}

void BraveBrowserProcessImpl::StartBraveServices() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  process_misc_metrics()->serp_metrics_p3a()->Init(
      p3a_service(), profile_manager()->GetProfileAttributesStorage());

#if BUILDFLAG(ENABLE_BRAVE_ADS)
  resource_component();
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

  // eagerly initialize for component updater
  https_upgrade_exceptions_service();

  if (base::FeatureList::IsEnabled(
          webcompat::features::kBraveWebcompatExceptionsService)) {
    webcompat::WebcompatExceptionsService::CreateInstance(
        local_data_files_service());
  }

  debounce_component_installer();
#if BUILDFLAG(ENABLE_REQUEST_OTR)
  request_otr_component_installer();
#endif
#if BUILDFLAG(ENABLE_SPEEDREADER)
  speedreader_rewriter_service();
#endif
  URLSanitizerComponentInstaller();
  // Now start the local data files service, which calls all observers.
  local_data_files_service()->Start();

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  brave_wallet::WalletDataFilesInstaller::GetInstance().SetDelegate(
      std::make_unique<brave_wallet::WalletDataFilesInstallerDelegateImpl>());
#endif
}

brave_shields::AdBlockService* BraveBrowserProcessImpl::ad_block_service() {
  if (!ad_block_service_) {
    scoped_refptr<base::SequencedTaskRunner> task_runner(
        base::ThreadPool::CreateSequencedTaskRunner(
            {base::MayBlock(), base::TaskPriority::USER_BLOCKING,
             base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN}));
    ad_block_service_ = std::make_unique<brave_shields::AdBlockService>(
        local_state(), GetApplicationLocale(), component_updater(), task_runner,
        AdBlockSubscriptionDownloadManagerGetter(),
        profile_manager()->user_data_dir().Append(
            profile_manager()->GetInitialProfileDir()));
  }
  return ad_block_service_.get();
}

NTPBackgroundImagesService*
BraveBrowserProcessImpl::ntp_background_images_service() {
  if (!ntp_background_images_service_) {
    ntp_background_images_service_ =
        std::make_unique<NTPBackgroundImagesService>(
            component_updater(), *sponsored_content_service());
    ntp_background_images_service_->Init();
  }

  return ntp_background_images_service_.get();
}

sponsored_content::SponsoredContentService*
BraveBrowserProcessImpl::sponsored_content_service() {
  if (!sponsored_content_service_) {
    sponsored_content_service_ =
        std::make_unique<sponsored_content::SponsoredContentService>(
            variations_service(), component_updater(), *local_state());
  }

  return sponsored_content_service_.get();
}

https_upgrade_exceptions::HttpsUpgradeExceptionsService*
BraveBrowserProcessImpl::https_upgrade_exceptions_service() {
  if (!https_upgrade_exceptions_service_) {
    https_upgrade_exceptions_service_ =
        https_upgrade_exceptions::HttpsUpgradeExceptionsServiceFactory(
            local_data_files_service());
  }
  return https_upgrade_exceptions_service_.get();
}

debounce::DebounceComponentInstaller*
BraveBrowserProcessImpl::debounce_component_installer() {
  if (!base::FeatureList::IsEnabled(debounce::features::kBraveDebounce)) {
    return nullptr;
  }
  if (!debounce_component_installer_) {
    debounce_component_installer_ =
        std::make_unique<debounce::DebounceComponentInstaller>(
            local_data_files_service());
  }
  return debounce_component_installer_.get();
}

#if BUILDFLAG(ENABLE_REQUEST_OTR)
request_otr::RequestOTRComponentInstallerPolicy*
BraveBrowserProcessImpl::request_otr_component_installer() {
  if (!base::FeatureList::IsEnabled(
          request_otr::features::kBraveRequestOTRTab)) {
    return nullptr;
  }
  if (!request_otr_component_installer_) {
    request_otr_component_installer_ =
        std::make_unique<request_otr::RequestOTRComponentInstallerPolicy>(
            local_data_files_service());
  }
  return request_otr_component_installer_.get();
}
#endif

brave::URLSanitizerComponentInstaller*
BraveBrowserProcessImpl::URLSanitizerComponentInstaller() {
  if (!url_sanitizer_component_installer_) {
    url_sanitizer_component_installer_ =
        std::make_unique<brave::URLSanitizerComponentInstaller>(
            local_data_files_service());
  }
  return url_sanitizer_component_installer_.get();
}

brave_component_updater::LocalDataFilesService*
BraveBrowserProcessImpl::local_data_files_service() {
  if (!local_data_files_service_) {
    local_data_files_service_ =
        brave_component_updater::LocalDataFilesServiceFactory(
            brave_component_updater_delegate());
  }
  return local_data_files_service_.get();
}

#if BUILDFLAG(ENABLE_BRAVE_AI_CHAT_AGENT_PROFILE)
void BraveBrowserProcessImpl::CreateAIChatAgentProfileManager() {
  CHECK(ai_chat::features::IsAIChatAgentProfileEnabled());
  ai_chat_agent_profile_manager_ =
      std::make_unique<ai_chat::AIChatAgentProfileManager>(profile_manager());
}
#endif

#if BUILDFLAG(ENABLE_TOR)
tor::BraveTorClientUpdater* BraveBrowserProcessImpl::tor_client_updater() {
  if (tor_client_updater_) {
    return tor_client_updater_.get();
  }

  base::FilePath user_data_dir;
  base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir);

  tor_client_updater_ = std::make_unique<tor::BraveTorClientUpdater>(
      brave_component_updater_delegate(), local_state(), user_data_dir);
  return tor_client_updater_.get();
}

tor::BraveTorPluggableTransportUpdater*
BraveBrowserProcessImpl::tor_pluggable_transport_updater() {
  if (!tor_pluggable_transport_updater_) {
    base::FilePath user_data_dir;
    base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir);

    tor_pluggable_transport_updater_ =
        std::make_unique<tor::BraveTorPluggableTransportUpdater>(
            brave_component_updater_delegate(), local_state(), user_data_dir);
  }
  return tor_pluggable_transport_updater_.get();
}

void BraveBrowserProcessImpl::OnTorEnabledChanged() {
  // Update all browsers' tor command status.
  GlobalBrowserCollection::GetInstance()->ForEach(
      [](BrowserWindowInterface* browser) {
        static_cast<chrome::BraveBrowserCommandController*>(
            chrome::BrowserCommandController::From(browser))
            ->UpdateCommandForTor();
        return true;
      });
}
#endif

p3a::P3AService* BraveBrowserProcessImpl::p3a_service() {
  if (p3a_service_) {
    return p3a_service_.get();
  }
  p3a_service_ = base::MakeRefCounted<p3a::P3AService>(
      *local_state(), brave::GetChannelName(),
      brave_stats::GetFirstRunTime(local_state()),
      p3a::P3AConfig::LoadFromCommandLine());
  p3a_service()->InitCallbacks();
  return p3a_service_.get();
}

brave::BraveReferralsService*
BraveBrowserProcessImpl::brave_referrals_service() {
  if (!brave_referrals_service_) {
    brave_referrals_service_ = std::make_unique<brave::BraveReferralsService>(
        local_state(), brave_stats::GetAPIKey(),
        brave_stats::GetPlatformIdentifier());
    brave_referrals_service_->set_delegate(
        std::make_unique<ReferralsServiceDelegate>(
            brave_referrals_service_.get()));
  }
  return brave_referrals_service_.get();
}

#if BUILDFLAG(ENABLE_BRAVE_STATS_UPDATER)
brave_stats::BraveStatsUpdater* BraveBrowserProcessImpl::brave_stats_updater() {
  if (!brave_stats_updater_) {
    brave_stats_updater_ = std::make_unique<brave_stats::BraveStatsUpdater>(
        local_state(), profile_manager());
  }
  return brave_stats_updater_.get();
}
#endif  // BUILDFLAG(ENABLE_BRAVE_STATS_UPDATER)

#if BUILDFLAG(ENABLE_BRAVE_ADS)
brave_ads::BraveStatsHelper* BraveBrowserProcessImpl::ads_brave_stats_helper() {
  if (!brave_stats_helper_) {
    brave_stats_helper_ = std::make_unique<brave_ads::BraveStatsHelper>(
        *local_state(), profile_manager());
  }
  return brave_stats_helper_.get();
}

brave_ads::ResourceComponent* BraveBrowserProcessImpl::resource_component() {
  if (!resource_component_) {
    resource_component_ = std::make_unique<brave_ads::ResourceComponent>(
        brave_component_updater_delegate());
  }
  return resource_component_.get();
}
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

void BraveBrowserProcessImpl::CreateProfileManager() {
  DCHECK(!created_profile_manager_ && !profile_manager_);
  created_profile_manager_ = true;

  base::FilePath user_data_dir;
  base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir);
  profile_manager_ = std::make_unique<BraveProfileManager>(user_data_dir);
}

NotificationPlatformBridge*
BraveBrowserProcessImpl::notification_platform_bridge() {
  return BrowserProcessImpl::notification_platform_bridge();
}

#if BUILDFLAG(ENABLE_SPEEDREADER)
speedreader::SpeedreaderRewriterService*
BraveBrowserProcessImpl::speedreader_rewriter_service() {
  if (!speedreader_rewriter_service_) {
    speedreader_rewriter_service_ =
        std::make_unique<speedreader::SpeedreaderRewriterService>();
  }
  return speedreader_rewriter_service_.get();
}
#endif  // BUILDFLAG(ENABLE_SPEEDREADER)

#if BUILDFLAG(ENABLE_BRAVE_VPN_V1)
brave_vpn::BraveVPNConnectionManager*
BraveBrowserProcessImpl::brave_vpn_connection_manager() {
  if (brave_vpn_connection_manager_) {
    return brave_vpn_connection_manager_.get();
  }

  brave_vpn_connection_manager_ = brave_vpn::CreateBraveVPNConnectionManager(
      shared_url_loader_factory(), local_state());
  return brave_vpn_connection_manager_.get();
}
#endif

misc_metrics::ProcessMiscMetrics*
BraveBrowserProcessImpl::process_misc_metrics() {
  if (!process_misc_metrics_) {
    process_misc_metrics_ =
        std::make_unique<misc_metrics::ProcessMiscMetrics>(local_state());
    if (p3a_service_) {
      p3a_service_->SetDefaultBrowserMonitor(
          process_misc_metrics_->default_browser_monitor());
    }
  }
  return process_misc_metrics_.get();
}

new_user_features::NewUserFeaturesManager*
BraveBrowserProcessImpl::new_user_features_manager() {
  return new_user_features_manager_.get();
}
