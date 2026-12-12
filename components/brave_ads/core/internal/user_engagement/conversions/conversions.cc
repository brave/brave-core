/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions.h"

#include <ranges>
#include <utility>

#include "base/check.h"
#include "base/containers/flat_map.h"
#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "base/trace_event/trace_event.h"
#include "brave/components/brave_ads/core/internal/common/logging_util.h"
#include "brave/components/brave_ads/core/internal/common/time/time_formatting_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/matching_campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_matcher.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_patterns_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_manager.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_builder.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_events.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversion/conversion_builder.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversion/conversion_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions_feature.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions_observer.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions_util.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/ads_constants.h"
#include "url/gurl.h"

namespace brave_ads {

namespace {

// Empty patterns rather than none at all, so the renderer always receives a
// well formed request and simply finds nothing to extract.
void RunCallbackWithoutExtractionRequests(
    Conversions::MaybeGetOrderPatternsCallback callback) {
  OrderIdExtractionRequestInfo order_id_extraction_request;
  order_id_extraction_request.extraction_patterns =
      mojom::OrderIdExtractionPatternsInfo::New();

  OrderValueExtractionRequestInfo order_value_extraction_request;
  order_value_extraction_request.extraction_patterns =
      mojom::OrderValueExtractionPatternsInfo::New();

  std::move(callback).Run(std::move(order_id_extraction_request),
                          std::move(order_value_extraction_request));
}

}  // namespace

Conversions::Conversions() {
  tab_manager_observation_.Observe(&TabManager::GetInstance());
}

Conversions::~Conversions() = default;

void Conversions::AddObserver(ConversionsObserver* const observer) {
  CHECK(observer);

  observers_.AddObserver(observer);
}

void Conversions::RemoveObserver(ConversionsObserver* const observer) {
  CHECK(observer);

  observers_.RemoveObserver(observer);
}

void Conversions::MaybeConvert(int32_t tab_id,
                               const std::vector<GURL>& redirect_chain) {
  CHECK(!redirect_chain.empty());

  BLOG(1, "Checking for campaign conversions");

  // Drawn from a single ever-increasing counter, not incremented per tab, so
  // a number is never reissued even if `tab_id` is later reused.
  const size_t conversion_check_sequence_number =
      ++next_conversion_check_sequence_number_;
  conversion_check_sequence_number_by_tab_id_[tab_id] =
      conversion_check_sequence_number;

  GetCampaignConversions(tab_id, conversion_check_sequence_number,
                         redirect_chain);
}

///////////////////////////////////////////////////////////////////////////////

void Conversions::GetCampaignConversions(
    int32_t tab_id,
    size_t conversion_check_sequence_number,
    const std::vector<GURL>& redirect_chain) {
  campaign_conversions_database_table_.GetUnexpired(base::BindOnce(
      &Conversions::GetCampaignConversionsCallback, weak_factory_.GetWeakPtr(),
      tab_id, conversion_check_sequence_number, redirect_chain));
}

void Conversions::GetCampaignConversionsCallback(
    int32_t tab_id,
    size_t conversion_check_sequence_number,
    const std::vector<GURL>& redirect_chain,
    bool success,
    const CampaignConversionList& campaign_conversions) {
  if (!success) {
    return BLOG(0, "Failed to get campaign conversions");
  }

  if (campaign_conversions.empty()) {
    return BLOG(1, "There are no campaign conversions");
  }

  GetAdEvents(tab_id, conversion_check_sequence_number, redirect_chain,
              campaign_conversions);
}

void Conversions::GetAdEvents(
    int32_t tab_id,
    size_t conversion_check_sequence_number,
    const std::vector<GURL>& redirect_chain,
    const CampaignConversionList& campaign_conversions) {
  ad_events_database_table_.GetUnexpired(
      kAdEventsTimeWindow.Get(),
      base::BindOnce(&Conversions::GetAdEventsCallback,
                     weak_factory_.GetWeakPtr(), tab_id,
                     conversion_check_sequence_number, redirect_chain,
                     campaign_conversions));
}

void Conversions::GetAdEventsCallback(
    int32_t tab_id,
    size_t conversion_check_sequence_number,
    const std::vector<GURL>& redirect_chain,
    const CampaignConversionList& campaign_conversions,
    bool success,
    const AdEventList& ad_events) {
  if (!success) {
    return BLOG(0, "Failed to get ad events");
  }

  CheckForConversions(tab_id, conversion_check_sequence_number, redirect_chain,
                      campaign_conversions, ad_events);
}

bool Conversions::IsCurrentConversionCheckAttempt(
    int32_t tab_id,
    size_t conversion_check_sequence_number) const {
  const size_t* const current_sequence_number =
      base::FindOrNull(conversion_check_sequence_number_by_tab_id_, tab_id);
  return current_sequence_number != nullptr &&
         *current_sequence_number == conversion_check_sequence_number;
}

void Conversions::CheckForConversions(
    int32_t tab_id,
    size_t conversion_check_sequence_number,
    const std::vector<GURL>& redirect_chain,
    const CampaignConversionList& campaign_conversions,
    const AdEventList& ad_events) {
  TRACE_EVENT(kTraceEventCategory, "Conversions::CheckForConversions",
              "redirect_chain", redirect_chain.size(), "campaign_conversions",
              campaign_conversions.size(), "ad_events", ad_events.size());

  // Resolved before anything else touches pending state or cached order
  // details, so a superseded response cannot interfere with a newer one.
  const bool allow_reading_extracted_order =
      IsCurrentConversionCheckAttempt(tab_id, conversion_check_sequence_number);

  const CampaignConversionList matching_campaign_conversions =
      GetMatchingCampaignConversions(campaign_conversions, redirect_chain);

  CampaignConversionBucketMap campaign_conversion_buckets =
      SortCampaignConversionsIntoBuckets(matching_campaign_conversions);

  // Runs even for a superseded check, since pruning depends only on this call's
  // own redirect chain, and a stale key would block later reconversion.
  PruneAttemptedAdEventKeysForTab(tab_id, campaign_conversion_buckets);

  if (matching_campaign_conversions.empty()) {
    return BLOG(1, "There are no matching campaign conversions");
  }

  CampaignConversionCountMap campaign_conversion_counts =
      GetCampaignConversionCounts(ad_events);

  const size_t campaign_conversion_cap = kCampaignConversionCap.Get();

  FilterCampaignConversionBucketsThatExceedTheCap(campaign_conversion_counts,
                                                  campaign_conversion_cap,
                                                  campaign_conversion_buckets);

  BLOG(1, matching_campaign_conversions.size()
              << " out of " << campaign_conversions.size()
              << " matching campaign conversions are sorted into "
              << campaign_conversion_buckets.size() << " buckets");

  // Click-through conversions should take priority over view-through
  // conversions. Ad events are ordered in chronological order by `created_at`;
  // click events are guaranteed to occur after view impression events.
  // Conversions are based on the last touch attribution model.
  bool did_convert = false;

  for (const auto& ad_event : std::views::reverse(ad_events)) {
    // Do we have campaign conversions for this ad event?
    const auto iter = campaign_conversion_buckets.find(ad_event.campaign_id);
    if (iter == campaign_conversion_buckets.cend()) {
      // No, so skip this ad event.
      continue;
    }
    const auto& [campaign_id, campaign_conversion_bucket] = *iter;

    const AdEventConversionResult result = MaybeConvertAdEvent(
        tab_id, redirect_chain, ad_event, campaign_id,
        campaign_conversion_bucket, campaign_conversion_cap,
        campaign_conversion_counts, allow_reading_extracted_order);
    if (result == AdEventConversionResult::kSkipped) {
      // Not yet resolved, so an older ad event for this campaign still gets
      // a chance.
      continue;
    }

    if (result == AdEventConversionResult::kConverted) {
      did_convert = true;
    }

    // Remove the bucket for this campaign now that its most recent
    // qualifying ad event has been resolved, whether newly converted or
    // already attempted, so last-touch attribution deduplicates the
    // remainder of the ad events.
    campaign_conversion_buckets.erase(campaign_id);
  }

  if (!did_convert) {
    BLOG(1, "There were no conversion matches");
  }
}

Conversions::AdEventConversionResult Conversions::MaybeConvertAdEvent(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    const AdEventInfo& ad_event,
    const std::string& campaign_id,
    const CampaignConversionList& campaign_conversion_bucket,
    size_t campaign_conversion_cap,
    CampaignConversionCountMap& campaign_conversion_counts,
    bool allow_reading_extracted_order) {
  // Have we exceeded the limit for campaign conversions?
  if (campaign_conversion_cap > 0 &&
      campaign_conversion_counts[campaign_id] == campaign_conversion_cap) {
    return AdEventConversionResult::kSkipped;
  }

  // Are we allowed to convert this ad event?
  if (!IsAllowedToConvertAdEvent(ad_event)) {
    return AdEventConversionResult::kSkipped;
  }

  // Convert the ad event only if it occurs within the observation window of
  // any matching campaign conversion.
  if (!HasCampaignConversionWithinObservationWindow(campaign_conversion_bucket,
                                                    ad_event)) {
    return AdEventConversionResult::kSkipped;
  }

  // Skip this ad event if it already converted since the tab last matched
  // the pattern, so a refresh cannot inflate the count.
  const AttemptedAdEventKey attempted_ad_event_key =
      BuildAttemptedAdEventKey(ad_event);
  const auto [_, did_insert] =
      attempted_ad_event_keys_by_tab_id_[tab_id][campaign_id].insert(
          attempted_ad_event_key);
  if (!did_insert) {
    return AdEventConversionResult::kAlreadyAttempted;
  }

  const bool should_extract_id = std::ranges::any_of(
      campaign_conversion_bucket, &CampaignConversionInfo::should_extract_id);
  const bool should_extract_value =
      std::ranges::any_of(campaign_conversion_bucket,
                          &CampaignConversionInfo::should_extract_value);

  ConversionAttemptInfo conversion_attempt{
      .ad_event = ad_event,
      .attempted_ad_event_key = attempted_ad_event_key,
      .should_extract_id = should_extract_id,
      .should_extract_value = should_extract_value};

  if (ShouldDeferConversionForOrderExtraction(tab_id, redirect_chain.back(),
                                              should_extract_id,
                                              should_extract_value)) {
    // Hold the ad event back rather than convert it incomplete; flushed once
    // `OnTabExtractedOrder` reports the order is ready.
    deferred_ad_events_by_tab_id_[tab_id].push_back(
        std::move(conversion_attempt));
  } else {
    Convert(tab_id, std::move(conversion_attempt),
            allow_reading_extracted_order);
  }

  // Track the conversion count for this campaign so later checks can
  // enforce the cap.
  ++campaign_conversion_counts[campaign_id];

  return AdEventConversionResult::kConverted;
}

void Conversions::PruneAttemptedAdEventKeysForTab(
    int32_t tab_id,
    const CampaignConversionBucketMap& campaign_conversion_buckets) {
  auto* const ad_event_keys_by_campaign_id =
      base::FindOrNull(attempted_ad_event_keys_by_tab_id_, tab_id);
  if (!ad_event_keys_by_campaign_id) {
    return;
  }

  base::EraseIf(
      *ad_event_keys_by_campaign_id,
      [&campaign_conversion_buckets](const auto& attempted_ad_event_keys) {
        const auto& [campaign_id, ad_event_keys] = attempted_ad_event_keys;
        return !campaign_conversion_buckets.contains(campaign_id);
      });
}

base::flat_set<AttemptedAdEventKey>* Conversions::FindAttemptedAdEventKeys(
    int32_t tab_id,
    const std::string& campaign_id) {
  auto* const ad_event_keys_by_campaign_id =
      base::FindOrNull(attempted_ad_event_keys_by_tab_id_, tab_id);
  if (!ad_event_keys_by_campaign_id) {
    return nullptr;
  }

  return base::FindOrNull(*ad_event_keys_by_campaign_id, campaign_id);
}

void Conversions::Convert(int32_t tab_id,
                          ConversionAttemptInfo conversion_attempt,
                          bool allow_reading_extracted_order) {
  // Read once here, not at the async write, since a later conversion could
  // overwrite it first; skipped when the page is no longer current, since a
  // superseded check's own cached order can no longer be trusted.
  ExtractedOrderInfo extracted_order;
  if (allow_reading_extracted_order) {
    if (std::optional<TabInfo> tab =
            TabManager::GetInstance().MaybeGetForId(tab_id)) {
      // Each campaign keeps its own cached order, so a different campaign's
      // extraction, or an earlier page's that this campaign already used,
      // can never be attributed to this one.
      if (const auto* const campaign_extracted_order =
              base::FindOrNull(tab->extracted_orders_by_campaign_id,
                               conversion_attempt.ad_event.campaign_id)) {
        extracted_order = *campaign_extracted_order;
      }
    }
  }

  // Only attach what this campaign itself requested, since the tab's cached
  // order can belong to a different campaign's extraction request.
  if (!conversion_attempt.should_extract_id) {
    extracted_order.id.reset();
  }
  if (!conversion_attempt.should_extract_value) {
    extracted_order.value.reset();
    extracted_order.currency.reset();
  }

  AdEventInfo rebuilt_ad_event = RebuildAdEvent(
      conversion_attempt.ad_event, mojom::ConfirmationType::kConversion,
      /*created_at=*/base::Time::Now());
  rebuilt_ad_event.has_order_id = extracted_order.id.has_value();
  rebuilt_ad_event.has_order_value = extracted_order.value.has_value();

  RecordAdEvent(
      rebuilt_ad_event,
      base::BindOnce(&Conversions::ConvertCallback, weak_factory_.GetWeakPtr(),
                     tab_id, std::move(conversion_attempt),
                     std::move(extracted_order)));
}

void Conversions::ConvertCallback(
    int32_t tab_id,
    const ConversionAttemptInfo& conversion_attempt,
    ExtractedOrderInfo extracted_order,
    bool success) {
  if (!success) {
    BLOG(0, "Failed to record ad conversion event");

    // Remove the attempt so this ad event can be retried, without
    // resurrecting state for a tab that has since closed. The cached order
    // details are left untouched for that retry to use.
    if (auto* const ad_event_keys = FindAttemptedAdEventKeys(
            tab_id, conversion_attempt.ad_event.campaign_id)) {
      ad_event_keys->erase(conversion_attempt.attempted_ad_event_key);
    }

    return NotifyFailedToConvertAd(
        conversion_attempt.ad_event.creative_instance_id);
  }

  // The tab's cached order for this campaign is deliberately left in place,
  // so a duplicate conversion would carry the same order details. Only a
  // navigation to a different site clears it, via `TabManager`.
  ConversionInfo conversion = BuildConversion(conversion_attempt.ad_event);
  conversion.extracted_order = std::move(extracted_order);

  NotifyDidConvertAd(conversion);
}

void Conversions::NotifyDidConvertAd(const ConversionInfo& conversion) {
  observers_.Notify(&ConversionsObserver::OnDidConvertAd, conversion);
}

void Conversions::NotifyFailedToConvertAd(
    const std::string& creative_instance_id) {
  observers_.Notify(&ConversionsObserver::OnFailedToConvertAd,
                    creative_instance_id);
}

void Conversions::MaybeGetOrderPatterns(
    int32_t tab_id,
    const GURL& url,
    std::optional<std::string> detected_language,
    MaybeGetOrderPatternsCallback callback) {
  CHECK(url.is_valid());

  campaign_conversions_database_table_.GetUnexpired(base::BindOnce(
      &Conversions::MaybeGetOrderPatternsForCampaignConversionsCallback,
      weak_factory_.GetWeakPtr(), tab_id, url, std::move(detected_language),
      std::move(callback)));
}

void Conversions::MaybeGetOrderPatternsForCampaignConversionsCallback(
    int32_t tab_id,
    const GURL& url,
    std::optional<std::string> detected_language,
    MaybeGetOrderPatternsCallback callback,
    bool success,
    const CampaignConversionList& campaign_conversions) {
  if (!success || campaign_conversions.empty()) {
    return RunCallbackWithoutExtractionRequests(std::move(callback));
  }

  ad_events_database_table_.GetUnexpired(
      kAdEventsTimeWindow.Get(),
      base::BindOnce(&Conversions::MaybeGetOrderPatternsForAdEventsCallback,
                     weak_factory_.GetWeakPtr(), tab_id, url,
                     std::move(detected_language), std::move(callback),
                     campaign_conversions));
}

void Conversions::MaybeGetOrderPatternsForAdEventsCallback(
    int32_t tab_id,
    const GURL& url,
    std::optional<std::string> detected_language,
    MaybeGetOrderPatternsCallback callback,
    const CampaignConversionList& campaign_conversions,
    bool success,
    const AdEventList& ad_events) {
  if (!success) {
    return RunCallbackWithoutExtractionRequests(std::move(callback));
  }

  const OrderExtractionInfo order_extraction =
      GetOrderExtraction(campaign_conversions, ad_events, url);
  if (!order_extraction.should_extract_id &&
      !order_extraction.should_extract_value) {
    return RunCallbackWithoutExtractionRequests(std::move(callback));
  }

  // Empty until the component delivers a valid resource, see
  // `OrderExtractionPatternsResource`.
  const OrderExtractionPatternsInfo& order_extraction_patterns =
      order_extraction_patterns_resource_.GetPatterns();

  const std::vector<std::string> site_candidates = BuildSiteCandidates(url);

  // Chosen once for both fields, so a page's settings always come from one
  // site level rather than mixing fields across levels.
  const std::optional<std::string> site = ResolveSiteForCandidates(
      order_extraction_patterns.id, order_extraction_patterns.value,
      site_candidates);

  // With no value, tries every language in schema order; see
  // `MaybeGetOrderPatterns`.
  const std::optional<std::string> language = std::move(detected_language);

  // Flattening only runs for a requested field, so the renderer gets empty
  // patterns, and skips real extraction work, for the other one.
  OrderIdExtractionRequestInfo order_id_extraction_request;
  order_id_extraction_request.should_extract =
      order_extraction.should_extract_id;
  order_id_extraction_request.extraction_patterns =
      order_extraction.should_extract_id
          ? ToOrderIdExtractionPatterns(order_extraction_patterns.id, site,
                                        order_extraction.matched_id_page_types,
                                        language)
          : mojom::OrderIdExtractionPatternsInfo::New();

  OrderValueExtractionRequestInfo order_value_extraction_request;
  order_value_extraction_request.should_extract =
      order_extraction.should_extract_value;
  order_value_extraction_request.extraction_patterns =
      order_extraction.should_extract_value
          ? ToOrderValueExtractionPatterns(
                order_extraction_patterns.value, site,
                order_extraction.matched_value_page_types, language)
          : mojom::OrderValueExtractionPatternsInfo::New();

  // So the result can be tagged to the specific campaigns that asked for it,
  // not just the page as a whole; see
  // `TabManager::OnNotifyOrderExtractionHasResolved`.
  for (const MatchingCampaignConversionInfo& matching_campaign_conversion :
       order_extraction.matching_campaign_conversions) {
    if (matching_campaign_conversion.should_extract_id) {
      order_id_extraction_request.campaign_ids.push_back(
          matching_campaign_conversion.campaign_id);
    }
    if (matching_campaign_conversion.should_extract_value) {
      order_value_extraction_request.campaign_ids.push_back(
          matching_campaign_conversion.campaign_id);
    }
  }

  // The tab may have moved on while the campaign conversions and ad events DB
  // reads were in flight, so skip marking pending for a page it left.
  const std::optional<TabInfo> tab =
      TabManager::GetInstance().MaybeGetForId(tab_id);
  if (!tab || tab->redirect_chain.empty() ||
      tab->redirect_chain.back() != url) {
    return RunCallbackWithoutExtractionRequests(std::move(callback));
  }

  MarkOrderExtractionPending(tab_id, order_extraction.should_extract_id,
                             order_extraction.should_extract_value);

  std::move(callback).Run(std::move(order_id_extraction_request),
                          std::move(order_value_extraction_request));
}

void Conversions::MarkOrderExtractionPending(int32_t tab_id,
                                             bool should_extract_id,
                                             bool should_extract_value) {
  if (should_extract_id) {
    tab_ids_awaiting_extracted_order_id_.insert(tab_id);
  }
  if (should_extract_value) {
    tab_ids_awaiting_extracted_order_value_.insert(tab_id);
  }
}

bool Conversions::ShouldDeferConversionForOrderExtraction(
    int32_t tab_id,
    const GURL& url,
    bool should_extract_id,
    bool should_extract_value) {
  if (!url.SchemeIsCryptographic()) {
    // Extraction is never attempted for a non-HTTPS page, so a deferral
    // here could never resolve; see
    // `AdsTabHelper::RequestOrderExtractionPatterns`.
    return false;
  }

  // A conversion check that resumes after the tab has already moved past
  // this page must not mark pending on its behalf -- the page it would be
  // waiting for is already gone, so convert now with whatever is cached
  // instead of waiting for an extraction that will never arrive.
  const std::optional<TabInfo> tab =
      TabManager::GetInstance().MaybeGetForId(tab_id);
  if (!tab || tab->redirect_chain.empty() ||
      tab->redirect_chain.back() != url) {
    return false;
  }

  // Checked before calling `MarkOrderExtractionPending`, so a field that
  // already resolved for this page isn't defeated by this call's own marking.
  const bool still_needs_id =
      should_extract_id &&
      !tab_ids_with_resolved_extracted_order_id_.contains(tab_id);
  const bool still_needs_value =
      should_extract_value &&
      !tab_ids_with_resolved_extracted_order_value_.contains(tab_id);

  if (still_needs_id || still_needs_value) {
    MarkOrderExtractionPending(tab_id, still_needs_id, still_needs_value);
  }

  return still_needs_id || still_needs_value;
}

void Conversions::FlushDeferredConversionsForTab(int32_t tab_id) {
  auto iter = deferred_ad_events_by_tab_id_.find(tab_id);
  if (iter == deferred_ad_events_by_tab_id_.cend()) {
    return;
  }

  std::vector<ConversionAttemptInfo> deferred_conversions =
      std::move(iter->second);
  deferred_ad_events_by_tab_id_.erase(iter);

  // Releases only a deferred conversion whose own requested field the
  // caller already cleared from the pending sets below, leaving one still
  // awaiting its other field deferred rather than tying its release to an
  // unrelated field.
  std::vector<ConversionAttemptInfo> still_deferred_conversions;
  for (auto& deferred_conversion : deferred_conversions) {
    const bool is_awaiting_id =
        deferred_conversion.should_extract_id &&
        tab_ids_awaiting_extracted_order_id_.contains(tab_id);
    const bool is_awaiting_value =
        deferred_conversion.should_extract_value &&
        tab_ids_awaiting_extracted_order_value_.contains(tab_id);
    if (is_awaiting_id || is_awaiting_value) {
      still_deferred_conversions.push_back(std::move(deferred_conversion));
      continue;
    }

    // Not subject to the async conversion-check race `Convert`'s other
    // caller guards against, so always safe to read.
    Convert(tab_id, std::move(deferred_conversion),
            /*allow_reading_extracted_order=*/true);
  }

  if (!still_deferred_conversions.empty()) {
    deferred_ad_events_by_tab_id_[tab_id] =
        std::move(still_deferred_conversions);
  }
}

void Conversions::OnDidOpenNewTab(const TabInfo& tab) {
  // `TabManager` fires this, not `OnTabDidChange`, for a tab's very first
  // navigation, e.g. an ad opening straight into a new tab.
  tab_ids_awaiting_extracted_order_id_.erase(tab.id);
  tab_ids_awaiting_extracted_order_value_.erase(tab.id);
  tab_ids_with_resolved_extracted_order_id_.erase(tab.id);
  tab_ids_with_resolved_extracted_order_value_.erase(tab.id);
  FlushDeferredConversionsForTab(tab.id);

  MaybeConvert(tab.id, tab.redirect_chain);
}

void Conversions::OnTabDidChange(const TabInfo& tab) {
  // A conversion deferred for the page just navigated away from can never
  // resolve, so flush it best-effort rather than leave it stuck forever.
  tab_ids_awaiting_extracted_order_id_.erase(tab.id);
  tab_ids_awaiting_extracted_order_value_.erase(tab.id);
  tab_ids_with_resolved_extracted_order_id_.erase(tab.id);
  tab_ids_with_resolved_extracted_order_value_.erase(tab.id);
  FlushDeferredConversionsForTab(tab.id);

  // `TabManager` only calls this for a genuine new navigation, never a
  // reload, back/forward, or restored tab; `OnTabOrderExtractionWillNotResolve`
  // is what catches those instead.
  MaybeConvert(tab.id, tab.redirect_chain);
}

void Conversions::OnTabExtractedOrder(
    const TabInfo& tab,
    ExtractedOrderFieldType extracted_order_field_type) {
  switch (extracted_order_field_type) {
    case ExtractedOrderFieldType::kId: {
      tab_ids_awaiting_extracted_order_id_.erase(tab.id);
      tab_ids_with_resolved_extracted_order_id_.insert(tab.id);
      break;
    }
    case ExtractedOrderFieldType::kValue: {
      tab_ids_awaiting_extracted_order_value_.erase(tab.id);
      tab_ids_with_resolved_extracted_order_value_.insert(tab.id);
      break;
    }
  }

  FlushDeferredConversionsForTab(tab.id);
}

void Conversions::OnTabOrderExtractionWillNotResolve(int32_t tab_id) {
  // A reload or back/forward navigation abandons the page an outstanding
  // extraction was for, without `OnTabDidChange` ever firing for it; this
  // is the only other point that can report it will never resolve.
  tab_ids_awaiting_extracted_order_id_.erase(tab_id);
  tab_ids_awaiting_extracted_order_value_.erase(tab_id);
  tab_ids_with_resolved_extracted_order_id_.erase(tab_id);
  tab_ids_with_resolved_extracted_order_value_.erase(tab_id);

  FlushDeferredConversionsForTab(tab_id);
}

void Conversions::OnDidCloseTab(int32_t tab_id) {
  attempted_ad_event_keys_by_tab_id_.erase(tab_id);
  // Safe to erase, since a conversion check for a reused `tab_id` draws a
  // fresh sequence number that no pending callback can already hold.
  conversion_check_sequence_number_by_tab_id_.erase(tab_id);
  tab_ids_with_resolved_extracted_order_id_.erase(tab_id);
  tab_ids_with_resolved_extracted_order_value_.erase(tab_id);

  // A conversion deferred for the closed tab can never resolve either, so
  // flush it best-effort the same as `OnTabDidChange` rather than drop it.
  tab_ids_awaiting_extracted_order_id_.erase(tab_id);
  tab_ids_awaiting_extracted_order_value_.erase(tab_id);
  FlushDeferredConversionsForTab(tab_id);
}

}  // namespace brave_ads
