/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/tabs/tab_manager.h"

#include "base/check.h"
#include "base/containers/flat_set.h"
#include "base/containers/map_util.h"
#include "base/containers/span.h"
#include "base/hash/hash.h"
#include "brave/components/brave_ads/core/internal/ads_client/ads_client_util.h"
#include "brave/components/brave_ads/core/internal/common/logging_util.h"
#include "brave/components/brave_ads/core/internal/global_state/global_state.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_util.h"
#include "brave/components/brave_ads/core/public/ads_client/ads_client.h"  // IWYU pragma: keep
#include "url/gurl.h"

namespace brave_ads {

TabManager::TabManager() {
  ads_client_observation_.Observe(&GetAdsClient());
}

TabManager::~TabManager() = default;

// static
TabManager& TabManager::GetInstance() {
  return GlobalState::GetInstance()->GetTabManager();
}

void TabManager::AddObserver(TabManagerObserver* const observer) {
  CHECK(observer);

  observers_.AddObserver(observer);
}

void TabManager::RemoveObserver(TabManagerObserver* const observer) {
  CHECK(observer);

  observers_.RemoveObserver(observer);
}

std::optional<TabInfo> TabManager::MaybeGetVisible() const {
  if (!visible_tab_id_) {
    // `OnNotifyTabDidChange` was not invoked for a tab that is currently
    // visible in the browsing session.
    return std::nullopt;
  }

  return MaybeGetForId(*visible_tab_id_);
}

std::optional<TabInfo> TabManager::MaybeGetForId(int32_t tab_id) const {
  if (!DoesExistForId(tab_id)) {
    return std::nullopt;
  }

  return tabs_.at(tab_id);
}

bool TabManager::IsPlayingMedia(int32_t tab_id) const {
  if (std::optional<TabInfo> tab = MaybeGetForId(tab_id)) {
    return tab->is_playing_media;
  }

  return false;
}

std::vector<TabInfo> TabManager::GetOrderExtractions() const {
  std::vector<TabInfo> order_extractions;

  for (const auto& [tab_id, tab] : tabs_) {
    if (HasOrderExtractionActivity(tab)) {
      order_extractions.push_back(tab);
    }
  }

  return order_extractions;
}

///////////////////////////////////////////////////////////////////////////////

bool TabManager::DoesExistForId(int32_t tab_id) const {
  return tabs_.contains(tab_id);
}

TabInfo& TabManager::GetOrCreateForId(int32_t tab_id) {
  if (!DoesExistForId(tab_id)) {
    // Create a new tab.
    TabInfo tab;
    tab.id = tab_id;
    tabs_[tab_id] = tab;
  }

  return tabs_[tab_id];
}

void TabManager::RemoveForId(int32_t tab_id) {
  tabs_.erase(tab_id);

  // Safe to erase: a future extraction for a reused `tab_id` (a discard
  // reuses it; see `AdsTabHelper::OnDiscardContents`) draws a fresh
  // sequence number from `next_extracted_order_sequence_number_`, never
  // one already captured by a pending callback.
  extracted_order_sequence_number_by_campaign_id_by_tab_id_.erase(tab_id);

  if (tabs_.empty()) {
    BLOG(2, "There are no tabs");

    // If there are no tabs left, clear the visible tab id.
    visible_tab_id_.reset();
    return;
  }

  if (visible_tab_id_ == tab_id) {
    // If the removed tab was the visible one, clear the visible tab id.
    visible_tab_id_.reset();
  }
}

void TabManager::ClearExtractedOrdersForTab(TabInfo& tab) {
  tab.extracted_orders_by_campaign_id.clear();
  extracted_order_sequence_number_by_campaign_id_by_tab_id_.erase(tab.id);
}

void TabManager::NotifyDidOpenNewTab(const TabInfo& tab) {
  observers_.Notify(&TabManagerObserver::OnDidOpenNewTab, tab);
}

void TabManager::NotifyTabDidLoad(const TabInfo& tab, int http_status_code) {
  observers_.Notify(&TabManagerObserver::OnTabDidLoad, tab, http_status_code);
}

void TabManager::NotifyTabDidFailToLoad(const TabInfo& tab) {
  observers_.Notify(&TabManagerObserver::OnTabDidFailToLoad, tab);
}

void TabManager::NotifyTabDidChangeFocus(int32_t tab_id) {
  observers_.Notify(&TabManagerObserver::OnTabDidChangeFocus, tab_id);
}

void TabManager::NotifyTabDidChange(const TabInfo& tab) {
  observers_.Notify(&TabManagerObserver::OnTabDidChange, tab);
}

void TabManager::NotifyTabExtractedOrder(const TabInfo& tab,
                                         bool id_requested,
                                         bool value_requested) {
  observers_.Notify(&TabManagerObserver::OnTabExtractedOrder, tab, id_requested,
                    value_requested);
}

void TabManager::NotifyTextContentDidChange(
    int32_t tab_id,
    base::span<const GURL> redirect_chain,
    const std::string& text) {
  observers_.Notify(&TabManagerObserver::OnTextContentDidChange, tab_id,
                    redirect_chain, text);
}

void TabManager::NotifyDidCloseTab(int32_t tab_id) {
  observers_.Notify(&TabManagerObserver::OnDidCloseTab, tab_id);
}

void TabManager::NotifyTabDidStartPlayingMedia(int32_t tab_id) {
  observers_.Notify(&TabManagerObserver::OnTabDidStartPlayingMedia, tab_id);
}

void TabManager::NotifyTabDidStopPlayingMedia(int32_t tab_id) {
  observers_.Notify(&TabManagerObserver::OnTabDidStopPlayingMedia, tab_id);
}

void TabManager::OnNotifyTabTextContentDidChange(
    int32_t tab_id,
    const std::vector<GURL>& redirect_chain,
    const std::string& text) {
  CHECK(!redirect_chain.empty());

  const uint32_t hash = base::FastHash(text);
  if (hash == last_text_content_hash_) {
    // No change.
    return;
  }
  last_text_content_hash_ = hash;

  BLOG(2, "Tab id " << tab_id << " text content changed");
  NotifyTextContentDidChange(tab_id, redirect_chain, text);
}

void TabManager::OnNotifyTabDidStartPlayingMedia(int32_t tab_id) {
  TabInfo& tab = GetOrCreateForId(tab_id);
  if (tab.is_playing_media) {
    // Already playing media.
    return;
  }
  tab.is_playing_media = true;

  BLOG(2, "Tab id " << tab_id << " started playing media");
  NotifyTabDidStartPlayingMedia(tab_id);
}

void TabManager::OnNotifyTabDidStopPlayingMedia(int32_t tab_id) {
  TabInfo& tab = GetOrCreateForId(tab_id);
  if (!tab.is_playing_media) {
    // Not playing media.
    return;
  }
  tab.is_playing_media = false;

  BLOG(2, "Tab id " << tab_id << " stopped playing media");
  NotifyTabDidStopPlayingMedia(tab_id);
}

void TabManager::OnNotifyTabDidChange(int32_t tab_id,
                                      const std::vector<GURL>& redirect_chain,
                                      bool is_new_navigation,
                                      bool is_restoring,
                                      bool is_visible) {
  CHECK(!redirect_chain.empty());

  const bool does_exist = DoesExistForId(tab_id);

  TabInfo& tab = GetOrCreateForId(tab_id);

  // Check if the tab changed.
  const bool did_change =
      does_exist && is_new_navigation && tab.redirect_chain != redirect_chain;

  // Check if the tab changed focus.
  const bool did_change_focus = !does_exist || tab.is_visible != is_visible;

  // Applied only after observers are notified, so a conversion deferred for
  // the page just left can still see its own extracted order.
  const bool should_clear_extracted_order =
      ShouldClearExtractedOrder(tab, redirect_chain);

  // Update the tab.
  tab.is_visible = is_visible;
  tab.redirect_chain = redirect_chain;

  if (is_visible) {
    // Update the visible tab id.
    visible_tab_id_ = tab_id;
  } else {
    if (visible_tab_id_ == tab_id) {
      // The visible tab id has become occluded.
      visible_tab_id_.reset();
    }
  }

  if (is_restoring) {
    if (should_clear_extracted_order) {
      ClearExtractedOrdersForTab(tab);
    }
    return BLOG(2, "Restored " << (is_visible ? "focused" : "occluded")
                               << " tab with id " << tab_id);
  }

  // Notify observers.
  if (!does_exist) {
    BLOG(2, "Created tab with id " << tab_id);
    NotifyDidOpenNewTab(tab);
  }

  if (did_change) {
    BLOG(2, "Tab id " << tab_id << " did change");
    NotifyTabDidChange(tab);
  }

  if (did_change_focus) {
    BLOG(2, "Tab id " << tab_id << " did become "
                      << (is_visible ? "focused" : "occluded"));
    NotifyTabDidChangeFocus(tab_id);
  }

  if (should_clear_extracted_order) {
    ClearExtractedOrdersForTab(tab);
  }
}

void TabManager::OnNotifyTabDidLoad(int32_t tab_id, int http_status_code) {
  if (std::optional<TabInfo> tab = MaybeGetForId(tab_id)) {
    NotifyTabDidLoad(*tab, http_status_code);
  }
}

void TabManager::OnNotifyTabDidFailToLoad(int32_t tab_id) {
  if (std::optional<TabInfo> tab = MaybeGetForId(tab_id)) {
    NotifyTabDidFailToLoad(*tab);
  }
}

void TabManager::OnNotifyDidCloseTab(int32_t tab_id) {
  BLOG(2, "Tab id " << tab_id << " was closed");

  // Observers (e.g. a deferred conversion) may still need this tab's state,
  // such as its extracted order, so notify before removing it.
  NotifyDidCloseTab(tab_id);

  RemoveForId(tab_id);
}

void TabManager::NotifyTabOrderExtractionWillNotResolve(int32_t tab_id) {
  observers_.Notify(&TabManagerObserver::OnTabOrderExtractionWillNotResolve,
                    tab_id);
}

void TabManager::OnNotifyOrderExtractionWillNotResolve(int32_t tab_id) {
  NotifyTabOrderExtractionWillNotResolve(tab_id);
}

void TabManager::OnNotifyOrderExtractionHasResolved(
    int32_t tab_id,
    const GURL& extracted_for_url,
    base::span<const std::string> id_extraction_campaign_ids,
    base::span<const std::string> value_extraction_campaign_ids,
    bool id_requested,
    base::optional_ref<const std::string> id,
    bool value_requested,
    base::optional_ref<const std::string> value,
    base::optional_ref<const std::string> currency) {
  TabInfo* const tab = base::FindOrNull(tabs_, tab_id);
  if (!tab || !IsSameDomainOrHost(*tab, extracted_for_url)) {
    return;
  }

  // Tracks which campaigns this call wrote to, so each is bumped once below.
  base::flat_set<std::string> campaign_ids_to_bump;

  // Each campaign keeps its own slot, gated by its own requested fields, so
  // a newly matching campaign can never inherit another campaign's order.
  //
  // A missing `id`/`value` does not clear what's already resolved, since a
  // later page in the flow may simply lack the matching selector. A
  // concluded attempt still tags the campaign's slot even when it found
  // nothing, so `HasOrderExtractionActivity` can tell extraction happened.
  //
  // Bumped only when the order ID or order value is actually written, not
  // merely touched, so reading an unchanged slot still allows a later clear.
  if (id_requested) {
    for (const std::string& campaign_id : id_extraction_campaign_ids) {
      const auto [iter, did_insert] =
          tab->extracted_orders_by_campaign_id.try_emplace(campaign_id);
      if (id) {
        iter->second.id = id.CopyAsOptional();
      }
      if (did_insert || id) {
        campaign_ids_to_bump.insert(campaign_id);
      }
    }
  }
  if (value_requested) {
    for (const std::string& campaign_id : value_extraction_campaign_ids) {
      const auto [iter, did_insert] =
          tab->extracted_orders_by_campaign_id.try_emplace(campaign_id);
      if (value) {
        iter->second.value = value.CopyAsOptional();
        iter->second.currency = currency.CopyAsOptional();
      }
      if (did_insert || value) {
        campaign_ids_to_bump.insert(campaign_id);
      }
    }
  }

  // Each bumped campaign draws a fresh sequence number from a single
  // ever-increasing counter, not an increment of its own prior number, so
  // a number is never reissued even once an entry is erased and recreated.
  base::flat_map<std::string, size_t>&
      extracted_order_sequence_number_by_campaign_id =
          extracted_order_sequence_number_by_campaign_id_by_tab_id_[tab_id];
  for (const std::string& campaign_id : campaign_ids_to_bump) {
    extracted_order_sequence_number_by_campaign_id[campaign_id] =
        ++next_extracted_order_sequence_number_;
  }

  NotifyTabExtractedOrder(*tab, id_requested, value_requested);
}

std::optional<size_t>
TabManager::MaybeGetExtractedOrderSequenceNumberForCampaign(
    int32_t tab_id,
    const std::string& campaign_id) const {
  const auto* const extracted_order_sequence_number_by_campaign_id =
      base::FindOrNull(
          extracted_order_sequence_number_by_campaign_id_by_tab_id_, tab_id);
  if (!extracted_order_sequence_number_by_campaign_id) {
    return std::nullopt;
  }

  const size_t* const sequence_number = base::FindOrNull(
      *extracted_order_sequence_number_by_campaign_id, campaign_id);
  if (!sequence_number) {
    return std::nullopt;
  }

  return *sequence_number;
}

void TabManager::ClearExtractedOrderForCampaignIfUnchanged(
    int32_t tab_id,
    const std::string& campaign_id,
    size_t expected_sequence_number) {
  if (MaybeGetExtractedOrderSequenceNumberForCampaign(tab_id, campaign_id) !=
      expected_sequence_number) {
    // Something has written to this campaign's cache entry since it was
    // read, so clearing now could destroy a different purchase's details.
    return;
  }

  if (TabInfo* const tab = base::FindOrNull(tabs_, tab_id)) {
    tab->extracted_orders_by_campaign_id.erase(campaign_id);
  }

  if (auto* const extracted_order_sequence_number_by_campaign_id =
          base::FindOrNull(
              extracted_order_sequence_number_by_campaign_id_by_tab_id_,
              tab_id)) {
    extracted_order_sequence_number_by_campaign_id->erase(campaign_id);
  }
}

}  // namespace brave_ads
