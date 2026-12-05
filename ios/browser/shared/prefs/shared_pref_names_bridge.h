// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_SHARED_PREFS_SHARED_PREF_NAMES_BRIDGE_H_
#define BRAVE_IOS_BROWSER_SHARED_PREFS_SHARED_PREF_NAMES_BRIDGE_H_

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

OBJC_EXPORT NSString* const kMediaBackgroundingEnabled;
OBJC_EXPORT NSString* const kBlockAllCookiesEnabled;
OBJC_EXPORT NSString* const kMetricsReportingEnabled;
OBJC_EXPORT NSString* const kHttpsOnlyModeEnabled;
OBJC_EXPORT NSString* const kAdsBlockedPrefName;
OBJC_EXPORT NSString* const kTrackersBlockedPrefName;
OBJC_EXPORT NSString* const kFingerprintingBlockedPrefName;
OBJC_EXPORT NSString* const kBandwidthSavedBytesPrefName;
OBJC_EXPORT NSString* const kAutomaticallyOpenTabGroupsEnabled;

NS_ASSUME_NONNULL_END

#endif  // BRAVE_IOS_BROWSER_SHARED_PREFS_SHARED_PREF_NAMES_BRIDGE_H_
