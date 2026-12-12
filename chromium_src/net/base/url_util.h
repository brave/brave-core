// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_CHROMIUM_SRC_NET_BASE_URL_UTIL_H_
#define BRAVE_CHROMIUM_SRC_NET_BASE_URL_UTIL_H_

#include <net/base/url_util.h>  // IWYU pragma: export

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "net/base/net_export.h"
#include "url/origin.h"

namespace net {

// Convert this URL into an encoded storage domain string, which is used
// to identify a particular storage domain uniquely in a BrowserContext.
NET_EXPORT std::string URLToEphemeralStorageDomain(const GURL& url);

// Returns the origin representing the ephemeral storage domain of `url`:
// or nullopt for opaque origins, which address no storage domain.
NET_EXPORT std::optional<url::Origin> URLToEphemeralStorageOrigin(
    const GURL& url);

// Returns every origin whose storage belongs to the ephemeral storage domain
// of `url`.
NET_EXPORT std::vector<url::Origin> EphemeralStorageDomainOrigins(
    const GURL& url);

NET_EXPORT bool IsOnion(const GURL& url);

NET_EXPORT bool IsOnion(const url::Origin& origin);

NET_EXPORT bool IsLocalhostOrOnion(const GURL& url);

// Whether a request to `url` initiated by `initiator` is a cross-origin request
// coming from a .onion page. A ws(s) `url` is compared as its http(s)
// equivalent.
NET_EXPORT bool IsCrossOriginOnionRequest(const url::Origin& initiator,
                                          const GURL& url);
NET_EXPORT bool IsCrossOriginOnionRequest(std::string_view initiator,
                                          const GURL& url);

// Returns true if `host` is "onion" or a subdomain of it. `host` is
// canonicalized first, so it does not need to be lowercase or free of a
// trailing dot.
NET_EXPORT bool IsOnionHostname(std::string_view host);

}  // namespace net

#endif  // BRAVE_CHROMIUM_SRC_NET_BASE_URL_UTIL_H_
