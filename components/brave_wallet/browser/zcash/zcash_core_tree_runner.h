// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_TREE_RUNNER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_TREE_RUNNER_H_

#include <memory>
#include <string>
#include <vector>

#include "base/containers/circular_deque.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/internal/orchard_block_scanner.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_storage.h"
#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet {

class ZCashCoreClient;

// Shard tree operations through the wasm ZCash core, with the same results
// as the OrchardSyncState methods they replace. One operation runs at a time:
// it is started on the sync state, carried out by the core (which reads and
// writes the tree through ZCashShardStore), then committed together with the
// rest of the update or dropped on failure.
class ZCashCoreTreeRunner {
 public:
  using ResultCallback = base::OnceCallback<void(
      base::expected<OrchardStorage::Result, OrchardStorage::Error>)>;
  using WitnessCallback = base::OnceCallback<void(
      base::expected<std::vector<OrchardInput>, OrchardStorage::Error>)>;

  ZCashCoreTreeRunner(ZCashCoreClient& core,
                      OrchardSyncState::SequenceBound& sync_state);
  ZCashCoreTreeRunner(const ZCashCoreTreeRunner&) = delete;
  ZCashCoreTreeRunner& operator=(const ZCashCoreTreeRunner&) = delete;
  ~ZCashCoreTreeRunner();

  // As OrchardSyncState::ApplyScanResults; `results` must come from the core
  // (carry `core_insert_request`).
  void ApplyScanResults(mojom::AccountIdPtr account_id,
                        OrchardBlockScanner::Result results,
                        ResultCallback callback);
  // As OrchardSyncState::Rewind.
  void Rewind(mojom::AccountIdPtr account_id,
              uint32_t rewind_block_height,
              std::string rewind_block_hash,
              ResultCallback callback);
  // As OrchardSyncState::CalculateWitnessForCheckpoint.
  void CalculateWitness(OrchardPool pool,
                        mojom::AccountIdPtr account_id,
                        std::vector<OrchardInput> notes,
                        uint32_t checkpoint,
                        WitnessCallback callback);

 private:
  struct Apply;
  struct RewindOp;
  struct Witness;

  void Enqueue(base::OnceClosure operation);
  void RunNext();
  void Done();

  void StartApply(std::unique_ptr<Apply> op);
  void ApplyNextPool(std::unique_ptr<Apply> op, bool begun);
  void OnTreeInserted(std::unique_ptr<Apply> op,
                      const std::optional<std::string>& error);

  void StartRewind(std::unique_ptr<RewindOp> op);
  void RewindNextPool(std::unique_ptr<RewindOp> op, bool begun);
  void OnTreeTruncated(std::unique_ptr<RewindOp> op,
                       bool existed,
                       const std::optional<std::string>& error);

  void StartWitness(std::unique_ptr<Witness> op);
  void WitnessNextNote(std::unique_ptr<Witness> op, bool begun);
  void OnWitness(std::unique_ptr<Witness> op,
                 const std::optional<std::vector<std::vector<uint8_t>>>& path,
                 const std::optional<std::string>& error);

  // Ends the core operation and reports `message` to the op's callback.
  template <typename Op>
  void Fail(std::unique_ptr<Op> op, const std::string& message);

  raw_ref<ZCashCoreClient> core_;
  raw_ref<OrchardSyncState::SequenceBound> sync_state_;
  base::circular_deque<base::OnceClosure> queue_;
  bool running_ = false;

  base::WeakPtrFactory<ZCashCoreTreeRunner> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CORE_TREE_RUNNER_H_
