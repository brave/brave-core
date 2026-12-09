/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/browser/ads_service_impl.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "base/base64.h"
#include "base/check.h"
#include "base/check_is_test.h"
#include "base/feature_list.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/metrics/field_trial_params.h"
#include "base/metrics/histogram_macros.h"
#include "base/numerics/safe_math.h"
#include "base/observer_list.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/trace_event/trace_event.h"
#include "base/types/to_address.h"
#include "base/values.h"
#include "brave/components/brave_ads/browser/bat_ads_service_factory.h"
#include "brave/components/brave_ads/browser/component_updater/resource_component.h"
#include "brave/components/brave_ads/browser/device_id/device_id.h"
#include "brave/components/brave_ads/browser/tooltips/ads_tooltips_delegate.h"
#include "brave/components/brave_ads/core/browser/network/http_client.h"
#include "brave/components/brave_ads/core/browser/service/ads_service_observer.h"
#include "brave/components/brave_ads/core/browser/virtual_pref/virtual_pref_provider.h"
#include "brave/components/brave_ads/core/public/ad_units/notification_ad/notification_ad_feature.h"
#include "brave/components/brave_ads/core/public/ad_units/notification_ad/notification_ad_info.h"
#include "brave/components/brave_ads/core/public/ad_units/notification_ad/notification_ad_value_util.h"
#include "brave/components/brave_ads/core/public/command_line_switches/command_line_switches_util.h"
#include "brave/components/brave_ads/core/public/common/locale/locale_util.h"
#include "brave/components/brave_ads/core/public/history/site_history.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "brave/components/brave_ads/core/public/user_attention/user_idle_detection/user_idle_detection_feature.h"
#include "brave/components/brave_policy/policy_initialization_waiter.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/mojom/rewards.mojom.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_rewards/core/rewards_util.h"
#include "brave/components/ntp_background_images/common/pref_names.h"
#include "brave/components/services/bat_ads/public/interfaces/bat_ads.mojom.h"
#include "build/build_config.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/url_row.h"
#include "components/metrics/metrics_pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/variations/pref_names.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "net/base/network_change_notifier.h"
#include "url/gurl.h"

#if !BUILDFLAG(IS_ANDROID)
#include "brave/components/brave_adaptive_captcha/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_rewards/content/rewards_service.h"
#endif

namespace brave_ads {

namespace {

constexpr char kClearDataHistogramName[] = "Brave.Ads.ClearData";

bool WriteOnFileTaskRunner(const base::FilePath& path,
                           const std::string& data) {
  return base::ImportantFileWriter::WriteFileAtomically(
      path, data,
      /*histogram_suffix=*/std::string_view());
}

std::optional<std::string> LoadOnFileTaskRunner(const base::FilePath& path) {
  std::string value;
  if (!base::ReadFileToString(path, &value)) {
    return std::nullopt;
  }

  return value;
}

bool EnsureBaseDirectoryExistsOnFileTaskRunner(const base::FilePath& path) {
  if (base::DirectoryExists(path)) {
    return true;
  }

  return base::CreateDirectory(path);
}

bool DeletePathOnFileTaskRunner(const base::FilePath& path) {
  bool recursive;

  base::File::Info file_info;
  if (base::GetFileInfo(path, &file_info)) {
    recursive = file_info.is_directory;
  } else {
    recursive = false;
  }

  if (recursive) {
    return base::DeletePathRecursively(path);
  }

  return base::DeleteFile(path);
}

}  // namespace

AdsServiceImpl::AdsServiceImpl(
    std::unique_ptr<Delegate> delegate,
    PrefService& prefs,
    PrefService& local_state,
    std::unique_ptr<brave_policy::PolicyInitializationWaiter>
        policy_initialization_waiter,
    std::unique_ptr<HttpClient> http_client,
    std::unique_ptr<VirtualPrefProvider::Delegate>
        virtual_pref_provider_delegate,
    std::string_view channel_name,
    const base::FilePath& profile_path,
    std::unique_ptr<AdsTooltipsDelegate> ads_tooltips_delegate,
    std::unique_ptr<DeviceId> device_id,
    std::unique_ptr<BatAdsServiceFactory> bat_ads_service_factory,
    std::unique_ptr<ApplicationStateMonitor> application_state_monitor,
    std::unique_ptr<ShutdownMonitor> shutdown_monitor,
    ResourceComponent& resource_component,
    sponsored_content::SponsoredContentService& sponsored_content_service,
    history::HistoryService* history_service,
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
    brave_rewards::RewardsService* rewards_service,
#endif
    HostContentSettingsMap* host_content_settings_map)
    : AdsService(std::move(delegate)),
      prefs_(prefs),
      local_state_(local_state),
      virtual_pref_provider_(std::make_unique<VirtualPrefProvider>(
          prefs,
          local_state,
          std::move(virtual_pref_provider_delegate))),
      http_client_(std::move(http_client)),
      channel_name_(channel_name),
      resource_component_(resource_component),
      sponsored_content_service_(sponsored_content_service),
      history_service_(history_service),
      host_content_settings_map_(host_content_settings_map),
      ads_tooltips_delegate_(std::move(ads_tooltips_delegate)),
      device_id_(std::move(device_id)),
      bat_ads_service_factory_(std::move(bat_ads_service_factory)),
      file_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})),
      ads_service_path_(profile_path.AppendASCII("ads_service")),
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
      rewards_service_(rewards_service),
#endif
      application_state_monitor_(std::move(application_state_monitor)),
      shutdown_monitor_(std::move(shutdown_monitor)),
      reminder_manager_(*delegate_),
      policy_initialization_waiter_(std::move(policy_initialization_waiter)),
      bat_ads_client_associated_receiver_(this) {
  CHECK(device_id_);
  CHECK(bat_ads_service_factory_);
  CHECK(application_state_monitor_);
  CHECK(shutdown_monitor_);
  CHECK(policy_initialization_waiter_);

  // Chrome only ever notifies app termination once per process, so subscribe
  // immediately rather than waiting for `InitializeBatAdsCallback`, otherwise
  // a profile that finishes initializing after that single notification has
  // already fired would never hear about it.
  app_terminating_subscription_ = shutdown_monitor_->AddAppTerminatingCallback(
      base::BindOnce(&AdsServiceImpl::OnBrowserWillShutdown,
                     weak_ptr_factory_.GetWeakPtr()));

  if (!http_client_ || !history_service_ || !host_content_settings_map_) {
    CHECK_IS_TEST();
  }
}

AdsServiceImpl::~AdsServiceImpl() = default;

void AdsServiceImpl::Init() {
  // Must run before the pref change registrars to keep prefs consistent across
  // upgrades regardless of whether the service is eligible to start.
  Migrate();

  // Always registered to observe eligibility pref changes even when the
  // service is not running.
  InitializeLocalStatePrefChangeRegistrar();
  InitializePrefChangeRegistrar();

  // Defer the initial start until the policy bundle has been merged into the
  // managed pref store, so that `BraveRewardsDisabled` (and any other policy
  // that gates ads eligibility) takes effect before the gate evaluates.
  policy_initialization_waiter_->Wait(
      base::BindOnce(&AdsServiceImpl::MaybeStartBatAdsService,
                     weak_ptr_factory_.GetWeakPtr()));
}

base::WeakPtr<AdsService> AdsServiceImpl::GetWeakPtr() {
  return weak_ptr_factory_.GetWeakPtr();
}

bool AdsServiceImpl::IsIneligibleToStart() const {
  return is_ineligible_to_start_;
}

bool AdsServiceImpl::IsInitialized() const {
  return is_bat_ads_initialized_;
}

void AdsServiceImpl::Shutdown() {
  // The profile is being destroyed and the service must never start again, so
  // this is never reset to false.
  is_shutting_down_ = true;

  // Detach from PolicyService eagerly rather than waiting for the destructor.
  policy_initialization_waiter_.reset();

  ShutdownAdsService();
}

///////////////////////////////////////////////////////////////////////////////



