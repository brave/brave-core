/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/services/bat_ads/bat_ads_client_notifier_impl.h"

#include <utility>

#include "base/check.h"
#include "base/values.h"
#include "ui/base/page_transition_types.h"

namespace bat_ads {

BatAdsClientNotifierImpl::BatAdsClientNotifierImpl(
    mojo::PendingReceiver<mojom::BatAdsClientNotifier>
        bat_ads_client_notifier_pending_receiver)
    : bat_ads_client_notifier_pending_receiver_(
          std::move(bat_ads_client_notifier_pending_receiver)) {
  bat_ads_client_notifier_receiver_.Bind(
      std::move(bat_ads_client_notifier_pending_receiver_));
}

BatAdsClientNotifierImpl::~BatAdsClientNotifierImpl() = default;

void BatAdsClientNotifierImpl::AddObserver(
    brave_ads::AdsClientNotifierObserver* observer) {
  CHECK(observer);

  ads_client_notifier_.AddObserver(observer);
}

void BatAdsClientNotifierImpl::RemoveObserver(
    brave_ads::AdsClientNotifierObserver* observer) {
  CHECK(observer);

  ads_client_notifier_.RemoveObserver(observer);
}

void BatAdsClientNotifierImpl::NotifyPendingObservers() {
  ads_client_notifier_.NotifyPendingObservers();
}

void BatAdsClientNotifierImpl::NotifyDidInitializeAds() {
  ads_client_notifier_.NotifyDidInitializeAds();
}

void BatAdsClientNotifierImpl::NotifyPrefDidChange(const std::string& path) {
  ads_client_notifier_.NotifyPrefDidChange(path);
}

void BatAdsClientNotifierImpl::NotifyResourceComponentDidChange(
    const std::string& manifest_version,
    const std::string& id) {
  ads_client_notifier_.NotifyResourceComponentDidChange(manifest_version, id);
}

void BatAdsClientNotifierImpl::NotifyDidUnregisterResourceComponent(
    const std::string& id) {
  ads_client_notifier_.NotifyDidUnregisterResourceComponent(id);
}

void BatAdsClientNotifierImpl::NotifySponsoredContentComponentDidChange(
    std::optional<base::DictValue> value) {
  ads_client_notifier_.NotifySponsoredContentComponentDidChange(
      std::move(value));
}

void BatAdsClientNotifierImpl::NotifyDidUnregisterSponsoredContentComponent() {
  ads_client_notifier_.NotifyDidUnregisterSponsoredContentComponent();
}

void BatAdsClientNotifierImpl::NotifyRewardsWalletDidUpdate(
    const std::string& payment_id,
    const std::string& recovery_seed_base64) {
  ads_client_notifier_.NotifyRewardsWalletDidUpdate(payment_id,
                                                    recovery_seed_base64);
}

void BatAdsClientNotifierImpl::NotifyTabTextContentDidChange(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    const std::string& text) {
  ads_client_notifier_.NotifyTabTextContentDidChange(tab_id, redirect_chain,
                                                     text);
}

void BatAdsClientNotifierImpl::NotifyTabDidStartPlayingMedia(int32_t tab_id) {
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(tab_id);
}

void BatAdsClientNotifierImpl::NotifyTabDidStopPlayingMedia(int32_t tab_id) {
  ads_client_notifier_.NotifyTabDidStopPlayingMedia(tab_id);
}

void BatAdsClientNotifierImpl::NotifyTabDidChange(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    bool is_new_navigation,
    bool is_restoring,
    bool is_visible) {
  ads_client_notifier_.NotifyTabDidChange(
      tab_id, redirect_chain, is_new_navigation, is_restoring, is_visible);
}

void BatAdsClientNotifierImpl::NotifyTabDidLoad(int32_t tab_id,
                                                int http_status_code) {
  ads_client_notifier_.NotifyTabDidLoad(tab_id, http_status_code);
}

void BatAdsClientNotifierImpl::NotifyTabDidFailToLoad(int32_t tab_id) {
  ads_client_notifier_.NotifyTabDidFailToLoad(tab_id);
}

void BatAdsClientNotifierImpl::NotifyDidCloseTab(int32_t tab_id) {
  ads_client_notifier_.NotifyDidCloseTab(tab_id);
}

void BatAdsClientNotifierImpl::NotifyOrderExtractionHasResolved(
    int32_t tab_id,
    const GURL& extracted_for_url,
    const std::vector<std::string>& id_extraction_campaign_ids,
    const std::vector<std::string>& value_extraction_campaign_ids,
    bool id_requested,
    const std::optional<std::string>& id,
    bool value_requested,
    const std::optional<std::string>& value,
    const std::optional<std::string>& currency) {
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      tab_id, extracted_for_url, id_extraction_campaign_ids,
      value_extraction_campaign_ids, id_requested, id, value_requested, value,
      currency);
}

void BatAdsClientNotifierImpl::NotifyOrderExtractionWillNotResolve(
    int32_t tab_id) {
  ads_client_notifier_.NotifyOrderExtractionWillNotResolve(tab_id);
}

void BatAdsClientNotifierImpl::NotifyUserGestureEventTriggered(
    int32_t page_transition) {
  if (ui::IsValidPageTransitionType(page_transition)) {
    ads_client_notifier_.NotifyUserGestureEventTriggered(
        static_cast<ui::PageTransition>(page_transition));
  }
}

void BatAdsClientNotifierImpl::NotifyUserDidBecomeIdle() {
  ads_client_notifier_.NotifyUserDidBecomeIdle();
}

void BatAdsClientNotifierImpl::NotifyUserDidBecomeActive(
    base::TimeDelta idle_time,
    bool screen_was_locked) {
  ads_client_notifier_.NotifyUserDidBecomeActive(idle_time, screen_was_locked);
}

void BatAdsClientNotifierImpl::NotifyBrowserDidEnterForeground() {
  ads_client_notifier_.NotifyBrowserDidEnterForeground();
}

void BatAdsClientNotifierImpl::NotifyBrowserDidEnterBackground() {
  ads_client_notifier_.NotifyBrowserDidEnterBackground();
}

void BatAdsClientNotifierImpl::NotifyBrowserDidBecomeActive() {
  ads_client_notifier_.NotifyBrowserDidBecomeActive();
}

void BatAdsClientNotifierImpl::NotifyBrowserDidResignActive() {
  ads_client_notifier_.NotifyBrowserDidResignActive();
}

void BatAdsClientNotifierImpl::NotifyDidSolveAdaptiveCaptcha() {
  ads_client_notifier_.NotifyDidSolveAdaptiveCaptcha();
}

}  // namespace bat_ads
