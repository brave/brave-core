// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/sync/brave_sync_controllers.h"

#include <memory>

#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "components/sync/base/data_type.h"
#include "components/sync/model/forwarding_data_type_controller_delegate.h"

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/browser/brave_news/brave_news_sync_service_factory.h"
#include "brave/components/brave_news/browser/sync/brave_news_sync_service.h"
#endif

namespace brave_sync {

syncer::DataTypeController::TypeVector CreateBraveControllers(
    Profile* profile) {
  syncer::DataTypeController::TypeVector controllers;

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
  // Null unless Brave News sync is enabled.
  if (auto* brave_news_sync_service =
          brave_news::BraveNewsSyncServiceFactory::GetForProfile(profile)) {
    auto* delegate = brave_news_sync_service->GetControllerDelegate().get();
    controllers.push_back(std::make_unique<syncer::DataTypeController>(
        syncer::BRAVE_NEWS_SUBSCRIPTION,
        /*delegate_for_full_sync_mode=*/
        std::make_unique<syncer::ForwardingDataTypeControllerDelegate>(
            delegate),
        /*delegate_for_transport_mode=*/
        std::make_unique<syncer::ForwardingDataTypeControllerDelegate>(
            delegate)));
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

  return controllers;
}

std::vector<KeyedServiceBaseFactory*> GetBraveSyncServiceFactoryDependencies() {
  return {
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
      brave_news::BraveNewsSyncServiceFactory::GetInstance(),
#endif
  };
}

}  // namespace brave_sync
