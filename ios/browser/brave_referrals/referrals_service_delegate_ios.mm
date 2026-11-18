// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_referrals/referrals_service_delegate_ios.h"

#include "ios/chrome/browser/shared/model/application_context/application_context.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

ReferralsServiceDelegateIOS::ReferralsServiceDelegateIOS() = default;

ReferralsServiceDelegateIOS::~ReferralsServiceDelegateIOS() = default;

void ReferralsServiceDelegateIOS::OnInitialized() {}

network::mojom::URLLoaderFactory*
ReferralsServiceDelegateIOS::GetURLLoaderFactory() {
  return GetApplicationContext()->GetSharedURLLoaderFactory().get();
}
