// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_REFERRALS_REFERRALS_SERVICE_DELEGATE_IOS_H_
#define BRAVE_IOS_BROWSER_BRAVE_REFERRALS_REFERRALS_SERVICE_DELEGATE_IOS_H_

#include "brave/components/brave_referrals/browser/brave_referrals_service.h"

// Supplies the iOS application dependencies to `BraveReferralsService`.
class ReferralsServiceDelegateIOS
    : public brave::BraveReferralsService::Delegate {
 public:
  ReferralsServiceDelegateIOS();
  ReferralsServiceDelegateIOS(const ReferralsServiceDelegateIOS&) = delete;
  ReferralsServiceDelegateIOS& operator=(const ReferralsServiceDelegateIOS&) =
      delete;
  ~ReferralsServiceDelegateIOS() override;

  // brave::BraveReferralsService::Delegate:
  void OnInitialized() override;
  network::mojom::URLLoaderFactory* GetURLLoaderFactory() override;
};

#endif  // BRAVE_IOS_BROWSER_BRAVE_REFERRALS_REFERRALS_SERVICE_DELEGATE_IOS_H_
