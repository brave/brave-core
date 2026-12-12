/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_ads/tabs/ads_tab_helper.h"

#include <algorithm>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/functional/bind.h"
#include "base/numerics/clamped_math.h"
#include "brave/browser/brave_ads/ads_service_factory.h"
#include "brave/browser/brave_ads/tabs/language_detection.h"
#include "brave/components/brave_ads/content/browser/credit_card_field_focus_observer.h"
#include "brave/components/brave_ads/content/browser/order_fetcher.h"
#include "brave/components/brave_ads/content/browser/order_fetcher_feature.h"
#include "brave/components/brave_ads/content/common/mojom/order_extractor.mojom.h"
#include "brave/components/brave_ads/core/browser/service/ads_service.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/session_id.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/media_player_id.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "net/http/http_response_headers.h"
#include "net/http/http_status_code.h"
#include "ui/base/page_transition_types.h"

#if !BUILDFLAG(IS_ANDROID)
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#endif

namespace brave_ads {

namespace {

constexpr int kHttpClientErrorResponseStatusCodeClass = 4;
constexpr int kHttpServerErrorResponseStatusCodeClass = 5;

constexpr char16_t kDocumentBodyInnerTextJavaScript[] =
    u"document?.body?.innerText";

// Returns 'false' if the navigation was a back/forward navigation or a reload,
// otherwise 'true'.
bool IsNewNavigation(content::NavigationHandle* const navigation_handle) {
  CHECK(navigation_handle);

  return ui::PageTransitionIsNewNavigation(
      navigation_handle->GetPageTransition());
}

// NOTE: DO NOT use this method before the navigation commit as it will return
// null. It is safe to use from `WebContentsObserver::DidFinishNavigation()`.
std::optional<int> HttpStatusCode(
    content::NavigationHandle* const navigation_handle) {
  CHECK(navigation_handle);

  if (const net::HttpResponseHeaders* const response_headers =
          navigation_handle->GetResponseHeaders()) {
    return response_headers->response_code();
  }

  return std::nullopt;
}

bool IsHttpErrorStatusCode(int http_status_code) {
  const int http_status_code_class = http_status_code / 100;
  return http_status_code_class == kHttpClientErrorResponseStatusCodeClass ||
         http_status_code_class == kHttpServerErrorResponseStatusCodeClass;
}

// Whether a campaign in `requesting_campaign_ids` never had this field
// extracted for it, meaning it is newly requesting it.
bool HasNewRequestingCampaigns(
    const std::vector<std::string>& requesting_campaign_ids,
    const std::vector<std::string>& previous_requesting_campaign_ids) {
  return std::ranges::any_of(
      requesting_campaign_ids,
      [&previous_requesting_campaign_ids](const std::string& campaign_id) {
        return !std::ranges::contains(previous_requesting_campaign_ids,
                                      campaign_id);
      });
}

}  // namespace

DEFINE_USER_DATA(AdsTabHelper);

// static
AdsTabHelper* AdsTabHelper::From(tabs::TabInterface* tab) {
  return tab ? Get(tab->GetUnownedUserDataHost()) : nullptr;
}

AdsTabHelper::AdsTabHelper(tabs::TabInterface& tab)
    : tabs::ContentsObservingTabFeature(tab),
      scoped_unowned_user_data_(tab.GetUnownedUserDataHost(), *this) {
  Initialize();
}

// TabFeatures, and so this helper, are destroyed before the tab's contents.
AdsTabHelper::~AdsTabHelper() {
  MaybeNotifyTabdidClose();
}

void AdsTabHelper::SetAdsServiceForTesting(AdsService* const ads_service) {
  CHECK_IS_TEST();

  ads_service_ = ads_service;
}

void AdsTabHelper::Initialize() {
  session_id_ = sessions::SessionTabHelper::IdForTab(web_contents());
  if (!session_id_.is_valid()) {
    return;
  }

  Profile* const profile =
      Profile::FromBrowserContext(web_contents()->GetBrowserContext());
  ads_service_ = AdsServiceFactory::GetForProfile(profile);
  if (!ads_service_) {
    return;
  }

#if !BUILDFLAG(IS_ANDROID)
  // See `application_state_monitor_android.h` for Android.
  browser_collection_observation_.Observe(
      GlobalBrowserCollection::GetInstance());
#endif  // !BUILDFLAG(IS_ANDROID)

  MaybeSetBrowserIsActive();

  OnVisibilityChanged(web_contents()->GetVisibility());
}

bool AdsTabHelper::IsNotificationAdsEnabled() const {
  const PrefService* const prefs =
      Profile::FromBrowserContext(web_contents()->GetBrowserContext())
          ->GetPrefs();

  return prefs->GetBoolean(brave_rewards::prefs::kEnabled) &&
         prefs->GetBoolean(prefs::kNotificationsEnabled);
}

bool AdsTabHelper::IsVisible() const {
  // The web contents must be visible and the browser must be active.
  return is_web_contents_visible_ && is_browser_active_.value_or(false);
}

void AdsTabHelper::MaybeSetBrowserIsActive() {
  if (is_browser_active_.has_value() && *is_browser_active_) {
    // Already active.
    return;
  }

  is_browser_active_ = true;

  MaybeNotifyBrowserDidBecomeActive();

  // Maybe notify of tab change after the browser's active state changes because
  // `OnVisibilityChanged` can be called before `OnBrowserActivated`.
  MaybeNotifyTabDidChange();
}

void AdsTabHelper::MaybeSetBrowserIsNoLongerActive() {
  if (is_browser_active_.has_value() && !*is_browser_active_) {
    // Already inactive.
    return;
  }

  is_browser_active_ = false;

  MaybeNotifyBrowserDidResignActive();

  // Maybe notify of tab change after the browser's active state changes because
  // `OnVisibilityChanged` can be called before `OnBrowserDeactivated`.
  MaybeNotifyTabDidChange();
}

void AdsTabHelper::ProcessNavigation() {
  MaybeNotifyTabTextContentDidChange();
  MaybeRequestOrderExtractionPatterns();
  MaybeWatchForPaymentFieldFocus();
}

void AdsTabHelper::ResetNavigationState() {
  redirect_chain_.clear();
  redirect_chain_.shrink_to_fit();

  http_status_code_.reset();

  is_order_extraction_allowed_ = false;

  // Invalidate a pending order extraction patterns request, even when
  // navigating to the same URL.
  ++order_extraction_patterns_request_id_;

  ResetOrderFetchRetryState();
  has_bypassed_credit_card_focus_guard_ = false;
  credit_card_field_focus_observer_.reset();

  DiscardExtractedOrder();

  // Stale values would otherwise attach to whichever page next interrupts.
  should_extract_id_ = false;
  should_extract_value_ = false;
  id_extraction_campaign_ids_.clear();
  value_extraction_campaign_ids_.clear();
  order_extraction_has_resolved_ = false;

  // Clear player tracking on navigation because all players from the previous
  // document are torn down and their IDs become invalid.
  started_media_players_.clear();
  media_players_with_audio_.clear();
}

void AdsTabHelper::ResetOrderFetchRetryState() {
  order_extraction_patterns_requested_for_url_.reset();
  order_fetch_retry_count_ = 0;
  order_fetch_retry_timer_.Stop();
}

void AdsTabHelper::ResetExtractedOrder() {
  extracted_order_id_.reset();
  extracted_order_value_.reset();
  extracted_order_currency_.reset();
}

void AdsTabHelper::DiscardExtractedOrder() {
  // Prevent pending order fetches from repopulating discarded order details.
  order_fetcher_.reset();
  ResetExtractedOrder();
}

void AdsTabHelper::MaybeNotifyOrderExtractionHasResolved() {
  if (!order_extraction_has_resolved_ && !redirect_chain_.empty() &&
      ShouldExtractOrder()) {
    NotifyOrderExtractionHasResolved(redirect_chain_.back());
  }
}

void AdsTabHelper::NotifyOrderExtractionHasResolved(
    const GURL& order_extraction_url) {
  if (ads_service_) {
    // Not moved; the next response's duplicate-notification check still
    // needs these as the previous campaign set.
    ads_service_->NotifyOrderExtractionHasResolved(
        /*tab_id=*/session_id_.id(), order_extraction_url,
        id_extraction_campaign_ids_, value_extraction_campaign_ids_,
        should_extract_id_, std::move(extracted_order_id_),
        should_extract_value_, std::move(extracted_order_value_),
        std::move(extracted_order_currency_));
  }
  order_extraction_has_resolved_ = true;
}

bool AdsTabHelper::ShouldExtractOrder() const {
  return should_extract_id_ || should_extract_value_;
}

void AdsTabHelper::MaybeNotifyOrderExtractionWillNotResolve(
    content::NavigationHandle* navigation_handle) {
  // Mutually exclusive with `MaybeNotifyOrderExtractionHasResolved`, and
  // whichever applies is for the page being left, not the one navigated to.
  if (order_extraction_has_resolved_ || redirect_chain_.empty() ||
      ShouldExtractOrder()) {
    return;
  }

  // A same-document re-commit of the page being left is not a departure
  // from it, e.g. a page's own `history.replaceState` on load.
  if (navigation_handle->IsSameDocument() &&
      navigation_handle->GetURL() == redirect_chain_.back()) {
    return;
  }

  if (ads_service_) {
    ads_service_->NotifyOrderExtractionWillNotResolve(
        /*tab_id=*/session_id_.id());
  }
}

void AdsTabHelper::MaybeNotifyBrowserDidBecomeActive() {
  if (ads_service_) {
    ads_service_->NotifyBrowserDidBecomeActive();
  }
}

void AdsTabHelper::MaybeNotifyBrowserDidResignActive() {
  if (ads_service_) {
    ads_service_->NotifyBrowserDidResignActive();
  }
}

void AdsTabHelper::MaybeNotifyUserGestureEventTriggered(
    content::NavigationHandle* const navigation_handle) {
  CHECK(navigation_handle);

  if (!ads_service_) {
    return;
  }

  if (was_restored_) {
    // Don't notify user gesture events for restored tabs.
    return;
  }

  if (!navigation_handle->HasUserGesture() &&
      navigation_handle->IsRendererInitiated()) {
    // Some browser initiated navigations return `false` for `HasUserGesture` so
    // we must also check `IsRendererInitiated`. See crbug.com/617904.
    return;
  }

  const ui::PageTransition page_transition =
      navigation_handle->GetPageTransition();
  ads_service_->NotifyUserGestureEventTriggered(page_transition);
}

void AdsTabHelper::MaybeNotifyTabDidChange() {
  if (!ads_service_) {
    return;
  }

  if (redirect_chain_.empty()) {
    // Don't notify content changes if the tab redirect chain is empty, i.e.,
    // the web contents are still loading.
    return;
  }

  ads_service_->NotifyTabDidChange(/*tab_id=*/session_id_.id(), redirect_chain_,
                                   is_new_navigation_, was_restored_,
                                   IsVisible());
}

void AdsTabHelper::MaybeNotifyTabDidLoad() {
  CHECK(http_status_code_);

  if (!ads_service_) {
    // No-op if the ads service is unavailable.
    return;
  }

  ads_service_->NotifyTabDidLoad(/*tab_id=*/session_id_.id(),
                                 *http_status_code_);
}

void AdsTabHelper::MaybeNotifyTabDidFailToLoad() {
  if (ads_service_) {
    ads_service_->NotifyTabDidFailToLoad(/*tab_id=*/session_id_.id());
  }
}

bool AdsTabHelper::ShouldProcessNavigation() const {
  // `http_status_code_` can have no value if the navigation never finishes,
  // e.g. the user constantly refreshes the page.
  return ads_service_ && !was_restored_ && is_new_navigation_ &&
         !redirect_chain_.empty() && http_status_code_ &&
         !IsHttpErrorStatusCode(*http_status_code_);
}

bool AdsTabHelper::ShouldProcessOrderExtraction() const {
  // Unlike normal navigation processing, order extraction also supports
  // restored tabs.
  return ads_service_ && is_order_extraction_allowed_ &&
         !redirect_chain_.empty() && http_status_code_ &&
         !IsHttpErrorStatusCode(*http_status_code_);
}

void AdsTabHelper::MaybeNotifyTabTextContentDidChange() {
  if (!ShouldProcessNavigation()) {
    return;
  }

  if (IsNotificationAdsEnabled()) {
    // Only utilized for text classification, which requires the user to have
    // joined Brave Rewards and notification ads to be enabled.
    web_contents()->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
        kDocumentBodyInnerTextJavaScript,
        base::BindOnce(&AdsTabHelper::OnMaybeNotifyTabTextContentDidChange,
                       weak_factory_.GetWeakPtr(), redirect_chain_),
        ISOLATED_WORLD_ID_BRAVE_INTERNAL);
  }
}

