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

  GetCampaignConversions(tab_id, redirect_chain);
}

///////////////////////////////////////////////////////////////////////////////

void Conversions::GetCampaignConversions(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain) {
  campaign_conversions_database_table_.GetUnexpired(
      base::BindOnce(&Conversions::GetCampaignConversionsCallback,
                     weak_factory_.GetWeakPtr(), tab_id, redirect_chain));
}

void Conversions::GetCampaignConversionsCallback(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    bool success,
    const CampaignConversionList& campaign_conversions) {
  if (!success) {
    return BLOG(0, "Failed to get campaign conversions");
  }

  if (campaign_conversions.empty()) {
    return BLOG(1, "There are no campaign conversions");
  }

  GetAdEvents(tab_id, redirect_chain, campaign_conversions);
}

void Conversions::GetAdEvents(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    const CampaignConversionList& campaign_conversions) {
  ad_events_database_table_.GetUnexpired(
      kAdEventsTimeWindow.Get(),
      base::BindOnce(&Conversions::GetAdEventsCallback,
                     weak_factory_.GetWeakPtr(), tab_id, redirect_chain,
                     campaign_conversions));
}

void Conversions::GetAdEventsCallback(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    const CampaignConversionList& campaign_conversions,
    bool success,
    const AdEventList& ad_events) {
  if (!success) {
    return BLOG(0, "Failed to get ad events");
  }

  CheckForConversions(tab_id, redirect_chain, campaign_conversions, ad_events);
}

