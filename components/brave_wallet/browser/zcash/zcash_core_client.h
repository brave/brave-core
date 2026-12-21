// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_

#include <memory>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

class ZCashCoreLauncher;

// Starts the ZCash core page on demand and stops it after the last reply.
// Mojo queues calls while the page is starting.
//
// Every reply callback runs exactly once: if the host is lost (crash, kill,
// launch failure) the reply carries an error instead.
class ZCashCoreClient {
 public:
  static constexpr char kCoreUnavailableError[] = "ZCash core unavailable";
  static constexpr base::TimeDelta kLaunchTimeout = base::Seconds(60);

  explicit ZCashCoreClient(std::unique_ptr<ZCashCoreLauncher> launcher);
  ZCashCoreClient(const ZCashCoreClient&) = delete;
  ZCashCoreClient& operator=(const ZCashCoreClient&) = delete;
  ~ZCashCoreClient();

  void MockCall(std::string_view input,
                mojom::ZCashCore::MockCallCallback callback);
  void PlaceholderCallForTesting(
      mojom::ZCashCore::PlaceholderCallForTestingCallback callback);

  base::WeakPtr<ZCashCoreClient> GetWeakPtr() {
    return weak_ptr_factory_.GetWeakPtr();
  }

  bool IsBoundForTesting() const {
    return core_.is_bound() && !launch_timer_.IsRunning();
  }

  ZCashCoreLauncher* ReturnLauncherForTesting() { return launcher_.get(); }

 private:
  void EnsureLaunched();
  void OnBound(mojo::PendingReceiver<mojom::ZCashCore> receiver,
               mojo::PendingRemote<mojom::ZCashCore> core);
  void OnCallDone();
  void Stop();

  // Counts the call as in flight until `callback` runs; if it is dropped
  // (host lost) it runs with `defaults`.
  template <typename... Args, typename... Defaults>
  base::OnceCallback<void(Args...)> TrackCall(
      base::OnceCallback<void(Args...)> callback,
      Defaults&&... defaults);

  template <typename... Args>
  static void RunTrackedCall(base::WeakPtr<ZCashCoreClient> client,
                             base::OnceCallback<void(Args...)> callback,
                             Args... args);

  SEQUENCE_CHECKER(sequence_checker_);

  std::unique_ptr<ZCashCoreLauncher> launcher_;
  mojo::Remote<mojom::ZCashCore> core_;
  size_t pending_calls_ = 0;
  base::OneShotTimer launch_timer_;

  base::WeakPtrFactory<ZCashCoreClient> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_