void AdsTabHelper::OnMaybeNotifyTabTextContentDidChange(
    const std::vector<GURL>& redirect_chain,
    base::Value value) {
  if (ads_service_ && value.is_string()) {
    ads_service_->NotifyTabTextContentDidChange(/*tab_id=*/session_id_.id(),
                                                redirect_chain,
                                                /*text=*/value.GetString());
  }
}

void AdsTabHelper::MaybeRequestOrderExtractionPatterns() {
  if (ShouldProcessOrderExtraction()) {
    RequestOrderExtractionPatterns();
  }
}

void AdsTabHelper::MaybeRequestOrderExtractionPatternsOnCreditCardFieldFocus() {
  if (!ShouldProcessOrderExtraction()) {
    return;
  }

  // A checkout page can render its total only once the user starts entering
  // payment details, so let the first focus on this page bypass the guard.
  if (!has_bypassed_credit_card_focus_guard_) {
    // This round gets its own retry budget, so a load-time round that
    // already exhausted retries does not leave this one with none.
    ResetOrderFetchRetryState();
    has_bypassed_credit_card_focus_guard_ = true;
  }
  RequestOrderExtractionPatterns();
}

void AdsTabHelper::RequestOrderExtractionPatterns() {
  if (redirect_chain_.empty()) {
    // The tab navigated away while a retry was pending.
    return;
  }

  if (!redirect_chain_.back().SchemeIsCryptographic()) {
    // Never extract from a page an on-path attacker could tamper with, since
    // the result could carry forward into a later, trusted conversion.
    return;
  }

  if (order_extraction_patterns_requested_for_url_ == redirect_chain_.back()) {
    // Already requested for this page; avoid a redundant round trip and DOM
    // walk for every subsequent credit card field focus.
    return;
  }
  order_extraction_patterns_requested_for_url_ = redirect_chain_.back();

  ads_service_->MaybeGetOrderPatterns(
      /*tab_id=*/session_id_.id(), redirect_chain_.back(),
      DetectedLanguage(*web_contents()),
      base::BindOnce(&AdsTabHelper::MaybeGetOrderPatternsCallback,
                     weak_factory_.GetWeakPtr(), redirect_chain_.back(),
                     ++order_extraction_patterns_request_id_));
}