void AdsServiceImpl::Migrate() {
  // Added 10/2025.
  if (!local_state_->HasPrefPath(prefs::kFirstRunAt)) {
    base::Time first_run_at =
        local_state_->HasPrefPath(metrics::prefs::kInstallDate)
            ? base::Time::FromSecondsSinceUnixEpoch(static_cast<double>(
                  local_state_->GetInt64(metrics::prefs::kInstallDate)))
            : base::Time::Now();

    local_state_->SetTime(prefs::kFirstRunAt, first_run_at);
  }
}

void AdsServiceImpl::RegisterResourceComponents() {
  RegisterCountryResourceComponent();

  if (IsNotificationAdsEnabled()) {
    // Only utilized for text classification, which requires the user to have
    // joined Brave Rewards and notification ads to be enabled.
    RegisterLanguageResourceComponent();
  }
}

void AdsServiceImpl::RegisterCountryResourceComponent() {
  resource_component_->RegisterCountryComponent(
      delegate_->GetVariationsCountryCode());
}

void AdsServiceImpl::UnregisterCountryResourceComponent() {
  resource_component_->UnregisterCountryComponent();
}

void AdsServiceImpl::RegisterLanguageResourceComponent() {
  resource_component_->RegisterLanguageComponent(CurrentLanguageCode());
}

void AdsServiceImpl::UnregisterLanguageResourceComponent() {
  resource_component_->UnregisterLanguageComponent();
}

bool AdsServiceImpl::UserHasJoinedBraveRewards() const {
  if (prefs_->IsManagedPreference(brave_rewards::prefs::kDisabledByPolicy) &&
      prefs_->GetBoolean(brave_rewards::prefs::kDisabledByPolicy)) {
    return false;
  }
  return prefs_->GetBoolean(brave_rewards::prefs::kEnabled);
}

bool AdsServiceImpl::IsSponsoredAdsEnabled() const {
  return prefs_->GetBoolean(prefs::kSponsoredEnabled);
}

bool AdsServiceImpl::IsNotificationAdsEnabled() const {
  return prefs_->GetBoolean(brave_rewards::prefs::kEnabled) &&
         prefs_->GetBoolean(prefs::kNotificationsEnabled);
}

bool AdsServiceImpl::CanStartBatAdsService() const {
  if (!brave_rewards::IsSupported(base::to_address(prefs_))) {
    // Never start if Rewards is disabled by policy, feature flag, or
    // unsupported region, regardless of which ad units are enabled.
    return false;
  }

  if (UserHasJoinedBraveRewards()) {
    // Always start the service to update brave://ads-internals,
    // brave://rewards, and brave://rewards-internals if the user has joined
    // Brave Rewards, even if all ad units are disabled.
    return true;
  }

  // The user has not joined Brave Rewards, so we only start the service if
  // sponsored ads are enabled.
  return IsSponsoredAdsEnabled();
}

void AdsServiceImpl::MaybeStartBatAdsService() {
  // `is_shutting_down_` is set permanently when `KeyedService::Shutdown` is
  // called and the profile begins tearing down. There is no recovery from that
  // state, so any subsequent attempt to restart the service must be suppressed.
  if (is_shutting_down_ || bat_ads_service_remote_.is_bound()) {
    return;
  }

  if (!CanStartBatAdsService()) {
    NotifyAdsServiceIneligibleToStart();
    return;
  }

  if (!cached_device_id_) {
    // Fetch and cache the device ID; startup resumes in the callback.
    device_id_->GetDeviceId(base::BindOnce(
        &AdsServiceImpl::GetDeviceIdAndMaybeStartBatAdsServiceCallback,
        weak_ptr_factory_.GetWeakPtr()));
    return;
  }

  StartBatAdsService();
}

void AdsServiceImpl::GetDeviceIdAndMaybeStartBatAdsServiceCallback(
    std::string device_id) {
  cached_device_id_ = std::move(device_id);
  sys_info_.device_id = *cached_device_id_;

  // Re-run all eligibility guards before proceeding; a pref change may have
  // made the service ineligible while the device ID fetch was in flight.
  MaybeStartBatAdsService();
}

void AdsServiceImpl::StartBatAdsService() {
  CHECK(!bat_ads_service_remote_.is_bound());

  bat_ads_service_remote_ = bat_ads_service_factory_->Launch();
  bat_ads_service_remote_.set_disconnect_handler(base::BindOnce(
      &AdsServiceImpl::DisconnectHandler, weak_ptr_factory_.GetWeakPtr()));
  CHECK(bat_ads_service_remote_.is_bound());

  if (!bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_pending_receiver_ =
        bat_ads_client_notifier_remote_.BindNewPipeAndPassReceiver();
  }

  bat_ads_service_remote_->Create(
      ads_service_path_,
      bat_ads_client_associated_receiver_.BindNewEndpointAndPassRemote(),
      bat_ads_associated_remote_.BindNewEndpointAndPassReceiver(),
      std::move(bat_ads_client_notifier_pending_receiver_),
      base::BindOnce(&AdsServiceImpl::BatAdsServiceCreatedCallback,
                     bat_ads_service_weak_ptr_factory_.GetWeakPtr()));

  bat_ads_associated_remote_.reset_on_disconnect();
  bat_ads_client_notifier_remote_.reset_on_disconnect();

  bat_ads_observer_receiver_.reset();
  AddBatAdsObserver(bat_ads_observer_receiver_.BindNewPipeAndPassRemote());
}

void AdsServiceImpl::DisconnectHandler() {
  VLOG(1) << "Bat Ads Service was disconnected";
  ShutdownAdsService();
}

void AdsServiceImpl::BatAdsServiceCreatedCallback() {
  // Guaranteed by `bat_ads_service_weak_ptr_factory_`. This callback is only
  // reachable while the service is alive, and `ShutdownAdsService` resets
  // `bat_ads_service_remote_` before invalidating the factory.
  CHECK(bat_ads_service_remote_.is_bound());

  SetSysInfo();

  SetBuildChannel();

  SetCommandLineSwitches();

  SetContentSettings();

  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&EnsureBaseDirectoryExistsOnFileTaskRunner,
                     ads_service_path_),
      base::BindOnce(&AdsServiceImpl::InitializeBasePathDirectoryCallback,
                     bat_ads_service_weak_ptr_factory_.GetWeakPtr()));
}

void AdsServiceImpl::InitializeBasePathDirectoryCallback(bool success) {
  if (!success) {
    VLOG(0) << "Failed to initialize " << ads_service_path_ << " directory";
    return ShutdownAdsService();
  }

  InitializeRewardsWallet();
}

void AdsServiceImpl::InitializeRewardsWallet() {
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  if (rewards_service_) {
    rewards_service_->GetRewardsWallet(
        base::BindOnce(&AdsServiceImpl::InitializeRewardsWalletCallback,
                       bat_ads_service_weak_ptr_factory_.GetWeakPtr()));
  } else {
    InitializeRewardsWalletCallback(/*mojom_rewards_wallet=*/nullptr);
  }
#else
  InitializeRewardsWalletCallback(/*mojom_rewards_wallet=*/nullptr);
#endif
}

void AdsServiceImpl::InitializeRewardsWalletCallback(
    brave_rewards::mojom::RewardsWalletPtr mojom_rewards_wallet) {
  // Guaranteed by `bat_ads_service_weak_ptr_factory_`. `ShutdownAdsService`
  // resets `bat_ads_associated_remote_` before invalidating the factory,
  // so the remote is bound for the lifetime of any pending init callback.
  CHECK(bat_ads_associated_remote_.is_bound());

  if (!mojom_rewards_wallet && UserHasJoinedBraveRewards()) {
    VLOG(0) << "Failed to initialize Brave Rewards wallet";
    return ShutdownAdsService();
  }

  InitializeBatAds(std::move(mojom_rewards_wallet));
}

void AdsServiceImpl::InitializeBatAds(
    brave_rewards::mojom::RewardsWalletPtr mojom_rewards_wallet) {
  // Called synchronously from `InitializeRewardsWalletCallback`, which already
  // checked this invariant.
  CHECK(bat_ads_associated_remote_.is_bound());

  mojom::WalletInfoPtr mojom_wallet;

  if (mojom_rewards_wallet) {
    mojom_wallet = mojom::WalletInfo::New();
    mojom_wallet->payment_id = mojom_rewards_wallet->payment_id;
    mojom_wallet->recovery_seed_base64 =
        base::Base64Encode(mojom_rewards_wallet->recovery_seed);
  }

  bat_ads_associated_remote_->Initialize(
      std::move(mojom_wallet),
      base::BindOnce(&AdsServiceImpl::InitializeBatAdsCallback,
                     bat_ads_service_weak_ptr_factory_.GetWeakPtr()));
}

