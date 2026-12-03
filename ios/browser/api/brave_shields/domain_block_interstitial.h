// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_API_BRAVE_SHIELDS_DOMAIN_BLOCK_INTERSTITIAL_H_
#define BRAVE_IOS_BROWSER_API_BRAVE_SHIELDS_DOMAIN_BLOCK_INTERSTITIAL_H_

#import <Foundation/Foundation.h>

@class CWVWebView;

NS_ASSUME_NONNULL_BEGIN

OBJC_EXPORT
@interface BraveDomainBlockInterstitial : NSObject
/// The error a navigation is cancelled with to display the domain block
/// interstitial.
@property(class, nonatomic, readonly) NSError* error;
/// Whether the user chose to proceed past the domain block interstitial for
/// `URL`'s site in `webView`'s tab.
+ (BOOL)isBypassedForURL:(NSURL*)URL inWebView:(CWVWebView*)webView;
- (instancetype)init NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END

#endif  // BRAVE_IOS_BROWSER_API_BRAVE_SHIELDS_DOMAIN_BLOCK_INTERSTITIAL_H_
