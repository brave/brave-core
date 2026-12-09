/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_BROWSER_ADS_SERVICE_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_BROWSER_ADS_SERVICE_IMPL_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/types/optional_ref.h"
#include "base/values.h"
#include "brave/components/brave_adaptive_captcha/brave_adaptive_captcha_service.h"
#include "brave/components/brave_ads/browser/application_state/application_state_monitor.h"
#include "brave/components/brave_ads/browser/application_state/application_state_observer.h"
#include "brave/components/brave_ads/browser/application_state/shutdown_monitor.h"
#include "brave/components/brave_ads/browser/component_updater/resource_component.h"
#include "brave/components/brave_ads/browser/component_updater/resource_component_observer.h"
#include "brave/components/brave_ads/browser/notification/notification_timeout_timers.h"
#include "brave/components/brave_ads/browser/reminder/reminder_manager.h"
#include "brave/components/brave_ads/core/browser/network/http_client.h"
#include "brave/components/brave_ads/core/browser/service/ads_service.h"
#include "brave/components/brave_ads/core/browser/service/ads_service_callback.h"
#include "brave/components/brave_ads/core/browser/virtual_pref/virtual_pref_provider.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/ads_callback.h"
#include "brave/components/brave_ads/core/public/ads_client/ads_client_callback.h"
#include "brave/components/brave_rewards/content/rewards_service_observer.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/mojom/rewards.mojom-forward.h"
#include "brave/components/services/bat_ads/public/interfaces/bat_ads.mojom.h"
#include "brave/components/sponsored_content/sponsored_content_service.h"
#include "brave/components/sponsored_content/sponsored_content_service_observer.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/history/core/browser/history_service.h"
#include "components/prefs/pref_change_registrar.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/base/idle/idle.h"

namespace brave_rewards {
class RewardsService;
}  // namespace brave_rewards
namespace history {
class HistoryService;
}  // namespace history

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_rewards/content/rewards_service.h"
#endif

class GURL;
class HostContentSettingsMap;
class PrefService;

namespace base {
class SequencedTaskRunner;
}  // namespace base

namespace brave_policy {
class PolicyInitializationWaiter;
}  // namespace brave_policy