void AdsTabHelper::MaybeWatchForPaymentFieldFocus() {
  if (!ShouldProcessOrderExtraction()) {
    return;
  }

  credit_card_field_focus_observer_ =
      std::make_unique<CreditCardFieldFocusObserver>(
          *web_contents(),
          base::BindRepeating(
              &AdsTabHelper::
                  MaybeRequestOrderExtractionPatternsOnCreditCardFieldFocus,
              weak_factory_.GetWeakPtr()));
}

void AdsTabHelper::MaybeGetOrderPatternsCallback(
    const GURL& order_extraction_url,
    size_t order_extraction_patterns_request_id,
    mojom::OrderExtractionPatternsInfoPtr mojom_order_extraction_patterns) {
  if (order_extraction_patterns_request_id !=
      order_extraction_patterns_request_id_) {
    // Ignore responses to order extraction patterns requests invalidated
    // by navigation or superseded by a newer request.
    return;
  }

  if (redirect_chain_.empty() ||
      redirect_chain_.back() != order_extraction_url) {
    // Ignore responses to order extraction patterns requests for a
    // previous page.
    return;
  }

  if (!mojom_order_extraction_patterns ||
      (!mojom_order_extraction_patterns->should_extract_id &&
       !mojom_order_extraction_patterns->should_extract_value)) {
    // No campaign requested extraction, or every requesting campaign's
    // patterns turned out unusable.
    const bool had_requesting_campaigns =
        mojom_order_extraction_patterns &&
        (!mojom_order_extraction_patterns->id_extraction_campaign_ids.empty() ||
         !mojom_order_extraction_patterns->value_extraction_campaign_ids
              .empty());

    // Compares against the previous response's requesting campaigns, still
    // held in these members at this point, so a campaign newly eligible
    // since the last unusable response is never mistaken for a duplicate.
    const bool has_newly_requesting_campaigns =
        had_requesting_campaigns &&
        (HasNewRequestingCampaigns(
             mojom_order_extraction_patterns->id_extraction_campaign_ids,
             id_extraction_campaign_ids_) ||
         HasNewRequestingCampaigns(
             mojom_order_extraction_patterns->value_extraction_campaign_ids,
             value_extraction_campaign_ids_));

    should_extract_id_ = false;
    should_extract_value_ = false;
    ResetOrderFetchRetry();
    DiscardExtractedOrder();

    if (!had_requesting_campaigns) {
      id_extraction_campaign_ids_.clear();
      value_extraction_campaign_ids_.clear();
      return;
    }

    id_extraction_campaign_ids_ =
        mojom_order_extraction_patterns->id_extraction_campaign_ids;
    value_extraction_campaign_ids_ =
        mojom_order_extraction_patterns->value_extraction_campaign_ids;

    // A campaign did request extraction but has no usable pattern, so no
    // fetch will ever be attempted; notify resolved with nothing extracted
    // now, rather than leaving a conversion check held back on this page
    // waiting for a fetch outcome that was never going to arrive. Guarded
    // the same way as `MaybeNotifyOrderExtractionHasResolved`, except a
    // newly eligible campaign still notifies even if this page already
    // resolved for an earlier, narrower campaign set; a repeat for the same
    // campaigns, or a narrowed set with nothing new, does not notify again.
    if (!order_extraction_has_resolved_ || has_newly_requesting_campaigns) {
      NotifyOrderExtractionHasResolved(order_extraction_url);
    }
    return;
  }

  // A newly requesting campaign never extracted for this field, so discard any
  // retained value, while `FetchOrder` cancels in-flight ones.
  if (HasNewRequestingCampaigns(
          mojom_order_extraction_patterns->id_extraction_campaign_ids,
          id_extraction_campaign_ids_)) {
    extracted_order_id_.reset();
  }
  if (HasNewRequestingCampaigns(
          mojom_order_extraction_patterns->value_extraction_campaign_ids,
          value_extraction_campaign_ids_)) {
    extracted_order_value_.reset();
    extracted_order_currency_.reset();
  }

  // Retained so an interrupting navigation or tab close can still flush
  // whatever resolved so far for this attempt.
  should_extract_id_ = mojom_order_extraction_patterns->should_extract_id;
  should_extract_value_ = mojom_order_extraction_patterns->should_extract_value;
  id_extraction_campaign_ids_ =
      mojom_order_extraction_patterns->id_extraction_campaign_ids;
  value_extraction_campaign_ids_ =
      mojom_order_extraction_patterns->value_extraction_campaign_ids;
  order_extraction_has_resolved_ = false;

  if (!order_fetcher_) {
    order_fetcher_ = std::make_unique<OrderFetcher>(*web_contents());
  }
  order_fetcher_->FetchOrder(
      *mojom_order_extraction_patterns,
      base::BindOnce(&AdsTabHelper::FetchOrderCallback,
                     weak_factory_.GetWeakPtr(), order_extraction_url));
}

