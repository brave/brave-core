/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_util.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/extend.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/containers/map_util.h"
#include "base/containers/span.h"
#include "base/numerics/safe_conversions.h"
#include "base/types/optional_ref.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/component_order_id_extraction_patterns_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/component_order_value_extraction_patterns_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_page_type.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_selector_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_ads/core/public/common/url/url_util.h"
#include "url/gurl.h"

namespace brave_ads {

namespace {

std::vector<mojom::OrderExtractionSelectorInfoPtr> ToMojomSelectors(
    OrderExtractionSelectors selectors) {
  std::vector<mojom::OrderExtractionSelectorInfoPtr> mojom_selectors;
  mojom_selectors.reserve(selectors.size());

  for (auto& selector : selectors) {
    mojom::OrderExtractionSelectorInfoPtr mojom_selector =
        mojom::OrderExtractionSelectorInfo::New();
    mojom_selector->selector = std::move(selector.selector);
    mojom_selector->attribute_name = std::move(selector.attribute_name);
    mojom_selector->pattern = std::move(selector.pattern);
    mojom_selector->validation_pattern = std::move(selector.validation_pattern);
    mojom_selectors.push_back(std::move(mojom_selector));
  }

  return mojom_selectors;
}

// Returns the regexes for the detected language first, followed by the
// remaining languages. With no `detected_language`, no lookup is attempted
// and every language is returned in schema order.
std::vector<std::string> OrderRegexesByLanguage(
    const base::flat_map<std::string, std::string>& regexes_by_language,
    base::optional_ref<const std::string> detected_language) {
  std::vector<std::string> ordered_regexes;
  ordered_regexes.reserve(regexes_by_language.size());

  if (detected_language) {
    if (const auto language_iter = regexes_by_language.find(*detected_language);
        language_iter != regexes_by_language.cend()) {
      ordered_regexes.push_back(language_iter->second);
    }
  }
  for (const auto& [language, regex] : regexes_by_language) {
    if (!detected_language || language != *detected_language) {
      ordered_regexes.push_back(regex);
    }
  }

  return ordered_regexes;
}

// Returns the order extraction selectors configured for `site`, unioning
// only the page types the current page actually matched as.
OrderExtractionSelectors ResolveSelectorsForSite(
    const base::flat_map<
        std::string,
        base::flat_map<OrderExtractionPageType, OrderExtractionSelectors>>&
        selectors_by_site,
    base::optional_ref<const std::string> site,
    const base::flat_set<OrderExtractionPageType>& page_types) {
  if (!site) {
    return {};
  }

  const auto* const selectors_by_page_type =
      base::FindOrNull(selectors_by_site, *site);
  if (!selectors_by_page_type) {
    return {};
  }

  OrderExtractionSelectors order_extraction_selectors;
  for (const OrderExtractionPageType page_type : page_types) {
    if (const auto* const selectors =
            base::FindOrNull(*selectors_by_page_type, page_type)) {
      base::Extend(order_extraction_selectors, base::span(*selectors));
    }
  }

  return order_extraction_selectors;
}

// Returns the validation pattern overridden for `site`, or the default
// pattern if it has none.
std::optional<std::string> ResolveValidationPatternForSite(
    const base::flat_map<std::string, std::string>& pattern_overrides,
    base::optional_ref<const std::string> site,
    const std::string& default_pattern) {
  if (site) {
    if (const auto* const override_pattern =
            base::FindOrNull(pattern_overrides, *site)) {
      return *override_pattern;
    }
  }

  if (!default_pattern.empty()) {
    return default_pattern;
  }

  return std::nullopt;
}

// Returns the search bound overridden for `site`, or the default bound if
// it has none.
int ResolveSearchBoundForSite(
    const base::flat_map<std::string, int>& bound_overrides,
    base::optional_ref<const std::string> site,
    int default_bound) {
  if (site) {
    if (const auto* const override_bound =
            base::FindOrNull(bound_overrides, *site)) {
      return *override_bound;
    }
  }

  return default_bound;
}

}  // namespace

std::optional<std::string> ResolveSiteForCandidates(
    const ComponentOrderIdExtractionPatternsInfo&
        component_order_id_extraction_patterns,
    const ComponentOrderValueExtractionPatternsInfo&
        component_order_value_extraction_patterns,
    base::span<const std::string> site_candidates) {
  // One site is selected across both ID and value extraction, most specific
  // first, so a page's settings never mix fields from different site levels.
  for (const std::string& site : site_candidates) {
    if (component_order_id_extraction_patterns.selectors.contains(site) ||
        component_order_id_extraction_patterns
            .max_combined_text_length_to_search_overrides.contains(site) ||
        component_order_id_extraction_patterns
            .number_of_descendant_levels_to_search_overrides.contains(site) ||
        component_order_id_extraction_patterns.validation_pattern_overrides
            .contains(site) ||
        component_order_value_extraction_patterns.selectors.contains(site) ||
        component_order_value_extraction_patterns
            .number_of_ancestor_levels_to_search_overrides.contains(site)) {
      return site;
    }
  }

  return std::nullopt;
}

std::vector<std::string> BuildSiteCandidates(const GURL& url) {
  std::vector<std::string> site_candidates;

  if (!url.has_host()) {
    return site_candidates;
  }

  const std::string registrable_domain = GetRegistrableDomainOrHost(url);

  // Most specific subdomain first, down to the registrable domain, so a
  // setting configured for an intermediate subdomain is never skipped over.
  std::string_view host = url.host();
  while (host != registrable_domain) {
    site_candidates.emplace_back(host);

    const size_t dot_pos = host.find('.');
    if (dot_pos == std::string_view::npos) {
      return site_candidates;
    }

    host.remove_prefix(dot_pos + 1);
  }

  site_candidates.emplace_back(host);
  return site_candidates;
}

mojom::OrderIdExtractionPatternsInfoPtr ToOrderIdExtractionPatterns(
    const ComponentOrderIdExtractionPatternsInfo&
        component_order_id_extraction_patterns,
    base::optional_ref<const std::string> site,
    const base::flat_set<OrderExtractionPageType>& page_types,
    base::optional_ref<const std::string> detected_language) {
  mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      mojom::OrderIdExtractionPatternsInfo::New();

  order_id_extraction_patterns->selectors =
      ToMojomSelectors(ResolveSelectorsForSite(
          component_order_id_extraction_patterns.selectors, site, page_types));
  order_id_extraction_patterns->regexes = OrderRegexesByLanguage(
      component_order_id_extraction_patterns.regexes, detected_language);
  order_id_extraction_patterns->max_combined_text_length_to_search =
      base::saturated_cast<uint32_t>(ResolveSearchBoundForSite(
          component_order_id_extraction_patterns
              .max_combined_text_length_to_search_overrides,
          site,
          component_order_id_extraction_patterns
              .default_max_combined_text_length_to_search));
  order_id_extraction_patterns->number_of_descendant_levels_to_search =
      base::saturated_cast<uint32_t>(ResolveSearchBoundForSite(
          component_order_id_extraction_patterns
              .number_of_descendant_levels_to_search_overrides,
          site,
          component_order_id_extraction_patterns
              .default_number_of_descendant_levels_to_search));
  order_id_extraction_patterns->validation_pattern =
      ResolveValidationPatternForSite(
          component_order_id_extraction_patterns.validation_pattern_overrides,
          site,
          component_order_id_extraction_patterns.default_validation_pattern);

  return order_id_extraction_patterns;
}

mojom::OrderValueExtractionPatternsInfoPtr ToOrderValueExtractionPatterns(
    const ComponentOrderValueExtractionPatternsInfo&
        component_order_value_extraction_patterns,
    base::optional_ref<const std::string> site,
    const base::flat_set<OrderExtractionPageType>& page_types,
    base::optional_ref<const std::string> detected_language) {
  mojom::OrderValueExtractionPatternsInfoPtr order_value_extraction_patterns =
      mojom::OrderValueExtractionPatternsInfo::New();

  order_value_extraction_patterns->selectors =
      ToMojomSelectors(ResolveSelectorsForSite(
          component_order_value_extraction_patterns.selectors, site,
          page_types));
  // Keeps the currency code as the map key, so a matching currency's
  // identity survives into `OrderInfo` rather than being discarded here.
  order_value_extraction_patterns->currency_regexes =
      component_order_value_extraction_patterns.currency_regexes;
  order_value_extraction_patterns->keyword_regexes = OrderRegexesByLanguage(
      component_order_value_extraction_patterns.keyword_regexes,
      detected_language);
  order_value_extraction_patterns->number_of_ancestor_levels_to_search =
      base::saturated_cast<uint32_t>(ResolveSearchBoundForSite(
          component_order_value_extraction_patterns
              .number_of_ancestor_levels_to_search_overrides,
          site,
          component_order_value_extraction_patterns
              .default_number_of_ancestor_levels_to_search));

  return order_value_extraction_patterns;
}

}  // namespace brave_ads
