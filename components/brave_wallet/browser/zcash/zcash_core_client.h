// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_

#include <memory>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace brave_wallet {

class ZCashCoreLauncher;

// Browser-side access to the ZCash core page. Starts the host on demand,
// queues calls until it is bound, restarts it when it goes away with calls
// waiting, and stops it when there are no pending calls.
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

  base::WeakPtr<ZCashCoreClient> GetWeakPtr() {
    return weak_ptr_factory_.GetWeakPtr();
  }

  bool IsBoundForTesting() const { return core_.is_bound(); }

 private:
  using Task = base::OnceCallback<void(mojom::ZCashCore*)>;

  // Runs `task` now if the core is bound, otherwise after it is.
  void Run(Task task);
  void EnsureLaunched();
  void OnBound(mojo::PendingRemote<mojom::ZCashCore> core);
  void OnLaunchTimeout();
  void OnDisconnected();
  void OnCallDone();
  void MaybeStop();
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
  bool launching_ = false;
  bool draining_ = false;
  std::vector<Task> queued_;
  size_t pending_calls_ = 0;
  base::OneShotTimer launch_timer_;

  base::WeakPtrFactory<ZCashCoreClient> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_
