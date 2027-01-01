/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_IOS_BROWSER_EMAIL_ALIASES_EMAIL_ALIASES_FEATURE_BRIDGE_H_
#define BRAVE_IOS_BROWSER_EMAIL_ALIASES_EMAIL_ALIASES_FEATURE_BRIDGE_H_

#import <Foundation/Foundation.h>

@protocol PrefServiceBridge;

NS_ASSUME_NONNULL_BEGIN

/// Whether Email Aliases should be accessible to the user within the UI for the
/// profile owning `prefService`. This is false when the feature is disabled,
/// when it's been turned off by policy / Brave Origin, or when it's compiled
/// out of the build.
OBJC_EXPORT BOOL IsEmailAliasesEnabled(id<PrefServiceBridge> prefService);

NS_ASSUME_NONNULL_END

#endif  // BRAVE_IOS_BROWSER_EMAIL_ALIASES_EMAIL_ALIASES_FEATURE_BRIDGE_H_
