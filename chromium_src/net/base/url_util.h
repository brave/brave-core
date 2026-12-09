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
//
// The result is a registrable domain ("example.com") when `url` has one, and a
// *serialized origin* ("https://localhost:9000") when it doesn't. Never
// prepend a scheme to it; use URLToEphemeralStorageOrigin() to get an
// addressable origin back.
NET_EXPORT std::string URLToEphemeralStorageDomain(const GURL& url);

// Returns the origin representing the ephemeral storage domain of `url`:
// https:// on the registrable domain when `url` has one, otherwise the origin
// of `url` itself. Returns nullopt for opaque origins, which address no
// storage domain.
//
// Guarantees that URLToEphemeralStorageDomain() of the result equals
// URLToEphemeralStorageDomain(`url`), which prepending a scheme to the domain
// does not.
NET_EXPORT std::optional<url::Origin> URLToEphemeralStorageOrigin(
    const GURL& url);

// Returns every origin whose storage belongs to the ephemeral storage domain
// of `url`. A registrable domain groups all of its schemes and subdomains into
// a single domain, so both https:// and http:// on the bare domain are
// returned. Without a registrable domain the domain is the serialized origin
// itself, so only that origin is returned: http://localhost:9000 and
// https://localhost:9000 are separate ephemeral storage domains. Empty for
// opaque origins.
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
