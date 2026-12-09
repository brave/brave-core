/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_ADS_TABS_ADS_TAB_HELPER_H_
#define BRAVE_BROWSER_BRAVE_ADS_TABS_ADS_TAB_HELPER_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "brave/components/brave_ads/content/common/mojom/order_extractor.mojom.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"
#include "build/build_config.h"
#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"
#include "components/sessions/core/session_id.h"
#include "content/public/browser/media_player_id.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

#if !BUILDFLAG(IS_ANDROID)
#include "base/scoped_observation.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#endif

class GURL;
class BrowserWindowInterface;
class BrowserCollection;

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace brave_ads {

class AdsService;
class CreditCardFieldFocusObserver;
class OrderFetcher;

// Notifies the ads service of tab events. Owned by BraveTabFeatures.
class AdsTabHelper final :
#if !BUILDFLAG(IS_ANDROID)
    public BrowserCollectionObserver,
#endif
    public tabs::ContentsObservingTabFeature {
 public:
  DECLARE_USER_DATA(AdsTabHelper);

  static AdsTabHelper* From(tabs::TabInterface* tab);

  explicit AdsTabHelper(tabs::TabInterface& tab);

  AdsTabHelper(const AdsTabHelper&) = delete;
  AdsTabHelper& operator=(const AdsTabHelper&) = delete;

  ~AdsTabHelper() override;

  AdsService* ads_service() { return ads_service_; }

  void SetAdsServiceForTesting(AdsService* ads_service);

  // Bypasses the per-page guard, since a reviewer retrying this from
  // `brave://ads-internals` expects a fresh request, not a silent no-op.
  // Also resets the retry count, for a fresh retry allowance.
  void ReRequestOrderExtractionPatterns();

 private:
  // Starts tracking the tab's current contents, as if this were a new helper.
  void Initialize();

  bool IsNotificationAdsEnabled() const;

  bool IsVisible() const;

  void MaybeSetBrowserIsActive();
  void MaybeSetBrowserIsNoLongerActive();

  void ProcessNavigation();
  void ResetNavigationState();
  void ResetExtractedOrder();
  void DiscardExtractedOrder();
  void MaybeNotifyOrderExtractionHasResolved();
  void MaybeNotifyOrderExtractionWillNotResolve(
      content::NavigationHandle* navigation_handle);

  void MaybeNotifyBrowserDidBecomeActive();
  void MaybeNotifyBrowserDidResignActive();

  void MaybeNotifyUserGestureEventTriggered(
      content::NavigationHandle* navigation_handle);

  void MaybeNotifyTabDidChange();

  void MaybeNotifyTabDidLoad();
  void MaybeNotifyTabDidFailToLoad();

  bool ShouldProcessNavigation() const;
  bool ShouldProcessOrderExtraction() const;
  void MaybeNotifyTabTextContentDidChange();
  void OnMaybeNotifyTabTextContentDidChange(
      const std::vector<GURL>& redirect_chain,
      base::Value value);

  void MaybeRequestOrderExtractionPatterns();
  void MaybeRequestOrderExtractionPatternsOnCreditCardFieldFocus();
  void RequestOrderExtractionPatterns();
  void MaybeWatchForPaymentFieldFocus();
  void MaybeGetOrderPatternsCallback(
      const GURL& order_extraction_url,
      size_t order_extraction_patterns_request_id,
      mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns);
  void FetchOrderCallback(const GURL& order_extraction_url,
                          bool should_extract_id,
                          bool should_extract_value,
                          mojom::ExtractedOrderInfoPtr mojom_extracted_order);
  void NotifyOrderExtractionHasResolved(const GURL& order_extraction_url);
  bool ShouldExtractOrder() const;
  bool MaybeRetryFetchingOrder();
  void ResetOrderFetchRetry();

  bool IsPlayingMediaWithAudio(const content::MediaPlayerId& id);
  void PlayerStartedPlayingWithAudio(const content::MediaPlayerId& id);
  void PlayerStoppedPlayingWithAudio(const content::MediaPlayerId& id);
  void MaybeNotifyTabDidStartPlayingMedia();
  void MaybeNotifyTabDidStopPlayingMedia();

  void MaybeNotifyTabdidClose();

  // tabs::ContentsObservingTabFeature:
  void OnDiscardContents(tabs::TabInterface* tab,
                         content::WebContents* old_contents,
                         content::WebContents* new_contents) override;

  // content::WebContentsObserver:
  void DidStartNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DocumentOnLoadCompletedInPrimaryMainFrame() override;
  void MediaStartedPlaying(const MediaPlayerInfo& video_type,
                           const content::MediaPlayerId& id) override;
  void MediaStoppedPlaying(
      const MediaPlayerInfo& video_type,
      const content::MediaPlayerId& id,
      WebContentsObserver::MediaStoppedReason reason) override;
  void MediaMutedStatusChanged(const content::MediaPlayerId& id,
                               bool muted) override;
  void OnVisibilityChanged(content::Visibility visibility) override;

#if !BUILDFLAG(IS_ANDROID)
  // BrowserCollectionObserver:
  void OnBrowserActivated(BrowserWindowInterface* browser) override;
  void OnBrowserDeactivated(BrowserWindowInterface* browser) override;
#endif

  SessionID session_id_ = SessionID::InvalidValue();

  raw_ptr<AdsService> ads_service_ = nullptr;  // Not owned.

  bool is_web_contents_visible_ = false;

  bool was_restored_ = false;
  bool is_new_navigation_ = false;

  // Captured once per navigation, since `was_restored_` is cleared after its
  // first use but order extraction must remain allowed for the rest of the
  // page's lifetime, e.g. for a later credit card field focus.
  bool is_order_extraction_allowed_ = false;

  std::vector<GURL> redirect_chain_;
  std::optional<int> http_status_code_;

  // Guards against a redundant round trip and DOM walk for every credit
  // card field focus on a page already requested once.
  std::optional<GURL> order_extraction_patterns_requested_for_url_;

  // Whether a credit card field focus has already bypassed the guard above
  // once for the current page.
  bool has_bypassed_credit_card_focus_guard_ = false;

  // Invalidates an order extraction patterns request's response once a newer
  // request has superseded it, since the per-page guard above can allow more
  // than one request in flight for the same URL.
  size_t order_extraction_patterns_request_id_ = 0;

  size_t order_fetch_retry_count_ = 0;
  base::OneShotTimer order_fetch_retry_timer_;

  // Best result seen across every attempt to extract this page's order, so
  // no attempt can downgrade a field an earlier one found.
  std::optional<std::string> extracted_order_id_;
  std::optional<std::string> extracted_order_value_;
  std::optional<std::string> extracted_order_currency_;

  // Retained from the last patterns response, so an interrupted extraction
  // still reports its resolved fields instead of discarding them.
  //
  // Kept per field, not one combined list, so a newly requesting campaign
  // is never credited with a value extracted on another's behalf.
  bool should_extract_id_ = false;
  bool should_extract_value_ = false;
  std::vector<std::string> id_extraction_campaign_ids_;
  std::vector<std::string> value_extraction_campaign_ids_;
  bool order_extraction_has_resolved_ = false;

  // Created lazily when order extraction is required.
  std::unique_ptr<OrderFetcher> order_fetcher_;

  // Recreated per document, so order extraction gets a second chance once
  // the checkout form is in use, not only at `load`.
  std::unique_ptr<CreditCardFieldFocusObserver>
      credit_card_field_focus_observer_;

  // Tracks media players that have started to guard against spurious
  // `MediaMutedStatusChanged` events for players that never actually started.
  base::flat_set<content::MediaPlayerId> started_media_players_;
  // Tracks media players that are currently playing with audio to determine
  // when to send start and stop playing notifications.
  base::flat_set<content::MediaPlayerId> media_players_with_audio_;

  std::optional<bool> is_browser_active_;

#if !BUILDFLAG(IS_ANDROID)
  base::ScopedObservation<BrowserCollection, BrowserCollectionObserver>
      browser_collection_observation_{this};
#endif

  ui::ScopedUnownedUserData<AdsTabHelper> scoped_unowned_user_data_;

  base::WeakPtrFactory<AdsTabHelper> weak_factory_{this};
};

}  // namespace brave_ads

#endif  // BRAVE_BROWSER_BRAVE_ADS_TABS_ADS_TAB_HELPER_H_
