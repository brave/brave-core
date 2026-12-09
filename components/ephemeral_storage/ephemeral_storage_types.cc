/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ephemeral_storage/ephemeral_storage_types.h"

#include "net/base/url_util.h"

namespace ephemeral_storage {

// static
TLDEphemeralAreaKey TLDEphemeralAreaKey::CreateForURL(
    const GURL& url,
    const content::StoragePartitionConfig& storage_partition_config) {
  return {net::URLToEphemeralStorageDomain(url),
          net::URLToEphemeralStorageOrigin(url), storage_partition_config};
}

std::vector<url::Origin> TLDEphemeralAreaKey::GetAreaOrigins() const {
  if (!origin) {
    return {};
  }
  return net::EphemeralStorageDomainOrigins(origin->GetURL());
}

}  // namespace ephemeral_storage
