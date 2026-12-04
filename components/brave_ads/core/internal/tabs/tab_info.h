/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_INFO_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_INFO_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/containers/flat_map.h"
#include "brave/components/brave_ads/core/internal/tabs/extracted_order_info.h"
#include "url/gurl.h"

namespace brave_ads {

struct TabInfo final {
  TabInfo();
  TabInfo(int32_t id,
          bool is_visible,
          std::vector<GURL> redirect_chain,
          bool is_playing_media);

  TabInfo(const TabInfo&);
  TabInfo& operator=(const TabInfo&);

  TabInfo(TabInfo&&) noexcept;
  TabInfo& operator=(TabInfo&&) noexcept;

  ~TabInfo();

  bool operator==(const TabInfo&) const = default;

  int32_t id = 0;
  bool is_visible = false;
  std::vector<GURL> redirect_chain;
  bool is_playing_media = false;

  // Each campaign's own extracted order, so a purchase for one campaign
  // never inherits or leaks details tied to another. A campaign's own entry
  // is cleared only once that campaign's conversion succeeds; an abandoned
  // purchase that never converts is not actively cleaned up, it is left
  // until that campaign's next real extraction overwrites it, or a domain
  // change or tab close clears it.
  base::flat_map</*campaign_id*/ std::string, ExtractedOrderInfo>
      extracted_orders_by_campaign_id;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_INFO_H_
