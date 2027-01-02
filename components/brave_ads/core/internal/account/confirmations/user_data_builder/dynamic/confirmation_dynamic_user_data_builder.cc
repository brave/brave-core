/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/account/confirmations/user_data_builder/dynamic/confirmation_dynamic_user_data_builder.h"

#include "brave/components/brave_ads/core/internal/account/user_data/dynamic/diagnostic_id_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/dynamic/system_timestamp_user_data.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-shared.h"

namespace brave_ads {

base::DictValue BuildDynamicUserData(
    mojom::ConfirmationType confirmation_type) {
  base::DictValue user_data;

  // A conversion never earns rewards, so dropping the stable `diagnosticId`
  // here keeps it unlinkable to the same device's reward confirmations.
  if (confirmation_type != mojom::ConfirmationType::kConversion) {
    user_data.Merge(BuildDiagnosticIdUserData());
    user_data.Merge(BuildSystemTimestampUserData());
  }

  return user_data;
}

}  // namespace brave_ads
