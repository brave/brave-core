/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/scoped_observation.h"
#include "base/types/optional_ref.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_database_table.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_id_extraction_request_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_value_extraction_request_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_patterns_resource.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_manager_observer.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_events_database_table.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/attempted_ad_event_key.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversion_attempt_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/pending_conversion_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"
#include "url/gurl.h"

namespace brave_ads {

class ConversionsObserver;
class TabManager;
struct ConversionInfo;
struct OrderExtractionInfo;

class Conversions final : public TabManagerObserver {
 public:
  Conversions();

  Conversions(const Conversions&) = delete;
  Conversions& operator=(const Conversions&) = delete;

  ~Conversions() override;

  void AddObserver(ConversionsObserver* observer);
  void RemoveObserver(ConversionsObserver* observer);

  // Checks for view-through or click-through conversions against the
  // redirect chain; an ad event converts once per tab until it changes URL.
  void MaybeConvert(int32_t tab_id, const std::vector<GURL>& redirect_chain);

  // Kept as two separate requests, so a campaign requesting one field is
  // never credited with the other.
  using MaybeGetOrderPatternsCallback = base::OnceCallback<void(
      OrderIdExtractionRequestInfo order_id_extraction_request,
      OrderValueExtractionRequestInfo order_value_extraction_request)>;

  // `detected_language` comes from Translate's page detection, supplied by
  // the caller; with no value, tries every language in schema order.
  void MaybeGetOrderPatterns(int32_t tab_id,
                             const GURL& url,
                             std::optional<std::string> detected_language,
                             MaybeGetOrderPatternsCallback callback);

  const OrderExtractionPatternsResource& GetOrderExtractionPatternsResource()
      const {
    return order_extraction_patterns_resource_;
  }

 private:
  // `success` distinguishes a failed read from an empty one, since a caller
  // must not treat a failure as proof that no campaign matches.
  using CampaignConversionsAndAdEventsCallback =
      base::OnceCallback<void(bool success,
                              CampaignConversionList campaign_conversions,
                              AdEventList ad_events)>;

  // Fetches campaign conversions, then their ad events.
  void GetCampaignConversionsAndAdEvents(
      CampaignConversionsAndAdEventsCallback callback);
  void GetCampaignConversionsCallback(
      CampaignConversionsAndAdEventsCallback callback,
      bool success,
      const CampaignConversionList& campaign_conversions);
  void GetAdEventsCallback(CampaignConversionList campaign_conversions,
                           CampaignConversionsAndAdEventsCallback callback,
                           bool success,
                           const AdEventList& ad_events);

  void GetCampaignConversionsAndAdEventsForConversionCheckCallback(
      int32_t tab_id,
      size_t conversion_check_sequence_number,
      std::vector<GURL> redirect_chain,
      bool success,
      CampaignConversionList campaign_conversions,
      AdEventList ad_events);

  void GetCampaignConversionsAndAdEventsForPatternsCallback(
      int32_t tab_id,
      const GURL& url,
      base::optional_ref<const std::string> detected_language,
      MaybeGetOrderPatternsCallback callback,
      bool success,
      CampaignConversionList campaign_conversions,
      AdEventList ad_events);

  // Resumes a conversion held back pending order extraction. Safe even
  // after the tab navigates away, since nothing newer can write first.
  void FinishOrderExtraction(int32_t tab_id);

  // Whether `conversion_check_sequence_number` is still the most recent
  // `MaybeConvert` attempt for `tab_id`.
  bool IsCurrentConversionCheckAttempt(
      int32_t tab_id,
      size_t conversion_check_sequence_number) const;

  // Converts `ad_events` matching `campaign_conversion_buckets`, enforcing the
  // campaign conversion cap.
  void ConvertMatchingAdEvents(
      int32_t tab_id,
      const AdEventList& ad_events,
      CampaignConversionBucketMap campaign_conversion_buckets,
      size_t campaign_conversion_cap,
      CampaignConversionCountMap campaign_conversion_counts,
      bool allow_reading_extracted_order);

  // `kSkipped` means the cap, allow-list, or observation window rejected
  // `ad_event` before it was even attempted, so an older ad event for the
  // same campaign still gets a chance; the other two values both mean this
  // campaign's most recent qualifying ad event has been resolved, whether
  // newly converted or already attempted.
  enum class AdEventConversionResult {
    kSkipped,
    kAlreadyAttempted,
    kConverted,
  };

  // Converts `ad_event` for `campaign_id` if it is still within the cap and
  // allowed to convert.
  AdEventConversionResult MaybeConvertAdEvent(
      int32_t tab_id,
      const AdEventInfo& ad_event,
      const std::string& campaign_id,
      const CampaignConversionList& campaign_conversion_bucket,
      size_t campaign_conversion_cap,
      CampaignConversionCountMap& campaign_conversion_counts,
      bool allow_reading_extracted_order);

