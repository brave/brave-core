// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/query_filter/browser/utils.h"

#include <optional>
#include <string>
#include <string_view>

#include "base/containers/fixed_flat_set.h"
#include "brave/components/query_filter/browser/query_filter_data.h"
#include "brave/components/url_filtering/stripper.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"

namespace {

// URLs with these hostnames will not be modified by the query filter.
// These are exact match comparisons. Sub-domains are not
// automatically included.
static constexpr auto kExemptedHostnames =
    base::MakeFixedFlatSet<std::string_view>(
        base::sorted_unique,
        {
            // https://github.com/brave/brave-browser/issues/41134
            "urldefense.com",
        });

}  // namespace

namespace query_filter {

std::optional<GURL> ApplyQueryFilter(const GURL& original_url) {
  return url_filtering::StripQueryParameter(
      original_url, QueryFilterData::GetInstance()->rules(),
      url_filtering::UrlStrippingClient::kQueryFilter);
}

std::optional<GURL> MaybeApplyQueryStringFilter(
    const std::optional<url::Origin>& request_initiator,
    const GURL& redirect_source_url,
    const GURL& request_url,
    const std::string& request_method,
    const bool internal_redirect) {
  if (!request_url.has_query()) {
    // Optimization:
    // If there are no query params then we have nothing to strip.
    return std::nullopt;
  }
  if (request_method != "GET") {
    return std::nullopt;
  }

  if (request_url.has_host() &&
      kExemptedHostnames.count(request_url.host()) == 1) {
    return std::nullopt;
  }

  if (redirect_source_url.is_valid()) {
    if (internal_redirect) {
      // Ignore internal redirects since we trigger them.
      return std::nullopt;
    }

    if (net::registry_controlled_domains::SameDomainOrHost(
            redirect_source_url, request_url,
            net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES)) {
      // Same-site redirects are exempted.
      return std::nullopt;
    }
  } else if (request_initiator.has_value() &&
             net::registry_controlled_domains::SameDomainOrHost(
                 request_url, *request_initiator,
                 net::registry_controlled_domains::
                     INCLUDE_PRIVATE_REGISTRIES)) {
    // Same-site requests are exempted.
    return std::nullopt;
  }

  return ApplyQueryFilter(request_url);
}
}  // namespace query_filter
