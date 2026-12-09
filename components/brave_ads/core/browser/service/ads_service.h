/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_BROWSER_SERVICE_ADS_SERVICE_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_BROWSER_SERVICE_ADS_SERVICE_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/time/time.h"
#include "brave/components/brave_ads/core/browser/service/ads_service_callback.h"
#include "brave/components/brave_ads/core/browser/service/ads_service_observer.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"
#include "brave/components/services/bat_ads/public/interfaces/bat_ads.mojom.h"
#include "components/keyed_service/core/keyed_service.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

class GURL;

namespace brave_ads {

// AdsService is the key interface for the Brave Ads component, managing ad
// serving, user interactions, and ad-related events. It handles all ad types
// including notification ads, new tab page ads, and search result ads.
// Note: This header can be included even when Brave Ads is disabled by build
// flag. When Brave Ads is disabled, the pointer to AdsService should be
// nullptr and no ads functionality should be available.
class AdsService : public KeyedService {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    virtual void MaybeInitNotificationHelper() = 0;
    virtual bool CanShowSystemNotificationsWhileBrowserIsBackgrounded() = 0;
    virtual bool DoesSupportSystemNotifications() = 0;
    virtual bool CanShowNotifications() = 0;
    virtual bool ShowOnboardingNotification() = 0;
    virtual void ShowScheduledCaptcha(const std::string& payment_id,
                                      const std::string& captcha_id) = 0;
    virtual void ClearScheduledCaptcha() = 0;
    virtual void SnoozeScheduledCaptcha() = 0;
    virtual void ShowNotificationAd(const std::string& id,
                                    const std::u16string& title,
                                    const std::u16string& body) = 0;
    virtual void CloseNotificationAd(const std::string& id) = 0;
    virtual void OpenNewTabWithUrl(const GURL& url) = 0;
    virtual bool IsFullScreenMode() = 0;
    virtual std::string GetVariationsCountryCode() = 0;

    // Re-runs order extraction for `tab_id`'s current page, bypassing the
    // per-page guard that would otherwise skip an already-requested page.
    virtual void ReExtractOrderForTab(int32_t tab_id) = 0;
  };

  explicit AdsService(std::unique_ptr<Delegate> delegate);

  AdsService(const AdsService&) = delete;
  AdsService& operator=(const AdsService&) = delete;

  ~AdsService() override;

  AdsService::Delegate* delegate() { return delegate_.get(); }

  // Returns a `WeakPtr` that becomes invalid once this object is destroyed,
  // regardless of any bat-ads-only shutdown/restart cycles it goes through in
  // the meantime. Consumers that outlive the profile's `AdsService`, e.g.
  // WebUI handlers, should hold this instead of a raw pointer.
  virtual base::WeakPtr<AdsService> GetWeakPtr() = 0;

  void AddObserver(AdsServiceObserver* observer);
  void RemoveObserver(AdsServiceObserver* observer);

  // Returns `true` if the service is ineligible to start.
  virtual bool IsIneligibleToStart() const = 0;

  // Returns `true` if the service successfully initialized.
  virtual bool IsInitialized() const = 0;

  // Returns `true` if a browser upgrade is required to serve ads.
  virtual bool IsBrowserUpgradeRequiredToServeAds() const = 0;

  // Returns the maximum number of notification ads that can be served per hour.
  virtual int64_t GetMaximumNotificationAdsPerHour() const = 0;

  // Called when a notification ad with `placement_id` is shown.
  virtual void OnNotificationAdShown(const std::string& placement_id) = 0;

  // Called when a notification ad with `placement_id` is closed. `by_user` is
  // `true` if the user closed the notification otherwise `false`.
  virtual void OnNotificationAdClosed(const std::string& placement_id,
                                      bool by_user) = 0;

  // Called when a notification ad with `placement_id` is clicked.
  virtual void OnNotificationAdClicked(const std::string& placement_id) = 0;

  // Called to clear ads data. The callback takes one argument - `bool`
  // is set to `true` if successful otherwise `false`
  virtual void ClearData(ResultCallback callback) = 0;

  // Called to add an ads observer.
  virtual void AddBatAdsObserver(
      mojo::PendingRemote<bat_ads::mojom::BatAdsObserver>
          bat_ads_observer_pending_remote) = 0;

  // Called to get internals. The callback takes one argument -
  // `base::ListValue` containing info of the obtained internals.
  virtual void GetInternals(GetInternalsCallback callback) = 0;

  // Called to get diagnostics to help identify issues, keyed by
  // `brave://ads-internals` tab. The callback takes one argument:
  // `base::DictValue` containing the obtained diagnostics.
  virtual void GetDiagnostics(GetDiagnosticsCallback callback) = 0;