void AdsServiceImpl::InitializeBatAdsCallback(bool success) {
  TRACE_EVENT1("brave.ads", "InitializeBatAdsCallback", "success", success);
  if (!success) {
    VLOG(0) << "Failed to initialize Bat Ads";
    return ShutdownAdsService();
  }

  is_bat_ads_initialized_ = true;

  delegate_->MaybeInitNotificationHelper();

  RegisterResourceComponents();

  resource_component_observation_.Observe(
      base::to_address(resource_component_));

  RegisterOrUnregisterSponsoredContentServiceObservation();

  if (host_content_settings_map_) {
    host_content_settings_map_observation_.Observe(
        host_content_settings_map_.get());
  }

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  if (rewards_service_) {
    rewards_service_observation_.Observe(rewards_service_.get());
  }
#endif

  application_state_monitor_observation_.Observe(
      application_state_monitor_.get());

  MaybeShowOnboardingNotification();

  MaybeOpenNewTabWithAd();

  CheckIdleStateAfterDelay();

  NotifyDidInitializeAdsService();
}

void AdsServiceImpl::NotifyAdsServiceIneligibleToStart() {
  if (is_ineligible_to_start_) {
    // Guard against notifying observers multiple times since
    // `MaybeStartBatAdsService` is called from multiple pref change handlers.
    return;
  }

  is_ineligible_to_start_ = true;

  observers_.Notify(&AdsServiceObserver::OnAdsServiceIneligibleToStart);
}

void AdsServiceImpl::NotifyDidInitializeAdsService() {
  // Re-arm the single-notification guard so that a subsequent pref change can
  // still notify observers of ineligibility.
  is_ineligible_to_start_ = false;

  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyDidInitializeAds();
  }

  observers_.Notify(&AdsServiceObserver::OnDidInitializeAdsService);
}

void AdsServiceImpl::NotifyDidShutdownAdsService() {
  observers_.Notify(&AdsServiceObserver::OnDidShutdownAdsService);
}

void AdsServiceImpl::NotifyDidClearAdsServiceData() {
  observers_.Notify(&AdsServiceObserver::OnDidClearAdsServiceData);
}

void AdsServiceImpl::ClearDataPrefsAndAdsServiceDataAndMaybeRestart(
    ResultCallback callback,
    bool shutdown_succeeded) {
  if (!shutdown_succeeded) {
    VLOG(0) << "Failed to clear ads data because Ads Service shutdown failed";
    return std::move(callback).Run(/*success=*/false);
  }

  VLOG(6) << "Clearing ads data";

  // Clear catalog preferences to ensure the catalog is redownloaded on restart
  // because the catalog will be remove from `ads_service`/`database.sqlite`,
  // leaving these preferences orphaned.
  prefs_->ClearPref(prefs::kCatalogId);
  prefs_->ClearPref(prefs::kCatalogVersion);
  prefs_->ClearPref(prefs::kCatalogPing);
  prefs_->ClearPref(prefs::kCatalogLastUpdated);

  // Clear reaction preferences as the history will be removed from
  // `ads_service`/`database.sqlite`, leaving these preferences orphaned.
  prefs_->ClearPref(prefs::kAdReactions);
  prefs_->ClearPref(prefs::kSegmentReactions);
  prefs_->ClearPref(prefs::kSaveAds);
  prefs_->ClearPref(prefs::kMarkedAsInappropriate);

  ClearAdsServiceDataAndMaybeRestart(std::move(callback));
}

void AdsServiceImpl::ClearAllPrefsAndAdsServiceDataAndMaybeRestart(
    ResultCallback callback,
    bool shutdown_succeeded) {
  if (!shutdown_succeeded) {
    VLOG(0) << "Failed to clear ads data because Ads Service shutdown failed";
    return std::move(callback).Run(/*success=*/false);
  }
  VLOG(6) << "Clearing ads data";

  ClearAdsPrefs();

  ClearAdsServiceDataAndMaybeRestart(std::move(callback));
}

void AdsServiceImpl::ClearAdsPrefs() {
  // Stop observing prefs before they are set below, otherwise the pref change
  // may trigger an Ads service start or stop before its data is cleared.
  pref_change_registrar_.RemoveAll();

  std::optional<bool> sponsored_enabled;
  if (prefs_->HasPrefPath(prefs::kSponsoredEnabled)) {
    sponsored_enabled = prefs_->GetBoolean(prefs::kSponsoredEnabled);
  }

  prefs_->ClearPrefsWithPrefixSilently("brave.brave_ads");

  if (sponsored_enabled) {
    prefs_->SetBoolean(prefs::kSponsoredEnabled, *sponsored_enabled);
  }

  InitializePrefChangeRegistrar();
}

