/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversions.h"

#include <ranges>
#include <utility>

#include "base/check.h"
#include "base/containers/flat_set.h"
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

// With no validation pattern, any extracted ID would be discarded by
// `OrderFetcher`'s authoritative check anyway, and with neither a selector
// nor a regex nothing can resolve at all; either way, asking the renderer
// to extract from the DOM is wasted work.
bool CanExtractOrderId(
    const mojom::OrderIdExtractionPatternsInfo& order_id_extraction_patterns) {
  return order_id_extraction_patterns.validation_pattern &&
         (!order_id_extraction_patterns.selectors.empty() ||
          !order_id_extraction_patterns.regexes.empty());
}

// A selector alone can resolve a value without a currency, whereas the
// regex fallback path needs both a currency and a keyword regex to resolve.
bool CanExtractOrderValue(const mojom::OrderValueExtractionPatternsInfo&
                              order_value_extraction_patterns) {
  return !order_value_extraction_patterns.selectors.empty() ||
         (!order_value_extraction_patterns.currency_regexes.empty() &&
          !order_value_extraction_patterns.keyword_regexes.empty());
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
  // a number is never reissued even if `tab_id` is later reused; see
  // `AdsTabHelper::OnDiscardContents`.
  const size_t conversion_check_sequence_number =
      ++next_conversion_check_sequence_number_;
  conversion_check_sequence_number_by_tab_id_[tab_id] =
      conversion_check_sequence_number;

  GetCampaignConversionsAndAdEvents(base::BindOnce(
      &Conversions::GetCampaignConversionsAndAdEventsForConversionCheckCallback,
      weak_factory_.GetWeakPtr(), tab_id, conversion_check_sequence_number,
      redirect_chain));
}

///////////////////////////////////////////////////////////////////////////////

