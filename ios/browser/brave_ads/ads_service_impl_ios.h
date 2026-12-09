/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_IOS_BROWSER_BRAVE_ADS_ADS_SERVICE_IMPL_IOS_H_
#define BRAVE_IOS_BROWSER_BRAVE_ADS_ADS_SERVICE_IMPL_IOS_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "brave/components/brave_ads/core/browser/service/ads_service.h"
#include "brave/components/brave_ads/core/browser/service/ads_service_callback.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/ads_callback.h"
#include "brave/components/brave_ads/core/public/ads_client/ads_client_notifier.h"
#include "brave/components/brave_ads/core/public/common/functional/once_closure_task_queue.h"
#include "components/prefs/pref_change_registrar.h"

class PrefService;

namespace base {
class SequencedTaskRunner;
}  // namespace base

namespace brave_ads {

class Ads;
class AdsClient;
class AdsFactory;

class AdsServiceImplIOS : public AdsService {
 public:
  AdsServiceImplIOS(PrefService& prefs,
                    std::unique_ptr<AdsFactory> ads_factory);

  AdsServiceImplIOS(const AdsServiceImplIOS&) = delete;
  AdsServiceImplIOS& operator=(const AdsServiceImplIOS&) = delete;

  ~AdsServiceImplIOS() override;

  AdsClientNotifier* GetAdsClientNotifier();

  void InitializeAds(const std::string& storage_path,
                     std::unique_ptr<AdsClient> ads_client,
                     mojom::SysInfoPtr mojom_sys_info,
                     mojom::BuildChannelInfoPtr mojom_build_channel,
                     mojom::WalletInfoPtr mojom_wallet,
                     ResultCallback callback);
  void ShutdownAds(ResultCallback callback);

  void MaybeGetNotificationAd(const std::string& placement_id,
                              MaybeGetNotificationAdCallback callback);
  void TriggerNotificationAdEvent(
      const std::string& placement_id,
      mojom::NotificationAdEventType mojom_ad_event_type,
      ResultCallback callback);

  void NotifyDidInitializeAdsService() const;
  void NotifyDidShutdownAdsService() const;
  void NotifyDidClearAdsServiceData() const;

  bool IsNetworkConnectionAvailable() const;

  // AdsService:
  base::WeakPtr<AdsService> GetWeakPtr() override;
  bool IsIneligibleToStart() const override;
  bool IsInitialized() const override;

  bool IsBrowserUpgradeRequiredToServeAds() const override;

  int64_t GetMaximumNotificationAdsPerHour() const override;

  void OnNotificationAdShown(const std::string& placement_id) override;
  void OnNotificationAdClosed(const std::string& placement_id,
                              bool by_user) override;
  void OnNotificationAdClicked(const std::string& placement_id) override;

  void ClearData(ResultCallback callback) override;

  void AddBatAdsObserver(mojo::PendingRemote<bat_ads::mojom::BatAdsObserver>
                             bat_ads_observer_pending_remote) override;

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

 private:
  // KeyedService:
  void Shutdown() override;

  bool CanStartBatAdsService() const;
  bool UserHasJoinedBraveRewards() const;
  void InitializeBatAds(ResultCallback callback);
  void InitializeBatAdsCallback(ResultCallback callback, bool success);

  void ShutdownAdsCallback(ResultCallback callback, bool success);

  void ClearAdsData(ResultCallback callback, bool was_running, bool success);
  void ClearAdsPrefs();
  void ClearAdsDataCallback(ResultCallback callback, bool was_running);

  void InitializePrefChangeRegistrar();
  void OnAdsPrefChanged(const std::string& path);
  bool ShouldClearAdsData(const std::string& path) const;
  void MaybeClearAdsData(const std::string& path);

  const raw_ref<PrefService> prefs_;

  const std::unique_ptr<AdsFactory> ads_factory_;

  PrefChangeRegistrar pref_change_registrar_;

  const scoped_refptr<base::SequencedTaskRunner> file_task_runner_;

  OnceClosureTaskQueue task_queue_;

  std::unique_ptr<AdsClientNotifier> ads_client_notifier_;

  base::FilePath storage_path_;
  std::unique_ptr<AdsClient> ads_client_;
  mojom::SysInfoPtr mojom_sys_info_;
  mojom::BuildChannelInfoPtr mojom_build_channel_;
  mojom::WalletInfoPtr mojom_wallet_;

  std::unique_ptr<Ads> ads_;

  base::WeakPtrFactory<AdsServiceImplIOS> weak_ptr_factory_{this};
};

}  // namespace brave_ads

#endif  // BRAVE_IOS_BROWSER_BRAVE_ADS_ADS_SERVICE_IMPL_IOS_H_
