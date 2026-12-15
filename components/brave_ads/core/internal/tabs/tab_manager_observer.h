/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_MANAGER_OBSERVER_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_MANAGER_OBSERVER_H_

#include <cstdint>
#include <string>

#include "base/containers/span.h"
#include "base/observer_list_types.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_field_type.h"
#include "url/gurl.h"

namespace brave_ads {

struct TabInfo;

class TabManagerObserver : public base::CheckedObserver {
 public:
  // Invoked when a new `tab` is opened.
  virtual void OnDidOpenNewTab(const TabInfo& tab) {}

  // Invoked when the `tab` has loaded.
  virtual void OnTabDidLoad(const TabInfo& tab, int http_status_code) {}

  // Invoked when the `tab` failed to load, e.g., due to a network error.
  virtual void OnTabDidFailToLoad(const TabInfo& tab) {}

  // Invoked when the tab specfied by `tab_id` changes focus.
  virtual void OnTabDidChangeFocus(int32_t tab_id) {}

  // Invoked when the `tab` is updated.
  virtual void OnTabDidChange(const TabInfo& tab) {}

  // Invoked when order id or value extraction for the `tab` resolves;
  // distinct from `OnTabDidChange`, which only fires for a new navigation.
  virtual void OnTabExtractedOrder(
      const TabInfo& tab,
      ExtractedOrderFieldType extracted_order_field_type) {}

  // Invoked when the text content for the tab specified by `tab_id` did change.
  virtual void OnTextContentDidChange(int32_t tab_id,
                                      base::span<const GURL> redirect_chain,
                                      const std::string& text) {}

  // Invoked when a tab is closed with the given `tab_id`.
  virtual void OnDidCloseTab(int32_t tab_id) {}

  // Invoked when the tab specified by `tab_id` navigates away from, or
  // closes, a page with an order id/value extraction request that will
  // now never resolve.
  virtual void OnTabOrderExtractionWillNotResolve(int32_t tab_id) {}

  // Invoked when media starts playing in a tab specified by `tab_id`.
  virtual void OnTabDidStartPlayingMedia(int32_t tab_id) {}

  // Invoked when media stops playing in a tab specified by `tab_id`.
  virtual void OnTabDidStopPlayingMedia(int32_t tab_id) {}
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_MANAGER_OBSERVER_H_
