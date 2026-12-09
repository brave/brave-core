/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_EPHEMERAL_STORAGE_EPHEMERAL_STORAGE_TYPES_H_
#define BRAVE_COMPONENTS_EPHEMERAL_STORAGE_EPHEMERAL_STORAGE_TYPES_H_

#include <optional>
#include <string>
#include <vector>

#include "content/public/browser/storage_partition_config.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ephemeral_storage {

// TLD ephemeral area is keyed by the TLD-specific security domain and
// StoragePartitionConfig.
struct TLDEphemeralAreaKey {
  // Builds the key addressing the ephemeral storage area of `url`. This is the
  // only way to build a key, so that `origin` always matches `storage_domain`.
  static TLDEphemeralAreaKey CreateForURL(
      const GURL& url,
      const content::StoragePartitionConfig& storage_partition_config);

  // net::URLToEphemeralStorageDomain() of the URL this area was created for: a
  // registrable domain, or a serialized origin when the host has none
  // (localhost, bare IP addresses). Used verbatim as the ephemeral cookie
  // store key.
  std::string storage_domain;
  // The origin representing `storage_domain`, nullopt for opaque origins. Use
  // this to address the area rather than prepending a scheme to
  // `storage_domain`, which is already a serialized origin in the latter case.
  std::optional<url::Origin> origin;
  content::StoragePartitionConfig storage_partition_config;

  // Every origin whose StorageKey-aware storage belongs to this area, see
  // net::EphemeralStorageDomainOrigins().
  std::vector<url::Origin> GetAreaOrigins() const;

  friend bool operator==(const TLDEphemeralAreaKey&,
                         const TLDEphemeralAreaKey&) = default;
  friend auto operator<=>(const TLDEphemeralAreaKey&,
                          const TLDEphemeralAreaKey&) = default;
};

// Defines storage cleanup enforcement modes.
enum class StorageCleanupMode {
  kDefault,
  kImmediateShred,
  kOnExitShred,
};

}  // namespace ephemeral_storage

#endif  // BRAVE_COMPONENTS_EPHEMERAL_STORAGE_EPHEMERAL_STORAGE_TYPES_H_
