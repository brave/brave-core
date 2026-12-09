// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/timer/timer.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace brave_wallet {

class ZCashCoreLauncher;

// Browser-side access to the ZCash wasm core. Starts the host on demand,
// queues calls until it is bound, restarts it when it goes away with calls
// waiting, and stops it after a period without calls.
//
// Every reply callback runs exactly once: if the host is lost (crash, kill,
// launch failure) the reply carries an error instead.
class ZCashCoreClient {
 public:
  using ShardStoreBinder = base::RepeatingCallback<void(
      mojo::PendingReceiver<mojom::ZCashShardStore>)>;

  static constexpr char kCoreUnavailableError[] = "ZCash core unavailable";
  static constexpr char kSecretNotWipedError[] = "ZCash core kept a secret";
  static constexpr base::TimeDelta kLaunchTimeout = base::Seconds(60);
  static constexpr base::TimeDelta kIdleTimeout = base::Minutes(10);

  explicit ZCashCoreClient(std::unique_ptr<ZCashCoreLauncher> launcher);
  ZCashCoreClient(const ZCashCoreClient&) = delete;
  ZCashCoreClient& operator=(const ZCashCoreClient&) = delete;
  ~ZCashCoreClient();

  // Where the core's storage requests are served. Without a binder they fail.
  void SetShardStoreBinder(ShardStoreBinder binder);

  // Builds the proving key ahead of a transaction (seconds of work, done
  // lazily otherwise). Calls queued behind it wait, so only use when a
  // transaction is about to be built.
  void Warmup();

  void CalculateFee(mojom::ZCashCoreFeeShapePtr shape,
                    mojom::ZCashCore::CalculateFeeCallback callback);
  void Propose(mojom::ZCashCoreProposeRequestPtr request,
               mojom::ZCashCore::ProposeCallback callback);
  void CreateProvenTransaction(
      mojom::ZCashCoreTxRequestPtr request,
      mojom::ZCashCore::CreateProvenTransactionCallback callback);
  // Secrets (`orchard_sk`, `seed`) go to the core in a shared memory region
  // of their own, which the core must zero before replying. If it did not,
  // the reply is dropped for kSecretNotWipedError, the message is reported as
  // bad and the host is restarted. On iOS they go as bytes, which the core
  // wipes unchecked (no shared memory over MojoFacade). `orchard_sk` is empty
  // when no shielded notes are spent.
  void Finalize(std::vector<uint8_t> proven_tx,
                std::vector<std::vector<uint8_t>> transparent_signatures,
                base::span<const uint8_t> orchard_sk,
                mojom::ZCashCore::FinalizeCallback callback);
  void DeriveOrchardAccounts(
      base::span<const uint8_t> seed,
      bool testnet,
      std::vector<uint32_t> accounts,
      mojom::ZCashCore::DeriveOrchardAccountsCallback callback);
  void DecodeActions(mojom::ZCashCoreDecodeRequestPtr request,
                     mojom::ZCashCore::DecodeActionsCallback callback);
  void TreeInsert(mojom::ZCashCoreTreeIdPtr tree,
                  mojom::ZCashCoreTreeInsertRequestPtr request,
                  mojom::ZCashCore::TreeInsertCallback callback);
  void TreeWitness(mojom::ZCashCoreTreeIdPtr tree,
                   uint32_t position,
                   uint32_t checkpoint,
                   mojom::ZCashCore::TreeWitnessCallback callback);
  void TreeTruncate(mojom::ZCashCoreTreeIdPtr tree,
                    uint32_t checkpoint,
                    mojom::ZCashCore::TreeTruncateCallback callback);
  // See ZCashCoreLauncher::SupportsSyncStorage.
  bool SupportsSyncStorage() const;
  void TreeInsertWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      mojom::ZCashCoreTreeInsertRequestPtr request,
      mojom::ZCashCore::TreeInsertWithSnapshotCallback callback);
  void TreeWitnessWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      uint32_t position,
      uint32_t checkpoint,
      mojom::ZCashCore::TreeWitnessWithSnapshotCallback callback);
  void TreeTruncateWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      uint32_t checkpoint,
      mojom::ZCashCore::TreeTruncateWithSnapshotCallback callback);

  base::WeakPtr<ZCashCoreClient> GetWeakPtr() {
    return weak_ptr_factory_.GetWeakPtr();
  }

  bool IsBoundForTesting() const { return core_.is_bound(); }
  ZCashCoreLauncher* launcher_for_testing() { return launcher_.get(); }

 private:
  using Task = base::OnceCallback<void(mojom::ZCashCore*)>;

  // Runs `task` now if the core is bound, otherwise after it is.
  void Run(Task task);
  void EnsureLaunched();
  void OnBound(mojo::PendingRemote<mojom::ZCashCore> core,
               mojo::PendingReceiver<mojom::ZCashShardStore> shard_store);
  void OnLaunchTimeout();
  void OnDisconnected();
  void OnCallDone();
  void OnIdle();
  void Stop();

  // Called when the core replied without wiping a secret.
  void OnSecretNotWiped();

  // Counts the call as in flight until `callback` runs; if it is dropped
  // (host lost) it runs with `defaults`.
  template <typename... Args, typename... Defaults>
  base::OnceCallback<void(Args...)> TrackCall(
      const char* method,
      base::OnceCallback<void(Args...)> callback,
      Defaults&&... defaults);

  SEQUENCE_CHECKER(sequence_checker_);

  std::unique_ptr<ZCashCoreLauncher> launcher_;
  ShardStoreBinder shard_store_binder_;
  mojo::Remote<mojom::ZCashCore> core_;
  bool launching_ = false;
  std::vector<Task> queued_;
  size_t pending_calls_ = 0;
  base::OneShotTimer launch_timer_;
  base::OneShotTimer idle_timer_;

  base::WeakPtrFactory<ZCashCoreClient> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_CLIENT_H_