  // Called to test whether `condition` matches the current value at
  // `pref_path`, for debugging condition matchers on brave://ads-internals.
  // If `test_value` is set, it's matched against instead of the real
  // value resolved from `pref_path`, so a hypothetical value can be tested
  // without needing a device that's actually in that state.
  virtual void EvaluateConditionMatcher(
      const std::string& pref_path,
      const std::string& condition,
      std::optional<std::string> test_value,
      EvaluateConditionMatcherCallback callback) = 0;

  // Called to get the statement of accounts. The callback takes one argument -
  // `mojom::StatementInfo` containing info of the obtained statement of
  // accounts.
  virtual void GetStatementOfAccounts(
      GetStatementOfAccountsCallback callback) = 0;

  // Called to parse and save creative new tab page ads. The callback takes one
  // argument - `bool` is set to `true` if successful otherwise `false`.
  virtual void ParseAndSaveNewTabPageAds(base::DictValue dict,
                                         ResultCallback callback) = 0;

  // Called to serve a new tab page ad. The callback takes one argument -
  // `mojom::NewTabPageAdInfoPtr` containing the info for the ad.
  virtual void MaybeServeNewTabPageAd(
      MaybeServeMojomNewTabPageAdCallback callback) = 0;

  // Called when a user views or interacts with a new tab page ad to trigger a
  // `mojom_ad_event_type` event for the specified `placement_id` and
  // `creative_instance_id`. `placement_id` should be a 128-bit random GUID in
  // the form of version 4. See RFC 4122, section 4.4. The same `placement_id`
  // generated for the viewed impression event should be used for all other
  // events for the same ad placement. The callback takes one argument - `bool`
  // is set to `true` if successful otherwise `false`. Must be called before the
  // `mojom::NewTabPageAdEventType::target_url` landing page is opened.
  virtual void TriggerNewTabPageAdEvent(
      const std::string& placement_id,
      const std::string& creative_instance_id,
      mojom::NewTabPageAdMetricType mojom_ad_metric_type,
      mojom::NewTabPageAdEventType mojom_ad_event_type,
      ResultCallback callback) = 0;

  // Called to get the search result ad specified by `placement_id`. The
  // callback takes one argument - `mojom::CreativeSearchResultAdInfoPtr`
  // containing the info of the search result ad.
  virtual void MaybeGetSearchResultAd(
      const std::string& placement_id,
      MaybeGetSearchResultAdCallback callback) = 0;

  // Called when a user views or interacts with a search result ad to trigger a
  // `mojom_ad_event_type` event for the ad specified in `mojom_creative_ad`.
  // The callback takes one argument - `bool` is set to `true` if successful
  // otherwise `false`. Must be called before the
  // `mojom::CreativeSearchResultAdInfo::target_url` landing page is opened.
  virtual void TriggerSearchResultAdEvent(
      mojom::CreativeSearchResultAdInfoPtr mojom_creative_ad,
      mojom::SearchResultAdEventType mojom_ad_event_type,
      ResultCallback callback) = 0;

  // Called, possibly repeatedly, for a checkout/thank-you page eligible for
  // order extraction; `callback` gets null patterns if none is pending.
  virtual void MaybeGetOrderPatterns(
      int32_t tab_id,
      const GURL& url,
      std::optional<std::string> detected_language,
      MaybeGetOrderPatternsCallback callback) = 0;

  // Called from `brave://ads-internals` to retry order extraction for
  // `tab_id` on demand, e.g. after a campaign's extraction pattern changed.
  virtual void ReExtractOrderForTab(int32_t tab_id) = 0;