void AdsServiceImpl::ClearAdsServiceDataAndMaybeRestart(
    ResultCallback callback) {
  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&DeletePathOnFileTaskRunner, ads_service_path_),
      base::BindOnce(
          &AdsServiceImpl::ClearAdsServiceDataAndMaybeRestartCallback,
          weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void AdsServiceImpl::ClearAdsServiceDataAndMaybeRestartCallback(
    ResultCallback callback,
    bool success) {
  if (!success) {
    VLOG(0) << "Failed to clear ads data";
  } else {
    VLOG(6) << "Cleared ads data";

    NotifyDidClearAdsServiceData();
  }

  std::move(callback).Run(success);

  MaybeStartBatAdsService();
}

void AdsServiceImpl::SetSysInfo() {
  if (bat_ads_associated_remote_.is_bound()) {
    bat_ads_associated_remote_->SetSysInfo(sys_info_.Clone());
  }
}

void AdsServiceImpl::SetBuildChannel() {
  if (!bat_ads_associated_remote_.is_bound()) {
    return;
  }

  mojom::BuildChannelInfoPtr mojom_build_channel =
      mojom::BuildChannelInfo::New();
  mojom_build_channel->name = channel_name_;
  mojom_build_channel->is_release = mojom_build_channel->name == "release";

  bat_ads_associated_remote_->SetBuildChannel(std::move(mojom_build_channel));
}

void AdsServiceImpl::SetCommandLineSwitches() {
  if (!bat_ads_associated_remote_.is_bound()) {
    return;
  }

  mojom::CommandLineSwitchesPtr mojom_command_line_switches =
      BuildCommandLineSwitches();
  CHECK(mojom_command_line_switches);
#if BUILDFLAG(IS_ANDROID)
  if (prefs_->GetBoolean(brave_rewards::prefs::kUseRewardsStagingServer)) {
    mojom_command_line_switches->environment_type =
        mojom::EnvironmentType::kStaging;
  }
#endif  // BUILDFLAG(IS_ANDROID)

  bat_ads_associated_remote_->SetCommandLineSwitches(
      std::move(mojom_command_line_switches));
}

void AdsServiceImpl::SetContentSettings() {
  if (!bat_ads_associated_remote_.is_bound() || !host_content_settings_map_) {
    return;
  }

  mojom::ContentSettingsPtr mojom_content_settings =
      mojom::ContentSettings::New();
  mojom_content_settings->allow_javascript =
      host_content_settings_map_->GetDefaultContentSetting(
          ContentSettingsType::JAVASCRIPT) == CONTENT_SETTING_ALLOW;

  bat_ads_associated_remote_->SetContentSettings(
      std::move(mojom_content_settings));
}

bool AdsServiceImpl::ShouldShowOnboardingNotification() {
  const bool should_show_onboarding_notification =
      prefs_->GetBoolean(prefs::kShouldShowOnboardingNotification);
  return should_show_onboarding_notification && IsNotificationAdsEnabled() &&
         CheckIfCanShowNotificationAds();
}

void AdsServiceImpl::MaybeShowOnboardingNotification() {
  if (!ShouldShowOnboardingNotification()) {
    return;
  }

  if (delegate_->ShowOnboardingNotification()) {
    SetProfilePref(prefs::kShouldShowOnboardingNotification,
                   base::Value(false));
  }
}

void AdsServiceImpl::ShowReminder(mojom::ReminderType mojom_reminder_type) {
  CHECK(mojom::IsKnownEnumValue(mojom_reminder_type));

#if !BUILDFLAG(IS_ANDROID)
  if (IsNotificationAdsEnabled() && CheckIfCanShowNotificationAds()) {
    reminder_manager_.MaybeShow(mojom_reminder_type);
  }
#endif
}

void AdsServiceImpl::CloseAdaptiveCaptcha() {
  delegate_->ClearScheduledCaptcha();
#if !BUILDFLAG(IS_ANDROID)
  ads_tooltips_delegate_->CloseCaptchaTooltip();
#endif  // !BUILDFLAG(IS_ANDROID)
}

void AdsServiceImpl::InitializeLocalStatePrefChangeRegistrar() {
  local_state_pref_change_registrar_.Init(base::to_address(local_state_));

  local_state_pref_change_registrar_.Add(
      variations::prefs::kVariationsCountry,
      base::BindRepeating(&AdsServiceImpl::OnVariationsCountryPrefChanged,
                          base::Unretained(this)));
}

void AdsServiceImpl::InitializePrefChangeRegistrar() {
  pref_change_registrar_.Init(base::to_address(prefs_));

  InitializeBraveRewardsPrefChangeRegistrar();
  InitializeSubdivisionTargetingPrefChangeRegistrar();
  InitializeNewTabPageBackgroundImagePrefChangeRegistrar();
  InitializeNotificationAdsPrefChangeRegistrar();
  InitializeSponsoredAdsPrefChangeRegistrar();
}

void AdsServiceImpl::InitializeBraveRewardsPrefChangeRegistrar() {
  pref_change_registrar_.Add(
      brave_rewards::prefs::kDisabledByPolicy,
      base::BindRepeating(&AdsServiceImpl::OnAdsPrefChanged,
                          base::Unretained(this)));

  pref_change_registrar_.Add(
      brave_rewards::prefs::kEnabled,
      base::BindRepeating(&AdsServiceImpl::OnAdsPrefChanged,
                          base::Unretained(this)));
}

void AdsServiceImpl::InitializeSubdivisionTargetingPrefChangeRegistrar() {
  pref_change_registrar_.Add(
      prefs::kSubdivisionTargetingUserSelectedSubdivision,
      base::BindRepeating(&AdsServiceImpl::NotifyPrefChanged,
                          base::Unretained(this),
                          prefs::kSubdivisionTargetingUserSelectedSubdivision));

  pref_change_registrar_.Add(
      prefs::kSubdivisionTargetingAutoDetectedSubdivision,
      base::BindRepeating(&AdsServiceImpl::NotifyPrefChanged,
                          base::Unretained(this),
                          prefs::kSubdivisionTargetingAutoDetectedSubdivision));
}

void AdsServiceImpl::InitializeNewTabPageBackgroundImagePrefChangeRegistrar() {
  pref_change_registrar_.Add(
      ntp_background_images::prefs::kNewTabPageShowBackgroundImage,
      base::BindRepeating(
          &AdsServiceImpl::NotifyPrefChanged, base::Unretained(this),
          ntp_background_images::prefs::kNewTabPageShowBackgroundImage));
}

void AdsServiceImpl::InitializeNotificationAdsPrefChangeRegistrar() {
  pref_change_registrar_.Add(
      prefs::kNotificationsEnabled,
      base::BindRepeating(&AdsServiceImpl::OnAdsPrefChanged,
                          base::Unretained(this)));

  pref_change_registrar_.Add(
      prefs::kMaximumNotificationAdsPerHour,
      base::BindRepeating(&AdsServiceImpl::NotifyPrefChanged,
                          base::Unretained(this),
                          prefs::kMaximumNotificationAdsPerHour));
}

void AdsServiceImpl::InitializeSponsoredAdsPrefChangeRegistrar() {
  pref_change_registrar_.Add(
      prefs::kSponsoredEnabled,
      base::BindRepeating(&AdsServiceImpl::OnAdsPrefChanged,
                          base::Unretained(this)));
}

bool AdsServiceImpl::ShouldClearAdsData(const std::string& path) const {
  // Only clear ads data once neither Sponsored Ads nor Brave Rewards remain
  // enabled, matching `CanStartBatAdsService`'s eligibility check. Clearing on
  // either pref alone would wipe data the service is still using for the
  // other ad unit.
  return (path == prefs::kSponsoredEnabled ||
          path == brave_rewards::prefs::kEnabled) &&
         !IsSponsoredAdsEnabled() && !UserHasJoinedBraveRewards();
}

void AdsServiceImpl::OnAdsPrefChanged(const std::string& path) {
  if (ShouldClearAdsData(path)) {
    // Clear ads data now. Posted because `ClearData` can synchronously reach
    // `ClearAdsPrefs`, which mutates `pref_change_registrar_` and must not do
    // so re-entrantly from within this pref's own change notification.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&AdsServiceImpl::MaybeClearAdsData,
                       weak_ptr_factory_.GetWeakPtr(), path));
  }

  if (path == prefs::kNotificationsEnabled) {
    // Runs before the eligibility check so notification ads opt-out cleanup
    // completes even if the service also shuts down.
    MaybeCloseAllNotificationAds();
  }

  if (!CanStartBatAdsService()) {
    // The pref change made the service ineligible to run, so tear it down and
    // release resource components that are no longer needed.
    UnregisterCountryResourceComponent();
    UnregisterLanguageResourceComponent();
    return ShutdownAdsService();
  }

  if (bat_ads_service_remote_.is_bound()) {
    // Re-evaluated on every relevant pref change, not just this `path`, since
    // `kEnabled` (leaving Rewards) can flip the gate too.
    RegisterOrUnregisterSponsoredContentServiceObservation();
  }

  if (path == prefs::kNotificationsEnabled &&
      bat_ads_service_remote_.is_bound()) {
    RegisterOrUnregisterLanguageResourceComponent();

    if (IsNotificationAdsEnabled()) {
      delegate_->MaybeInitNotificationHelper();
    }
  }

  MaybeStartBatAdsService();

  NotifyPrefChanged(path);
}

void AdsServiceImpl::MaybeClearAdsData(const std::string& path) {
  if (!ShouldClearAdsData(path)) {
    // The triggering pref was toggled back before this posted task ran, so
    // the data is still relevant and the service may already be running
    // again. Clearing it now would wipe live data and needlessly restart the
    // service.
    return;
  }

  ClearData(base::DoNothing());
}

void AdsServiceImpl::OnVariationsCountryPrefChanged() {
  if (bat_ads_service_remote_.is_bound()) {
    RegisterCountryResourceComponent();
  }
}

void AdsServiceImpl::NotifyPrefChanged(const std::string& path) const {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyPrefDidChange(path);
  }
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
void AdsServiceImpl::GetRewardsWallet() {
  if (rewards_service_) {
    rewards_service_->GetRewardsWallet(
        base::BindOnce(&AdsServiceImpl::NotifyRewardsWalletDidUpdate,
                       weak_ptr_factory_.GetWeakPtr()));
  }
}

void AdsServiceImpl::NotifyRewardsWalletDidUpdate(
    brave_rewards::mojom::RewardsWalletPtr mojom_rewards_wallet) {
  if (mojom_rewards_wallet && bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyRewardsWalletDidUpdate(
        mojom_rewards_wallet->payment_id,
        base::Base64Encode(mojom_rewards_wallet->recovery_seed));
  }
}
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

void AdsServiceImpl::CheckIdleStateAfterDelay() {
#if !BUILDFLAG(IS_ANDROID)
  idle_state_timer_.Stop();

  idle_state_timer_.Start(FROM_HERE, base::Seconds(1), this,
                          &AdsServiceImpl::CheckIdleState);
#endif
}

