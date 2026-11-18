// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_referrals/brave_referrals_service_bridge_impl.h"

#include <string>

#include "base/check.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/sys_string_conversions.h"
#include "brave/components/brave_referrals/browser/brave_referrals_service.h"

@implementation BraveReferralsServiceBridgeImpl {
  raw_ptr<brave::BraveReferralsService> _service;
}

- (instancetype)initWithBraveReferralsService:
    (brave::BraveReferralsService*)service {
  if ((self = [super init])) {
    CHECK(service);
    _service = service;
  }
  return self;
}

- (nullable NSString*)promoCode {
  const std::string promoCode = _service->GetPromoCode();
  if (promoCode.empty()) {
    return nil;
  }
  return base::SysUTF8ToNSString(promoCode);
}

- (void)setPromoCode:(NSString*)promoCode {
  _service->SetPromoCode(base::SysNSStringToUTF8(promoCode));
}

@end
