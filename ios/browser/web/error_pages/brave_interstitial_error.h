// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_WEB_ERROR_PAGES_BRAVE_INTERSTITIAL_ERROR_H_
#define BRAVE_IOS_BROWSER_WEB_ERROR_PAGES_BRAVE_INTERSTITIAL_ERROR_H_

#import <Foundation/Foundation.h>

#include <optional>

#import "ios/web/public/navigation/web_state_policy_decider.h"

namespace brave_error_pages {

// Values are used as NSError codes.
enum class InterstitialType : NSInteger {
  kDomainBlock = 1,
};

extern const NSErrorDomain kBraveInterstitialErrorDomain;

web::WebStatePolicyDecider::PolicyDecision CreateInterstitialErrorDecision(
    InterstitialType type);

// Returns the interstitial type if `error` (or its final underlying error)
// was created by `CreateInterstitialErrorDecision`.
std::optional<InterstitialType> GetInterstitialType(NSError* error);

}  // namespace brave_error_pages

#endif  // BRAVE_IOS_BROWSER_WEB_ERROR_PAGES_BRAVE_INTERSTITIAL_ERROR_H_
