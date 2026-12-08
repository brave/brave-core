// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_UI_H_
#define BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_UI_H_

#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "url/gurl.h"

namespace web {
class WebUIIOS;
}  // namespace web

namespace brave_wallet {

// chrome-untrusted://zcash-core/: hosts the ZCash wasm core. Binds
// ZCashCoreHost only in the launcher's hidden WebState (see
// ZCashCorePageBindingIOS).
class UntrustedZCashCoreUI : public web::WebUIIOSController {
 public:
  UntrustedZCashCoreUI(web::WebUIIOS* web_ui, const GURL& url);
  UntrustedZCashCoreUI(const UntrustedZCashCoreUI&) = delete;
  UntrustedZCashCoreUI& operator=(const UntrustedZCashCoreUI&) = delete;
  ~UntrustedZCashCoreUI() override;

 private:
  void BindInterface(mojo::PendingReceiver<mojom::ZCashCoreHost> receiver);

  const GURL url_;
  bool bound_interface_ = false;
};

}  // namespace brave_wallet

#endif  // BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_UI_H_