void AdsTabHelper::FetchOrderCallback(
    const GURL& order_extraction_url,
    bool should_extract_id,
    bool should_extract_value,
    mojom::ExtractedOrderInfoPtr mojom_extracted_order) {
  CHECK(mojom_extracted_order);

  if (!ads_service_) {
    return;
  }

  // Retain previously extracted order details across retries.
  if (mojom_extracted_order->id) {
    extracted_order_id_ = std::move(mojom_extracted_order->id);
  }
  if (mojom_extracted_order->value) {
    extracted_order_value_ = std::move(mojom_extracted_order->value);
    extracted_order_currency_ = std::move(mojom_extracted_order->currency);
  }

  // False if the user navigated away before this fetch finished, since the
  // result it comes back with is now stale.
  const bool is_still_on_extraction_page =
      !redirect_chain_.empty() &&
      redirect_chain_.back() == order_extraction_url;
  if (is_still_on_extraction_page) {
    const bool order_still_unresolved =
        (should_extract_id && !extracted_order_id_) ||
        (should_extract_value && !extracted_order_value_);
    if (order_still_unresolved && MaybeRetryFetchingOrder()) {
      // Retry extraction while order details remain unresolved.
      return;
    }

    // Either everything resolved, or retries are exhausted; notify with
    // whatever resolved, leaving any still-unresolved field null.
    NotifyOrderExtractionHasResolved(order_extraction_url);

    // A credit card focus bypass can resolve extraction before an earlier
    // scheduled retry fires, so cancel it explicitly.
    ResetOrderFetchRetry();
  }

  // Discard order details extracted from a previous page, or clear them
  // after notifying for the current page.
  ResetExtractedOrder();
}

