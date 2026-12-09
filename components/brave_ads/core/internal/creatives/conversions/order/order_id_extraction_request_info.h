/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_ID_EXTRACTION_REQUEST_INFO_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_ID_EXTRACTION_REQUEST_INFO_H_

#include <string>
#include <vector>

#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"

namespace brave_ads {

// What a page's order ID extraction should do, and which campaigns asked
// for it, see `Conversions::MaybeGetOrderPatternsCallback`.
struct OrderIdExtractionRequestInfo final {
  bool should_extract = false;
  mojom::OrderIdExtractionPatternsInfoPtr extraction_patterns;
  std::vector<std::string> campaign_ids;
};

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_ID_EXTRACTION_REQUEST_INFO_H_
