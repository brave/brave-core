// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/in_process_zcash_core_for_testing.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_span.h"
#include "base/memory/shared_memory_mapping.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "base/numerics/byte_conversions.h"
#include "brave/components/brave_wallet/browser/internal/hd_key_zip32.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proposal.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "crypto/secure_util.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

namespace brave_wallet {

namespace {

constexpr char kUnsupported[] = "not supported in-process";

template <size_t N>
std::array<uint8_t, N> ToArray(const std::vector<uint8_t>& bytes) {
  std::array<uint8_t, N> result{};
  base::span(result).copy_from(base::span(bytes).first<N>());
  return result;
}

orchard::ZCashProposalPool ToPool(mojom::ZCashCorePool pool) {
  return static_cast<orchard::ZCashProposalPool>(pool);
}

orchard::ZCashProposeRequest ToProposeRequest(
    const mojom::ZCashCoreProposeRequest& request) {
  orchard::ZCashProposeRequest result;
  result.is_testnet = request.testnet;
  result.target_height = request.target_height;
  result.anchor_height = request.anchor_height;
  result.fvk = ToArray<kOrchardFullViewKeySize>(request.fvk);
  result.source_pool = ToPool(request.source_pool);
  if (request.recipient->is_transparent_script()) {
    result.recipient = request.recipient->get_transparent_script();
  } else {
    result.recipient = ToArray<kOrchardRawBytesSize>(
        request.recipient->get_shielded_address());
  }
  result.amount = request.amount;
  if (request.memo) {
    result.memo = ToArray<kOrchardMemoSize>(*request.memo);
  }
  for (const auto& note : request.notes) {
    orchard::ZCashProposeRequest::Note out;
    out.id = note->id;
    out.pool = ToPool(note->pool);
    out.note.addr = ToArray<kOrchardRawBytesSize>(note->addr);
    out.note.amount = note->value;
    out.note.rho = ToArray<kOrchardNoteRhoSize>(note->rho);
    out.note.seed = ToArray<kOrchardNoteRSeedSize>(note->rseed);
    out.note.note_version = note->note_version;
    out.note.orchard_commitment_tree_position = note->position;
    out.note.block_id = note->mined_height;
    result.notes.push_back(std::move(out));
  }
  for (const auto& utxo : request.utxos) {
    orchard::ZCashProposeRequest::Utxo out;
    out.txid = ToArray<32>(utxo->txid);
    out.index = utxo->index;
    out.value = utxo->value;
    out.script_pubkey = utxo->script_pubkey;
    out.mined_height = utxo->mined_height;
    result.utxos.push_back(std::move(out));
  }
  return result;
}

orchard::ZCashTxBuildRequest::Pool ToPoolRequest(
    const mojom::ZCashCorePoolRequest& pool) {
  orchard::ZCashTxBuildRequest::Pool result;
  result.tree_state = pool.tree_state;
  for (const auto& spend : pool.spends) {
    OrchardInput input;
    input.note.addr = ToArray<kOrchardRawBytesSize>(spend->addr);
    input.note.amount = spend->value;
    input.note.rho = ToArray<kOrchardNoteRhoSize>(spend->rho);
    input.note.seed = ToArray<kOrchardNoteRSeedSize>(spend->rseed);
    input.note.note_version = spend->note_version;
    if (!spend->auth_path.empty()) {
      input.witness = OrchardNoteWitness();
      input.witness->position = spend->position;
      for (const auto& hash : spend->auth_path) {
        input.witness->merkle_path.push_back(
            ToArray<kOrchardShardTreeHashSize>(hash));
      }
    }
    result.inputs.push_back(std::move(input));
  }
  for (const auto& output : pool.outputs) {
    OrchardOutput out;
    out.addr = ToArray<kOrchardRawBytesSize>(output->addr);
    out.value = output->value;
    if (output->memo) {
      out.memo = ToArray<kOrchardMemoSize>(*output->memo);
    }
    result.outputs.push_back(std::move(out));
  }
  return result;
}

orchard::ZCashTxBuildRequest ToTxRequest(
    const mojom::ZCashCoreTxRequest& request) {
  orchard::ZCashTxBuildRequest result;
  result.is_testnet = request.testnet;
  result.target_height = request.target_height;
  result.expiry_height = request.expiry_height;
  result.lock_time = request.lock_time;
  result.consensus_branch_id = request.expected_branch_id;
  result.is_v6 = request.tx_version == 6;
  result.fee = request.fee;
  result.fvk = ToArray<kOrchardFullViewKeySize>(request.fvk);
  for (const auto& input : request.transparent_inputs) {
    orchard::ZCashTxBuildRequest::TransparentInput out;
    out.txid = ToArray<32>(input->txid);
    out.index = input->index;
    out.value = input->value;
    out.script_pubkey = input->script_pubkey;
    out.pubkey = input->pubkey;
    result.transparent_inputs.push_back(std::move(out));
  }
  for (const auto& output : request.transparent_outputs) {
    orchard::ZCashTxBuildRequest::TransparentOutput out;
    out.script_pubkey = output->script_pubkey;
    out.value = output->value;
    result.transparent_outputs.push_back(std::move(out));
  }
  result.orchard = ToPoolRequest(*request.orchard);
  result.ironwood = ToPoolRequest(*request.ironwood);
  return result;
}

// Writable bytes of a call's secret, whichever way it came, so they can be
// wiped as the zcash-core page does.
class SecretBytes {
 public:
  explicit SecretBytes(mojom::ZCashCoreSecret& secret) {
    if (secret.is_bytes()) {
      bytes_ = secret.get_bytes();
      return;
    }
    mapping_ = secret.get_region().Map();
    if (mapping_.IsValid()) {
      bytes_ = mapping_.GetMemoryAsSpan<uint8_t>();
    }
  }

