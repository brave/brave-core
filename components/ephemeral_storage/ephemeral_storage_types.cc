/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ephemeral_storage/ephemeral_storage_types.h"

#include <optional>
#include <string>
#include <utility>

#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/base/url_util.h"
#include "url/url_canon.h"

namespace ephemeral_storage {

namespace {

// Returns the origin representing the ephemeral storage domain of `url`, or
// nullopt for opaque origins, which address no storage domain.
std::optional<url::Origin> URLToEphemeralStorageOrigin(const GURL& url) {
  const std::string domain =
      net::registry_controlled_domains::GetDomainAndRegistry(
          url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  if (!domain.empty()) {
    const int default_port = url::DefaultPortForScheme(url.scheme());
    const uint16_t port = default_port == url::PORT_UNSPECIFIED
                              ? url.EffectiveIntPort()
                              : default_port;
    return url::Origin::CreateFromNormalizedTuple(url.GetScheme(),
                                                   std::move(domain), port);
  }

  // The storage domain is the serialized origin in this case, so the origin
  // already represents itself.
  url::Origin origin = url::Origin::Create(url);
  if (origin.opaque()) {
    return std::nullopt;
  }
  return origin;
}

}  // namespace

// static
TLDEphemeralAreaKey TLDEphemeralAreaKey::CreateForURL(
    const GURL& url,
    const content::StoragePartitionConfig& storage_partition_config) {
  return {net::URLToEphemeralStorageDomain(url),
          URLToEphemeralStorageOrigin(url), storage_partition_config};
}

}  // namespace ephemeral_storage
