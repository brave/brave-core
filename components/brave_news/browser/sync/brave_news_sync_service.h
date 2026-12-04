// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_SERVICE_H_
#define BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_SERVICE_H_

#include <memory>

#include "base/memory/weak_ptr.h"
#include "brave/components/brave_news/browser/brave_news_pref_manager.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/sync/model/data_type_store.h"

class PrefService;

namespace syncer {
class DataTypeControllerDelegate;
}  // namespace syncer

namespace version_info {
enum class Channel;
}  // namespace version_info

namespace brave_news {

class BraveNewsSyncBridge;

// Owns the sync bridge for Brave News subscriptions.
class BraveNewsSyncService : public KeyedService {
 public:
  BraveNewsSyncService(PrefService& prefs,
                       syncer::OnceDataTypeStoreFactory store_factory,
                       version_info::Channel channel);
  BraveNewsSyncService(const BraveNewsSyncService&) = delete;
  BraveNewsSyncService& operator=(const BraveNewsSyncService&) = delete;
  ~BraveNewsSyncService() override;

  base::WeakPtr<syncer::DataTypeControllerDelegate> GetControllerDelegate();

 private:
  BraveNewsPrefManager pref_manager_;
  std::unique_ptr<BraveNewsSyncBridge> bridge_;
};

}  // namespace brave_news

#endif  // BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_SERVICE_H_
