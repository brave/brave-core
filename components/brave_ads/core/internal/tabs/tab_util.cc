/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/tabs/tab_util.h"

#include <algorithm>

#include "brave/components/brave_ads/core/internal/tabs/tab_info.h"
#include "brave/components/brave_ads/core/public/common/url/url_util.h"
#include "url/gurl.h"

namespace brave_ads {

bool IsSameDomain(const TabInfo& tab, const GURL& extracted_for_url) {
  return !tab.redirect_chain.empty() &&
         SameDomainOrHost(extracted_for_url, tab.redirect_chain.back());
}

bool HasExtractedOrder(const TabInfo& tab) {
  return tab.extracted_order.id.has_value() ||
         tab.extracted_order.value.has_value();
}

bool ShouldClearExtractedOrder(bool does_exist,
                               const TabInfo& tab,
                               base::span<const GURL> new_redirect_chain) {
  // Independent of whether this is a new navigation, so back/forward cannot
  // leak an order value/ID into an unrelated conversion either.
  return does_exist && !tab.redirect_chain.empty() &&
         !std::ranges::equal(tab.redirect_chain, new_redirect_chain) &&
         !SameDomainOrHost(tab.redirect_chain.back(),
                           new_redirect_chain.back());
}

}  // namespace brave_ads
