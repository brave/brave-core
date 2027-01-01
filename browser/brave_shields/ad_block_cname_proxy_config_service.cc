// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_shields/ad_block_cname_proxy_config_service.h"

#include <utility>

#include "base/check.h"
#include "components/proxy_config/pref_proxy_config_tracker.h"

namespace brave_shields {

AdBlockCnameProxyConfigService::AdBlockCnameProxyConfigService(
    std::unique_ptr<PrefProxyConfigTracker> pref_proxy_config_tracker,
    std::unique_ptr<net::ProxyConfigService> proxy_config_service)
    : pref_proxy_config_tracker_(std::move(pref_proxy_config_tracker)),
      proxy_config_service_(std::move(proxy_config_service)) {
  DCHECK(pref_proxy_config_tracker_);
  DCHECK(proxy_config_service_);

  last_proxy_config_availability_ =
      proxy_config_service_->GetLatestProxyConfig(&last_proxy_config_);
  proxy_config_service_->AddObserver(this);
}

AdBlockCnameProxyConfigService::~AdBlockCnameProxyConfigService() = default;

net::ProxyConfigService::ConfigAvailability
AdBlockCnameProxyConfigService::GetLatestProxyConfig(
    net::ProxyConfigWithAnnotation* config) const {
  DCHECK(pref_proxy_config_tracker_ && proxy_config_service_);

  *config = last_proxy_config_;
  return last_proxy_config_availability_;
}

void AdBlockCnameProxyConfigService::Shutdown() {
  // `pref_proxy_config_tracker_` has a reference to `proxy_config_service_`,
  // therefore detach `pref_proxy_config_tracker_` first, to prevent the
  // reference from dangling.

  if (pref_proxy_config_tracker_) {
    pref_proxy_config_tracker_->DetachFromPrefService();
    pref_proxy_config_tracker_.reset();
  }

  if (proxy_config_service_) {
    proxy_config_service_->RemoveObserver(this);
    proxy_config_service_.reset();
  }
}

void AdBlockCnameProxyConfigService::OnProxyConfigChanged(
    const net::ProxyConfigWithAnnotation& config,
    net::ProxyConfigService::ConfigAvailability availability) {
  last_proxy_config_availability_ = availability;
  last_proxy_config_ = config;
}

}  // namespace brave_shields
