// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_ERROR_H_
#define BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_ERROR_H_

#import <Foundation/Foundation.h>

namespace brave_shields {

extern const NSErrorDomain kDomainBlockErrorDomain;

extern const NSInteger kDomainBlockErrorCode;

// The error a navigation is cancelled with to display the domain block
// interstitial.
NSError* CreateDomainBlockError();

}  // namespace brave_shields

#endif  // BRAVE_IOS_BROWSER_BRAVE_SHIELDS_DOMAIN_BLOCK_DOMAIN_BLOCK_ERROR_H_
