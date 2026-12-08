// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_PAGE_BINDING_IOS_H_
#define BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_PAGE_BINDING_IOS_H_

#include "base/functional/callback.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "ios/web/public/web_state_user_data.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

namespace brave_wallet {

// Attached by the launcher to the hidden WebState it creates for
// chrome-untrusted://zcash-core/. The page can only bind ZCashCoreHost in a
// WebState carrying this, so the same URL opened in a tab gets nothing. As
// ZCashCorePageBinding on desktop.
class ZCashCorePageBindingIOS
    : public web::WebStateUserData<ZCashCorePageBindingIOS> {
 public:
  using BindHostCallback = base::RepeatingCallback<void(
      mojo::PendingReceiver<mojom::ZCashCoreHost>)>;

  ZCashCorePageBindingIOS(const ZCashCorePageBindingIOS&) = delete;
  ZCashCorePageBindingIOS& operator=(const ZCashCorePageBindingIOS&) = delete;
  ~ZCashCorePageBindingIOS() override;

  void BindHost(mojo::PendingReceiver<mojom::ZCashCoreHost> receiver);

 private:
  friend class web::WebStateUserData<ZCashCorePageBindingIOS>;

  ZCashCorePageBindingIOS(web::WebState* web_state, BindHostCallback bind_host);

  BindHostCallback bind_host_;
};

}  // namespace brave_wallet

#endif  // BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_PAGE_BINDING_IOS_H_