void Conversions::CheckForConversions(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    const CampaignConversionList& campaign_conversions,
    const AdEventList& ad_events) {
  TRACE_EVENT(kTraceEventCategory, "Conversions::CheckForConversions",
              "redirect_chain", redirect_chain.size(), "campaign_conversions",
              campaign_conversions.size(), "ad_events", ad_events.size());

  const CampaignConversionList matching_campaign_conversions =
      GetMatchingCampaignConversions(campaign_conversions, redirect_chain);

  CampaignConversionBucketMap campaign_conversion_buckets =
      SortCampaignConversionsIntoBuckets(matching_campaign_conversions);

  // Must run even when nothing matches, as navigating to an unrelated page
  // is exactly when a tab's stale attempted ad events need pruning.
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

    // Have we exceeded the limit for campaign conversions?
    if (campaign_conversion_cap > 0 &&
        campaign_conversion_counts[campaign_id] == campaign_conversion_cap) {
      continue;
    }

    // Yes, so are we allowed to convert this ad event?
    if (!IsAllowedToConvertAdEvent(ad_event)) {
      // No, so skip this ad event.
      continue;
    }

    // Yes, so convert the ad event if it occurs within the observation
    // window of any matching campaign conversion.
    if (!HasCampaignConversionWithinObservationWindow(
            campaign_conversion_bucket, ad_event)) {
      continue;
    }

    // Skip this ad event if it already converted since the tab last
    // matched the pattern, so a refresh cannot inflate the count.
    const AttemptedAdEventKey ad_event_key = BuildAttemptedAdEventKey(ad_event);
    const auto [_, did_insert] =
        attempted_ad_event_keys_by_tab_id_[tab_id][campaign_id].insert(
            ad_event_key);
    if (did_insert) {
      if (ShouldDeferConversionForOrderExtraction(tab_id, redirect_chain.back(),
                                                  campaign_conversion_bucket)) {
        // Hold the ad event back rather than convert it incomplete; flushed
        // once `OnTabExtractedOrder` reports the order is ready.
        deferred_ad_events_by_tab_id_[tab_id].emplace_back(ad_event,
                                                           ad_event_key);
      } else {
        Convert(tab_id, ad_event, ad_event_key);
      }

      did_convert = true;

      // Track the conversion count for this campaign so later checks can
      // enforce the cap.
      ++campaign_conversion_counts[campaign_id];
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
                          const AdEventInfo& ad_event,
                          const AttemptedAdEventKey& ad_event_key) {
  // Some checkout flows only show the order ID/value on an earlier page than
  // the one that matches the conversion URL pattern, so by this point order
  // extraction, if requested, has already resolved. Read it once here, not
  // when `RecordAdEvent` below finishes, since a later extraction on this
  // same tab could overwrite it first.
  ExtractedOrderInfo extracted_order;
  if (const std::optional<TabInfo> tab =
          TabManager::GetInstance().MaybeGetForId(tab_id)) {
    extracted_order = tab->extracted_order;
  }

  RecordAdEvent(RebuildAdEvent(ad_event, mojom::ConfirmationType::kConversion,
                               /*created_at=*/base::Time::Now()),
                base::BindOnce(&Conversions::ConvertCallback,
                               weak_factory_.GetWeakPtr(), tab_id, ad_event,
                               ad_event_key, std::move(extracted_order)));
}

void Conversions::ConvertCallback(int32_t tab_id,
                                  const AdEventInfo& ad_event,
                                  const AttemptedAdEventKey& ad_event_key,
                                  ExtractedOrderInfo extracted_order,
                                  bool success) {
  if (!success) {
    BLOG(0, "Failed to record ad conversion event");

    // Remove the attempt so this ad event can be retried, without
    // resurrecting state for a tab that has since closed.
    if (auto* const ad_event_keys =
            FindAttemptedAdEventKeys(tab_id, ad_event.campaign_id)) {
      ad_event_keys->erase(ad_event_key);
    }

    return NotifyFailedToConvertAd(ad_event.creative_instance_id);
  }

  ConversionInfo conversion = BuildConversion(ad_event);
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
    return std::move(callback).Run(
        /*should_extract_id=*/false,
        mojom::OrderIdExtractionPatternsInfo::New(),
        /*should_extract_value=*/false,
        mojom::OrderValueExtractionPatternsInfo::New());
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
    return std::move(callback).Run(
        /*should_extract_id=*/false,
        mojom::OrderIdExtractionPatternsInfo::New(),
        /*should_extract_value=*/false,
        mojom::OrderValueExtractionPatternsInfo::New());
  }

  const OrderExtractionInfo order_extraction =
      GetOrderExtraction(campaign_conversions, ad_events, url);
  if (!order_extraction.should_extract_id &&
      !order_extraction.should_extract_value) {
    return std::move(callback).Run(
        /*should_extract_id=*/false,
        mojom::OrderIdExtractionPatternsInfo::New(),
        /*should_extract_value=*/false,
        mojom::OrderValueExtractionPatternsInfo::New());
  }

  // Falls back to the compiled-in default patterns until the component
  // delivers a real set, see `OrderExtractionPatternsResource`.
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
  mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      order_extraction.should_extract_id
          ? ToOrderIdExtractionPatterns(order_extraction_patterns.id, site,
                                        order_extraction.matched_id_page_types,
                                        language)
          : mojom::OrderIdExtractionPatternsInfo::New();

  mojom::OrderValueExtractionPatternsInfoPtr order_value_extraction_patterns =
      order_extraction.should_extract_value
          ? ToOrderValueExtractionPatterns(
                order_extraction_patterns.value, site,
                order_extraction.matched_value_page_types, language)
          : mojom::OrderValueExtractionPatternsInfo::New();

  // The tab may have navigated away while the two DB reads above were in
  // flight; marking pending for a page it is no longer on could never
  // resolve, since `AdsTabHelper` would reject the patterns as stale too.
  const std::optional<TabInfo> tab =
      TabManager::GetInstance().MaybeGetForId(tab_id);
  if (!tab || tab->redirect_chain.empty() ||
      tab->redirect_chain.back() != url) {
    return std::move(callback).Run(
        /*should_extract_id=*/false,
        mojom::OrderIdExtractionPatternsInfo::New(),
        /*should_extract_value=*/false,
        mojom::OrderValueExtractionPatternsInfo::New());
  }

  MarkOrderExtractionPending(tab_id, order_extraction.should_extract_id,
                             order_extraction.should_extract_value);

  std::move(callback).Run(order_extraction.should_extract_id,
                          std::move(order_id_extraction_patterns),
                          order_extraction.should_extract_value,
                          std::move(order_value_extraction_patterns));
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

bool Conversions::IsOrderExtractionPendingForTab(int32_t tab_id) const {
  return tab_ids_awaiting_extracted_order_id_.contains(tab_id) ||
         tab_ids_awaiting_extracted_order_value_.contains(tab_id);
}

bool Conversions::ShouldDeferConversionForOrderExtraction(
    int32_t tab_id,
    const GURL& url,
    const CampaignConversionList& campaign_conversion_bucket) {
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

  const bool should_extract_id = std::ranges::any_of(
      campaign_conversion_bucket, &CampaignConversionInfo::should_extract_id);
  const bool should_extract_value =
      std::ranges::any_of(campaign_conversion_bucket,
                          &CampaignConversionInfo::should_extract_value);

  // Checked before marking, so a field that already resolved for this page
  // -- even before this is the first call to ask about it -- isn't defeated
  // by this call's own marking below.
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
  tab_ids_awaiting_extracted_order_id_.erase(tab_id);
  tab_ids_awaiting_extracted_order_value_.erase(tab_id);

  auto iter = deferred_ad_events_by_tab_id_.find(tab_id);
  if (iter == deferred_ad_events_by_tab_id_.cend()) {
    return;
  }

  std::vector<std::pair<AdEventInfo, AttemptedAdEventKey>> deferred_ad_events =
      std::move(iter->second);
  deferred_ad_events_by_tab_id_.erase(iter);

  // Converts with whatever order extraction resolved, if any, by now; see
  // `OnTabDidChange` and `OnDidCloseTab` for the cases where it never does.
  for (const auto& [ad_event, ad_event_key] : deferred_ad_events) {
    Convert(tab_id, ad_event, ad_event_key);
  }
}

void Conversions::OnDidOpenNewTab(const TabInfo& tab) {
  // `TabManager` fires this, not `OnTabDidChange`, for a tab's very first
  // navigation, e.g. an ad opening straight into a new tab.
  tab_ids_with_resolved_extracted_order_id_.erase(tab.id);
  tab_ids_with_resolved_extracted_order_value_.erase(tab.id);

  FlushDeferredConversionsForTab(tab.id);
  MaybeConvert(tab.id, tab.redirect_chain);
}

void Conversions::OnTabDidChange(const TabInfo& tab) {
  // A conversion deferred for the page just navigated away from can never
  // resolve, so flush it best-effort rather than leave it stuck forever.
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

  if (IsOrderExtractionPendingForTab(tab.id)) {
    // Still waiting on the other field.
    return;
  }

  FlushDeferredConversionsForTab(tab.id);
}

void Conversions::OnTabOrderExtractionWillNotResolve(int32_t tab_id) {
  // A reload or back/forward navigation abandons the page an outstanding
  // extraction was for, without `OnTabDidChange` ever firing for it; this
  // is the only other point that can report it will never resolve.
  tab_ids_with_resolved_extracted_order_id_.erase(tab_id);
  tab_ids_with_resolved_extracted_order_value_.erase(tab_id);

  FlushDeferredConversionsForTab(tab_id);
}

void Conversions::OnDidCloseTab(int32_t tab_id) {
  attempted_ad_event_keys_by_tab_id_.erase(tab_id);
  tab_ids_with_resolved_extracted_order_id_.erase(tab_id);
  tab_ids_with_resolved_extracted_order_value_.erase(tab_id);

  // A conversion deferred for the closed tab can never resolve either, so
  // flush it best-effort the same as `OnTabDidChange` rather than drop it.
  FlushDeferredConversionsForTab(tab_id);
}

}  // namespace brave_ads