void AdsServiceImpl::CheckIdleState() {
  const int64_t idle_threshold = kUserIdleDetectionThreshold.Get().InSeconds();
  ProcessIdleState(
      ui::CalculateIdleState(base::saturated_cast<int>(idle_threshold)),
      last_idle_time_);
  last_idle_time_ = base::Seconds(ui::CalculateIdleTime());
}

void AdsServiceImpl::ProcessIdleState(ui::IdleState idle_state,
                                      base::TimeDelta idle_time) {
  if (idle_state == last_idle_state_) {
    return;
  }

  switch (idle_state) {
    case ui::IdleState::IDLE_STATE_ACTIVE: {
      const bool screen_was_locked =
          last_idle_state_ == ui::IdleState::IDLE_STATE_LOCKED;
      if (bat_ads_client_notifier_remote_.is_bound()) {
        bat_ads_client_notifier_remote_->NotifyUserDidBecomeActive(
            idle_time, screen_was_locked);
      }

      break;
    }

    case ui::IdleState::IDLE_STATE_IDLE:
    case ui::IdleState::IDLE_STATE_LOCKED: {
      if (bat_ads_client_notifier_remote_.is_bound()) {
        bat_ads_client_notifier_remote_->NotifyUserDidBecomeIdle();
      }

      break;
    }

    case ui::IdleState::IDLE_STATE_UNKNOWN: {
      // Preserve the last known state; the OS cannot determine the current
      // state, so treating this as a real transition would corrupt
      // `last_idle_state_` and cause missed or duplicate notifications.
      return;
    }
  }

  last_idle_state_ = idle_state;
}

bool AdsServiceImpl::CheckIfCanShowNotificationAds() {
  if (!base::FeatureList::IsEnabled(kNotificationAdFeature)) {
    VLOG(1) << "Notification not made: Ad notifications feature is disabled";
    return false;
  }

  return delegate_->CanShowNotifications();
}

void AdsServiceImpl::StartNotificationAdTimeOutTimer(
    const std::string& placement_id) {
  notification_timeout_timers_.Start(
      placement_id,
      base::BindOnce(&AdsServiceImpl::NotificationAdTimedOut,
                     weak_ptr_factory_.GetWeakPtr(), placement_id));
}

bool AdsServiceImpl::StopNotificationAdTimeOutTimer(
    const std::string& placement_id) {
  return notification_timeout_timers_.Stop(placement_id);
}

void AdsServiceImpl::NotificationAdTimedOut(const std::string& placement_id) {
  VLOG(2) << "Timed-out notification ad with placement id " << placement_id;

  CloseNotificationAd(placement_id);

  if (!bat_ads_associated_remote_.is_bound()) {
    return;
  }

  bat_ads_associated_remote_->TriggerNotificationAdEvent(
      placement_id, mojom::NotificationAdEventType::kTimedOut,
      /*intentional*/ base::DoNothing());
}

void AdsServiceImpl::CloseAllNotificationAds() {
  const auto& list = prefs_->GetList(prefs::kNotificationAds);
  const base::circular_deque<NotificationAdInfo> ads =
      NotificationAdsFromList(list);

  for (const auto& ad : ads) {
    CloseNotificationAd(ad.placement_id);
  }

  prefs_->SetList(prefs::kNotificationAds, {});
}

void AdsServiceImpl::MaybeCloseAllNotificationAds() {
  if (!IsNotificationAdsEnabled()) {
    CloseAllNotificationAds();
  }
}

void AdsServiceImpl::RegisterOrUnregisterLanguageResourceComponent() {
  if (IsNotificationAdsEnabled()) {
    // Only utilized for text classification, which requires the user to have
    // joined Brave Rewards and notification ads to be enabled.
    RegisterLanguageResourceComponent();
  } else {
    UnregisterLanguageResourceComponent();
  }
}

void AdsServiceImpl::RegisterOrUnregisterSponsoredContentServiceObservation() {
  if (IsNotificationAdsEnabled() || IsSponsoredAdsEnabled()) {
    if (!sponsored_content_service_observation_.IsObserving()) {
      sponsored_content_service_observation_.Observe(
          base::to_address(sponsored_content_service_));
    }
  } else if (sponsored_content_service_observation_.IsObserving()) {
    // Neither ad unit that could use the patterns is enabled, so do not keep
    // the sponsored content component downloaded for nothing.
    sponsored_content_service_observation_.Reset();
  }
}

void AdsServiceImpl::MaybeOpenNewTabWithAd() {
  if (!retry_opening_new_tab_for_ad_with_placement_id_) {
    return;
  }

  OpenNewTabWithAd(*retry_opening_new_tab_for_ad_with_placement_id_);

  retry_opening_new_tab_for_ad_with_placement_id_.reset();
}

void AdsServiceImpl::OpenNewTabWithAd(const std::string& placement_id) {
  if (StopNotificationAdTimeOutTimer(placement_id)) {
    VLOG(2) << "Canceled timeout for notification ad with placement id "
            << placement_id;
  }

  if (!is_bat_ads_initialized_) {
    return RetryOpeningNewTabWithAd(placement_id);
  }

  bat_ads_associated_remote_->MaybeGetNotificationAd(
      placement_id, base::BindOnce(&AdsServiceImpl::OpenNewTabWithAdCallback,
                                   weak_ptr_factory_.GetWeakPtr()));
}

void AdsServiceImpl::OpenNewTabWithAdCallback(
    brave_ads::mojom::NotificationAdInfoPtr notification_ad) {
  if (!notification_ad) {
    return VLOG(0) << "Failed to get notification ad";
  }

  OpenNewTabWithUrl(notification_ad->target_url);
}

void AdsServiceImpl::RetryOpeningNewTabWithAd(const std::string& placement_id) {
  VLOG(2) << "Retry opening new tab for ad with placement id " << placement_id;
  retry_opening_new_tab_for_ad_with_placement_id_ = placement_id;
}

void AdsServiceImpl::OpenNewTabWithUrl(const GURL& url) {
  if (is_shutting_down_) {
    return;
  }

  if (!url.is_valid()) {
    VLOG(0) << "Failed to open new tab due to invalid URL: " << url;
    return;
  }

  delegate_->OpenNewTabWithUrl(url);
}

void AdsServiceImpl::ShowScheduledCaptchaCallback(
    const std::string& payment_id,
    const std::string& captcha_id) {
  delegate_->ShowScheduledCaptcha(payment_id, captcha_id);
}

void AdsServiceImpl::SnoozeScheduledCaptchaCallback() {
  delegate_->SnoozeScheduledCaptcha();
}

void AdsServiceImpl::ShutdownAds(ResultCallback callback) {
  if (!bat_ads_associated_remote_) {
    return std::move(callback).Run(/*success=*/true);
  }

  // Use `weak_ptr_factory_` because `bat_ads_service_weak_ptr_factory_` is
  // invalidated to cancel pending startups; this callback must always fire.
  bat_ads_associated_remote_->Shutdown(
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(
          base::BindOnce(&AdsServiceImpl::ShutdownAdsCallback,
                         weak_ptr_factory_.GetWeakPtr(), std::move(callback)),
          /*success=*/false));
}

void AdsServiceImpl::ShutdownAdsCallback(ResultCallback callback,
                                         bool success) {
  ShutdownAdsService();

  std::move(callback).Run(success);
}

void AdsServiceImpl::ShutdownAdsService() {
  TRACE_EVENT("brave.ads", "AdsServiceImpl::ShutdownAdsService");
  if (is_bat_ads_initialized_) {
    VLOG(2) << "Shutting down Bat Ads Service";
  }

  // Invalidate weak pointers before resetting mojo endpoints so no in-flight
  // callback fires against a partially torn-down service.
  bat_ads_service_weak_ptr_factory_.InvalidateWeakPtrs();

  // Supersedes any `Launch` whose delayed bind is still pending on its own
  // dedicated thread, so it either drops its receiver or closes the service
  // it already bound, instead of leaving a stale service running after this
  // shutdown.
  bat_ads_service_factory_->Invalidate();

  bat_ads_client_notifier_remote_.reset();
  bat_ads_client_notifier_pending_receiver_.reset();
  bat_ads_associated_remote_.reset();
  bat_ads_client_associated_receiver_.reset();
  bat_ads_service_remote_.reset();

  if (http_client_) {
    http_client_->CancelRequests();
  }

  idle_state_timer_.Stop();

  notification_timeout_timers_.StopAll();

  reminder_manager_.Shutdown();

  resource_component_observation_.Reset();

  sponsored_content_service_observation_.Reset();

  host_content_settings_map_observation_.Reset();

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  rewards_service_observation_.Reset();
#endif

  application_state_monitor_observation_.Reset();

  app_terminating_subscription_ = {};

  CloseAllNotificationAds();

  CloseAdaptiveCaptcha();

  if (is_bat_ads_initialized_) {
    VLOG(2) << "Shutdown Bat Ads Service";

    NotifyDidShutdownAdsService();
  }

  is_bat_ads_initialized_ = false;
}