bool AdsTabHelper::MaybeRetryFetchingOrder() {
  if (order_fetch_retry_count_ >= kOrderFetchMaxRetries.Get()) {
    return false;
  }

  const base::TimeDelta retry_delay =
      kOrderFetchRetryInitialDelay.Get() *
      base::ClampLsh(1, order_fetch_retry_count_);
  ++order_fetch_retry_count_;

  order_extraction_patterns_requested_for_url_.reset();

  order_fetch_retry_timer_.Start(
      FROM_HERE, retry_delay,
      base::BindOnce(&AdsTabHelper::RequestOrderExtractionPatterns,
                     weak_factory_.GetWeakPtr()));
  return true;
}

void AdsTabHelper::ResetOrderFetchRetry() {
  order_fetch_retry_timer_.Stop();
  order_fetch_retry_count_ = 0;
}
bool AdsTabHelper::IsPlayingMediaWithAudio(const content::MediaPlayerId& id) {
  return media_players_with_audio_.contains(id);
}

void AdsTabHelper::PlayerStartedPlayingWithAudio(
    const content::MediaPlayerId& id) {
  if (IsPlayingMediaWithAudio(id)) {
    return;
  }

  media_players_with_audio_.insert(id);
  if (media_players_with_audio_.size() == 1) {
    // If this is the first media player that has started playing, notify that
    // the tab has started playing media.
    MaybeNotifyTabDidStartPlayingMedia();
  }
}

