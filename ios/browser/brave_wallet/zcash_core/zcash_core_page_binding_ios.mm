// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_wallet/zcash_core/zcash_core_page_binding_ios.h"

#include <utility>

namespace brave_wallet {

ZCashCorePageBindingIOS::ZCashCorePageBindingIOS(web::WebState* web_state,
                                                 BindHostCallback bind_host)
    : bind_host_(std::move(bind_host)) {}

ZCashCorePageBindingIOS::~ZCashCorePageBindingIOS() = default;

void ZCashCorePageBindingIOS::BindHost(
    mojo::PendingReceiver<mojom::ZCashCoreHost> receiver) {
  bind_host_.Run(std::move(receiver));
}

}  // namespace brave_wallet
