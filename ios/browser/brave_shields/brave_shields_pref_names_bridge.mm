// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_shields/brave_shields_pref_names_bridge.h"

#include "base/strings/sys_string_conversions.h"
#include "brave/components/brave_perf_predictor/common/pref_names.h"
#include "brave/components/brave_recap/common/constants.h"
#include "brave/components/brave_recap/common/pref_names.h"
#include "brave/components/brave_shields/core/common/pref_names.h"

NSString* const kAdsBlockedPrefName =
    base::SysUTF8ToNSString(brave_shields::prefs::kAdsBlocked);

NSString* const kTrackersBlockedPrefName =
    base::SysUTF8ToNSString(brave_shields::prefs::kTrackersBlocked);

NSString* const kFingerprintingBlockedPrefName =
    base::SysUTF8ToNSString(brave_shields::prefs::kFingerprintingBlocked);

NSString* const kBandwidthSavedBytesPrefName =
    base::SysUTF8ToNSString(brave_perf_predictor::prefs::kBandwidthSavedBytes);

NSString* const kNewTabPageRecapPromoDismissedVersionPrefName =
    base::SysUTF8ToNSString(
        brave_recap::prefs::kNewTabPageRecapPromoDismissedVersion);

const NSInteger kCurrentRecapPromoVersion =
    brave_recap::kCurrentRecapPromoVersion;

const NSInteger kMinBlockedForRecapPromo =
    brave_recap::kMinBlockedForRecapPromo;