void AdsServiceImpl::AddBatAdsObserver(
    mojo::PendingRemote<bat_ads::mojom::BatAdsObserver>
        bat_ads_observer_pending_remote) {
  CHECK(bat_ads_observer_pending_remote.is_valid());

  if (bat_ads_associated_remote_.is_bound()) {
    bat_ads_associated_remote_->AddBatAdsObserver(
        std::move(bat_ads_observer_pending_remote));
  }
}

bool AdsServiceImpl::IsBrowserUpgradeRequiredToServeAds() const {
  return browser_upgrade_required_to_serve_ads_;
}

int64_t AdsServiceImpl::GetMaximumNotificationAdsPerHour() const {
  int64_t ads_per_hour =
      prefs_->GetInt64(prefs::kMaximumNotificationAdsPerHour);
  if (ads_per_hour == -1) {
    ads_per_hour = kDefaultNotificationAdsPerHour.Get();
  }

  return ads_per_hour;
}

void AdsServiceImpl::OnNotificationAdShown(const std::string& placement_id) {
  if (reminder_manager_.IsShowingReminder(placement_id)) {
    return;
  }

  if (bat_ads_associated_remote_.is_bound()) {
    bat_ads_associated_remote_->TriggerNotificationAdEvent(
        placement_id, mojom::NotificationAdEventType::kViewedImpression,
        /*intentional*/ base::DoNothing());
  }
}

void AdsServiceImpl::OnNotificationAdClosed(const std::string& placement_id,
                                            bool by_user) {
  if (StopNotificationAdTimeOutTimer(placement_id)) {
    VLOG(2) << "Canceled timeout for notification ad with placement id "
            << placement_id;
  }

  if (reminder_manager_.MaybeHandleClosed(placement_id)) {
    return;
  }

  if (bat_ads_associated_remote_.is_bound()) {
    bat_ads_associated_remote_->TriggerNotificationAdEvent(
        placement_id,
        by_user ? mojom::NotificationAdEventType::kDismissed
                : mojom::NotificationAdEventType::kTimedOut,
        /*intentional*/ base::DoNothing());
  }
}

void AdsServiceImpl::OnNotificationAdClicked(const std::string& placement_id) {
  if (reminder_manager_.MaybeHandleClicked(placement_id)) {
    return;
  }

  if (!bat_ads_associated_remote_.is_bound()) {
    return;
  }

  OpenNewTabWithAd(placement_id);

  bat_ads_associated_remote_->TriggerNotificationAdEvent(
      placement_id, mojom::NotificationAdEventType::kClicked,
      /*intentional*/ base::DoNothing());
}

void AdsServiceImpl::ClearData(ResultCallback callback) {
  UMA_HISTOGRAM_BOOLEAN(kClearDataHistogramName, true);
  ShutdownAds(base::BindOnce(
      &AdsServiceImpl::ClearAllPrefsAndAdsServiceDataAndMaybeRestart,
      weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void AdsServiceImpl::GetInternals(GetInternalsCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*internals=*/std::nullopt);
  }

  bat_ads_associated_remote_->GetInternals(
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*internals=*/std::nullopt));
}

void AdsServiceImpl::GetDiagnostics(GetDiagnosticsCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*diagnostics*/ std::nullopt);
  }

  bat_ads_associated_remote_->GetDiagnostics(
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(
          std::move(callback),
          /*diagnostics=*/std::nullopt));
}

void AdsServiceImpl::EvaluateConditionMatcher(
    const std::string& pref_path,
    const std::string& condition,
    std::optional<std::string> test_value,
    EvaluateConditionMatcherCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*current_value=*/"Unknown",
                                   /*matches=*/"N/A");
  }

  bat_ads_associated_remote_->EvaluateConditionMatcher(
      pref_path, condition, std::move(test_value),
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(
          base::BindOnce(
              [](EvaluateConditionMatcherCallback callback,
                 const std::string& current_value, const std::string& matches) {
                std::move(callback).Run(current_value, matches);
              },
              std::move(callback)),
          /*current_value=*/"Unknown", /*matches=*/"N/A"));
}

void AdsServiceImpl::GetStatementOfAccounts(
    GetStatementOfAccountsCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*statement*/ nullptr);
  }

  bat_ads_associated_remote_->GetStatementOfAccounts(
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*statement*/ nullptr));
}

void AdsServiceImpl::ParseAndSaveNewTabPageAds(base::DictValue dict,
                                               ResultCallback callback) {
  // Neither the service not being bound nor it shutting down before a reply
  // arrives is a failure, so report `success` as `true` in both cases.
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success=*/true);
  }

  bat_ads_associated_remote_->ParseAndSaveNewTabPageAds(
      std::move(dict), mojo::WrapCallbackWithDefaultInvokeIfNotRun(
                           std::move(callback), /*success=*/true));
}

void AdsServiceImpl::MaybeServeNewTabPageAd(
    MaybeServeMojomNewTabPageAdCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*ad=*/nullptr);
  }

  bat_ads_associated_remote_->MaybeServeNewTabPageAd(
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*ad=*/nullptr));
}

void AdsServiceImpl::TriggerNewTabPageAdEvent(
    const std::string& placement_id,
    const std::string& creative_instance_id,
    mojom::NewTabPageAdMetricType mojom_ad_metric_type,
    mojom::NewTabPageAdEventType mojom_ad_event_type,
    ResultCallback callback) {
  CHECK(mojom::IsKnownEnumValue(mojom_ad_event_type));

  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->TriggerNewTabPageAdEvent(
      placement_id, creative_instance_id, mojom_ad_metric_type,
      mojom_ad_event_type,
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success=*/false));
}

void AdsServiceImpl::MaybeGetSearchResultAd(
    const std::string& placement_id,
    MaybeGetSearchResultAdCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*mojom_creative_ad*/ {});
  }

  bat_ads_associated_remote_->MaybeGetSearchResultAd(
      placement_id, mojo::WrapCallbackWithDefaultInvokeIfNotRun(
                        std::move(callback), nullptr));
}

void AdsServiceImpl::TriggerSearchResultAdEvent(
    mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
    mojom::SearchResultAdEventType mojom_ad_event_type,
    ResultCallback callback) {
  CHECK(mojom::IsKnownEnumValue(mojom_ad_event_type));

  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success=*/false);
  }

  bat_ads_associated_remote_->TriggerSearchResultAdEvent(
      std::move(mojom_creative_ad), mojom_ad_event_type,
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success=*/false));
}

void AdsServiceImpl::MaybeGetOrderPatterns(
    int32_t tab_id,
    const GURL& url,
    std::optional<std::string> detected_language,
    MaybeGetOrderPatternsCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*mojom_order_patterns=*/{});
  }

  bat_ads_associated_remote_->MaybeGetOrderPatterns(
      tab_id, url, detected_language,
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  nullptr));
}

void AdsServiceImpl::ReExtractOrderForTab(int32_t tab_id) {
  delegate_->ReExtractOrderForTab(tab_id);
}

void AdsServiceImpl::PurgeOrphanedAdEventsForType(mojom::AdType mojom_ad_type,
                                                  ResultCallback callback) {
  CHECK(mojom::IsKnownEnumValue(mojom_ad_type));

  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->PurgeOrphanedAdEventsForType(
      mojom_ad_type, mojo::WrapCallbackWithDefaultInvokeIfNotRun(
                         std::move(callback), /*success=*/false));
}

