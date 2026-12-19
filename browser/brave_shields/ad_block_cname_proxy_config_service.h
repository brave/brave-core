// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_CNAME_PROXY_CONFIG_SERVICE_H_
#define BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_CNAME_PROXY_CONFIG_SERVICE_H_

#include <memory>

#include "components/keyed_service/core/keyed_service.h"
#include "net/proxy_resolution/proxy_config_service.h"
#include "net/proxy_resolution/proxy_config_with_annotation.h"

class PrefProxyConfigTracker;

namespace brave_shields {

// Tracks the latest proxy configuration of a profile, so that adblock CNAME
// uncloaking can be skipped when its DNS queries would bypass a proxy.
class AdBlockCnameProxyConfigService
    : public KeyedService,
      public net::ProxyConfigService::Observer {
 public:
  AdBlockCnameProxyConfigService(
      std::unique_ptr<PrefProxyConfigTracker> pref_proxy_config_tracker,
      std::unique_ptr<net::ProxyConfigService> proxy_config_service);
  AdBlockCnameProxyConfigService(const AdBlockCnameProxyConfigService&) =
      delete;
  AdBlockCnameProxyConfigService& operator=(
      const AdBlockCnameProxyConfigService&) = delete;
  ~AdBlockCnameProxyConfigService() override;

  net::ProxyConfigService::ConfigAvailability GetLatestProxyConfig(
      net::ProxyConfigWithAnnotation* config) const;

 private:
  // KeyedService:
  void Shutdown() override;

  // net::ProxyConfigService::Observer:
  void OnProxyConfigChanged(
      const net::ProxyConfigWithAnnotation& config,
      net::ProxyConfigService::ConfigAvailability availability) override;

  std::unique_ptr<PrefProxyConfigTracker> pref_proxy_config_tracker_;
  std::unique_ptr<net::ProxyConfigService> proxy_config_service_;

  net::ProxyConfigService::ConfigAvailability last_proxy_config_availability_;
  net::ProxyConfigWithAnnotation last_proxy_config_;
};

}  // namespace brave_shields

#endif  // BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_CNAME_PROXY_CONFIG_SERVICE_H_
