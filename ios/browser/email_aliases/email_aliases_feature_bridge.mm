/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#import "brave/ios/browser/email_aliases/email_aliases_feature_bridge.h"

#include "base/apple/foundation_util.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/ios/components/prefs/pref_service_bridge_impl.h"

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/components/email_aliases/features.h"
#endif

BOOL IsEmailAliasesEnabled(id<PrefServiceBridge> prefService) {
#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
  PrefServiceBridgeImpl* holder =
      base::apple::ObjCCastStrict<PrefServiceBridgeImpl>(prefService);
  return email_aliases::features::IsEmailAliasesEnabledForProfile(
      *holder.prefService);
#else
  return NO;
#endif
}
