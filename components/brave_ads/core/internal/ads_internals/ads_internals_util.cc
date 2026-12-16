/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/ads_internals/ads_internals_util.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/barrier_closure.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "base/types/optional_ref.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/confirmation_type.h"
#include "brave/components/brave_ads/core/internal/ad_units/ad_type.h"
#include "brave/components/brave_ads/core/internal/ads_core/ads_core_util.h"
#include "brave/components/brave_ads/core/internal/ads_internals/ads_internals_info.h"
#include "brave/components/brave_ads/core/internal/common/logging_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_database_table.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/matching_campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_matcher.h"
#include "brave/components/brave_ads/core/internal/creatives/new_tab_page_ads/creative_new_tab_page_ads_database_table.h"
#include "brave/components/brave_ads/core/internal/creatives/notification_ads/creative_notification_ads_database_table.h"
#include "brave/components/brave_ads/core/internal/diagnostics/diagnostic_manager.h"
#include "brave/components/brave_ads/core/internal/prefs/pref_util.h"
#include "brave/components/brave_ads/core/internal/segments/segment_constants.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_manager.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_events_database_table.h"
#include "brave/components/brave_ads/core/internal/user_engagement/reactions/reactions.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-shared.h"
#include "brave/components/brave_ads/core/public/history/ad_history_feature.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "url/gurl.h"