namespace brave_ads {

class AdsTooltipsDelegate;
class BatAdsServiceFactory;
class BraveAdsAdsServiceImplTest;
class DeviceId;
class ResourceComponent;
class ApplicationStateMonitor;
class HttpClient;

class AdsServiceImpl
    : public AdsService,
      public bat_ads::mojom::BatAdsClient,
      public bat_ads::mojom::BatAdsObserver,
      public ApplicationStateObserver,
      public ResourceComponentObserver,
      public sponsored_content::SponsoredContentServiceObserver,
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
      public brave_rewards::RewardsServiceObserver,
#endif
      public content_settings::Observer {
 public:
  // `http_client`, `history_service`, and `host_content_settings` can be
  // `nullptr` in tests. `rewards_service` can be `nullptr` when Rewards is
  // unsupported or disabled by policy. `policy_initialization_waiter` defers
  // the initial ads-eligibility gate until the policy bundle has been merged
  // into the managed pref store.
  explicit AdsServiceImpl(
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
      HostContentSettingsMap* host_content_settings);

  AdsServiceImpl(const AdsServiceImpl&) = delete;
  AdsServiceImpl& operator=(const AdsServiceImpl&) = delete;

  ~AdsServiceImpl() override;

  // Runs the migration step for this service, registers the pref change
  // registrars, and evaluates ads-eligibility to start the `bat_ads` service.
  void Init();

  // AdsService:
  base::WeakPtr<AdsService> GetWeakPtr() override;
  bool IsIneligibleToStart() const override;
  bool IsInitialized() const override;

  // KeyedService:
  void Shutdown() override;

 private:
  friend class BraveAdsAdsServiceImplTest;

  void Migrate();

  void RegisterResourceComponents();
  void RegisterCountryResourceComponent();
  void UnregisterCountryResourceComponent();
  void RegisterLanguageResourceComponent();
  void UnregisterLanguageResourceComponent();

  bool UserHasJoinedBraveRewards() const;
  bool IsSponsoredAdsEnabled() const;
  bool IsNotificationAdsEnabled() const;

  bool CanStartBatAdsService() const;
  void MaybeStartBatAdsService();
  void GetDeviceIdAndMaybeStartBatAdsServiceCallback(std::string device_id);
  void StartBatAdsService();
  void DisconnectHandler();
  void BatAdsServiceCreatedCallback();
  void InitializeBasePathDirectoryCallback(bool success);
  void InitializeRewardsWallet();
  void InitializeRewardsWalletCallback(
      brave_rewards::mojom::RewardsWalletPtr mojom_rewards_wallet);
  void InitializeBatAds(
      brave_rewards::mojom::RewardsWalletPtr mojom_rewards_wallet);
  void InitializeBatAdsCallback(bool success);

  void NotifyAdsServiceIneligibleToStart();
  void NotifyDidInitializeAdsService();
  void NotifyDidShutdownAdsService();
  void NotifyDidClearAdsServiceData();

  void ClearDataPrefsAndAdsServiceDataAndMaybeRestart(ResultCallback callback,
                                                      bool shutdown_succeeded);
  void ClearAllPrefsAndAdsServiceDataAndMaybeRestart(ResultCallback callback,
                                                     bool shutdown_succeeded);
  void ClearAdsPrefs();
  void ClearAdsServiceDataAndMaybeRestart(ResultCallback callback);
  void ClearAdsServiceDataAndMaybeRestartCallback(ResultCallback callback,
                                                  bool success);

  void SetSysInfo();
  void SetBuildChannel();
  void SetCommandLineSwitches();
  void SetContentSettings();

  bool ShouldShowOnboardingNotification();
  void MaybeShowOnboardingNotification();

  void ShowReminder(mojom::ReminderType mojom_reminder_type);

  void CloseAdaptiveCaptcha();

  void InitializeLocalStatePrefChangeRegistrar();
  void InitializePrefChangeRegistrar();
  void InitializeBraveRewardsPrefChangeRegistrar();
  void InitializeSubdivisionTargetingPrefChangeRegistrar();
  void InitializeNewTabPageBackgroundImagePrefChangeRegistrar();
  void InitializeNotificationAdsPrefChangeRegistrar();
  void InitializeSponsoredAdsPrefChangeRegistrar();
  void OnAdsPrefChanged(const std::string& path);
  bool ShouldClearAdsData(const std::string& path) const;
  void MaybeClearAdsData(const std::string& path);
  void OnVariationsCountryPrefChanged();
  void NotifyPrefChanged(const std::string& path) const;

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  void GetRewardsWallet();
  void NotifyRewardsWalletDidUpdate(
      brave_rewards::mojom::RewardsWalletPtr mojom_rewards_wallet);
#endif

  // TODO(https://github.com/brave/brave-browser/issues/14666) Decouple idle
  // state business logic.
  void CheckIdleStateAfterDelay();
  void CheckIdleState();
  void ProcessIdleState(ui::IdleState idle_state, base::TimeDelta idle_time);

  // TODO(https://github.com/brave/brave-browser/issues/23974) Decouple
  // notification ad business logic.
  bool CheckIfCanShowNotificationAds();
  void StartNotificationAdTimeOutTimer(const std::string& placement_id);
  bool StopNotificationAdTimeOutTimer(const std::string& placement_id);
  void NotificationAdTimedOut(const std::string& placement_id);
  void CloseAllNotificationAds();
  void MaybeCloseAllNotificationAds();
  void RegisterOrUnregisterLanguageResourceComponent();
  void RegisterOrUnregisterSponsoredContentServiceObservation();

  // TODO(https://github.com/brave/brave-browser/issues/26193) Decouple open
  // new tab with ad business logic.
  void MaybeOpenNewTabWithAd();
  void OpenNewTabWithAd(const std::string& placement_id);
  void OpenNewTabWithAdCallback(
      brave_ads::mojom::NotificationAdInfoPtr notification_ad);
  void RetryOpeningNewTabWithAd(const std::string& placement_id);
  void OpenNewTabWithUrl(const GURL& url);

  void ShowScheduledCaptchaCallback(const std::string& payment_id,
                                    const std::string& captcha_id);
  void SnoozeScheduledCaptchaCallback();

  void ShutdownAds(ResultCallback callback);
  void ShutdownAdsCallback(ResultCallback callback, bool success);

  void ShutdownAdsService();

  // AdsService:
  void AddBatAdsObserver(mojo::PendingRemote<bat_ads::mojom::BatAdsObserver>
                             bat_ads_observer_pending_remote) override;

  bool IsBrowserUpgradeRequiredToServeAds() const override;

  int64_t GetMaximumNotificationAdsPerHour() const override;

  void OnNotificationAdShown(const std::string& placement_id) override;
  void OnNotificationAdClosed(const std::string& placement_id,
                              bool by_user) override;
  void OnNotificationAdClicked(const std::string& placement_id) override;

  void ClearData(ResultCallback callback) override;

  void GetInternals(GetInternalsCallback callback) override;

  void GetDiagnostics(GetDiagnosticsCallback callback) override;

  void EvaluateConditionMatcher(
      const std::string& pref_path,
      const std::string& condition,
      std::optional<std::string> test_value,
      EvaluateConditionMatcherCallback callback) override;

  void GetStatementOfAccounts(GetStatementOfAccountsCallback callback) override;

  void ParseAndSaveNewTabPageAds(base::DictValue dict,
                                 ResultCallback callback) override;
  void MaybeServeNewTabPageAd(
      MaybeServeMojomNewTabPageAdCallback callback) override;
  void TriggerNewTabPageAdEvent(
      const std::string& placement_id,
      const std::string& creative_instance_id,
      mojom::NewTabPageAdMetricType mojom_ad_metric_type,
      mojom::NewTabPageAdEventType mojom_ad_event_type,
      ResultCallback callback) override;

  void MaybeGetSearchResultAd(const std::string& placement_id,
                              MaybeGetSearchResultAdCallback callback) override;
  void TriggerSearchResultAdEvent(
      mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
      mojom::SearchResultAdEventType mojom_ad_event_type,
      ResultCallback callback) override;

  void MaybeGetOrderPatterns(int32_t tab_id,
                             const GURL& url,
                             std::optional<std::string> detected_language,
                             MaybeGetOrderPatternsCallback callback) override;

  void ReExtractOrderForTab(int32_t tab_id) override;

  void PurgeOrphanedAdEventsForType(mojom::AdType mojom_ad_type,
                                    ResultCallback callback) override;

  void GetAdHistory(base::Time from_time,
                    base::Time to_time,
                    GetAdHistoryForUICallback callback) override;

  void ToggleLikeAd(mojom::ReactionInfoPtr mojom_reaction,
                    ResultCallback callback) override;
  void ToggleDislikeAd(mojom::ReactionInfoPtr mojom_reaction,
                       ResultCallback callback) override;
  void ToggleLikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                         ResultCallback callback) override;
  void ToggleDislikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                            ResultCallback callback) override;
  void ToggleSaveAd(mojom::ReactionInfoPtr mojom_reaction,
                    ResultCallback callback) override;
  void ToggleMarkAdAsInappropriate(mojom::ReactionInfoPtr mojom_reaction,
                                   ResultCallback callback) override;

  void NotifyTabTextContentDidChange(int32_t tab_id,
                                     const std::vector<GURL>& redirect_chain,
                                     const std::string& text) override;
  void NotifyTabDidStartPlayingMedia(int32_t tab_id) override;
  void NotifyTabDidStopPlayingMedia(int32_t tab_id) override;
  void NotifyTabDidChange(int32_t tab_id,
                          const std::vector<GURL>& redirect_chain,
                          bool is_new_navigation,
                          bool is_restoring,
                          bool is_visible) override;
  void NotifyTabDidLoad(int32_t tab_id, int http_status_code) override;
  void NotifyTabDidFailToLoad(int32_t tab_id) override;
  void NotifyDidCloseTab(int32_t tab_id) override;
  void NotifyOrderExtractionHasResolved(
      int32_t tab_id,
      const GURL& extracted_for_url,
      std::vector<std::string> id_extraction_campaign_ids,
      std::vector<std::string> value_extraction_campaign_ids,
      bool id_requested,
      std::optional<std::string> id,
      bool value_requested,
      std::optional<std::string> value,
      std::optional<std::string> currency) override;
  void NotifyOrderExtractionWillNotResolve(int32_t tab_id) override;

  void NotifyUserGestureEventTriggered(int32_t page_transition) override;

  void NotifyBrowserDidBecomeActive() override;
  void NotifyBrowserDidResignActive() override;

  void NotifyDidSolveAdaptiveCaptcha() override;

  // bat_ads::mojom::BatAdsClient:
  void IsNetworkConnectionAvailable(
      IsNetworkConnectionAvailableCallback callback) override;

  void IsBrowserActive(IsBrowserActiveCallback callback) override;
  void IsBrowserInFullScreenMode(
      IsBrowserInFullScreenModeCallback callback) override;

  void CanShowNotificationAds(CanShowNotificationAdsCallback callback) override;
  void CanShowNotificationAdsWhileBrowserIsBackgrounded(
      CanShowNotificationAdsWhileBrowserIsBackgroundedCallback callback)
      override;
  void ShowNotificationAd(
      brave_ads::mojom::NotificationAdInfoPtr notification_ad) override;
  void CloseNotificationAd(const std::string& placement_id) override;

  void GetSiteHistory(int max_count,
                      int recent_day_range,
                      GetSiteHistoryCallback callback) override;

  // TODO(https://github.com/brave/brave-browser/issues/14676) Decouple URL
  // request business logic.
  void UrlRequest(mojom::UrlRequestInfoPtr mojom_url_request,
                  UrlRequestCallback callback) override;

  // TODO(https://github.com/brave/brave-browser/issues/26194) Decouple
  // load/save file business logic.
  void Save(const std::string& name,
            const std::string& value,
            ResultCallback callback) override;
  void Remove(const std::string& name, ResultCallback callback) override;
  void Load(const std::string& name, LoadCallback callback) override;

  // TODO(https://github.com/brave/brave-browser/issues/26195) Decouple load
  // resources business logic.
  void LoadResourceComponent(const std::string& id,
                             int version,
                             LoadResourceComponentCallback callback) override;

  void ShowScheduledCaptcha(const std::string& payment_id,
                            const std::string& captcha_id) override;

  void FindProfilePref(const std::string& path,
                       FindProfilePrefCallback callback) override;
  void GetProfilePref(const std::string& path,
                      GetProfilePrefCallback callback) override;
  void SetProfilePref(const std::string& path, base::Value value) override;
  void ClearProfilePref(const std::string& path) override;
  void HasProfilePrefPath(const std::string& path,
                          HasProfilePrefPathCallback callback) override;

  void FindLocalStatePref(const std::string& path,
                          FindLocalStatePrefCallback callback) override;
  void GetLocalStatePref(const std::string& path,
                         GetLocalStatePrefCallback callback) override;
  void SetLocalStatePref(const std::string& path, base::Value value) override;
  void ClearLocalStatePref(const std::string& path) override;
  void HasLocalStatePrefPath(const std::string& path,
                             HasLocalStatePrefPathCallback callback) override;

  void GetVirtualPrefs(GetVirtualPrefsCallback callback) override;

  void Log(const std::string& file,
           int32_t line,
           int32_t verbose_level,
           const std::string& message) override;

  // bat_ads::mojom::BatAdsObserver:
  void OnAdRewardsDidChange() override {}
  void OnBrowserUpgradeRequiredToServeAds() override;
  void OnIneligibleWalletToServeAds() override {}
  void OnRemindUser(mojom::ReminderType mojom_reminder_type) override;

  // ApplicationStateObserver:
  void OnBrowserDidBecomeActive() override;
  void OnBrowserDidResignActive() override;

  // ShutdownMonitor:
  void OnBrowserWillShutdown();

  // ResourceComponentObserver:
  void OnResourceComponentDidChange(const std::string& manifest_version,
                                    const std::string& id) override;
  void OnDidUnregisterResourceComponent(const std::string& id) override;

  // SponsoredContentServiceObserver:
  void OnSponsoredConversionConfigContentDidUpdate(
      const base::FilePath& installed_dir,
      base::optional_ref<const base::DictValue> dict) override;
  void OnSponsoredContentComponentDidUnregister() override;

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  // RewardsServiceObserver:
  void OnRewardsWalletCreated() override;
  void OnExternalWalletConnected() override;
  void OnCompleteReset(bool success) override;
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  bool is_ineligible_to_start_ = false;

  bool is_bat_ads_initialized_ = false;

  bool is_shutting_down_ = false;

  bool browser_upgrade_required_to_serve_ads_ = false;

  PrefChangeRegistrar pref_change_registrar_;

  PrefChangeRegistrar local_state_pref_change_registrar_;

  mojom::SysInfo sys_info_;

  std::optional<std::string> cached_device_id_;

  base::RepeatingTimer idle_state_timer_;
  ui::IdleState last_idle_state_ = ui::IdleState::IDLE_STATE_ACTIVE;
  base::TimeDelta last_idle_time_;

  NotificationTimeoutTimers notification_timeout_timers_;

  std::optional<std::string> retry_opening_new_tab_for_ad_with_placement_id_;

  base::CancelableTaskTracker history_service_task_tracker_;

  const raw_ref<PrefService> prefs_;

  const raw_ref<PrefService> local_state_;

  const std::unique_ptr<VirtualPrefProvider> virtual_pref_provider_;

  const std::unique_ptr<HttpClient> http_client_;

  const std::string channel_name_;

  const raw_ref<ResourceComponent> resource_component_;
  base::ScopedObservation<ResourceComponent, ResourceComponentObserver>
      resource_component_observation_{this};

  const raw_ref<sponsored_content::SponsoredContentService>
      sponsored_content_service_;
  base::ScopedObservation<sponsored_content::SponsoredContentService,
                          sponsored_content::SponsoredContentServiceObserver>
      sponsored_content_service_observation_{this};

  const raw_ptr<history::HistoryService> history_service_;  // Not owned.

  const raw_ptr<HostContentSettingsMap>
      host_content_settings_map_;  // Not owned.
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      host_content_settings_map_observation_{this};

  const std::unique_ptr<AdsTooltipsDelegate> ads_tooltips_delegate_;

  const std::unique_ptr<DeviceId> device_id_;

  const std::unique_ptr<BatAdsServiceFactory> bat_ads_service_factory_;

  const scoped_refptr<base::SequencedTaskRunner> file_task_runner_;

  const base::FilePath ads_service_path_;

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  const raw_ptr<brave_rewards::RewardsService> rewards_service_;  // Not owned.
  base::ScopedObservation<brave_rewards::RewardsService,
                          brave_rewards::RewardsServiceObserver>
      rewards_service_observation_{this};
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

  std::unique_ptr<ApplicationStateMonitor> application_state_monitor_;
  base::ScopedObservation<ApplicationStateMonitor, ApplicationStateObserver>
      application_state_monitor_observation_{this};

  std::unique_ptr<ShutdownMonitor> shutdown_monitor_;
  base::CallbackListSubscription app_terminating_subscription_;

  ReminderManager reminder_manager_;

  // Reset eagerly in Shutdown() so the observer is detached from
  // PolicyService before the destructor runs.
  std::unique_ptr<brave_policy::PolicyInitializationWaiter>
      policy_initialization_waiter_;

  mojo::Receiver<bat_ads::mojom::BatAdsObserver> bat_ads_observer_receiver_{
      this};
  mojo::Remote<bat_ads::mojom::BatAdsService> bat_ads_service_remote_;
  mojo::AssociatedReceiver<bat_ads::mojom::BatAdsClient>
      bat_ads_client_associated_receiver_;
  mojo::AssociatedRemote<bat_ads::mojom::BatAds> bat_ads_associated_remote_;
  mojo::Remote<bat_ads::mojom::BatAdsClientNotifier>
      bat_ads_client_notifier_remote_;
  mojo::PendingReceiver<bat_ads::mojom::BatAdsClientNotifier>
      bat_ads_client_notifier_pending_receiver_;

  // Invalidated in `ShutdownAdsService` to no-op pending initialization
  // callbacks, aborting any startup that was mid-sequence on stop.
  base::WeakPtrFactory<AdsServiceImpl> bat_ads_service_weak_ptr_factory_{this};

  // Only invalidated on destruction; used for callbacks that must always
  // fire regardless of service state, such as shutdown and disconnect handling.
  base::WeakPtrFactory<AdsServiceImpl> weak_ptr_factory_{this};
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_BROWSER_ADS_SERVICE_IMPL_H_
