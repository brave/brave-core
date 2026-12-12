/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_USER_ENGAGEMENT_CONVERSIONS_CONVERSIONS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/scoped_observation.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_database_table.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/campaign_conversion_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_id_extraction_request_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_value_extraction_request_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_patterns_resource.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_field_type.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_manager_observer.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_event_info.h"
#include "brave/components/brave_ads/core/internal/user_engagement/ad_events/ad_events_database_table.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/attempted_ad_event_key.h"
#include "brave/components/brave_ads/core/internal/user_engagement/conversions/conversion_attempt_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"

class GURL;

namespace brave_ads {

class ConversionsObserver;
class TabManager;
struct ConversionInfo;

class Conversions final : public TabManagerObserver {
 public:
  Conversions();

  Conversions(const Conversions&) = delete;
  Conversions& operator=(const Conversions&) = delete;

  ~Conversions() override;

  void AddObserver(ConversionsObserver* observer);
  void RemoveObserver(ConversionsObserver* observer);

  // Examine potential view-through or click-through conversions by matching URL
  // patterns in the redirect chain; an ad event converts at most once per
  // tab_id until that tab navigates away from the matching URL or closes.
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
  void GetCampaignConversions(int32_t tab_id,
                              size_t conversion_check_sequence_number,
                              const std::vector<GURL>& redirect_chain);
  void GetCampaignConversionsCallback(
      int32_t tab_id,
      size_t conversion_check_sequence_number,
      const std::vector<GURL>& redirect_chain,
      bool success,
      const CampaignConversionList& campaign_conversions);

  void GetAdEvents(int32_t tab_id,
                   size_t conversion_check_sequence_number,
                   const std::vector<GURL>& redirect_chain,
                   const CampaignConversionList& campaign_conversions);
  void GetAdEventsCallback(int32_t tab_id,
                           size_t conversion_check_sequence_number,
                           const std::vector<GURL>& redirect_chain,
                           const CampaignConversionList& campaign_conversions,
                           bool success,
                           const AdEventList& ad_events);

  void CheckForConversions(int32_t tab_id,
                           size_t conversion_check_sequence_number,
                           const std::vector<GURL>& redirect_chain,
                           const CampaignConversionList& campaign_conversions,
                           const AdEventList& ad_events);

  // Whether `conversion_check_sequence_number` is still the most recent
  // `MaybeConvert` attempt for `tab_id`, so a superseded async response
  // can tell it is no longer current before acting on stale state.
  bool IsCurrentConversionCheckAttempt(
      int32_t tab_id,
      size_t conversion_check_sequence_number) const;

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

  // Converts or defers `ad_event` for `campaign_id` if it is still within
  // the cap and allowed to convert. It converts either way, attaching the
  // extracted order only when `allow_reading_extracted_order` is set.
  AdEventConversionResult MaybeConvertAdEvent(
      int32_t tab_id,
      const std::vector<GURL>& redirect_chain,
      const AdEventInfo& ad_event,
      const std::string& campaign_id,
      const CampaignConversionList& campaign_conversion_bucket,
      size_t campaign_conversion_cap,
      CampaignConversionCountMap& campaign_conversion_counts,
      bool allow_reading_extracted_order);

  void MaybeGetOrderPatternsForCampaignConversionsCallback(
      int32_t tab_id,
      const GURL& url,
      std::optional<std::string> detected_language,
      MaybeGetOrderPatternsCallback callback,
      bool success,
      const CampaignConversionList& campaign_conversions);
  void MaybeGetOrderPatternsForAdEventsCallback(
      int32_t tab_id,
      const GURL& url,
      std::optional<std::string> detected_language,
      MaybeGetOrderPatternsCallback callback,
      const CampaignConversionList& campaign_conversions,
      bool success,
      const AdEventList& ad_events);

