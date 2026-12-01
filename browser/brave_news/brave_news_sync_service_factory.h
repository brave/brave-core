// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_NEWS_BRAVE_NEWS_SYNC_SERVICE_FACTORY_H_
#define BRAVE_BROWSER_BRAVE_NEWS_BRAVE_NEWS_SYNC_SERVICE_FACTORY_H_

#include <memory>

#include "chrome/browser/profiles/profile_keyed_service_factory.h"

namespace base {
template <typename T>
class NoDestructor;
}  // namespace base

class Profile;

namespace brave_news {

class BraveNewsSyncService;

// Creates the BraveNewsSyncService, which syncs Brave News subscriptions.
// Returns null unless kBraveSyncBraveNews is enabled.
class BraveNewsSyncServiceFactory : public ProfileKeyedServiceFactory {
 public:
  static BraveNewsSyncService* GetForProfile(Profile* profile);
  static BraveNewsSyncServiceFactory* GetInstance();

  BraveNewsSyncServiceFactory(const BraveNewsSyncServiceFactory&) = delete;
  BraveNewsSyncServiceFactory& operator=(const BraveNewsSyncServiceFactory&) =
      delete;

 private:
  friend base::NoDestructor<BraveNewsSyncServiceFactory>;

  BraveNewsSyncServiceFactory();
  ~BraveNewsSyncServiceFactory() override;

  // BrowserContextKeyedServiceFactory:
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
};

}  // namespace brave_news

#endif  // BRAVE_BROWSER_BRAVE_NEWS_BRAVE_NEWS_SYNC_SERVICE_FACTORY_H_
