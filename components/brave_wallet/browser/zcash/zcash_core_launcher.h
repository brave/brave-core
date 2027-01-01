// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_LAUNCHER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_LAUNCHER_H_

#include "base/functional/callback.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom-forward.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

// Starts and stops the page hosting the ZCash core. Implemented by the
// embedder (a hidden WebContents on desktop); this layer only
// sees the mojo endpoint the page hands over.
class ZCashCoreLauncher {
 public:
  using BoundCallback =
      base::OnceCallback<void(mojo::PendingRemote<mojom::ZCashCore>)>;

  virtual ~ZCashCoreLauncher() = default;

  // Starts the host, replacing a running one. `on_bound` runs once, when the
  // page has bound the core. If the host fails first, `on_bound` is dropped
  // without running.
  virtual void Launch(BoundCallback on_bound) = 0;

  // Stops the host. Its mojo endpoints disconnect.
  virtual void Shutdown() = 0;
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_LAUNCHER_H_