  // Prunes attempted ad events for campaigns the tab no longer matches, so
  // a later, distinct conversion under the same ad event can succeed again.
  void PruneAttemptedAdEventKeysForTab(
      int32_t tab_id,
      const CampaignConversionBucketMap& campaign_conversion_buckets);

  base::flat_set<AttemptedAdEventKey>* FindAttemptedAdEventKeys(
      int32_t tab_id,
      const std::string& campaign_id);

  // Mirrors the per-ad-event checks `MaybeConvertAdEvent` applies, without
  // inserting into `attempted_ad_event_keys_by_tab_id_`, so checking never
  // itself consumes an ad event. Used to skip requesting extraction for a
  // campaign that could not convert from any currently known ad event.
  bool CouldCampaignStillConvert(
      int32_t tab_id,
      const std::string& campaign_id,
      const AdEventList& ad_events,
      const CampaignConversionBucketMap& campaign_conversion_buckets,
      size_t campaign_conversion_cap,
      const CampaignConversionCountMap& campaign_conversion_counts);

  // Used only by the extraction request itself; the conversion check
  // decides deferral from `matching_campaign_conversion.should_extract_id`/
  // `should_extract_value` directly, without resolving patterns, see
  // `GetCampaignConversionsAndAdEventsForConversionCheckCallback`.
  std::pair<mojom::OrderIdExtractionPatternsInfoPtr,
            mojom::OrderValueExtractionPatternsInfoPtr>
  BuildOrderExtractionPatterns(
      const GURL& url,
      const OrderExtractionInfo& order_extraction,
      base::optional_ref<const std::string> detected_language) const;

  // Reads the extraction request once here, not at the async write, so the
  // attached order reflects what was true now, see `RecordAdEventCallback`.
  void Convert(int32_t tab_id,
               ConversionAttemptInfo conversion_attempt,
               bool allow_reading_extracted_order);

  void RecordAdEventCallback(int32_t tab_id,
                             const ConversionAttemptInfo& conversion_attempt,
                             ExtractedOrderInfo extracted_order,
                             bool success);

  void NotifyDidConvertAd(const ConversionInfo& conversion);
  void NotifyFailedToConvertAd(const std::string& creative_instance_id);

  // TabManagerObserver:
  void OnDidOpenNewTab(const TabInfo& tab) override;
  void OnTabDidChange(const TabInfo& tab) override;
  void OnTabWillClearExtractedOrder(const TabInfo& tab) override;
  void OnTabExtractedOrder(const TabInfo& tab) override;
  void OnDidCloseTab(int32_t tab_id) override;
  void OnTabOrderExtractionWillNotResolve(int32_t tab_id) override;

  base::ObserverList<ConversionsObserver> observers_;

  // Per tab and campaign, ad events already converted since the tab last
  // matched the conversion URL pattern, so repeat matches cannot reconvert.
  base::flat_map<
      /*tab_id*/ int32_t,
      base::flat_map</*campaign_id*/ std::string,
                     base::flat_set<AttemptedAdEventKey>>>
      attempted_ad_event_keys_by_tab_id_;

  // The most recent `MaybeConvert` attempt's sequence number for a tab, so a
  // superseded attempt's callback can tell it is no longer the current one.
  base::flat_map</*tab_id*/ int32_t, size_t>
      conversion_check_sequence_number_by_tab_id_;

  // Source of the values in `conversion_check_sequence_number_by_tab_id_`,
  // shared across tabs so a value is never reissued, even after an erase.
  size_t next_conversion_check_sequence_number_ = 0;

  // A tab's conversion check held back awaiting order extraction; absent
  // once resumed by `FinishOrderExtraction`.
  base::flat_map</*tab_id*/ int32_t, PendingConversionInfo>
      pending_conversion_by_tab_id_;

  // The URL order extraction last resolved for, per tab; cleared on every
  // navigation so a stale entry can't match a later revisit to the same URL.
  base::flat_map</*tab_id*/ int32_t, GURL>
      order_extraction_resolved_url_by_tab_id_;

  const database::table::CampaignConversions
      campaign_conversions_database_table_;

  const database::table::AdEvents ad_events_database_table_;

  const OrderExtractionPatternsResource order_extraction_patterns_resource_;

  base::ScopedObservation<TabManager, TabManagerObserver>
      tab_manager_observation_{this};

  base::WeakPtrFactory<Conversions> weak_factory_{this};
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_H_
