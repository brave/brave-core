/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/common/url/url_util_internal.h"

#include <string>
#include <string_view>

#include "base/check.h"
#include "base/containers/fixed_flat_set.h"
#include "base/feature_list.h"
#include "brave/components/brave_recap/common/features.h"
#include "brave/components/brave_recap/common/webui_constants.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/base/url_util.h"
#include "url/gurl.h"

namespace brave_ads {

namespace {

constexpr std::string_view kChromeScheme = "chrome";

constexpr auto kAllowedInternalRootHosts =
    base::MakeFixedFlatSet<std::string_view>(
        {"getting-started", "leo-ai", "rewards", "sync", "wallet"});

constexpr std::string_view kInternalSettingsHost = "settings";

constexpr std::string_view kSearchEnginesPath = "/searchEngines";
constexpr std::string_view kSearchPath = "/search";
constexpr std::string_view kDefaultSearchPath = "/search/defaultSearch";
constexpr std::string_view kSearchQuery = "search";

// Allows a future ad promoting the gestures feature to target this page as
// a conversion.
constexpr std::string_view kGesturesPath = "/system/gestures";

bool IsAllowedInternalRootHost(std::string_view host) {
  if (host == kBraveRecapHost) {
    return base::FeatureList::IsEnabled(brave_recap::features::kBraveRecap);
  }

  return kAllowedInternalRootHosts.contains(host);
}

}  // namespace

bool HasSearchQuery(const GURL& url) {
  CHECK(url.is_valid());
  CHECK(url.has_query());

  for (net::QueryIterator iter(url); !iter.IsAtEnd(); iter.Advance()) {
    if (iter.GetKey() != kSearchQuery || iter.GetValue().empty()) {
      return false;
    }
  }

  return true;
}

bool ShouldSupportInternalUrl(const GURL& url) {
  if (!url.is_valid()) {
    return false;
  }

  if (!url.SchemeIs(kChromeScheme)) {
    // Do not support schemes other than chrome://.
    return false;
  }

  std::string_view url_host = url.host();
  std::string_view url_path = url.path();

  if (IsAllowedInternalRootHost(url_host)) {
    // Only support the root path for these hosts, without a query.
    return url_path == "/" && !url.has_query();
  }

  if (url_host != kInternalSettingsHost) {
    // Do not support hosts other than chrome://settings.
    return false;
  }

  if (url_path == kGesturesPath || url_path == kSearchEnginesPath ||
      url_path == kSearchPath || url_path == kDefaultSearchPath) {
    if (!url.has_query()) {
      // Support chrome://settings/system/gestures,
      // chrome://settings/searchEngines,
      // chrome://settings/searchEngines/defaultSearch and
      // chrome://settings/search paths without a query.
      return true;
    }

    // Support chrome://settings/search paths with a query.
    return url_path != kGesturesPath && HasSearchQuery(url);
  }

  // We can reject everything else!
  return false;
}

bool HostHasRegistryControlledDomain(std::string_view host) {
  return net::registry_controlled_domains::HostHasRegistryControlledDomain(
      host, net::registry_controlled_domains::EXCLUDE_UNKNOWN_REGISTRIES,
      net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
}

bool DoesETLDPlusOneContainWildcards(const GURL& url) {
  if (!url.is_valid()) {
    return false;
  }

  // There's no need to check for a question mark wildcard, because
  // `GetDomainAndRegistry` returns an empty string for invalid URLs. Host names
  // containing a '?' are deemed invalid.
  constexpr char kUrlEncodedAsteriskWildcard[] = "%2A";

  const std::string domain_and_registry =
      net::registry_controlled_domains::GetDomainAndRegistry(
          url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);

  return domain_and_registry.contains(kUrlEncodedAsteriskWildcard);
}

}  // namespace brave_ads
