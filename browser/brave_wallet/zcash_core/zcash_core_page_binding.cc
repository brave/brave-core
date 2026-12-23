// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_wallet/zcash_core/zcash_core_page_binding.h"

#include <utility>

#include "brave/components/brave_wallet/common/buildflags/buildflags.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

ZCashCorePageBinding::ZCashCorePageBinding(content::WebContents* web_contents,
                                           BindHostCallback bind_host)
    : content::WebContentsUserData<ZCashCorePageBinding>(*web_contents),
      bind_host_(std::move(bind_host)) {}

ZCashCorePageBinding::~ZCashCorePageBinding() = default;

void ZCashCorePageBinding::BindHost(
    mojo::PendingReceiver<mojom::ZCashCoreHost> receiver) {
  bind_host_.Run(std::move(receiver));
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(ZCashCorePageBinding);

}  // namespace brave_wallet
