/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/account/confirmations/queue/confirmation_queue_database_util.h"

#include "base/functional/bind.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/queue/confirmation_queue_database_table.h"
#include "brave/components/brave_ads/core/internal/common/logging_util.h"

namespace brave_ads::database {

void PurgeExpiredConfirmationQueueItems() {
  const table::ConfirmationQueue database_table;
  database_table.PurgeExpired(base::BindOnce([](bool success) {
    if (!success) {
      return BLOG(0, "Failed to purge expired confirmation queue items");
    }

    BLOG(3, "Successfully purged expired confirmation queue items");
  }));
}

}  // namespace brave_ads::database
