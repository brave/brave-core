// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_news/brave_news_sync_service_factory.h"

#include "base/feature_list.h"
#include "base/no_destructor.h"
#include "brave/components/brave_news/browser/sync/brave_news_sync_service.h"
#include "brave/components/brave_news/common/features.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sync/data_type_store_service_factory.h"
#include "chrome/common/channel_info.h"
#include "components/sync/model/data_type_store_service.h"

namespace brave_news {

// static
BraveNewsSyncService* BraveNewsSyncServiceFactory::GetForProfile(
    Profile* profile) {
  return static_cast<BraveNewsSyncService*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

// static
BraveNewsSyncServiceFactory* BraveNewsSyncServiceFactory::GetInstance() {
  static base::NoDestructor<BraveNewsSyncServiceFactory> instance;
  return instance.get();
}

BraveNewsSyncServiceFactory::BraveNewsSyncServiceFactory()
    : ProfileKeyedServiceFactory(
          "BraveNewsSyncService",
          ProfileSelections::Builder()
              .WithRegular(ProfileSelection::kOriginalOnly)
              .WithGuest(ProfileSelection::kNone)
              .WithAshInternals(ProfileSelection::kNone)
              .Build()) {
  DependsOn(DataTypeStoreServiceFactory::GetInstance());
}

BraveNewsSyncServiceFactory::~BraveNewsSyncServiceFactory() = default;

std::unique_ptr<KeyedService>
BraveNewsSyncServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  if (!base::FeatureList::IsEnabled(features::kBraveSyncBraveNews)) {
    return nullptr;
  }

  Profile* profile = Profile::FromBrowserContext(context);
  return std::make_unique<BraveNewsSyncService>(
      *profile->GetPrefs(),
      DataTypeStoreServiceFactory::GetForProfile(profile)->GetStoreFactory(),
      chrome::GetChannel());
}

}  // namespace brave_news