void AdsTabHelper::PlayerStoppedPlayingWithAudio(
    const content::MediaPlayerId& id) {
  if (!IsPlayingMediaWithAudio(id)) {
    return;
  }

  media_players_with_audio_.erase(id);
  if (media_players_with_audio_.empty()) {
    // If this is the last media player that has stopped playing, notify that
    // the tab has stopped playing media.
    MaybeNotifyTabDidStopPlayingMedia();
  }
}

void AdsTabHelper::MaybeNotifyTabDidStartPlayingMedia() {
  if (ads_service_) {
    ads_service_->NotifyTabDidStartPlayingMedia(/*tab_id=*/session_id_.id());
  }
}

void AdsTabHelper::MaybeNotifyTabDidStopPlayingMedia() {
  if (ads_service_) {
    ads_service_->NotifyTabDidStopPlayingMedia(/*tab_id=*/session_id_.id());
  }
}

void AdsTabHelper::MaybeNotifyTabdidClose() {
  // Must run before `NotifyDidCloseTab`, which erases this tab from
  // `TabManager`; after that, a resolved order has nowhere to be recorded.
  MaybeNotifyOrderExtractionHasResolved();

  if (ads_service_) {
    ads_service_->NotifyDidCloseTab(/*tab_id=*/session_id_.id());
  }
}

