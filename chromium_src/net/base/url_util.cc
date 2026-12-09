// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/origin.h"
#include "url/third_party/mozilla/url_parse.h"
#include "url/url_canon.h"
#include "url/url_canon_ip.h"
#include "url/url_constants.h"

#include <net/base/url_util.cc>

namespace net {

namespace {

constexpr char kOnionDomain[] = "onion";
constexpr uint16_t kDefaultHttpsPort = 443;
constexpr uint16_t kDefaultHttpPort = 80;

// Returns the registrable domain of `url`, or an empty string when it has none
// (an IP address, a host in no registry, or a non-standard scheme).
std::string GetEphemeralStorageRegistrableDomain(const GURL& url) {
  return registry_controlled_domains::GetDomainAndRegistry(
      url, registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
}

}  // namespace

std::string URLToEphemeralStorageDomain(const GURL& url) {
  std::string domain = GetEphemeralStorageRegistrableDomain(url);

  // GetDomainAndRegistry might return an empty string if this host is an IP
  // address or a file URL.
  if (domain.empty()) {
    domain = url::Origin::Create(url).Serialize();
  }

  return domain;
}

std::optional<url::Origin> URLToEphemeralStorageOrigin(const GURL& url) {
  if (std::string domain = GetEphemeralStorageRegistrableDomain(url);
      !domain.empty()) {
    return url::Origin::CreateFromNormalizedTuple(
        url::kHttpsScheme, std::move(domain), kDefaultHttpsPort);
  }

  // The storage domain is the serialized origin in this case, so the origin
  // already represents itself.
  url::Origin origin = url::Origin::Create(url);
  if (origin.opaque()) {
    return std::nullopt;
  }
  return origin;
}

std::vector<url::Origin> EphemeralStorageDomainOrigins(const GURL& url) {
  if (std::string domain = GetEphemeralStorageRegistrableDomain(url);
      !domain.empty()) {
    return {url::Origin::CreateFromNormalizedTuple(url::kHttpsScheme, domain,
                                                   kDefaultHttpsPort),
            url::Origin::CreateFromNormalizedTuple(
                url::kHttpScheme, std::move(domain), kDefaultHttpPort)};
  }

  url::Origin origin = url::Origin::Create(url);
  if (origin.opaque()) {
    return {};
  }
  return {std::move(origin)};
}

bool IsOnion(const GURL& url) {
  return (url.SchemeIsWSOrWSS() || url.SchemeIsHTTPOrHTTPS()) &&
         IsOnionHostname(url.host());
}

bool IsOnion(const url::Origin& origin) {
  // Recognize opaque origins (e.g. an .onion page sandboxed via
  // `Content-Security-Policy: sandbox`) via their precursor tuple, since
  // url::Origin::DomainIs() returns false for opaque origins. Without this,
  // sandboxed .onion pages are not treated as .onion, so insecure form
  // submissions and mixed autofill are not caught.
  return origin.DomainIs(kOnionDomain) ||
         IsOnion(origin.GetTupleOrPrecursorTupleIfOpaque().GetURL());
}

bool IsLocalhostOrOnion(const GURL& url) {
  return IsLocalhost(url) || IsOnion(url);
}

bool IsCrossOriginOnionRequest(const url::Origin& initiator, const GURL& url) {
  if (!IsOnion(initiator)) {
    return false;
  }
  const GURL& target_url =
      url.SchemeIsWSOrWSS() ? ChangeWebSocketSchemeToHttpScheme(url) : url;
  return !initiator.IsSameOriginWith(target_url);
}

bool IsCrossOriginOnionRequest(std::string_view initiator, const GURL& url) {
  return IsCrossOriginOnionRequest(url::Origin::Create(GURL(initiator)), url);
}

bool IsOnionHostname(std::string_view host) {
  url::CanonHostInfo host_info;
  return url::DomainIs(CanonicalizeHost(host, &host_info), kOnionDomain);
}

}  // namespace net