  // Remembers that this instance requested order id/value extraction for
  // `tab_id`, so a conversion for that tab can wait for it to resolve.
  void MarkOrderExtractionPending(int32_t tab_id,
                                  bool should_extract_id,
                                  bool should_extract_value);

  // Whether `tab_id` must wait for an unresolved order id/value, marked via
  // `MarkOrderExtractionPending` for `FlushDeferredConversionsForTab`.
  bool ShouldDeferConversionForOrderExtraction(int32_t tab_id,
                                               const GURL& url,
                                               bool should_extract_id,
                                               bool should_extract_value);

  // Converts every conversion deferred for `tab_id` whose own requested
  // field is no longer in the pending sets below; the caller decides how
  // much that releases by clearing one field or both beforehand.
  void FlushDeferredConversionsForTab(int32_t tab_id);

  // Prunes attempted ad events for campaigns the tab no longer matches, so
  // a later, distinct purchase under the same ad event can convert again.
  void PruneAttemptedAdEventKeysForTab(
      int32_t tab_id,
      const CampaignConversionBucketMap& campaign_conversion_buckets);

  base::flat_set<AttemptedAdEventKey>* FindAttemptedAdEventKeys(
      int32_t tab_id,
      const std::string& campaign_id);

  // Reads `conversion_attempt`'s own extraction request once here, so the
  // attached order reflects what was true now, not at the async write;
  // skipped entirely when the page is no longer current.
  void Convert(int32_t tab_id,
               ConversionAttemptInfo conversion_attempt,
               bool allow_reading_extracted_order);
  void ConvertCallback(int32_t tab_id,
                       const ConversionAttemptInfo& conversion_attempt,
                       ExtractedOrderInfo extracted_order,
                       bool success);

  void NotifyDidConvertAd(const ConversionInfo& conversion);
  void NotifyFailedToConvertAd(const std::string& creative_instance_id);

  // TabManagerObserver:
  void OnDidOpenNewTab(const TabInfo& tab) override;
  void OnTabDidChange(const TabInfo& tab) override;
  void OnTabExtractedOrder(
      const TabInfo& tab,
      ExtractedOrderFieldType extracted_order_field_type) override;
  void OnDidCloseTab(int32_t tab_id) override;
  void OnTabOrderExtractionWillNotResolve(int32_t tab_id) override;

  base::ObserverList<ConversionsObserver> observers_;

  // The most recent `MaybeConvert` attempt's sequence number for a tab, so a
  // superseded attempt's callback can tell it is no longer the current one.
  base::flat_map</*tab_id*/ int32_t, size_t>
      conversion_check_sequence_number_by_tab_id_;

  // Source of the values in `conversion_check_sequence_number_by_tab_id_`,
  // shared across tabs so a value is never reissued, even after an erase.
  size_t next_conversion_check_sequence_number_ = 0;

  // Per tab and campaign, ad events already converted since the tab last
  // matched the conversion URL pattern, so repeat matches cannot reconvert.
  base::flat_map<
      /*tab_id*/ int32_t,
      base::flat_map</*campaign_id*/ std::string,
                     base::flat_set<AttemptedAdEventKey>>>
      attempted_ad_event_keys_by_tab_id_;

  // Tabs with an order id/value extraction request that has not yet resolved
  // or timed out.
  base::flat_set<int32_t> tab_ids_awaiting_extracted_order_id_;
  base::flat_set<int32_t> tab_ids_awaiting_extracted_order_value_;

  // Tabs where order id/value extraction has concluded for the current
  // page (found or not), so a conversion check isn't fooled into thinking
  // it must still wait, even on its first call for that page.
  base::flat_set<int32_t> tab_ids_with_resolved_extracted_order_id_;
  base::flat_set<int32_t> tab_ids_with_resolved_extracted_order_value_;

  base::flat_map</*tab_id*/ int32_t, std::vector<ConversionAttemptInfo>>
      deferred_ad_events_by_tab_id_;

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
