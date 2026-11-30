// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>

#include "base/feature_list.h"
#include "brave/ios/browser/saved_tab_groups/brave_tab_group_sync_delegate.h"
#import "brave/ios/browser/saved_tab_groups/brave_tab_group_sync_model.h"
#include "brave/ios/browser/saved_tab_groups/features.h"
#import "brave/ios/browser/saved_tab_groups/tab_group_sync_bridge.h"
#include "components/saved_tab_groups/public/tab_group_sync_service.h"

namespace brave {

bool BraveTabGroupSyncServiceEnabled() {
  return base::FeatureList::IsEnabled(features::kTabGroupsEnabled);
}

void BraveInstallTabGroupSyncDelegate(tab_groups::TabGroupSyncService* service,
                                      PrefService* prefs) {
  id<BraveTabGroupSyncLocalModel> model =
      [BraveTabGroupSyncLocalModels sharedModel];
  // The bridge is registered first. The service notifies observers in
  // registration order, and local groups have to be added before the
  // delegate's startup close.
  InstallTabGroupSyncBridge(service, model);
  service->SetTabGroupSyncDelegate(
      std::make_unique<BraveTabGroupSyncDelegate>(model, service, prefs));
}

}  // namespace brave
