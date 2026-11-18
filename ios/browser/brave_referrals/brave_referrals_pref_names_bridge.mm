// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_referrals/brave_referrals_pref_names_bridge.h"

#include "base/strings/sys_string_conversions.h"
#include "brave/components/brave_referrals/common/pref_names.h"
#include "brave/components/constants/pref_names.h"

NSString* const kReferralPromoCodePrefName =
    base::SysUTF8ToNSString(kReferralPromoCode);

NSString* const kReferralInitializationPrefName =
    base::SysUTF8ToNSString(kReferralInitialization);

NSString* const kReferralDownloadIDPrefName =
    base::SysUTF8ToNSString(kReferralDownloadID);

NSString* const kReferralAttemptTimestampPrefName =
    base::SysUTF8ToNSString(kReferralAttemptTimestamp);

NSString* const kReferralAttemptCountPrefName =
    base::SysUTF8ToNSString(kReferralAttemptCount);

NSString* const kReferralFirstRunTimestampPrefName =
    base::SysUTF8ToNSString(kReferralFirstRunTimestamp);
