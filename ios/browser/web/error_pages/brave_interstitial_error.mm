// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#import "brave/ios/browser/web/error_pages/brave_interstitial_error.h"

#include "base/ios/ns_error_util.h"

namespace brave_error_pages {

const NSErrorDomain kBraveInterstitialErrorDomain =
    @"com.brave.ios.interstitial";

web::WebStatePolicyDecider::PolicyDecision CreateInterstitialErrorDecision(
    InterstitialType type) {
  return web::WebStatePolicyDecider::PolicyDecision::CancelAndDisplayError(
      [NSError errorWithDomain:kBraveInterstitialErrorDomain
                          code:static_cast<NSInteger>(type)
                      userInfo:nil]);
}

std::optional<InterstitialType> GetInterstitialType(NSError* error) {
  NSError* final_error = base::ios::GetFinalUnderlyingErrorFromError(error);
  if (![final_error.domain isEqualToString:kBraveInterstitialErrorDomain]) {
    return std::nullopt;
  }
  switch (static_cast<InterstitialType>(final_error.code)) {
    case InterstitialType::kDomainBlock:
      return InterstitialType::kDomainBlock;
  }
  return std::nullopt;
}

}  // namespace brave_error_pages
