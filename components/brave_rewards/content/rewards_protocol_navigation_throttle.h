/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_REWARDS_CONTENT_REWARDS_PROTOCOL_NAVIGATION_THROTTLE_H_
#define BRAVE_COMPONENTS_BRAVE_REWARDS_CONTENT_REWARDS_PROTOCOL_NAVIGATION_THROTTLE_H_

#include <optional>

#include "content/public/browser/navigation_throttle.h"
#include "url/gurl.h"

namespace brave_rewards {

class RewardsService;

class RewardsProtocolNavigationThrottle : public content::NavigationThrottle {
 public:
  explicit RewardsProtocolNavigationThrottle(
      content::NavigationThrottleRegistry& registry);
  ~RewardsProtocolNavigationThrottle() override;

  RewardsProtocolNavigationThrottle(const RewardsProtocolNavigationThrottle&) =
      delete;
  RewardsProtocolNavigationThrottle& operator=(
      const RewardsProtocolNavigationThrottle&) = delete;

  static void MaybeCreateAndAdd(content::NavigationThrottleRegistry& registry,
                                RewardsService* rewards_service);

  // Implements content::NavigationThrottle.
  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  const char* GetNameForLogging() override;

 private:
  ThrottleCheckResult MaybeRedirect();

  // The last committed URL of the primary main frame, if that frame's current
  // document initiated this navigation. Captured when the throttle is created,
  // since the initiator is fixed for the lifetime of the navigation.
  const std::optional<GURL> initiator_url_;
};

}  // namespace brave_rewards

#endif  // BRAVE_COMPONENTS_BRAVE_REWARDS_CONTENT_REWARDS_PROTOCOL_NAVIGATION_THROTTLE_H_
