// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_shields/domain_block/domain_block_tab_storage.h"

#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

std::string GetSiteKey(const GURL& url) {
  std::string domain = net::registry_controlled_domains::GetDomainAndRegistry(
      url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return domain.empty() ? url.GetHost() : domain;
}

}  // namespace

DomainBlockTabStorage::DomainBlockTabStorage(web::WebState* web_state) {}

DomainBlockTabStorage::~DomainBlockTabStorage() = default;

// static
DomainBlockTabStorage* DomainBlockTabStorage::GetOrCreate(
    web::WebState* web_state) {
  CreateForWebState(web_state);
  return FromWebState(web_state);
}

void DomainBlockTabStorage::AllowDomain(const GURL& url) {
  allowed_domains_.insert(GetSiteKey(url));
}

bool DomainBlockTabStorage::IsDomainAllowed(const GURL& url) const {
  return allowed_domains_.contains(GetSiteKey(url));
}

}  // namespace brave_shields
