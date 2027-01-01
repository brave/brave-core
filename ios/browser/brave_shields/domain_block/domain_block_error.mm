// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#import "brave/ios/browser/brave_shields/domain_block/domain_block_error.h"

namespace brave_shields {

const NSErrorDomain kDomainBlockErrorDomain = @"com.brave.ios.domain_block";

const NSInteger kDomainBlockErrorCode = -1;

NSError* CreateDomainBlockError() {
  return [NSError errorWithDomain:kDomainBlockErrorDomain
                             code:kDomainBlockErrorCode
                         userInfo:nil];
}

}  // namespace brave_shields
