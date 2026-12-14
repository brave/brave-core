// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_shields/ad_block_cname_proxy_config_service_factory.h"

#include <memory>
#include <utility>

#include "base/no_destructor.h"
#include "brave/browser/brave_shields/ad_block_cname_proxy_config_service.h"
#include "chrome/browser/net/proxy_service_factory.h"
#include "chrome/browser/policy/profile_policy_connector.h"
#include "chrome/browser/profiles/incognito_helpers.h"
#include "chrome/browser/profiles/profile.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/proxy_config/pref_proxy_config_tracker.h"
#include "net/proxy_resolution/proxy_config_service.h"

namespace brave_shields {

// static
AdBlockCnameProxyConfigService*
AdBlockCnameProxyConfigServiceFactory::GetForBrowserContext(
    content::BrowserContext* context) {
  return static_cast<AdBlockCnameProxyConfigService*>(
      GetInstance()->GetServiceForBrowserContext(context,
                                                 /*create_service=*/true));
}

// static
AdBlockCnameProxyConfigServiceFactory*
AdBlockCnameProxyConfigServiceFactory::GetInstance() {
  static base::NoDestructor<AdBlockCnameProxyConfigServiceFactory> instance;
  return instance.get();
}

AdBlockCnameProxyConfigServiceFactory::AdBlockCnameProxyConfigServiceFactory()
    : BrowserContextKeyedServiceFactory(
          "AdBlockCnameProxyConfigService",
          BrowserContextDependencyManager::GetInstance()) {}

AdBlockCnameProxyConfigServiceFactory::
    ~AdBlockCnameProxyConfigServiceFactory() = default;

std::unique_ptr<KeyedService>
AdBlockCnameProxyConfigServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* profile = Profile::FromBrowserContext(context);

  auto* profile_policy_connector = profile->GetProfilePolicyConnector();
  auto pref_proxy_config_tracker =
      ProxyServiceFactory::CreatePrefProxyConfigTrackerOfProfile(
          profile->GetPrefs(), nullptr,
          profile_policy_connector ? profile_policy_connector->policy_service()
                                   : nullptr,
          /*enterprise_proxy_service=*/nullptr);
  auto proxy_config_service = ProxyServiceFactory::CreateProxyConfigService(
      pref_proxy_config_tracker.get(), profile);
  return std::make_unique<AdBlockCnameProxyConfigService>(
      std::move(pref_proxy_config_tracker), std::move(proxy_config_service));
}

content::BrowserContext*
AdBlockCnameProxyConfigServiceFactory::GetBrowserContextToUse(
    content::BrowserContext* context) const {
  return GetBrowserContextOwnInstanceInIncognito(context);
}

bool AdBlockCnameProxyConfigServiceFactory::ServiceIsCreatedWithBrowserContext()
    const {
  return true;
}

}  // namespace brave_shields
