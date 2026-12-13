/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_PATTERNS_UTIL_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_PATTERNS_UTIL_H_

#include <optional>
#include <string>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "base/types/optional_ref.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_page_type.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-forward.h"

class GURL;

namespace brave_ads {

struct ComponentOrderIdExtractionPatternsInfo;
struct ComponentOrderValueExtractionPatternsInfo;

// Returns the most specific subdomain first, down to the registrable
// domain, so every setting resolves against one consistent site list.
std::vector<std::string> BuildSiteCandidates(const GURL& url);

// Returns the most specific site, across `site_candidates`, configured with
// an override in either component, or `std::nullopt` if none are. Chosen
// once for both ID and value extraction, so a page's settings always come
// from one site level rather than mixing fields across levels.
std::optional<std::string> ResolveSiteForCandidates(
    const ComponentOrderIdExtractionPatternsInfo&
        component_order_id_extraction_patterns,
    const ComponentOrderValueExtractionPatternsInfo&
        component_order_value_extraction_patterns,
    base::span<const std::string> site_candidates);

// Converts component-level patterns to site-specific Mojom patterns for
// `site`, and `detected_language` regexes first (else every language in
// schema order). Only selectors for `page_types` are resolved.
mojom::OrderIdExtractionPatternsInfoPtr ToOrderIdExtractionPatterns(
    const ComponentOrderIdExtractionPatternsInfo&
        component_order_id_extraction_patterns,
    base::optional_ref<const std::string> site,
    const base::flat_set<OrderExtractionPageType>& page_types,
    base::optional_ref<const std::string> detected_language);

// Converts component-level patterns to site-specific Mojom patterns for
// `site`, and `detected_language` regexes first (else every language in
// schema order). Only selectors for `page_types` are resolved.
mojom::OrderValueExtractionPatternsInfoPtr ToOrderValueExtractionPatterns(
    const ComponentOrderValueExtractionPatternsInfo&
        component_order_value_extraction_patterns,
    base::optional_ref<const std::string> site,
    const base::flat_set<OrderExtractionPageType>& page_types,
    base::optional_ref<const std::string> detected_language);

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_CREATIVES_CONVERSIONS_ORDER_ORDER_EXTRACTION_PATTERNS_UTIL_H_
