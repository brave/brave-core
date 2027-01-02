/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/account/confirmations/user_data_builder/fixed/confirmation_fixed_user_data_builder.h"

#include "brave/components/brave_ads/core/internal/account/transactions/transaction_info.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/build_channel_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/catalog_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/country_code_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/created_at_timestamp_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/platform_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/rotating_hash_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/segment_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/studies_user_data.h"
#include "brave/components/brave_ads/core/internal/account/user_data/fixed/version_number_user_data.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom-shared.h"

namespace brave_ads {

base::DictValue BuildFixedUserData(const TransactionInfo& transaction) {
  base::DictValue user_data;

  user_data.Merge(BuildBuildChannelUserData());
  user_data.Merge(BuildCountryCodeUserData());
  user_data.Merge(BuildPlatformUserData());
  user_data.Merge(BuildVersionNumberUserData());

  // A conversion never earns rewards, so dropping these fields keeps it
  // unlinkable to the same device's reward confirmations.
  if (transaction.confirmation_type != mojom::ConfirmationType::kConversion) {
    user_data.Merge(BuildCatalogUserData());
    user_data.Merge(BuildCreatedAtTimestampUserData(transaction));
    user_data.Merge(BuildRotatingHashUserData(transaction));
    user_data.Merge(BuildSegmentUserData(transaction));
    user_data.Merge(BuildStudiesUserData());
  }

  return user_data;
}

}  // namespace brave_ads
