// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_PAGE_BINDING_H_
#define BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_PAGE_BINDING_H_

#include "base/functional/callback.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom-forward.h"
#include "content/public/browser/web_contents_user_data.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

// Attached by the launcher to the hidden WebContents it creates for
// chrome-untrusted://zcash-core/. The page can only bind ZCashCoreHost in a
// WebContents carrying this, so the same URL opened elsewhere gets nothing.
class ZCashCorePageBinding
    : public content::WebContentsUserData<ZCashCorePageBinding> {
 public:
  using BindHostCallback = base::RepeatingCallback<void(
      mojo::PendingReceiver<mojom::ZCashCoreHost>)>;

  ZCashCorePageBinding(const ZCashCorePageBinding&) = delete;
  ZCashCorePageBinding& operator=(const ZCashCorePageBinding&) = delete;
  ~ZCashCorePageBinding() override;

  void BindHost(mojo::PendingReceiver<mojom::ZCashCoreHost> receiver);

 private:
  friend class content::WebContentsUserData<ZCashCorePageBinding>;

  ZCashCorePageBinding(content::WebContents* web_contents,
                       BindHostCallback bind_host);

  BindHostCallback bind_host_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_PAGE_BINDING_H_
