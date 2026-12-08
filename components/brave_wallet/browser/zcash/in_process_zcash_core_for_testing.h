// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_IN_PROCESS_ZCASH_CORE_FOR_TESTING_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_IN_PROCESS_ZCASH_CORE_FOR_TESTING_H_

#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proven_transaction.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "mojo/public/cpp/bindings/receiver.h"

namespace brave_wallet {

// mojom::ZCashCore served in-process by the native Rust core, so unit tests
// run the wasm-core code paths of the ZCash tasks without a renderer. Wipes
// secret regions like the zcash-core page does.
class InProcessZCashCoreForTesting : public mojom::ZCashCore {
 public:
  explicit InProcessZCashCoreForTesting(
      std::optional<uint64_t> rng_seed = std::nullopt);
  ~InProcessZCashCoreForTesting() override;

  // A launcher that binds this core on Launch().
  std::unique_ptr<ZCashCoreLauncher> CreateLauncher();

  size_t finalize_calls() const { return finalize_calls_; }

  // mojom::ZCashCore:
  void Warmup(WarmupCallback callback) override;
  void CalculateFee(mojom::ZCashCoreFeeShapePtr shape,
                    CalculateFeeCallback callback) override;
  void Propose(mojom::ZCashCoreProposeRequestPtr request,
               ProposeCallback callback) override;
  void CreateProvenTransaction(
      mojom::ZCashCoreTxRequestPtr request,
      CreateProvenTransactionCallback callback) override;
  void Finalize(const std::vector<uint8_t>& proven_tx,
                const std::vector<std::vector<uint8_t>>& transparent_signatures,
                mojom::ZCashCoreSecretPtr orchard_sk,
                FinalizeCallback callback) override;
  void DeriveOrchardAccounts(mojom::ZCashCoreSecretPtr seed,
                             uint32_t seed_size,
                             bool testnet,
                             const std::vector<uint32_t>& accounts,
                             DeriveOrchardAccountsCallback callback) override;
  void DecodeActions(mojom::ZCashCoreDecodeRequestPtr request,
                     DecodeActionsCallback callback) override;
  void TreeInsert(mojom::ZCashCoreTreeIdPtr tree,
                  mojom::ZCashCoreTreeInsertRequestPtr request,
                  TreeInsertCallback callback) override;
  void TreeWitness(mojom::ZCashCoreTreeIdPtr tree,
                   uint32_t position,
                   uint32_t checkpoint,
                   TreeWitnessCallback callback) override;
  void TreeTruncate(mojom::ZCashCoreTreeIdPtr tree,
                    uint32_t checkpoint,
                    TreeTruncateCallback callback) override;
  void TreeInsertWithSnapshot(mojom::ZCashCoreTreeSnapshotPtr snapshot,
                              mojom::ZCashCoreTreeInsertRequestPtr request,
                              TreeInsertWithSnapshotCallback callback) override;
  void TreeWitnessWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      uint32_t position,
      uint32_t checkpoint,
      TreeWitnessWithSnapshotCallback callback) override;
  void TreeTruncateWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      uint32_t checkpoint,
      TreeTruncateWithSnapshotCallback callback) override;

 private:
  class Launcher;

  std::optional<uint64_t> rng_seed_;
  mojo::Receiver<mojom::ZCashCore> receiver_{this};
  // Proven transactions handed out by id; `proven_tx` bytes carry the id.
  std::map<uint32_t, std::unique_ptr<orchard::ZCashProvenTransaction>> proven_;
  uint32_t next_id_ = 1;
  size_t finalize_calls_ = 0;
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_IN_PROCESS_ZCASH_CORE_FOR_TESTING_H_