void Conversions::GetCampaignConversionsAndAdEvents(
    CampaignConversionsAndAdEventsCallback callback) {
  campaign_conversions_database_table_.GetUnexpired(
      base::BindOnce(&Conversions::GetCampaignConversionsCallback,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void Conversions::GetCampaignConversionsCallback(
    CampaignConversionsAndAdEventsCallback callback,
    bool success,
    const CampaignConversionList& campaign_conversions) {
  if (!success) {
    BLOG(0, "Failed to get campaign conversions");

    return std::move(callback).Run(/*success=*/false,
                                   /*campaign_conversions=*/{},
                                   /*ad_events=*/{});
  }

  if (campaign_conversions.empty()) {
    BLOG(1, "There are no campaign conversions");

    return std::move(callback).Run(/*success=*/true,
                                   /*campaign_conversions=*/{},
                                   /*ad_events=*/{});
  }

  ad_events_database_table_.GetUnexpired(
      kAdEventsTimeWindow.Get(),
      base::BindOnce(&Conversions::GetAdEventsCallback,
                     weak_factory_.GetWeakPtr(), campaign_conversions,
                     std::move(callback)));
}

void Conversions::GetAdEventsCallback(
    CampaignConversionList campaign_conversions,
    CampaignConversionsAndAdEventsCallback callback,
    bool success,
    const AdEventList& ad_events) {
  if (!success) {
    BLOG(0, "Failed to get ad events");

    return std::move(callback).Run(/*success=*/false,
                                   /*campaign_conversions=*/{},
                                   /*ad_events=*/{});
  }

  std::move(callback).Run(/*success=*/true, std::move(campaign_conversions),
                          ad_events);
}

void Conversions::GetCampaignConversionsAndAdEventsForConversionCheckCallback(
    int32_t tab_id,
    size_t conversion_check_sequence_number,
    std::vector<GURL> redirect_chain,
    bool success,
    CampaignConversionList campaign_conversions,
    AdEventList ad_events) {
  if (!success) {
    // A failed read is not evidence that no campaign matches, so pruning here
    // would erase the keys that stop an ad event converting twice.
    return;
  }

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

  if (campaign_conversion_buckets.empty()) {
    return BLOG(1, "There are no matching campaign conversions");
  }

  const OrderExtractionInfo order_extraction = GetOrderExtraction(
      campaign_conversions, ad_events, redirect_chain.back());

  const size_t campaign_conversion_cap = kCampaignConversionCap.Get();
  CampaignConversionCountMap campaign_conversion_counts =
      GetCampaignConversionCounts(ad_events);

  // Gated on `CouldCampaignStillConvert`, since a campaign would otherwise
  // wait on a notification for a conversion that was never going to happen.
  base::flat_set<std::string> requiring_extraction_campaign_ids;
  for (const MatchingCampaignConversionInfo& matching_campaign_conversion :
       order_extraction.matching_campaign_conversions) {
    if ((matching_campaign_conversion.should_extract_id ||
         matching_campaign_conversion.should_extract_value) &&
        CouldCampaignStillConvert(
            tab_id, matching_campaign_conversion.campaign_id, ad_events,
            campaign_conversion_buckets, campaign_conversion_cap,
            campaign_conversion_counts)) {
      requiring_extraction_campaign_ids.insert(
          matching_campaign_conversion.campaign_id);
    }
  }

  CampaignConversionBucketMap not_requiring_extraction_buckets;
  CampaignConversionBucketMap requiring_extraction_buckets;
  for (auto& [campaign_id, campaign_conversion_bucket] :
       campaign_conversion_buckets) {
    CampaignConversionBucketMap& destination =
        requiring_extraction_campaign_ids.contains(campaign_id)
            ? requiring_extraction_buckets
            : not_requiring_extraction_buckets;
    destination[campaign_id] = std::move(campaign_conversion_bucket);
  }

  if (!not_requiring_extraction_buckets.empty()) {
    // Campaigns not requiring extraction proceed immediately, rather than
    // waiting on the campaigns that do.
    ConvertMatchingAdEvents(tab_id, ad_events,
                            std::move(not_requiring_extraction_buckets),
                            campaign_conversion_cap, campaign_conversion_counts,
                            allow_reading_extracted_order);
  }

  if (requiring_extraction_buckets.empty()) {
    return;
  }

  if (!allow_reading_extracted_order) {
    // This check's own page is no longer current, so convert without the
    // extracted order rather than silently dropping an eligible match.
    return ConvertMatchingAdEvents(
        tab_id, ad_events, std::move(requiring_extraction_buckets),
        campaign_conversion_cap, std::move(campaign_conversion_counts),
        /*allow_reading_extracted_order=*/false);
  }

  if (const GURL* const order_extraction_resolved_url =
          base::FindOrNull(order_extraction_resolved_url_by_tab_id_, tab_id);
      order_extraction_resolved_url &&
      *order_extraction_resolved_url == redirect_chain.back()) {
    // Extraction for this page already resolved, and will not fire again,
    // so resolve now instead of waiting on a trigger that will never come.
    return ConvertMatchingAdEvents(
        tab_id, ad_events, std::move(requiring_extraction_buckets),
        campaign_conversion_cap, std::move(campaign_conversion_counts),
        /*allow_reading_extracted_order=*/true);
  }

  // The tab has already left the page this check was for, without a newer
  // check superseding this one, e.g. a back/forward or reload navigation to
  // another domain, which `TabManager` reports through
  // `OnTabWillClearExtractedOrder` alone. This page's extraction can never
  // resolve now, and the only order a later trigger could carry belongs to
  // another page, so convert without one rather than hold back.
  if (const std::optional<TabInfo> tab =
          TabManager::GetInstance().MaybeGetForId(tab_id);
      !tab || tab->redirect_chain.empty() ||
      tab->redirect_chain.back() != redirect_chain.back()) {
    return ConvertMatchingAdEvents(
        tab_id, ad_events, std::move(requiring_extraction_buckets),
        campaign_conversion_cap, std::move(campaign_conversion_counts),
        /*allow_reading_extracted_order=*/false);
  }

  // Held back rather than convert ahead of the order it needs; resumed by
  // `OnTabExtractedOrder`, or best-effort on the next navigation or close.
  PendingConversionInfo pending_conversion;
  pending_conversion.ad_events = std::move(ad_events);
  pending_conversion.campaign_conversion_buckets =
      std::move(requiring_extraction_buckets);
  pending_conversion.campaign_conversion_cap = campaign_conversion_cap;
  pending_conversion.campaign_conversion_counts =
      std::move(campaign_conversion_counts);
  pending_conversion_by_tab_id_[tab_id] = std::move(pending_conversion);
}

void Conversions::GetCampaignConversionsAndAdEventsForPatternsCallback(
    int32_t tab_id,
    const GURL& url,
    base::optional_ref<const std::string> detected_language,
    MaybeGetOrderPatternsCallback callback,
    // A failed read yields no campaign conversions, which this path already
    // handles as nothing to extract.
    bool /*success*/,
    CampaignConversionList campaign_conversions,
    AdEventList ad_events) {
  const OrderExtractionInfo order_extraction =
      GetOrderExtraction(campaign_conversions, ad_events, url);

  if (!order_extraction.should_extract_id &&
      !order_extraction.should_extract_value) {
    OrderIdExtractionRequestInfo order_id_extraction_request;
    order_id_extraction_request.extraction_patterns =
        mojom::OrderIdExtractionPatternsInfo::New();
    OrderValueExtractionRequestInfo order_value_extraction_request;
    order_value_extraction_request.extraction_patterns =
        mojom::OrderValueExtractionPatternsInfo::New();
    return std::move(callback).Run(std::move(order_id_extraction_request),
                                   std::move(order_value_extraction_request));
  }

  auto [order_id_extraction_patterns, order_value_extraction_patterns] =
      BuildOrderExtractionPatterns(url, order_extraction, detected_language);

  const bool can_extract_order_id =
      CanExtractOrderId(*order_id_extraction_patterns);
  const bool can_extract_order_value =
      CanExtractOrderValue(*order_value_extraction_patterns);

  // The tab may have navigated away since this resolved; `AdsTabHelper`
  // would reject patterns for a page it is no longer on anyway.
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(tab_id);
  if (!tab || tab->redirect_chain.empty() ||
      tab->redirect_chain.back() != url) {
    OrderIdExtractionRequestInfo order_id_extraction_request;
    order_id_extraction_request.extraction_patterns =
        mojom::OrderIdExtractionPatternsInfo::New();
    OrderValueExtractionRequestInfo order_value_extraction_request;
    order_value_extraction_request.extraction_patterns =
        mojom::OrderValueExtractionPatternsInfo::New();
    return std::move(callback).Run(std::move(order_id_extraction_request),
                                   std::move(order_value_extraction_request));
  }

  const CampaignConversionBucketMap campaign_conversion_buckets =
      SortCampaignConversionsIntoBuckets(campaign_conversions);
  const CampaignConversionCountMap campaign_conversion_counts =
      GetCampaignConversionCounts(ad_events);
  const size_t campaign_conversion_cap = kCampaignConversionCap.Get();

  // Kept per field, not flattened into one combined list, so a campaign
  // requesting only one field is never credited with the other.
  bool should_extract_id = false;
  bool should_extract_value = false;
  OrderIdExtractionRequestInfo order_id_extraction_request;
  OrderValueExtractionRequestInfo order_value_extraction_request;
  for (const MatchingCampaignConversionInfo& matching_campaign_conversion :
       order_extraction.matching_campaign_conversions) {
    if (!CouldCampaignStillConvert(
            tab_id, matching_campaign_conversion.campaign_id, ad_events,
            campaign_conversion_buckets, campaign_conversion_cap,
            campaign_conversion_counts)) {
      // This campaign's own conversion check will never convert from any
      // currently known ad event, so asking the renderer to extract for it
      // is wasted work.
      continue;
    }

    if (matching_campaign_conversion.should_extract_id) {
      should_extract_id = true;
      order_id_extraction_request.campaign_ids.push_back(
          matching_campaign_conversion.campaign_id);
    }
    if (matching_campaign_conversion.should_extract_value) {
      should_extract_value = true;
      order_value_extraction_request.campaign_ids.push_back(
          matching_campaign_conversion.campaign_id);
    }
  }
  order_id_extraction_request.should_extract =
      should_extract_id && can_extract_order_id;
  order_id_extraction_request.extraction_patterns =
      std::move(order_id_extraction_patterns);
  order_value_extraction_request.should_extract =
      should_extract_value && can_extract_order_value;
  order_value_extraction_request.extraction_patterns =
      std::move(order_value_extraction_patterns);

  std::move(callback).Run(std::move(order_id_extraction_request),
                          std::move(order_value_extraction_request));
}

void Conversions::FinishOrderExtraction(int32_t tab_id) {
  PendingConversionInfo* const pending_conversion_entry =
      base::FindOrNull(pending_conversion_by_tab_id_, tab_id);
  if (!pending_conversion_entry) {
    return;
  }

  PendingConversionInfo pending_conversion =
      std::move(*pending_conversion_entry);
  pending_conversion_by_tab_id_.erase(tab_id);

  // Always resolved synchronously from a tab lifecycle event, so nothing
  // has had a chance to write a newer page's extracted order yet.
  ConvertMatchingAdEvents(
      tab_id, pending_conversion.ad_events,
      std::move(pending_conversion.campaign_conversion_buckets),
      pending_conversion.campaign_conversion_cap,
      std::move(pending_conversion.campaign_conversion_counts),
      /*allow_reading_extracted_order=*/true);
}

bool Conversions::IsCurrentConversionCheckAttempt(
    int32_t tab_id,
    size_t conversion_check_sequence_number) const {
  const size_t* const current_sequence_number =
      base::FindOrNull(conversion_check_sequence_number_by_tab_id_, tab_id);
  return current_sequence_number != nullptr &&
         *current_sequence_number == conversion_check_sequence_number;
}

void Conversions::ConvertMatchingAdEvents(
    int32_t tab_id,
    const AdEventList& ad_events,
    CampaignConversionBucketMap campaign_conversion_buckets,
    size_t campaign_conversion_cap,
    CampaignConversionCountMap campaign_conversion_counts,
    bool allow_reading_extracted_order) {
  TRACE_EVENT(kTraceEventCategory, "Conversions::ConvertMatchingAdEvents",
              "ad_events", ad_events.size(), "campaign_conversion_buckets",
              campaign_conversion_buckets.size());

  FilterCampaignConversionBucketsThatExceedTheCap(campaign_conversion_counts,
                                                  campaign_conversion_cap,
                                                  campaign_conversion_buckets);

  BLOG(1, campaign_conversion_buckets.size()
              << " campaign conversion buckets are eligible to convert");

  // Click-through conversions take priority over view-through conversions,
  // since click events are ordered after view impressions by `created_at`.
  bool did_convert = false;

  for (const auto& ad_event : std::views::reverse(ad_events)) {
    // Do we have a campaign conversion bucket for this ad event?
    const CampaignConversionList* const campaign_conversion_bucket =
        base::FindOrNull(campaign_conversion_buckets, ad_event.campaign_id);
    if (!campaign_conversion_bucket) {
      // No, so skip this ad event.
      continue;
    }

    const AdEventConversionResult result = MaybeConvertAdEvent(
        tab_id, ad_event, ad_event.campaign_id, *campaign_conversion_bucket,
        campaign_conversion_cap, campaign_conversion_counts,
        allow_reading_extracted_order);
    if (result == AdEventConversionResult::kSkipped) {
      // Not yet resolved, so an older ad event for this campaign still gets
      // a chance.
      continue;
    }

    if (result == AdEventConversionResult::kConverted) {
      did_convert = true;
    }

    // This campaign's most recent qualifying ad event is now resolved, so
    // last-touch attribution deduplicates the remainder of the ad events.
    campaign_conversion_buckets.erase(ad_event.campaign_id);
  }

  if (!did_convert) {
    BLOG(1, "There were no conversion matches");
  }
}

Conversions::AdEventConversionResult Conversions::MaybeConvertAdEvent(
    int32_t tab_id,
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

  // Not a genuine impression or click, e.g. a past `kConversion`; an older
  // ad event for this campaign still gets a chance.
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

  // By the time this runs, order extraction for this campaign either
  // already resolved or was never required.
  Convert(tab_id, std::move(conversion_attempt), allow_reading_extracted_order);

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

bool Conversions::CouldCampaignStillConvert(
    int32_t tab_id,
    const std::string& campaign_id,
    const AdEventList& ad_events,
    const CampaignConversionBucketMap& campaign_conversion_buckets,
    size_t campaign_conversion_cap,
    const CampaignConversionCountMap& campaign_conversion_counts) {
  if (campaign_conversion_cap > 0) {
    const size_t* const campaign_conversion_count =
        base::FindOrNull(campaign_conversion_counts, campaign_id);
    if (campaign_conversion_count &&
        *campaign_conversion_count >= campaign_conversion_cap) {
      // No future ad event can convert this campaign again.
      return false;
    }
  }

  // No bucket means the campaign does not match this page at all.
  const CampaignConversionList* const campaign_conversion_bucket =
      base::FindOrNull(campaign_conversion_buckets, campaign_id);
  if (!campaign_conversion_bucket) {
    return false;
  }

  // `ConvertMatchingAdEvents` erases a campaign's bucket right after its
  // most recent qualifying ad event, win or lose; an older one is unreachable.
  for (const auto& ad_event : std::views::reverse(ad_events)) {
    if (ad_event.campaign_id != campaign_id ||
        !IsAllowedToConvertAdEvent(ad_event)) {
      continue;
    }

    // Last touch attribution never reaches an older ad event, so an expired
    // observation window rules the campaign out rather than skipping it.
    if (!HasCampaignConversionWithinObservationWindow(
            *campaign_conversion_bucket, ad_event)) {
      return false;
    }

    const AttemptedAdEventKey attempted_ad_event_key =
        BuildAttemptedAdEventKey(ad_event);
    const auto* const attempted_ad_event_keys =
        FindAttemptedAdEventKeys(tab_id, campaign_id);
    return !attempted_ad_event_keys ||
           !attempted_ad_event_keys->contains(attempted_ad_event_key);
  }

  // No qualifying ad event for this campaign, so nothing can convert.
  return false;
}

std::pair<mojom::OrderIdExtractionPatternsInfoPtr,
          mojom::OrderValueExtractionPatternsInfoPtr>
Conversions::BuildOrderExtractionPatterns(
    const GURL& url,
    const OrderExtractionInfo& order_extraction,
    base::optional_ref<const std::string> detected_language) const {
  // Empty patterns that match nothing until the component delivers a real
  // set, see `OrderExtractionPatternsResource`.
  const OrderExtractionPatternsInfo& order_extraction_patterns =
      order_extraction_patterns_resource_.GetPatterns();

  const std::vector<std::string> site_candidates = BuildSiteCandidates(url);

  // Resolved once across both fields, so a page's settings always come from
  // one site level rather than mixing fields across levels.
  std::optional<std::string> resolved_site = ResolveSiteForCandidates(
      order_extraction_patterns.id, order_extraction_patterns.value,
      site_candidates);

  // Flattening only runs for a requested field, so the renderer gets empty
  // patterns, and skips real extraction work, for the other one.
  mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      order_extraction.should_extract_id
          ? ToOrderIdExtractionPatterns(
                order_extraction_patterns.id, resolved_site,
                order_extraction.matched_id_page_types, detected_language)
          : mojom::OrderIdExtractionPatternsInfo::New();

  mojom::OrderValueExtractionPatternsInfoPtr order_value_extraction_patterns =
      order_extraction.should_extract_value
          ? ToOrderValueExtractionPatterns(
                order_extraction_patterns.value, resolved_site,
                order_extraction.matched_value_page_types, detected_language)
          : mojom::OrderValueExtractionPatternsInfo::New();

  return {std::move(order_id_extraction_patterns),
          std::move(order_value_extraction_patterns)};
}

void Conversions::Convert(int32_t tab_id,
                          ConversionAttemptInfo conversion_attempt,
                          bool allow_reading_extracted_order) {
  // Read once here, not at the async write, since a later conversion could
  // overwrite it first; skipped when the page is no longer current.
  ExtractedOrderInfo extracted_order;
  if (allow_reading_extracted_order) {
    if (std::optional<TabInfo> tab =
            TabManager::GetInstance().MaybeGetForId(tab_id)) {
      if (const auto* const campaign_extracted_order =
              base::FindOrNull(tab->extracted_orders_by_campaign_id,
                               conversion_attempt.ad_event.campaign_id)) {
        if (conversion_attempt.should_extract_id) {
          extracted_order.id = campaign_extracted_order->id;
        }
        if (conversion_attempt.should_extract_value) {
          extracted_order.value = campaign_extracted_order->value;
          extracted_order.currency = campaign_extracted_order->currency;
        }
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

  RecordAdEvent(rebuilt_ad_event,
                base::BindOnce(&Conversions::RecordAdEventCallback,
                               weak_factory_.GetWeakPtr(), tab_id,
                               std::move(conversion_attempt),
                               std::move(extracted_order)));
}

void Conversions::RecordAdEventCallback(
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

  GetCampaignConversionsAndAdEvents(base::BindOnce(
      &Conversions::GetCampaignConversionsAndAdEventsForPatternsCallback,
      weak_factory_.GetWeakPtr(), tab_id, url, std::move(detected_language),
      std::move(callback)));
}

void Conversions::OnDidOpenNewTab(const TabInfo& tab) {
  // `TabManager` fires this, not `OnTabDidChange`, for a tab's very first
  // navigation, e.g. an ad opening straight into a new tab.
  FinishOrderExtraction(tab.id);

  // See `order_extraction_resolved_url_by_tab_id_`.
  order_extraction_resolved_url_by_tab_id_.erase(tab.id);

  MaybeConvert(tab.id, tab.redirect_chain);
}

void Conversions::OnTabDidChange(const TabInfo& tab) {
  // Finish best-effort with whatever order details already resolved, since
  // this page's own extraction can never complete after this navigation.
  FinishOrderExtraction(tab.id);

  // See `order_extraction_resolved_url_by_tab_id_`.
  order_extraction_resolved_url_by_tab_id_.erase(tab.id);

  // `TabManager` only calls this for a genuine new navigation, never a
  // reload, back/forward, or restored tab, so those can never reconvert.
  MaybeConvert(tab.id, tab.redirect_chain);
}

void Conversions::OnTabWillClearExtractedOrder(const TabInfo& tab) {
  // Same best-effort flush as `OnTabDidChange`, but without reconverting,
  // since a reload or back/forward navigation must never trigger one.
  FinishOrderExtraction(tab.id);

  // See `order_extraction_resolved_url_by_tab_id_`.
  order_extraction_resolved_url_by_tab_id_.erase(tab.id);
}

void Conversions::OnTabExtractedOrder(const TabInfo& tab) {
  if (!tab.redirect_chain.empty()) {
    order_extraction_resolved_url_by_tab_id_[tab.id] =
        tab.redirect_chain.back();
  }

  FinishOrderExtraction(tab.id);
}

void Conversions::OnTabOrderExtractionWillNotResolve(int32_t tab_id) {
  // Any in-flight `MaybeConvert` callback finds its sequence number gone
  // and converts now, without an order it would never receive.
  conversion_check_sequence_number_by_tab_id_.erase(tab_id);

  // A conversion already held back awaiting this tab's order would
  // otherwise wait forever for a trigger that will never come.
  FinishOrderExtraction(tab_id);
}

void Conversions::OnDidCloseTab(int32_t tab_id) {
  // Finish best-effort, same as `OnTabDidChange`, while the dedup state it
  // may still need is intact.
  FinishOrderExtraction(tab_id);

  attempted_ad_event_keys_by_tab_id_.erase(tab_id);
  // Safe to erase, since a conversion check for a reused `tab_id` draws a
  // fresh sequence number that no pending callback can already hold.
  conversion_check_sequence_number_by_tab_id_.erase(tab_id);
  order_extraction_resolved_url_by_tab_id_.erase(tab_id);
}

}  // namespace brave_ads