namespace brave_ads {

namespace {

// A campaign conversion isn't itself tied to a specific ad format, unlike
// an ad event; there's no local database table for search result ads to look
// up, so that format is inferred by elimination: present in neither set.
std::string_view GetAdType(
    const std::string& campaign_id,
    const base::flat_set<std::string>& notification_ad_campaign_ids,
    const base::flat_set<std::string>& new_tab_page_ad_campaign_ids) {
  if (notification_ad_campaign_ids.contains(campaign_id)) {
    return ToString(mojom::AdType::kNotificationAd);
  }
  if (new_tab_page_ad_campaign_ids.contains(campaign_id)) {
    return ToString(mojom::AdType::kNewTabPageAd);
  }
  return ToString(mojom::AdType::kSearchResultAd);
}

base::ListValue BuildCampaignConversions(
    const CampaignConversionList& campaign_conversions,
    const base::flat_set<std::string>& notification_ad_campaign_ids,
    const base::flat_set<std::string>& new_tab_page_ad_campaign_ids) {
  base::ListValue list;
  list.reserve(campaign_conversions.size());

  for (const auto& campaign_conversion : campaign_conversions) {
    if (!campaign_conversion.IsValid()) {
      // Skip invalid campaign conversions.
      continue;
    }

    list.Append(
        base::DictValue()
            .Set("Campaign ID", campaign_conversion.id)
            .Set("Ad Type",
                 GetAdType(campaign_conversion.id, notification_ad_campaign_ids,
                           new_tab_page_ad_campaign_ids))
            .Set("Checkout URL Pattern",
                 campaign_conversion.checkout_url_pattern.value_or(""))
            .Set("Thank You URL Pattern",
                 campaign_conversion.thank_you_url_pattern)
            .Set("Expires At",
                 campaign_conversion.expire_at->InSecondsFSinceUnixEpoch())
            .Set("Observation Window",
                 static_cast<int>(
                     campaign_conversion.observation_window.InDays())));
  }

  return list;
}

// Omits the key when `campaign_conversions` never asked this tab to extract
// the field (so the WebUI can show "not applicable" rather than "not
// found"), sets it to an empty string when asked but nothing was found yet,
// and otherwise sets the extracted value itself.
void SetExtractedOrderField(
    base::DictValue& dict,
    std::string_view key,
    base::optional_ref<const std::string> extracted_value,
    bool should_extract) {
  if (!should_extract) {
    // Omitted even when a value is still cached from before this campaign
    // stopped requesting the field, so the panel never implies it's live.
    return;
  }

  dict.Set(key, extracted_value ? *extracted_value : "");
}

// Lists each matching campaign, which order fields it requested, and what
// was extracted for it.
base::ListValue BuildMatchingCampaignConversions(
    const std::vector<MatchingCampaignConversionInfo>&
        matching_campaign_conversions,
    const base::flat_map<std::string, ExtractedOrderInfo>&
        extracted_orders_by_campaign_id) {
  base::ListValue list;
  list.reserve(matching_campaign_conversions.size());

  for (const auto& matching_campaign_conversion :
       matching_campaign_conversions) {
    base::DictValue dict =
        base::DictValue()
            .Set("Campaign ID", matching_campaign_conversion.campaign_id)
            .Set("Order ID", matching_campaign_conversion.should_extract_id)
            .Set("Order Value",
                 matching_campaign_conversion.should_extract_value);

    if (const auto* const extracted_order =
            base::FindOrNull(extracted_orders_by_campaign_id,
                             matching_campaign_conversion.campaign_id)) {
      SetExtractedOrderField(dict, "Extracted Order ID", extracted_order->id,
                             matching_campaign_conversion.should_extract_id);
      SetExtractedOrderField(dict, "Extracted Order Value",
                             extracted_order->value,
                             matching_campaign_conversion.should_extract_value);
      SetExtractedOrderField(dict, "Extracted Order Currency",
                             extracted_order->currency,
                             matching_campaign_conversion.should_extract_value);
    }

    list.Append(std::move(dict));
  }

  return list;
}

base::ListValue BuildOrderExtractions(
    const std::vector<TabInfo>& order_extractions,
    const CampaignConversionList& campaign_conversions,
    const AdEventList& ad_events) {
  base::ListValue list;
  list.reserve(order_extractions.size());

  for (const auto& tab : order_extractions) {
    // Reuses extraction's own matcher so a checkout page's requested field
    // is never mislabeled as not requested. A tab with no navigation yet has
    // no URL to match against.
    const OrderExtractionInfo order_extraction = GetOrderExtraction(
        campaign_conversions, ad_events,
        tab.redirect_chain.empty() ? GURL() : tab.redirect_chain.back());

    base::DictValue dict =
        base::DictValue()
            .Set("Tab ID", tab.id)
            .Set("URL", tab.redirect_chain.empty()
                            ? ""
                            : tab.redirect_chain.back().spec());
    dict.Set("Matching Campaigns",
             BuildMatchingCampaignConversions(
                 order_extraction.matching_campaign_conversions,
                 tab.extracted_orders_by_campaign_id));
    list.Append(std::move(dict));
  }

  return list;
}

base::ListValue BuildAdEvents(const AdEventList& ad_events) {
  base::ListValue list;
  list.reserve(ad_events.size());

  for (const auto& ad_event : ad_events) {
    if (!ad_event.IsValid()) {
      // Skip invalid ad events.
      continue;
    }

    if (ad_event.confirmation_type ==
        mojom::ConfirmationType::kServedImpression) {
      // Skip served impressions.
      continue;
    }

    base::DictValue dict =
        base::DictValue()
            .Set("Placement ID", ad_event.placement_id)
            .Set("Creative Instance ID", ad_event.creative_instance_id)
            .Set("Target URL", ad_event.target_url.spec())
            .Set("Ad Type", ToString(ad_event.type))
            .Set("Event Type", ToString(ad_event.confirmation_type))
            .Set("Created At", ad_event.created_at->InSecondsFSinceUnixEpoch());
    if (ad_event.segment != kUntargetedSegment) {
      dict.Set("Segment", ad_event.segment);
    }
    if (ad_event.confirmation_type == mojom::ConfirmationType::kConversion) {
      dict.Set("Has Order ID", ad_event.has_order_id);
      dict.Set("Has Order Value", ad_event.has_order_value);
    }
    list.Append(std::move(dict));
  }

  return list;
}

base::ListValue BuildDislikedIds(const ReactionMap& reactions) {
  base::ListValue list;

  for (const auto& [id, type] : reactions) {
    if (type == mojom::ReactionType::kDisliked) {
      list.Append(id);
    }
  }

  return list;
}

base::ListValue BuildLikedIds(const ReactionMap& reactions) {
  base::ListValue list;

  for (const auto& [id, type] : reactions) {
    if (type == mojom::ReactionType::kLiked) {
      list.Append(id);
    }
  }

  return list;
}

base::ListValue BuildIds(const ReactionSet& ids) {
  base::ListValue list;
  list.reserve(ids.size());

  for (const auto& id : ids) {
    list.Append(id);
  }

  return list;
}

void Failed(GetInternalsCallback callback) {
  BLOG(0, "Failed to get ads internals");
  std::move(callback).Run(/*internals=*/std::nullopt);
}

void Successful(GetInternalsCallback callback, AdsInternalsInfo ads_internals) {
  const Reactions& reactions = GetReactions();

  base::DictValue dict =
      base::DictValue()
          .Set("campaignConversions",
               BuildCampaignConversions(
                   ads_internals.campaign_conversions,
                   ads_internals.notification_ad_campaign_ids,
                   ads_internals.new_tab_page_ad_campaign_ids))
          .Set("adEvents", BuildAdEvents(ads_internals.ad_events))
          .Set("orderExtractions",
               BuildOrderExtractions(ads_internals.order_extractions,
                                     ads_internals.campaign_conversions,
                                     ads_internals.ad_events))
          .Set("confirmationQueue", std::move(ads_internals.confirmation_queue))
          .Set("paymentTokens", std::move(ads_internals.payment_tokens))
          .Set("activeNotificationAdCount",
               static_cast<int>(ads_internals.active_notification_ad_count))
          .Set("activeNewTabPageAdCount",
               static_cast<int>(ads_internals.active_new_tab_page_ad_count))
          .Set("activeNotificationAdCampaigns",
               std::move(ads_internals.active_notification_ad_campaigns))
          .Set("activeNewTabPageAdCampaigns",
               std::move(ads_internals.active_new_tab_page_ad_campaigns))
          .Set("conditionMatchers", std::move(ads_internals.condition_matchers))
          .Set("transactions", std::move(ads_internals.transactions))
          .Set("dislikedAds", BuildDislikedIds(reactions.Ads()))
          .Set("dislikedSegments", BuildDislikedIds(reactions.Segments()))
          .Set("likedAds", BuildLikedIds(reactions.Ads()))
          .Set("likedSegments", BuildLikedIds(reactions.Segments()))
          .Set("savedAds", BuildIds(reactions.SavedAds()))
          .Set("adsMarkedAsInappropriate",
               BuildIds(reactions.MarkedAdsAsInappropriate()))
          .Set("adHistoryRetentionPeriodDays",
               static_cast<int>(kAdHistoryRetentionPeriod.Get().InDays()));

  const base::Time next_payment_token_redemption_at =
      GetProfileTimePref(prefs::kNextPaymentTokenRedemptionAt);
  if (!next_payment_token_redemption_at.is_null()) {
    dict.Set("nextPaymentTokenRedemptionAt",
             next_payment_token_redemption_at.InSecondsFSinceUnixEpoch());
  }

  // New tab page ads are excluded until the grace period ends (see
  // `GracePeriodExclusionRule`).
  const base::Time grace_period_end_at =
      GetLocalStateTimePref(prefs::kFirstRunAt) +
      GetProfileTimeDeltaPref(prefs::kGracePeriod);
  dict.Set("newTabPageAdGracePeriodEndAt",
           grace_period_end_at.InSecondsFSinceUnixEpoch());

  std::move(callback).Run(std::move(dict));
}

// Bundles the six independent `DiagnosticManager` queries below (none of
// them depends on another's result) plus whether all of them succeeded, so
// they can fan out concurrently and fan back in through one
// `base::BarrierClosure` instead of daisy-chaining six sequential round
// trips to the database.
struct AdsInternalsBarrierResult {
  AdsInternalsInfo ads_internals;
  bool success = true;
};

void OnAllInternalsCollected(
    GetInternalsCallback callback,
    std::unique_ptr<AdsInternalsBarrierResult> barrier_result) {
  if (!barrier_result->success) {
    return Failed(std::move(callback));
  }

  Successful(std::move(callback), std::move(barrier_result->ads_internals));
}

void GetTransactionsForInternalsCallback(
    AdsInternalsBarrierResult* barrier_result,
    base::RepeatingClosure barrier_closure,
    bool success,
    base::ListValue transactions) {
  if (success) {
    barrier_result->ads_internals.transactions = std::move(transactions);
  } else {
    barrier_result->success = false;
  }
  barrier_closure.Run();
}

void GetConditionMatchersCallback(AdsInternalsBarrierResult* barrier_result,
                                  base::RepeatingClosure barrier_closure,
                                  bool success,
                                  base::ListValue condition_matchers) {
  if (success) {
    barrier_result->ads_internals.condition_matchers =
        std::move(condition_matchers);
  } else {
    barrier_result->success = false;
  }
  barrier_closure.Run();
}

void GetNewTabPageAdCampaignsCallback(AdsInternalsBarrierResult* barrier_result,
                                      base::RepeatingClosure barrier_closure,
                                      bool success,
                                      size_t active_new_tab_page_ad_count,
                                      base::ListValue campaigns) {
  if (success) {
    barrier_result->ads_internals.active_new_tab_page_ad_count =
        active_new_tab_page_ad_count;
    barrier_result->ads_internals.active_new_tab_page_ad_campaigns =
        std::move(campaigns);
  } else {
    barrier_result->success = false;
  }
  barrier_closure.Run();
}

void GetNotificationAdCampaignsCallback(
    AdsInternalsBarrierResult* barrier_result,
    base::RepeatingClosure barrier_closure,
    bool success,
    size_t active_notification_ad_count,
    base::ListValue campaigns) {
  if (success) {
    barrier_result->ads_internals.active_notification_ad_count =
        active_notification_ad_count;
    barrier_result->ads_internals.active_notification_ad_campaigns =
        std::move(campaigns);
  } else {
    barrier_result->success = false;
  }
  barrier_closure.Run();
}

void GetPaymentTokensForInternalsCallback(
    AdsInternalsBarrierResult* barrier_result,
    base::RepeatingClosure barrier_closure,
    bool success,
    base::ListValue payment_tokens) {
  if (success) {
    barrier_result->ads_internals.payment_tokens = std::move(payment_tokens);
  } else {
    barrier_result->success = false;
  }
  barrier_closure.Run();
}

void GetConfirmationQueueForInternalsCallback(
    AdsInternalsBarrierResult* barrier_result,
    base::RepeatingClosure barrier_closure,
    bool success,
    base::ListValue confirmation_queue) {
  if (success) {
    barrier_result->ads_internals.confirmation_queue =
        std::move(confirmation_queue);
  } else {
    barrier_result->success = false;
  }
  barrier_closure.Run();
}

void GetUnexpiredAdEventsCallback(GetInternalsCallback callback,
                                  AdsInternalsInfo ads_internals,
                                  bool success,
                                  const AdEventList& ad_events) {
  if (!success) {
    return Failed(std::move(callback));
  }

  ads_internals.ad_events = ad_events;

  auto barrier_result = std::make_unique<AdsInternalsBarrierResult>();
  barrier_result->ads_internals = std::move(ads_internals);
  AdsInternalsBarrierResult* const barrier_result_ptr = barrier_result.get();

  static constexpr size_t kInternalsQueryCount = 6;
  base::RepeatingClosure barrier_closure = base::BarrierClosure(
      kInternalsQueryCount,
      base::BindOnce(&OnAllInternalsCollected, std::move(callback),
                     std::move(barrier_result)));

  DiagnosticManager::GetConfirmationQueue(
      base::BindOnce(&GetConfirmationQueueForInternalsCallback,
                     barrier_result_ptr, barrier_closure));
  DiagnosticManager::GetPaymentTokens(
      base::BindOnce(&GetPaymentTokensForInternalsCallback, barrier_result_ptr,
                     barrier_closure));
  DiagnosticManager::GetNotificationAdCampaigns(
      base::BindOnce(&GetNotificationAdCampaignsCallback, barrier_result_ptr,
                     barrier_closure));
  DiagnosticManager::GetNewTabPageAdCampaigns(base::BindOnce(
      &GetNewTabPageAdCampaignsCallback, barrier_result_ptr, barrier_closure));
  DiagnosticManager::GetConditionMatchers(base::BindOnce(
      &GetConditionMatchersCallback, barrier_result_ptr, barrier_closure));
  DiagnosticManager::GetTransactions(
      base::BindOnce(&GetTransactionsForInternalsCallback, barrier_result_ptr,
                     barrier_closure));
}

void GetNewTabPageAdCreativeSetIdsCallback(
    GetInternalsCallback callback,
    AdsInternalsInfo ads_internals,
    bool success,
    const SegmentList& /*segments*/,
    CreativeNewTabPageAdList creative_ads) {
  if (!success) {
    return Failed(std::move(callback));
  }

  for (const auto& creative_ad : creative_ads) {
    ads_internals.new_tab_page_ad_campaign_ids.insert(creative_ad.campaign_id);
  }

  database::table::AdEvents database_table;
  database_table.GetUnexpired(base::BindOnce(&GetUnexpiredAdEventsCallback,
                                             std::move(callback),
                                             std::move(ads_internals)));
}

void GetNotificationAdCreativeSetIdsCallback(
    GetInternalsCallback callback,
    AdsInternalsInfo ads_internals,
    bool success,
    const SegmentList& /*segments*/,
    CreativeNotificationAdList creative_ads) {
  if (!success) {
    return Failed(std::move(callback));
  }

  for (const auto& creative_ad : creative_ads) {
    ads_internals.notification_ad_campaign_ids.insert(creative_ad.campaign_id);
  }

  database::table::CreativeNewTabPageAds database_table;
  database_table.GetAll(base::BindOnce(&GetNewTabPageAdCreativeSetIdsCallback,
                                       std::move(callback),
                                       std::move(ads_internals)));
}

void GetCampaignConversionsCallback(
    GetInternalsCallback callback,
    bool success,
    const CampaignConversionList& campaign_conversions) {
  if (!success) {
    return Failed(std::move(callback));
  }

  AdsInternalsInfo ads_internals;
  ads_internals.campaign_conversions = campaign_conversions;
  ads_internals.order_extractions =
      TabManager::GetInstance().GetOrderExtractions();

  database::table::CreativeNotificationAds database_table;
  database_table.GetAll(base::BindOnce(&GetNotificationAdCreativeSetIdsCallback,
                                       std::move(callback),
                                       std::move(ads_internals)));
}

}  // namespace

void BuildAdsInternals(GetInternalsCallback callback) {
  database::table::CampaignConversions database_table;
  database_table.GetActive(
      base::BindOnce(&GetCampaignConversionsCallback, std::move(callback)));
}

}  // namespace brave_ads
