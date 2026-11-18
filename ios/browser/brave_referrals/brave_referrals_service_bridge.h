// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_REFERRALS_BRAVE_REFERRALS_SERVICE_BRIDGE_H_
#define BRAVE_IOS_BROWSER_BRAVE_REFERRALS_BRAVE_REFERRALS_SERVICE_BRIDGE_H_

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Reports referral promo codes and periodically checks whether a referral
/// has been finalized.
NS_SWIFT_NAME(BraveReferralsService)
@protocol BraveReferralsServiceBridge

/// The referral promo code stored for this install, or `nil` if none has been
/// supplied or it has since been deleted.
@property(readonly, nullable) NSString* promoCode;

/// Supplies the promo code for this install once it has been determined. The
/// code is ignored if the referral has already been initialized or an
/// initialization attempt is in progress.
- (void)setPromoCode:(NSString*)promoCode;

@end

NS_ASSUME_NONNULL_END

#endif  // BRAVE_IOS_BROWSER_BRAVE_REFERRALS_BRAVE_REFERRALS_SERVICE_BRIDGE_H_
