// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_NETWORK_BLOCKER_H_
#define BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_NETWORK_BLOCKER_H_

#include "brave/components/brave_wallet/common/buildflags/buildflags.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace network {
class URLLoaderFactoryBuilder;
}  // namespace network

namespace url {
class Origin;
}  // namespace url

namespace brave_wallet {

// The ZCash core page must not reach the network. CSP and the fetch checks of
// Connection-Allowlist run in the renderer, so these browser-side checks keep
// the network closed even if that renderer is compromised. The initiator
// origins they key on come from the browser, not the renderer.

bool IsZCashCoreOrigin(const url::Origin& origin);

// Fails every request through `factory_builder` and returns true if the
// factory reaches the network on behalf of the ZCash core origin.
bool MaybeBlockZCashCoreNetworkFactory(
    const url::Origin& request_initiator,
    bool is_for_network_service,
    network::URLLoaderFactoryBuilder& factory_builder);

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_NETWORK_BLOCKER_H_