void AdsTabHelper::OnDiscardContents(tabs::TabInterface* tab,
                                     content::WebContents* old_contents,
                                     content::WebContents* new_contents) {
  // The old contents are destroyed. Report the tab as closed and start over
  // with the new contents, as the ads service expects for a new tab.
  MaybeNotifyTabdidClose();

  weak_factory_.InvalidateWeakPtrs();
#if !BUILDFLAG(IS_ANDROID)
  browser_collection_observation_.Reset();
#endif  // !BUILDFLAG(IS_ANDROID)
  session_id_ = SessionID::InvalidValue();
  ads_service_ = nullptr;
  is_web_contents_visible_ = false;
  was_restored_ = false;
  is_new_navigation_ = false;
  is_order_extraction_allowed_ = false;
  redirect_chain_.clear();
  http_status_code_.reset();
  order_extraction_patterns_requested_for_url_.reset();
  started_media_players_.clear();
  media_players_with_audio_.clear();
  is_browser_active_.reset();
  // Wraps `old_contents`, about to be destroyed.
  order_fetcher_.reset();
  credit_card_field_focus_observer_.reset();

  tabs::ContentsObservingTabFeature::OnDiscardContents(tab, old_contents,
                                                       new_contents);
  Initialize();
}

void AdsTabHelper::DidStartNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!ads_service_) {
    // No-op if the ads service is unavailable.
    return;
  }

  if (!navigation_handle->IsInPrimaryMainFrame()) {
    return;
  }

  // Not restricted by URL scheme. Some `chrome://` pages, such as
  // `chrome://wallet`, are supported ad targets, so their navigations must
  // still reach the redirect chain that page land and conversion tracking
  // check against.

  was_restored_ =
      navigation_handle->GetRestoreType() == content::RestoreType::kRestored;

  is_new_navigation_ = IsNewNavigation(navigation_handle);
}

// Called when a main frame or subframe navigation has committed; the document
// may still be loading resources.
void AdsTabHelper::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!ads_service_) {
    return;
  }

  if (!navigation_handle->IsInPrimaryMainFrame() ||
      !navigation_handle->HasCommitted()) {
    return;
  }

  // For the page being left; deferred until commit so an uncommitted
  // navigation never discards a still-pending extraction for that page.
  MaybeNotifyOrderExtractionHasResolved();

  // Its own guard makes this mutually exclusive with
  // `MaybeNotifyOrderExtractionHasResolved`, which also runs at tab close.
  MaybeNotifyOrderExtractionWillNotResolve(navigation_handle);
  ResetNavigationState();

  redirect_chain_ = navigation_handle->GetRedirectChain();

  http_status_code_ = HttpStatusCode(navigation_handle);

  MaybeNotifyUserGestureEventTriggered(navigation_handle);

  // Notify of tab changes after navigation completes but before notifying that
  // the tab has loaded, so that any listeners can process the tab changes
  // before the tab is considered loaded. This must also happen before
  // `MaybeNotifyTabDidFailToLoad()` below, as `TabManager` only knows about a
  // tab once it has observed a tab change for it, and looks up the tab by id
  // to include its details in the fail-to-load notification.
  MaybeNotifyTabDidChange();

  if (navigation_handle->IsErrorPage()) {
    // Reset `http_status_code_` as the page failed to load, even if response
    // headers with a non-error status code were received before the network
    // error occurred.
    http_status_code_.reset();

    // Notify the tab failed to load, instead of the tab loaded, to prevent an
    // ad landing from being incorrectly recorded for network error pages.
    MaybeNotifyTabDidFailToLoad();
    return;
  }

  if (!http_status_code_) {
    // No response headers were received, but the navigation did not commit an
    // error page, so treat it as HTTP OK.
    http_status_code_ = net::HTTP_OK;
  }

  MaybeNotifyTabDidLoad();

  if (navigation_handle->IsSameDocument() &&
      web_contents()->IsDocumentOnLoadCompletedInPrimaryMainFrame()) {
    // Capture whether order extraction is allowed before `was_restored_` is
    // reset to false, since the captured value must persist for the rest of
    // the page's lifetime, e.g. for a later credit card field focus.
    is_order_extraction_allowed_ = is_new_navigation_ || was_restored_;

    // Set `was_restored_` to `false` so that listeners are notified of tab
    // changes after the tab is restored.
    was_restored_ = false;

    // A single-page app can swap to a checkout/thank-you view without a new
    // document load, so extraction must also run from this same-document path.
    MaybeRequestOrderExtractionPatterns();
  }
}

