// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_SYNC_BRAVE_SYNC_CONTROLLERS_H_
#define BRAVE_BROWSER_SYNC_BRAVE_SYNC_CONTROLLERS_H_

#include <vector>

#include "components/sync/service/data_type_controller.h"

class KeyedServiceBaseFactory;
class Profile;

namespace brave_sync {

// Creates the controllers for Brave's own sync data types, to be registered
// with the SyncService alongside Chromium's.
syncer::DataTypeController::TypeVector CreateBraveControllers(Profile* profile);

// The factories of the services backing Brave's sync data types, which the
// SyncService must depend on so they outlive it.
std::vector<KeyedServiceBaseFactory*> GetBraveSyncServiceFactoryDependencies();

}  // namespace brave_sync

#endif  // BRAVE_BROWSER_SYNC_BRAVE_SYNC_CONTROLLERS_H_