  base::span<uint8_t> get() const { return bytes_; }

 private:
  base::WritableSharedMemoryMapping mapping_;
  base::raw_span<uint8_t> bytes_;
};

}  // namespace

class InProcessZCashCoreForTesting::Launcher : public ZCashCoreLauncher {
 public:
  explicit Launcher(InProcessZCashCoreForTesting* core) : core_(core) {}

  void Launch(BoundCallback on_bound) override {
    core_->receiver_.reset();
    mojo::PendingRemote<mojom::ZCashShardStore> shard_store;
    std::move(on_bound).Run(core_->receiver_.BindNewPipeAndPassRemote(),
                            shard_store.InitWithNewPipeAndPassReceiver());
  }

  void Shutdown() override { core_->receiver_.reset(); }

 private:
  raw_ptr<InProcessZCashCoreForTesting> core_;
};

InProcessZCashCoreForTesting::InProcessZCashCoreForTesting(
    std::optional<uint64_t> rng_seed)
    : rng_seed_(rng_seed) {}

InProcessZCashCoreForTesting::~InProcessZCashCoreForTesting() = default;

std::unique_ptr<ZCashCoreLauncher>
InProcessZCashCoreForTesting::CreateLauncher() {
  return std::make_unique<Launcher>(this);
}

void InProcessZCashCoreForTesting::Warmup(WarmupCallback callback) {
  std::move(callback).Run();
}

void InProcessZCashCoreForTesting::CalculateFee(
    mojom::ZCashCoreFeeShapePtr shape,
    CalculateFeeCallback callback) {
  auto fee = orchard::CalculateZip317Fee(
      {shape->transparent_inputs, shape->transparent_outputs,
       shape->orchard_spends, shape->orchard_outputs, shape->ironwood_spends,
       shape->ironwood_outputs});
  std::move(callback).Run(
      fee, fee ? std::nullopt : std::optional<std::string>("overflow"));
}

void InProcessZCashCoreForTesting::Propose(
    mojom::ZCashCoreProposeRequestPtr request,
    ProposeCallback callback) {
  auto proposal = orchard::ProposeZCashTransaction(ToProposeRequest(*request));
  if (!proposal.has_value()) {
    std::move(callback).Run(nullptr, proposal.error());
    return;
  }
  auto result = mojom::ZCashCoreProposal::New();
  result->fee = proposal->fee;
  result->note_ids = proposal->note_ids;
  result->utxo_indices = proposal->utxo_indices;
  result->payment_pool =
      static_cast<mojom::ZCashCorePool>(proposal->payment_pool);
  result->payment_value = proposal->payment_value;
  for (const auto& change : proposal->change) {
    result->change.push_back(mojom::ZCashCoreProposedChange::New(
        static_cast<mojom::ZCashCorePool>(change.pool), change.value));
  }
  result->ironwood_min_actions = proposal->ironwood_min_actions;
  std::move(callback).Run(std::move(result), std::nullopt);
}

void InProcessZCashCoreForTesting::CreateProvenTransaction(
    mojom::ZCashCoreTxRequestPtr request,
    CreateProvenTransactionCallback callback) {
  auto proven =
      orchard::ZCashProvenTransaction::Create(ToTxRequest(*request), rng_seed_);
  if (!proven.has_value()) {
    std::move(callback).Run(nullptr, proven.error());
    return;
  }
  auto sighashes = (*proven)->GetTransparentSighashes();
  if (!sighashes.has_value()) {
    std::move(callback).Run(nullptr, sighashes.error());
    return;
  }
  auto result = mojom::ZCashCoreProvenTransaction::New();
  const uint32_t id = next_id_++;
  result->proven_tx = base::ToVector(base::U32ToLittleEndian(id));
  for (const auto& sighash : *sighashes) {
    result->transparent_sighashes.push_back(base::ToVector(sighash));
  }
  proven_[id] = std::move(*proven);
  std::move(callback).Run(std::move(result), std::nullopt);
}

void InProcessZCashCoreForTesting::Finalize(
    const std::vector<uint8_t>& proven_tx,
    const std::vector<std::vector<uint8_t>>& transparent_signatures,
    mojom::ZCashCoreSecretPtr orchard_sk,
    FinalizeCallback callback) {
  ++finalize_calls_;
  std::optional<OrchardSpendingKey> sk;
  if (orchard_sk) {
    SecretBytes secret(*orchard_sk);
    auto bytes = secret.get();
    if (bytes.size() != kOrchardSpendingKeySize) {
      std::move(callback).Run(nullptr, "bad key size");
      return;
    }
    sk.emplace();
    base::span(*sk).copy_from(bytes);
    // As the zcash-core page does.
    crypto::SecureZeroBuffer(bytes);
  }
  auto it = proven_tx.size() == sizeof(uint32_t)
                ? proven_.find(base::U32FromLittleEndian(
                      base::span(proven_tx).first<sizeof(uint32_t)>()))
                : proven_.end();
  if (it == proven_.end()) {
    std::move(callback).Run(nullptr, "unknown proven transaction");
    return;
  }
  auto tx = it->second->Finalize(transparent_signatures, sk);
  if (sk) {
    crypto::SecureZeroBuffer(*sk);
  }
  if (!tx.has_value()) {
    std::move(callback).Run(nullptr, tx.error());
    return;
  }
  auto result = mojom::ZCashCoreExtractedTransaction::New();
  result->raw_tx = std::move(tx->raw_tx);
  result->txid = base::ToVector(tx->txid);
  std::move(callback).Run(std::move(result), std::nullopt);
}

void InProcessZCashCoreForTesting::DeriveOrchardAccounts(
    mojom::ZCashCoreSecretPtr seed,
    uint32_t seed_size,
    bool testnet,
    const std::vector<uint32_t>& accounts,
    DeriveOrchardAccountsCallback callback) {
  SecretBytes secret(*seed);
  if (secret.get().size() < seed_size) {
    std::move(callback).Run(std::nullopt, "invalid seed");
    return;
  }
  auto seed_bytes = secret.get().first(seed_size);
  // m/32'/coin'
  auto root = HDKeyZip32::GenerateFromSeed(seed_bytes);
  // Wiped like the page does; the client checks it.
  std::ranges::fill(seed_bytes, 0);
  if (root) {
    root = root->DeriveHardenedChild(kZip32Purpose);
  }
  if (root) {
    root = root->DeriveHardenedChild(
        testnet ? kTestnetCoinType
                : static_cast<uint32_t>(mojom::CoinType::ZEC));
  }
  if (!root) {
    std::move(callback).Run(std::nullopt, "derivation failed");
    return;
  }
  std::vector<mojom::ZCashCoreOrchardAccountKeysPtr> result;
  for (uint32_t account : accounts) {
    auto key = root->DeriveHardenedChild(account);
    if (!key) {
      std::move(callback).Run(std::nullopt, "derivation failed");
      return;
    }
    auto external = key->GetDiversifiedAddress(0, OrchardAddressKind::External);
    auto internal = key->GetDiversifiedAddress(0, OrchardAddressKind::Internal);
    if (!external || !internal) {
      std::move(callback).Run(std::nullopt, "derivation failed");
      return;
    }
    auto sk = key->GetSpendingKey();
    result.push_back(mojom::ZCashCoreOrchardAccountKeys::New(
        account, base::ToVector(key->GetFullViewKey()), base::ToVector(sk),
        base::ToVector(*external), base::ToVector(*internal)));
    crypto::SecureZeroBuffer(sk);
  }
  std::move(callback).Run(std::move(result), std::nullopt);
}

void InProcessZCashCoreForTesting::DecodeActions(
    mojom::ZCashCoreDecodeRequestPtr request,
    DecodeActionsCallback callback) {
  std::move(callback).Run(nullptr, kUnsupported);
}

void InProcessZCashCoreForTesting::TreeInsert(
    mojom::ZCashCoreTreeIdPtr tree,
    mojom::ZCashCoreTreeInsertRequestPtr request,
    TreeInsertCallback callback) {
  std::move(callback).Run(kUnsupported);
}

void InProcessZCashCoreForTesting::TreeWitness(mojom::ZCashCoreTreeIdPtr tree,
                                               uint32_t position,
                                               uint32_t checkpoint,
                                               TreeWitnessCallback callback) {
  std::move(callback).Run(std::nullopt, kUnsupported);
}

void InProcessZCashCoreForTesting::TreeTruncate(mojom::ZCashCoreTreeIdPtr tree,
                                                uint32_t checkpoint,
                                                TreeTruncateCallback callback) {
  std::move(callback).Run(false, kUnsupported);
}

void InProcessZCashCoreForTesting::TreeInsertWithSnapshot(
    mojom::ZCashCoreTreeSnapshotPtr snapshot,
    mojom::ZCashCoreTreeInsertRequestPtr request,
    TreeInsertWithSnapshotCallback callback) {
  std::move(callback).Run(std::nullopt, false, kUnsupported);
}

void InProcessZCashCoreForTesting::TreeWitnessWithSnapshot(
    mojom::ZCashCoreTreeSnapshotPtr snapshot,
    uint32_t position,
    uint32_t checkpoint,
    TreeWitnessWithSnapshotCallback callback) {
  std::move(callback).Run(std::nullopt, false, kUnsupported);
}

void InProcessZCashCoreForTesting::TreeTruncateWithSnapshot(
    mojom::ZCashCoreTreeSnapshotPtr snapshot,
    uint32_t checkpoint,
    TreeTruncateWithSnapshotCallback callback) {
  std::move(callback).Run(false, std::nullopt, false, kUnsupported);
}

}  // namespace brave_wallet