// Called once the primary main frame's document and all its subresources
// have finished loading.
void AdsTabHelper::DocumentOnLoadCompletedInPrimaryMainFrame() {
  if (!ads_service_) {
    return;
  }

  // Capture whether order extraction is allowed before `was_restored_` is
  // cleared below, since the captured value must persist for the rest of
  // the page's lifetime, e.g. for a later credit card field focus.
  is_order_extraction_allowed_ = is_new_navigation_ || was_restored_;

  ProcessNavigation();

  // Set `was_restored_` to `false` so that listeners are notified of tab
  // changes after the tab is restored.
  was_restored_ = false;
}

void AdsTabHelper::MediaStartedPlaying(const MediaPlayerInfo& video_type,
                                       const content::MediaPlayerId& id) {
  started_media_players_.insert(id);

  if (!video_type.has_audio) {
    // Media without an audio track should not suppress ads, as the user is not
    // actively engaged with audible content.
    return;
  }

  PlayerStartedPlayingWithAudio(id);
}

void AdsTabHelper::MediaStoppedPlaying(
    const MediaPlayerInfo& /*video_type*/,
    const content::MediaPlayerId& id,
    WebContentsObserver::MediaStoppedReason /*reason*/) {
  started_media_players_.erase(id);
  PlayerStoppedPlayingWithAudio(id);
}

void AdsTabHelper::MediaMutedStatusChanged(const content::MediaPlayerId& id,
                                           bool muted) {
  if (!started_media_players_.contains(id)) {
    // Only process mute transitions for players that have actually started, to
    // avoid spurious notifications from blocked autoplay or pre-start events.
    return;
  }

  if (muted) {
    PlayerStoppedPlayingWithAudio(id);
  } else {
    PlayerStartedPlayingWithAudio(id);
  }
}

void AdsTabHelper::OnVisibilityChanged(const content::Visibility visibility) {
  const bool last_is_web_contents_visible = is_web_contents_visible_;
  is_web_contents_visible_ = visibility == content::Visibility::VISIBLE;
  if (last_is_web_contents_visible != is_web_contents_visible_) {
    MaybeNotifyTabDidChange();
  }
}

#if !BUILDFLAG(IS_ANDROID)
// TODO(https://github.com/brave/brave-browser/issues/24970): Decouple
// BrowserCollectionObserver.

void AdsTabHelper::OnBrowserActivated(BrowserWindowInterface* /*browser*/) {
  MaybeSetBrowserIsActive();
}

void AdsTabHelper::OnBrowserDeactivated(BrowserWindowInterface* /*browser*/) {
  MaybeSetBrowserIsNoLongerActive();
}
#endif

}  // namespace brave_ads