void AdsServiceImpl::GetAdHistory(base::Time from_time,
                                  base::Time to_time,
                                  GetAdHistoryForUICallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*ad_history*/ std::nullopt);
  }

  bat_ads_associated_remote_->GetAdHistory(
      from_time, to_time,
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*ad_history*/ std::nullopt));
}

void AdsServiceImpl::ToggleLikeAd(mojom::ReactionInfoPtr mojom_reaction,
                                  ResultCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->ToggleLikeAd(
      std::move(mojom_reaction),
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success*/ false));
}

void AdsServiceImpl::ToggleDislikeAd(mojom::ReactionInfoPtr mojom_reaction,
                                     ResultCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->ToggleDislikeAd(
      std::move(mojom_reaction),
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success*/ false));
}

void AdsServiceImpl::ToggleLikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                       ResultCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->ToggleLikeSegment(
      std::move(mojom_reaction),
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success*/ false));
}

void AdsServiceImpl::ToggleDislikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                          ResultCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->ToggleDislikeSegment(
      std::move(mojom_reaction),
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success*/ false));
}

void AdsServiceImpl::ToggleSaveAd(mojom::ReactionInfoPtr mojom_reaction,
                                  ResultCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->ToggleSaveAd(
      std::move(mojom_reaction),
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success*/ false));
}

void AdsServiceImpl::ToggleMarkAdAsInappropriate(
    mojom::ReactionInfoPtr mojom_reaction,
    ResultCallback callback) {
  if (!bat_ads_associated_remote_.is_bound()) {
    return std::move(callback).Run(/*success*/ false);
  }

  bat_ads_associated_remote_->ToggleMarkAdAsInappropriate(
      std::move(mojom_reaction),
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                  /*success*/ false));
}

void AdsServiceImpl::NotifyTabTextContentDidChange(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    const std::string& text) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyTabTextContentDidChange(
        tab_id, redirect_chain, text);
  }
}

void AdsServiceImpl::NotifyTabDidStartPlayingMedia(int32_t tab_id) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyTabDidStartPlayingMedia(tab_id);
  }
}

void AdsServiceImpl::NotifyTabDidStopPlayingMedia(int32_t tab_id) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyTabDidStopPlayingMedia(tab_id);
  }
}

void AdsServiceImpl::NotifyTabDidChange(int32_t tab_id,
                                        const std::vector<GURL>& redirect_chain,
                                        bool is_new_navigation,
                                        bool is_restoring,
                                        bool is_visible) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyTabDidChange(
        tab_id, redirect_chain, is_new_navigation, is_restoring, is_visible);
  }
}

void AdsServiceImpl::NotifyTabDidLoad(int32_t tab_id, int http_status_code) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyTabDidLoad(tab_id, http_status_code);
  }
}

void AdsServiceImpl::NotifyTabDidFailToLoad(int32_t tab_id) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyTabDidFailToLoad(tab_id);
  }
}

void AdsServiceImpl::NotifyDidCloseTab(int32_t tab_id) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyDidCloseTab(tab_id);
  }
}

void AdsServiceImpl::NotifyOrderExtractionHasResolved(
    int32_t tab_id,
    const GURL& extracted_for_url,
    std::vector<std::string> id_extraction_campaign_ids,
    std::vector<std::string> value_extraction_campaign_ids,
    bool id_requested,
    std::optional<std::string> id,
    bool value_requested,
    std::optional<std::string> value,
    std::optional<std::string> currency) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyOrderExtractionHasResolved(
        tab_id, extracted_for_url, id_extraction_campaign_ids,
        value_extraction_campaign_ids, id_requested, id, value_requested, value,
        currency);
  }
}

void AdsServiceImpl::NotifyOrderExtractionWillNotResolve(int32_t tab_id) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyOrderExtractionWillNotResolve(
        tab_id);
  }
}

void AdsServiceImpl::NotifyUserGestureEventTriggered(int32_t page_transition) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyUserGestureEventTriggered(
        page_transition);
  }
}

void AdsServiceImpl::NotifyBrowserDidBecomeActive() {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyBrowserDidBecomeActive();
  }
}

void AdsServiceImpl::NotifyBrowserDidResignActive() {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyBrowserDidResignActive();
  }
}

void AdsServiceImpl::NotifyDidSolveAdaptiveCaptcha() {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyDidSolveAdaptiveCaptcha();
  }
}

void AdsServiceImpl::IsNetworkConnectionAvailable(
    IsNetworkConnectionAvailableCallback callback) {
  std::move(callback).Run(!net::NetworkChangeNotifier::IsOffline());
}

void AdsServiceImpl::IsBrowserActive(IsBrowserActiveCallback callback) {
  std::move(callback).Run(application_state_monitor_->IsBrowserActive());
}

void AdsServiceImpl::IsBrowserInFullScreenMode(
    IsBrowserInFullScreenModeCallback callback) {
  std::move(callback).Run(delegate_->IsFullScreenMode());
}

void AdsServiceImpl::CanShowNotificationAds(
    CanShowNotificationAdsCallback callback) {
  std::move(callback).Run(CheckIfCanShowNotificationAds());
}

void AdsServiceImpl::CanShowNotificationAdsWhileBrowserIsBackgrounded(
    CanShowNotificationAdsWhileBrowserIsBackgroundedCallback callback) {
  std::move(callback).Run(
      delegate_->CanShowSystemNotificationsWhileBrowserIsBackgrounded());
}

void AdsServiceImpl::ShowNotificationAd(
    brave_ads::mojom::NotificationAdInfoPtr notification_ad) {
  CHECK(notification_ad);

  std::u16string title;
  if (base::IsStringUTF8(notification_ad->title)) {
    title = base::UTF8ToUTF16(notification_ad->title);
  }

  std::u16string body;
  if (base::IsStringUTF8(notification_ad->body)) {
    body = base::UTF8ToUTF16(notification_ad->body);
  }

  delegate_->ShowNotificationAd(notification_ad->placement_id, title, body);

  StartNotificationAdTimeOutTimer(notification_ad->placement_id);
}

void AdsServiceImpl::CloseNotificationAd(const std::string& placement_id) {
  StopNotificationAdTimeOutTimer(placement_id);

  delegate_->CloseNotificationAd(placement_id);
}

void AdsServiceImpl::GetSiteHistory(int max_count,
                                    int recent_day_range,
                                    GetSiteHistoryCallback callback) {
  const std::u16string search_text;
  history::QueryOptions options;
  options.SetRecentDayRange(recent_day_range);
  options.max_count = max_count;
  options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
  history_service_->QueryHistory(
      search_text, options,
      base::BindOnce(
          [](GetSiteHistoryCallback callback, history::QueryResults results) {
            SiteHistoryList site_history;
            for (const auto& result : results) {
              site_history.push_back(result.url().GetWithEmptyPath());
            }

            std::ranges::sort(site_history);
            auto to_remove = std::ranges::unique(site_history);
            site_history.erase(to_remove.begin(), to_remove.end());
            std::move(callback).Run(site_history);
          },
          std::move(callback)),
      &history_service_task_tracker_);
}

void AdsServiceImpl::UrlRequest(mojom::UrlRequestInfoPtr url_request,
                                UrlRequestCallback callback) {
  if (http_client_) {
    http_client_->SendRequest(std::move(url_request), std::move(callback));
  }
}

void AdsServiceImpl::Save(const std::string& name,
                          const std::string& value,
                          ResultCallback callback) {
  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&WriteOnFileTaskRunner,
                     ads_service_path_.AppendASCII(name), value),
      std::move(callback));
}

void AdsServiceImpl::Remove(const std::string& name, ResultCallback callback) {
  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&base::DeleteFile, ads_service_path_.AppendASCII(name)),
      std::move(callback));
}

void AdsServiceImpl::Load(const std::string& name, LoadCallback callback) {
  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&LoadOnFileTaskRunner,
                     ads_service_path_.AppendASCII(name)),
      std::move(callback));
}

