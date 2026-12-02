// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_COMPLETE_TRANSACTION_TASK_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_COMPLETE_TRANSACTION_TASK_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/shared_memory_mapping.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_storage.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proven_transaction.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_action_context.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_transaction.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"

namespace brave_wallet {

class KeyringService;
class ZCashCoreClient;

// A transaction ready to be broadcast.
struct ZCashSignedTransaction {
  ZCashSignedTransaction();
  ~ZCashSignedTransaction();
  ZCashSignedTransaction(ZCashSignedTransaction&&);
  ZCashSignedTransaction& operator=(ZCashSignedTransaction&&);

  // Original transaction with network-derived fields (branch id, lock time,
  // expiry height) filled in.
  ZCashTransaction transaction;
  std::vector<uint8_t> raw_tx;
  // Transaction id as a hex string in display (big-endian) byte order.
  std::string tx_id;
};

// Builds, proves and signs a ZCashTransaction using librustzcash (see
// zcash_wallet_core). Network and storage access stays here; the transaction
// itself is constructed in Rust.
class ZCashCompleteTransactionTask {
 public:
  using Callback = base::OnceCallback<void(
      base::expected<ZCashSignedTransaction, std::string>)>;

  // With `core_client` the transaction is proved and signed by the wasm core,
  // otherwise in this process.
  ZCashCompleteTransactionTask(ZCashActionContext context,
                               KeyringService& keyring_service,
                               ZCashCoreClient* core_client,
                               const ZCashTransaction& transaction);
  ~ZCashCompleteTransactionTask();

  void Start(Callback callback);

  // Makes proofs and signatures deterministic. Tests only.
  static void OverrideRandomSeedForTesting(std::optional<uint64_t> seed);

 private:
  struct PoolState {
    PoolState();
    ~PoolState();
    PoolState(PoolState&&);
    PoolState& operator=(PoolState&&);

    bool witness_done = false;
    std::optional<std::vector<uint8_t>> tree_state;
  };

  void ScheduleWorkOnTask();
  void WorkOnTask();
  void Fail();

  void GetLightdInfo();
  void OnGetLightdInfo(
      base::expected<zcash::mojom::LightdInfoPtr, std::string> result);
  void GetLatestBlock();
  void OnGetLatestBlock(
      base::expected<zcash::mojom::BlockIDPtr, std::string> result);
  void CalculateWitness(OrchardPool pool);
  void OnCalculateWitness(
      OrchardPool pool,
      base::expected<std::vector<OrchardInput>, OrchardStorage::Error> result);
  void GetTreeState(OrchardPool pool);
  void OnGetTreeState(
      OrchardPool pool,
      base::expected<zcash::mojom::TreeStatePtr, std::string> result);

  std::optional<orchard::ZCashTxBuildRequest> CreateBuildRequest();
  void BuildTransaction();
  void OnTransactionBuilt(
      base::expected<std::unique_ptr<orchard::ZCashProvenTransaction>,
                     std::string> result);
  void OnTransactionFinalized(
      base::expected<orchard::ZCashExtractedTransaction, std::string> result);

  struct SigningMaterial {
    SigningMaterial();
    ~SigningMaterial();
    SigningMaterial(SigningMaterial&&);
    SigningMaterial& operator=(SigningMaterial&&);

    std::vector<std::vector<uint8_t>> transparent_signatures;
    std::optional<OrchardSpendingKey> orchard_sk;
  };
  // Signs `sighashes` (one per transparent input) with the keyring and fetches
  // the Orchard spending key when shielded pools are involved.
  std::optional<SigningMaterial> PrepareSigning(
      const std::vector<std::array<uint8_t, kZCashDigestSize>>& sighashes);

  // Wasm core path.
  void OnCoreTransactionBuilt(mojom::ZCashCoreProvenTransactionPtr transaction,
                              const std::optional<std::string>& error);
  void OnCoreTransactionFinalized(
      mojom::ZCashCoreExtractedTransactionPtr transaction,
      const std::optional<std::string>& error);

  ZCashTransaction::ShieldedPool* GetPool(OrchardPool pool);

  ZCashActionContext context_;
  raw_ref<KeyringService> keyring_service_;
  raw_ptr<ZCashCoreClient> core_client_;
  ZCashTransaction transaction_;
  Callback callback_;

  bool failed_ = false;
  bool building_ = false;
  std::optional<uint32_t> consensus_branch_id_;
  std::optional<uint32_t> chain_tip_height_;
  std::map<OrchardPool, PoolState> pool_states_;
  // Our side of the region holding the spending key handed to the wasm core;
  // checked to be wiped by the core when it replies.
  base::WritableSharedMemoryMapping sk_mapping_;

  base::WeakPtrFactory<ZCashCompleteTransactionTask> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_COMPLETE_TRANSACTION_TASK_H_