  // Called to purge orphaned served ad events for the specified `mojom_ad_type`
  // before calling `MaybeServe*Ad`. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void PurgeOrphanedAdEventsForType(mojom::AdType mojom_ad_type,
                                            ResultCallback callback) = 0;

  // Called to get ad history for the given date range in descending order. The
  // callback takes one argument - a vector of `mojom::AdHistoryItemInfo`
  // containing the obtained ad history enriched with reaction state.
  virtual void GetAdHistory(base::Time from_time,
                            base::Time to_time,
                            GetAdHistoryForUICallback callback) = 0;

  // Called to like an ad. This is a toggle, so calling it again returns the
  // setting to the neutral state. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void ToggleLikeAd(mojom::ReactionInfoPtr mojom_reaction,
                            ResultCallback callback) = 0;

  // Called to dislike an ad. This is a toggle, so calling it again returns the
  // setting to the neutral state. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void ToggleDislikeAd(mojom::ReactionInfoPtr mojom_reaction,
                               ResultCallback callback) = 0;

  // Called to like a category. This is a toggle, so calling it again returns
  // the setting to the neutral state. The callback takes one argument - `bool`
  // is set to `true` if successful otherwise `false`.
  virtual void ToggleLikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                 ResultCallback callback) = 0;

  // Called to dislike a category. This is a toggle, so calling it again
  // returns the setting to the neutral state. The callback takes one argument -
  // `bool` is set to `true` if successful otherwise `false`.
  virtual void ToggleDislikeSegment(mojom::ReactionInfoPtr mojom_reaction,
                                    ResultCallback callback) = 0;

  // Called to save an ad for later viewing. This is a toggle, so calling it
  // again removes the ad from the saved list. The callback takes one argument -
  // `bool` is set to `true` if successful otherwise `false`.
  virtual void ToggleSaveAd(mojom::ReactionInfoPtr mojom_reaction,
                            ResultCallback callback) = 0;

  // Called to mark an ad as inappropriate. This is a toggle, so calling it
  // again unmarks the ad. The callback takes one argument - `bool` is
  // set to `true` if successful otherwise `false`.
  virtual void ToggleMarkAdAsInappropriate(
      mojom::ReactionInfoPtr mojom_reaction,
      ResultCallback callback) = 0;

  // Called when the page for `tab_id` has loaded and the content is available
  // for analysis. `redirect_chain` containing a list of redirect URLs that
  // occurred on the way to the current page. The current page is the last one
  // in the list (so even when there's no redirect, there should be one entry in
  // the list). `text` containing the page content as text.
  virtual void NotifyTabTextContentDidChange(
      int32_t tab_id,
      const std::vector<GURL>& redirect_chain,
      const std::string& text) = 0;

  // Called when media starts playing on a browser tab for the specified
  // `tab_id`.
  virtual void NotifyTabDidStartPlayingMedia(int32_t tab_id) = 0;

  // Called when media stops playing on a browser tab for the specified
  // `tab_id`.
  virtual void NotifyTabDidStopPlayingMedia(int32_t tab_id) = 0;

  // Called when a browser tab is updated with the specified `redirect_chain`
  // containing a list of redirect URLs that occurred on the way to the current
  // page. The current page is the last one in the list (so even when there's no
  // redirect, there should be one entry in the list). `is_restoring` should be
  // set to `true` if the page is restoring otherwise should be set to `false`.
  // `is_visible` should be set to `true` if `tab_id` refers to the currently
  // visible tab otherwise should be set to `false`.
  virtual void NotifyTabDidChange(int32_t tab_id,
                                  const std::vector<GURL>& redirect_chain,
                                  bool is_new_navigation,
                                  bool is_restoring,
                                  bool is_visible) = 0;

  // Called when a browser tab has loaded. `http_status_code` should be set to
  // the HTTP status code.
  virtual void NotifyTabDidLoad(int32_t tab_id, int http_status_code) = 0;

  // Called when a browser tab failed to load, e.g., due to a network error.
  virtual void NotifyTabDidFailToLoad(int32_t tab_id) = 0;

  // Called when a browser tab with the specified `tab_id` is closed.
  virtual void NotifyDidCloseTab(int32_t tab_id) = 0;

  // Called when order extraction for `tab_id` resolves; `extracted_for_url`
  // is the URL extraction ran against, not the tab's current URL.
  virtual void NotifyOrderExtractionHasResolved(
      int32_t tab_id,
      const GURL& extracted_for_url,
      std::vector<std::string> id_extraction_campaign_ids,
      std::vector<std::string> value_extraction_campaign_ids,
      bool id_requested,
      std::optional<std::string> id,
      bool value_requested,
      std::optional<std::string> value,
      std::optional<std::string> currency) = 0;

  // Called when the tab specified by `tab_id` navigates away from, or
  // closes, a page with an order id/value extraction request that will
  // now never resolve.
  virtual void NotifyOrderExtractionWillNotResolve(int32_t tab_id) = 0;

  // Called when a page navigation was initiated by a user gesture.
  // `page_transition` containing the page transition type, see enums for
  // `ui::PageTransition`.
  virtual void NotifyUserGestureEventTriggered(int32_t page_transition) = 0;

  // Called when the browser did become active.
  virtual void NotifyBrowserDidBecomeActive() = 0;

  // Called when the browser did resign active.
  virtual void NotifyBrowserDidResignActive() = 0;

  // Called when the user solves an adaptive captcha.
  virtual void NotifyDidSolveAdaptiveCaptcha() = 0;

 protected:
  std::unique_ptr<Delegate> delegate_;

  base::ObserverList<AdsServiceObserver> observers_;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_BROWSER_SERVICE_ADS_SERVICE_H_