void AdsServiceImpl::LoadResourceComponent(
    const std::string& id,
    int version,
    LoadResourceComponentCallback callback) {
  std::optional<base::FilePath> file_path =
      resource_component_->MaybeGetPath(id, version);
  if (!file_path) {
    return std::move(callback).Run(/*file=*/{},
                                   /*exists=*/false);
  }

  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](const base::FilePath& path,
             scoped_refptr<base::SequencedTaskRunner> file_task_runner) {
            std::unique_ptr<base::File, base::OnTaskRunnerDeleter> file(
                new base::File(path, base::File::Flags::FLAG_OPEN |
                                         base::File::Flags::FLAG_READ),
                base::OnTaskRunnerDeleter(std::move(file_task_runner)));
            return file;
          },
          std::move(*file_path), file_task_runner_),
      base::BindOnce(
          [](LoadResourceComponentCallback callback,
             std::unique_ptr<base::File, base::OnTaskRunnerDeleter> file) {
            CHECK(file);
            std::move(callback).Run(std::move(*file),
                                    /*exists=*/true);
          },
          std::move(callback)));
}

void AdsServiceImpl::ShowScheduledCaptcha(const std::string& payment_id,
                                          const std::string& captcha_id) {
#if BUILDFLAG(IS_ANDROID)
  ShowScheduledCaptchaCallback(payment_id, captcha_id);
#else   // BUILDFLAG(IS_ANDROID)
  if (prefs_->GetBoolean(
          brave_adaptive_captcha::prefs::kScheduledCaptchaPaused)) {
    return VLOG(1) << "Ads paused; support intervention required";
  }

  CHECK(ads_tooltips_delegate_);

  ads_tooltips_delegate_->ShowCaptchaTooltip(
      payment_id, captcha_id, /*include_cancel_button=*/true,
      base::BindOnce(&AdsServiceImpl::ShowScheduledCaptchaCallback,
                     weak_ptr_factory_.GetWeakPtr()),
      base::BindOnce(&AdsServiceImpl::SnoozeScheduledCaptchaCallback,
                     weak_ptr_factory_.GetWeakPtr()));
#endif  // !BUILDFLAG(IS_ANDROID)
}

void AdsServiceImpl::FindProfilePref(const std::string& path,
                                     FindProfilePrefCallback callback) {
  std::move(callback).Run(prefs_->FindPreference(path) != nullptr);
}

void AdsServiceImpl::GetProfilePref(const std::string& path,
                                    GetProfilePrefCallback callback) {
  std::move(callback).Run(prefs_->GetValue(path).Clone());
}

void AdsServiceImpl::SetProfilePref(const std::string& path,
                                    base::Value value) {
  prefs_->Set(path, std::move(value));
  NotifyPrefChanged(path);
}

void AdsServiceImpl::ClearProfilePref(const std::string& path) {
  prefs_->ClearPref(path);
  NotifyPrefChanged(path);
}

void AdsServiceImpl::HasProfilePrefPath(const std::string& path,
                                        HasProfilePrefPathCallback callback) {
  std::move(callback).Run(prefs_->HasPrefPath(path));
}

void AdsServiceImpl::FindLocalStatePref(const std::string& path,
                                        FindLocalStatePrefCallback callback) {
  std::move(callback).Run(local_state_->FindPreference(path) != nullptr);
}

void AdsServiceImpl::GetLocalStatePref(const std::string& path,
                                       GetLocalStatePrefCallback callback) {
  std::move(callback).Run(local_state_->GetValue(path).Clone());
}

void AdsServiceImpl::SetLocalStatePref(const std::string& path,
                                       base::Value value) {
  local_state_->Set(path, std::move(value));
  NotifyPrefChanged(path);
}

void AdsServiceImpl::ClearLocalStatePref(const std::string& path) {
  local_state_->ClearPref(path);
  NotifyPrefChanged(path);
}

void AdsServiceImpl::HasLocalStatePrefPath(
    const std::string& path,
    HasLocalStatePrefPathCallback callback) {
  std::move(callback).Run(local_state_->HasPrefPath(path));
}

void AdsServiceImpl::GetVirtualPrefs(GetVirtualPrefsCallback callback) {
  std::move(callback).Run(virtual_pref_provider_->GetPrefs());
}

void AdsServiceImpl::Log(const std::string& file,
                         int32_t line,
                         int32_t verbose_level,
                         const std::string& message) {
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  if (rewards_service_) {
    rewards_service_->WriteDiagnosticLog(file, line, verbose_level, message);
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

  const int vlog_level =
      ::logging::GetVlogLevelHelper(file.c_str(), file.length());
  if (verbose_level <= vlog_level) {
    ::logging::LogMessage(file.c_str(), line, -verbose_level).stream()
        << message;
  }
}

void AdsServiceImpl::OnBrowserUpgradeRequiredToServeAds() {
  browser_upgrade_required_to_serve_ads_ = true;
}

void AdsServiceImpl::OnRemindUser(mojom::ReminderType mojom_reminder_type) {
  ShowReminder(mojom_reminder_type);
}

void AdsServiceImpl::OnBrowserDidBecomeActive() {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyBrowserDidEnterForeground();
#if BUILDFLAG(IS_ANDROID)
    bat_ads_client_notifier_remote_->NotifyBrowserDidBecomeActive();
#endif  // BUILDFLAG(IS_ANDROID)
  }
}

void AdsServiceImpl::OnBrowserDidResignActive() {
  if (bat_ads_client_notifier_remote_.is_bound()) {
#if BUILDFLAG(IS_ANDROID)
    bat_ads_client_notifier_remote_->NotifyBrowserDidResignActive();
#endif  // BUILDFLAG(IS_ANDROID)
    bat_ads_client_notifier_remote_->NotifyBrowserDidEnterBackground();
  }
}

void AdsServiceImpl::OnBrowserWillShutdown() {
  // Runs before `ShutdownAdsService()`'s call, closing the ad as soon as
  // quitting starts instead of leaving it clickable until profile teardown.
  CloseAllNotificationAds();
}

void AdsServiceImpl::OnResourceComponentDidChange(
    const std::string& manifest_version,
    const std::string& id) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyResourceComponentDidChange(
        manifest_version, id);
  }
}

void AdsServiceImpl::OnDidUnregisterResourceComponent(const std::string& id) {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_->NotifyDidUnregisterResourceComponent(id);
  }
}

void AdsServiceImpl::OnSponsoredConversionConfigContentDidUpdate(
    const base::FilePath& /*installed_dir*/,
    base::optional_ref<const base::DictValue> dict) {
  if (!bat_ads_client_notifier_remote_.is_bound()) {
    return;
  }

  bat_ads_client_notifier_remote_->NotifySponsoredContentComponentDidChange(
      dict ? std::make_optional(dict->Clone()) : std::nullopt);
}

void AdsServiceImpl::OnSponsoredContentComponentDidUnregister() {
  if (bat_ads_client_notifier_remote_.is_bound()) {
    bat_ads_client_notifier_remote_
        ->NotifyDidUnregisterSponsoredContentComponent();
  }
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
void AdsServiceImpl::OnRewardsWalletCreated() {
  GetRewardsWallet();
}

void AdsServiceImpl::OnExternalWalletConnected() {
  ShutdownAds(base::BindOnce(
      &AdsServiceImpl::ClearDataPrefsAndAdsServiceDataAndMaybeRestart,
      weak_ptr_factory_.GetWeakPtr(),
      base::IgnoreArgs<bool>(base::BindOnce(
          &AdsServiceImpl::ShowReminder, weak_ptr_factory_.GetWeakPtr(),
          mojom::ReminderType::kExternalWalletConnected))));
}

void AdsServiceImpl::OnCompleteReset(bool success) {
  if (success) {
    ShutdownAds(base::BindOnce(
        &AdsServiceImpl::ClearAllPrefsAndAdsServiceDataAndMaybeRestart,
        weak_ptr_factory_.GetWeakPtr(), /*intentional*/ base::DoNothing()));
  }
}
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

void AdsServiceImpl::OnContentSettingChanged(
    const ContentSettingsPattern& /*primary_pattern*/,
    const ContentSettingsPattern& /*secondary_pattern*/,
    ContentSettingsTypeSet content_type_set) {
  if (content_type_set.Contains(ContentSettingsType::JAVASCRIPT)) {
    SetContentSettings();
  }
}

}  // namespace brave_ads
