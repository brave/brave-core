/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_MANAGER_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_MANAGER_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/span.h"
#include "base/observer_list.h"
#include "base/scoped_observation.h"
#include "base/types/optional_ref.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_info.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_manager_observer.h"
#include "brave/components/brave_ads/core/public/ads_client/ads_client_notifier_observer.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_map.h"

class GURL;

namespace brave_ads {

class AdsClient;

class TabManager final : public AdsClientNotifierObserver {
 public:
  TabManager();

  TabManager(const TabManager&) = delete;
  TabManager& operator=(const TabManager&) = delete;

  ~TabManager() override;

  static TabManager& GetInstance();

  void AddObserver(TabManagerObserver* observer);
  void RemoveObserver(TabManagerObserver* observer);

  bool IsVisible(int32_t tab_id) const { return visible_tab_id_ == tab_id; }
  std::optional<TabInfo> MaybeGetVisible() const;

  std::optional<TabInfo> MaybeGetForId(int32_t tab_id) const;

  bool IsPlayingMedia(int32_t tab_id) const;

  // Tabs with `HasOrderExtractionActivity`, surfaced on
  // `brave://ads-internals` to confirm extraction without a real purchase.
  std::vector<TabInfo> GetOrderExtractions() const;

  // The sequence number of `campaign_id`'s own cache entry for `tab_id`, so
  // a conversion can tell whether anything has written to it since.
  std::optional<size_t> MaybeGetExtractedOrderSequenceNumberForCampaign(
      int32_t tab_id,
      const std::string& campaign_id) const;

  // Erases `campaign_id`'s own extracted order only if its sequence number
  // still equals `expected_sequence_number`, so a newer write is never lost.
  void ClearExtractedOrderForCampaignIfUnchanged(
      int32_t tab_id,
      const std::string& campaign_id,
      size_t expected_sequence_number);

 private:
  bool DoesExistForId(int32_t tab_id) const;
  TabInfo& GetOrCreateForId(int32_t tab_id);
  void RemoveForId(int32_t tab_id);

  // Clears `tab`'s extracted orders and their sequence numbers together,
  // so neither lingers once the other is gone.
  void ClearExtractedOrdersForTab(TabInfo& tab);

  void NotifyTabDidChangeFocus(int32_t tab_id);
  void NotifyTabDidChange(const TabInfo& tab);
  void NotifyTabExtractedOrder(const TabInfo& tab,
                               bool id_requested,
                               bool value_requested);
  void NotifyTabOrderExtractionWillNotResolve(int32_t tab_id);
  void NotifyTabDidLoad(const TabInfo& tab, int http_status_code);
  void NotifyTabDidFailToLoad(const TabInfo& tab);
  void NotifyDidOpenNewTab(const TabInfo& tab);
  void NotifyTextContentDidChange(int32_t tab_id,
                                  base::span<const GURL> redirect_chain,
                                  const std::string& text);
  void NotifyDidCloseTab(int32_t tab_id);
  void NotifyTabDidStartPlayingMedia(int32_t tab_id);
  void NotifyTabDidStopPlayingMedia(int32_t tab_id);

  // AdsClientNotifierObserver:
  void OnNotifyTabTextContentDidChange(int32_t tab_id,
                                       const std::vector<GURL>& redirect_chain,
                                       const std::string& text) override;
  void OnNotifyTabDidStartPlayingMedia(int32_t tab_id) override;
  void OnNotifyTabDidStopPlayingMedia(int32_t tab_id) override;
  void OnNotifyTabDidChange(int32_t tab_id,
                            const std::vector<GURL>& redirect_chain,
                            bool is_new_navigation,
                            bool is_restoring,
                            bool is_visible) override;
  void OnNotifyTabDidLoad(int32_t tab_id, int http_status_code) override;
  void OnNotifyTabDidFailToLoad(int32_t tab_id) override;
  void OnNotifyDidCloseTab(int32_t tab_id) override;
  void OnNotifyOrderExtractionHasResolved(
      int32_t tab_id,
      const GURL& extracted_for_url,
      base::span<const std::string> id_extraction_campaign_ids,
      base::span<const std::string> value_extraction_campaign_ids,
      bool id_requested,
      base::optional_ref<const std::string> id,
      bool value_requested,
      base::optional_ref<const std::string> value,
      base::optional_ref<const std::string> currency) override;
  void OnNotifyOrderExtractionWillNotResolve(int32_t tab_id) override;

  base::ObserverList<TabManagerObserver> observers_;

  base::ScopedObservation<AdsClient, AdsClientNotifierObserver>
      ads_client_observation_{this};

  std::optional<int32_t> visible_tab_id_;

  absl::flat_hash_map</*tab_id*/ int32_t, TabInfo> tabs_;

  // The sequence number a campaign's cache entry was last written with.
  // Cache-management metadata only; never exposed through `TabInfo`.
  absl::flat_hash_map<
      /*tab_id*/ int32_t,
      base::flat_map</*campaign_id*/ std::string, size_t>>
      extracted_order_sequence_number_by_campaign_id_by_tab_id_;

  // Source of the values stored above, shared across all tabs and campaigns
  // so a value is never reissued even once an entry is erased and recreated.
  size_t next_extracted_order_sequence_number_ = 0;

  uint32_t last_text_content_hash_ = 0;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_MANAGER_H_
