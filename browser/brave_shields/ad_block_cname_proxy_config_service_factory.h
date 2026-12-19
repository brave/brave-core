// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_CNAME_PROXY_CONFIG_SERVICE_FACTORY_H_
#define BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_CNAME_PROXY_CONFIG_SERVICE_FACTORY_H_

#include <memory>

#include "components/keyed_service/content/browser_context_keyed_service_factory.h"

namespace base {
template <typename T>
class NoDestructor;
}  // namespace base

namespace brave_shields {

class AdBlockCnameProxyConfigService;

class AdBlockCnameProxyConfigServiceFactory
    : public BrowserContextKeyedServiceFactory {
 public:
  AdBlockCnameProxyConfigServiceFactory(
      const AdBlockCnameProxyConfigServiceFactory&) = delete;
  AdBlockCnameProxyConfigServiceFactory& operator=(
      const AdBlockCnameProxyConfigServiceFactory&) = delete;

  static AdBlockCnameProxyConfigService* GetForBrowserContext(
      content::BrowserContext* context);

  static AdBlockCnameProxyConfigServiceFactory* GetInstance();

 private:
  friend base::NoDestructor<AdBlockCnameProxyConfigServiceFactory>;

  AdBlockCnameProxyConfigServiceFactory();
  ~AdBlockCnameProxyConfigServiceFactory() override;

  // BrowserContextKeyedServiceFactory:
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;

  // Incognito profiles can have their own proxy settings, so they get their
  // own instance.
  content::BrowserContext* GetBrowserContextToUse(
      content::BrowserContext* context) const override;

  bool ServiceIsCreatedWithBrowserContext() const override;
};

}  // namespace brave_shields

#endif  // BRAVE_BROWSER_BRAVE_SHIELDS_AD_BLOCK_CNAME_PROXY_CONFIG_SERVICE_FACTORY_H_
