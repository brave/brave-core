// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_news/browser/sync/brave_news_sync_service.h"

#include <utility>

#include "base/functional/bind.h"
#include "brave/components/brave_news/browser/sync/brave_news_sync_bridge.h"
#include "components/sync/base/data_type.h"
#include "components/sync/base/report_unrecoverable_error.h"
#include "components/sync/model/client_tag_based_data_type_processor.h"

namespace brave_news {

BraveNewsSyncService::BraveNewsSyncService(
    PrefService& prefs,
    syncer::OnceDataTypeStoreFactory store_factory,
    version_info::Channel channel)
    : pref_manager_(prefs),
      bridge_(std::make_unique<BraveNewsSyncBridge>(
          prefs,
          pref_manager_,
          std::move(store_factory),
          std::make_unique<syncer::ClientTagBasedDataTypeProcessor>(
              syncer::BRAVE_NEWS_SUBSCRIPTION,
              base::BindRepeating(&syncer::ReportUnrecoverableError,
                                  channel)))) {}

BraveNewsSyncService::~BraveNewsSyncService() = default;

base::WeakPtr<syncer::DataTypeControllerDelegate>
BraveNewsSyncService::GetControllerDelegate() {
  return bridge_->change_processor()->GetControllerDelegate();
}

}  // namespace brave_news
