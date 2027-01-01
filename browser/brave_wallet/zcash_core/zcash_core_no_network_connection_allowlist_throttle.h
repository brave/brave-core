// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_NO_NETWORK_CONNECTION_ALLOWLIST_THROTTLE_H_
#define BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_NO_NETWORK_CONNECTION_ALLOWLIST_THROTTLE_H_

#include <memory>

#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

class GURL;

namespace brave_wallet {

// Adds an empty `Connection-Allowlist` to every response from the ZCash core
// origin. The page runs wallet WASM and must not reach the network.
class ZCashCoreNoNetworkConnectionAllowlistThrottle
    : public blink::URLLoaderThrottle {
 public:
  // Returns a throttle if `url` is on the ZCash core origin and
  // `network::features::kConnectionAllowlists` is enabled, or nullptr.
  static std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateThrottleFor(
      const GURL& url);

  ZCashCoreNoNetworkConnectionAllowlistThrottle();
  ~ZCashCoreNoNetworkConnectionAllowlistThrottle() override;

  // blink::URLLoaderThrottle:
  void WillProcessResponse(const GURL& response_url,
                           network::mojom::URLResponseHead* response_head,
                           bool* defer) override;
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_NO_NETWORK_CONNECTION_ALLOWLIST_THROTTLE_H_
