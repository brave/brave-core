// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_LAUNCHER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_LAUNCHER_H_

#include "base/functional/callback.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

namespace brave_wallet {

// Starts and stops the process hosting the ZCash wasm core. Implemented in
// //brave/browser (hidden WebContents); this layer only sees the mojo
// endpoints the host page hands over.
class ZCashCoreLauncher {
 public:
  using BoundCallback =
      base::OnceCallback<void(mojo::PendingRemote<mojom::ZCashCore>,
                              mojo::PendingReceiver<mojom::ZCashShardStore>)>;

  virtual ~ZCashCoreLauncher() = default;

  // Starts the host, replacing a running one. `on_bound` runs once, when the
  // page has loaded the core and bound it; never if the host fails first.
  virtual void Launch(BoundCallback on_bound) = 0;

  // Stops the host. Its mojo endpoints disconnect.
  virtual void Shutdown() = 0;
  // Whether the page can serve ZCashShardStore requests in the middle of a
  // core call (needs SharedArrayBuffer). If not, tree calls go through the
  // ZCashCore *WithSnapshot methods.
  virtual bool SupportsSyncStorage() const;
  // Set by the client: stops the host unless calls are in flight or queued.
  // The launcher may run it, e.g. when the app goes to the background.
  virtual void SetStopIfIdleCallback(base::RepeatingClosure stop_if_idle);
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_LAUNCHER_H_
