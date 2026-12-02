// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_complete_transaction_task.h"

#include <algorithm>
#include <map>
#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "base/numerics/checked_math.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_converters.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_tree_runner.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_rpc.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "components/grit/brave_components_strings.h"
#include "crypto/secure_util.h"
#include "ui/base/l10n/l10n_util.h"

namespace brave_wallet {

namespace {

std::optional<uint64_t>& RandomSeedForTesting() {
  static std::optional<uint64_t> seed;
  return seed;
}

using BuildResult =
    base::expected<std::unique_ptr<orchard::ZCashProvenTransaction>,
                   std::string>;

BuildResult BuildOnThreadPool(orchard::ZCashTxBuildRequest request,
                              std::optional<uint64_t> rng_seed) {
  return orchard::ZCashProvenTransaction::Create(request, rng_seed);
}

base::expected<orchard::ZCashExtractedTransaction, std::string>
FinalizeOnThreadPool(std::unique_ptr<orchard::ZCashProvenTransaction> tx,
                     std::vector<std::vector<uint8_t>> transparent_signatures,
                     std::optional<OrchardSpendingKey> orchard_sk) {
  return tx->Finalize(transparent_signatures, orchard_sk);
}

}  // namespace

ZCashSignedTransaction::ZCashSignedTransaction() = default;
ZCashSignedTransaction::~ZCashSignedTransaction() = default;
ZCashSignedTransaction::ZCashSignedTransaction(ZCashSignedTransaction&&) =
    default;
ZCashSignedTransaction& ZCashSignedTransaction::operator=(
    ZCashSignedTransaction&&) = default;

ZCashCompleteTransactionTask::PoolState::PoolState() = default;
ZCashCompleteTransactionTask::PoolState::~PoolState() = default;
ZCashCompleteTransactionTask::PoolState::PoolState(PoolState&&) = default;
ZCashCompleteTransactionTask::PoolState&
ZCashCompleteTransactionTask::PoolState::operator=(PoolState&&) = default;

ZCashCompleteTransactionTask::ZCashCompleteTransactionTask(
    ZCashActionContext context,
    KeyringService& keyring_service,
    ZCashCoreClient* core_client,
    const ZCashTransaction& transaction)
    : context_(std::move(context)),
      keyring_service_(keyring_service),
      core_client_(core_client),
      transaction_(transaction) {
  CHECK(transaction_.is_v5() || transaction_.is_v6());
}

ZCashCompleteTransactionTask::~ZCashCompleteTransactionTask() = default;

ZCashCompleteTransactionTask::SigningMaterial::SigningMaterial() = default;
ZCashCompleteTransactionTask::SigningMaterial::~SigningMaterial() {
  if (orchard_sk) {
    crypto::SecureZeroBuffer(*orchard_sk);
  }
}
ZCashCompleteTransactionTask::SigningMaterial::SigningMaterial(
    SigningMaterial&&) = default;
ZCashCompleteTransactionTask::SigningMaterial&
ZCashCompleteTransactionTask::SigningMaterial::operator=(SigningMaterial&&) =
    default;

// static
void ZCashCompleteTransactionTask::OverrideRandomSeedForTesting(
    std::optional<uint64_t> seed) {
  RandomSeedForTesting() = seed;
}

void ZCashCompleteTransactionTask::Start(Callback callback) {
  CHECK(!callback_);
  callback_ = std::move(callback);
  ScheduleWorkOnTask();
}

void ZCashCompleteTransactionTask::ScheduleWorkOnTask() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ZCashCompleteTransactionTask::WorkOnTask,
                                weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCompleteTransactionTask::Fail() {
  failed_ = true;
  ScheduleWorkOnTask();
}

ZCashTransaction::ShieldedPool* ZCashCompleteTransactionTask::GetPool(
    OrchardPool pool) {
  if (transaction_.is_v5()) {
    return pool == OrchardPool::kOrchard ? &transaction_.v5_part().orchard
                                         : nullptr;
  }
  return pool == OrchardPool::kIronwood
             ? &transaction_.v6_part().ironwood
             : &transaction_.v6_part().legacy_orchard;
}

void ZCashCompleteTransactionTask::WorkOnTask() {
  if (!callback_) {
    return;
  }
  if (failed_) {
    std::move(callback_).Run(base::unexpected(WalletInternalErrorMessage()));
    return;
  }
  if (!consensus_branch_id_) {
    GetLightdInfo();
    return;
  }
  if (!chain_tip_height_) {
    GetLatestBlock();
    return;
  }
  for (OrchardPool pool : {OrchardPool::kOrchard, OrchardPool::kIronwood}) {
    auto* shielded = GetPool(pool);
    if (!shielded || (shielded->inputs.empty() && shielded->outputs.empty())) {
      continue;
    }
    if (!shielded->anchor_block_height) {
      Fail();
      return;
    }
    auto& state = pool_states_[pool];
    if (!state.witness_done) {
      CalculateWitness(pool);
      return;
    }
    if (!state.tree_state) {
      GetTreeState(pool);
      return;
    }
  }
  if (!building_) {
    BuildTransaction();
  }
}

void ZCashCompleteTransactionTask::GetLightdInfo() {
  context_.zcash_rpc->GetLightdInfo(
      context_.chain_id,
      base::BindOnce(&ZCashCompleteTransactionTask::OnGetLightdInfo,
                     weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCompleteTransactionTask::OnGetLightdInfo(
    base::expected<zcash::mojom::LightdInfoPtr, std::string> result) {
  uint32_t consensus_branch_id = 0;
  if (!result.has_value() || !result.value() ||
      !base::HexStringToUInt(result.value()->consensusBranchId,
                             &consensus_branch_id)) {
    Fail();
    return;
  }
  consensus_branch_id_ = consensus_branch_id;
  transaction_.set_consensus_brach_id(consensus_branch_id);
  ScheduleWorkOnTask();
}

void ZCashCompleteTransactionTask::GetLatestBlock() {
  context_.zcash_rpc->GetLatestBlock(
      context_.chain_id,
      base::BindOnce(&ZCashCompleteTransactionTask::OnGetLatestBlock,
                     weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCompleteTransactionTask::OnGetLatestBlock(
    base::expected<zcash::mojom::BlockIDPtr, std::string> result) {
  if (!result.has_value() || !result.value()) {
    Fail();
    return;
  }
  auto expiry_height = base::CheckAdd<uint32_t>(result.value()->height,
                                                kDefaultZCashBlockHeightDelta);
  if (!expiry_height.IsValid()) {
    Fail();
    return;
  }
  chain_tip_height_ = result.value()->height;
  transaction_.set_locktime(result.value()->height);
  transaction_.set_expiry_height(expiry_height.ValueOrDie());
  ScheduleWorkOnTask();
}

void ZCashCompleteTransactionTask::CalculateWitness(OrchardPool pool) {
  auto* shielded = GetPool(pool);
  CHECK(shielded);
  if (shielded->inputs.empty()) {
    pool_states_[pool].witness_done = true;
    ScheduleWorkOnTask();
    return;
  }
  auto on_witness =
      base::BindOnce(&ZCashCompleteTransactionTask::OnCalculateWitness,
                     weak_ptr_factory_.GetWeakPtr(), pool);
  if (context_.core_tree_runner) {
    context_.core_tree_runner->CalculateWitness(
        pool, context_.account_id.Clone(), shielded->inputs,
        shielded->anchor_block_height.value(), std::move(on_witness));
    return;
  }
  context_.sync_state
      ->AsyncCall(&OrchardSyncState::CalculateWitnessForCheckpoint)
      .WithArgs(pool, context_.account_id.Clone(), shielded->inputs,
                shielded->anchor_block_height.value())
      .Then(std::move(on_witness));
}

void ZCashCompleteTransactionTask::OnCalculateWitness(
    OrchardPool pool,
    base::expected<std::vector<OrchardInput>, OrchardStorage::Error> result) {
  if (!result.has_value()) {
    Fail();
    return;
  }
  GetPool(pool)->inputs = std::move(result.value());
  pool_states_[pool].witness_done = true;
  ScheduleWorkOnTask();
}

void ZCashCompleteTransactionTask::GetTreeState(OrchardPool pool) {
  context_.zcash_rpc->GetTreeState(
      context_.chain_id,
      zcash::mojom::BlockID::New(GetPool(pool)->anchor_block_height.value(),
                                 std::vector<uint8_t>()),
      base::BindOnce(&ZCashCompleteTransactionTask::OnGetTreeState,
                     weak_ptr_factory_.GetWeakPtr(), pool));
}

void ZCashCompleteTransactionTask::OnGetTreeState(
    OrchardPool pool,
    base::expected<zcash::mojom::TreeStatePtr, std::string> result) {
  if (!result.has_value() || !result.value()) {
    Fail();
    return;
  }
  const std::string& tree_hex = pool == OrchardPool::kIronwood
                                    ? result.value()->ironwoodTree
                                    : result.value()->orchardTree;
  auto tree_state = PrefixedHexStringToBytes(base::StrCat({"0x", tree_hex}));
  if (!tree_state) {
    Fail();
    return;
  }
  pool_states_[pool].tree_state = std::move(tree_state);
  ScheduleWorkOnTask();
}

std::optional<orchard::ZCashTxBuildRequest>
ZCashCompleteTransactionTask::CreateBuildRequest() {
  auto target_height = base::CheckAdd<uint32_t>(chain_tip_height_.value(), 1);
  if (!target_height.IsValid()) {
    return std::nullopt;
  }

  orchard::ZCashTxBuildRequest request;
  request.is_testnet = IsZCashTestnetKeyring(context_.account_id->keyring_id);
  request.target_height = target_height.ValueOrDie();
  request.expiry_height = transaction_.expiry_height();
  request.lock_time = transaction_.locktime();
  request.consensus_branch_id = consensus_branch_id_.value();
  request.is_v6 = transaction_.is_v6();
  request.fee = transaction_.fee();

  auto fvk = keyring_service_->GetOrchardFullViewKey(context_.account_id);
  if (!fvk) {
    return std::nullopt;
  }
  request.fvk = *fvk;

  if (!transaction_.transparent_part().inputs.empty()) {
    auto addresses = keyring_service_->GetZCashAddresses(context_.account_id);
    if (!addresses) {
      return std::nullopt;
    }
    std::map<std::string, mojom::ZCashKeyIdPtr> key_ids;
    for (auto& address : *addresses) {
      key_ids.emplace(address->address_string, std::move(address->key_id));
    }
    for (const auto& input : transaction_.transparent_part().inputs) {
      auto key_id = key_ids.find(input.utxo_address);
      if (key_id == key_ids.end()) {
        return std::nullopt;
      }
      auto pubkey =
          keyring_service_->GetZCashPubKey(context_.account_id, key_id->second);
      if (!pubkey) {
        return std::nullopt;
      }
      orchard::ZCashTxBuildRequest::TransparentInput request_input;
      request_input.txid = input.utxo_outpoint.txid;
      request_input.index = input.utxo_outpoint.index;
      request_input.value = input.utxo_value;
      request_input.script_pubkey = input.script_pub_key;
      request_input.pubkey = std::move(*pubkey);
      request.transparent_inputs.push_back(std::move(request_input));
    }
  }
  for (const auto& output : transaction_.transparent_part().outputs) {
    orchard::ZCashTxBuildRequest::TransparentOutput request_output;
    request_output.script_pubkey = output.script_pubkey;
    request_output.value = output.amount;
    request.transparent_outputs.push_back(std::move(request_output));
  }

  for (OrchardPool pool : {OrchardPool::kOrchard, OrchardPool::kIronwood}) {
    auto* shielded = GetPool(pool);
    if (!shielded || !pool_states_.contains(pool)) {
      continue;
    }
    auto& request_pool =
        pool == OrchardPool::kIronwood ? request.ironwood : request.orchard;
    request_pool.tree_state = pool_states_[pool].tree_state.value();
    request_pool.inputs = shielded->inputs;
    request_pool.outputs = shielded->outputs;
  }
  return request;
}

void ZCashCompleteTransactionTask::BuildTransaction() {
  auto request = CreateBuildRequest();
  if (!request) {
    Fail();
    return;
  }
  building_ = true;
  if (core_client_) {
    core_client_->CreateProvenTransaction(
        ToMojomTxRequest(*request),
        base::BindOnce(&ZCashCompleteTransactionTask::OnCoreTransactionBuilt,
                       weak_ptr_factory_.GetWeakPtr()));
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce(&BuildOnThreadPool, std::move(*request),
                     RandomSeedForTesting()),
      base::BindOnce(&ZCashCompleteTransactionTask::OnTransactionBuilt,
                     weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCompleteTransactionTask::OnTransactionBuilt(BuildResult result) {
  if (!result.has_value()) {
    LOG(ERROR) << "Failed to build ZCash transaction: " << result.error();
    Fail();
    return;
  }

  auto sighashes = result.value()->GetTransparentSighashes();
  if (!sighashes.has_value()) {
    Fail();
    return;
  }
  auto signing = PrepareSigning(*sighashes);
  if (!signing) {
    Fail();
    return;
  }

  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce(&FinalizeOnThreadPool, std::move(result.value()),
                     std::move(signing->transparent_signatures),
                     signing->orchard_sk),
      base::BindOnce(&ZCashCompleteTransactionTask::OnTransactionFinalized,
                     weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCompleteTransactionTask::OnTransactionFinalized(
    base::expected<orchard::ZCashExtractedTransaction, std::string> result) {
  if (!result.has_value()) {
    LOG(ERROR) << "Failed to sign ZCash transaction: " << result.error();
    Fail();
    return;
  }
  ZCashSignedTransaction signed_tx;
  signed_tx.transaction = std::move(transaction_);
  signed_tx.raw_tx = std::move(result->raw_tx);
  auto txid = result->txid;
  std::ranges::reverse(txid);
  signed_tx.tx_id = base::HexEncodeLower(txid);
  std::move(callback_).Run(std::move(signed_tx));
}

std::optional<ZCashCompleteTransactionTask::SigningMaterial>
ZCashCompleteTransactionTask::PrepareSigning(
    const std::vector<std::array<uint8_t, kZCashDigestSize>>& sighashes) {
  if (sighashes.size() != transaction_.transparent_part().inputs.size()) {
    return std::nullopt;
  }
  SigningMaterial signing;
  if (!sighashes.empty()) {
    auto addresses = keyring_service_->GetZCashAddresses(context_.account_id);
    if (!addresses) {
      return std::nullopt;
    }
    std::map<std::string, mojom::ZCashKeyIdPtr> key_ids;
    for (auto& address : *addresses) {
      key_ids.emplace(address->address_string, std::move(address->key_id));
    }
    for (size_t i = 0; i < sighashes.size(); ++i) {
      const auto& input = transaction_.transparent_part().inputs[i];
      auto key_id = key_ids.find(input.utxo_address);
      if (key_id == key_ids.end()) {
        return std::nullopt;
      }
      auto signature = keyring_service_->SignMessageByZCashKeyring(
          context_.account_id, key_id->second, base::span(sighashes[i]));
      if (!signature) {
        return std::nullopt;
      }
      signing.transparent_signatures.push_back(std::move(*signature));
    }
  }

  for (OrchardPool pool : {OrchardPool::kOrchard, OrchardPool::kIronwood}) {
    auto* shielded = GetPool(pool);
    if (shielded && !(shielded->inputs.empty() && shielded->outputs.empty())) {
      signing.orchard_sk =
          keyring_service_->GetOrchardSpendingKey(context_.account_id);
      if (!signing.orchard_sk) {
        return std::nullopt;
      }
      break;
    }
  }
  return signing;
}

void ZCashCompleteTransactionTask::OnCoreTransactionBuilt(
    mojom::ZCashCoreProvenTransactionPtr transaction,
    const std::optional<std::string>& error) {
  if (!transaction) {
    LOG(ERROR) << "Failed to build ZCash transaction: "
               << error.value_or(std::string());
    Fail();
    return;
  }
  std::vector<std::array<uint8_t, kZCashDigestSize>> sighashes;
  for (const auto& sighash : transaction->transparent_sighashes) {
    if (sighash.size() != kZCashDigestSize) {
      Fail();
      return;
    }
    auto& hash = sighashes.emplace_back();
    base::span(hash).copy_from(sighash);
  }
  auto signing = PrepareSigning(sighashes);
  if (!signing) {
    Fail();
    return;
  }

  // The spending key goes to the core in a region of its own, so the core can
  // wipe it (see zcash_core.mojom).
  base::UnsafeSharedMemoryRegion sk_region;
  if (signing->orchard_sk) {
    sk_region = base::UnsafeSharedMemoryRegion::Create(kOrchardSpendingKeySize);
    sk_mapping_ = sk_region.Map();
    if (!sk_mapping_.IsValid()) {
      Fail();
      return;
    }
    sk_mapping_.GetMemoryAsSpan<uint8_t>().copy_from(*signing->orchard_sk);
  }
  core_client_->Finalize(
      std::move(transaction->proven_tx),
      std::move(signing->transparent_signatures), std::move(sk_region),
      base::BindOnce(&ZCashCompleteTransactionTask::OnCoreTransactionFinalized,
                     weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCompleteTransactionTask::OnCoreTransactionFinalized(
    mojom::ZCashCoreExtractedTransactionPtr transaction,
    const std::optional<std::string>& error) {
  if (sk_mapping_.IsValid()) {
    auto sk = sk_mapping_.GetMemoryAsSpan<uint8_t>();
    const bool wiped =
        std::ranges::all_of(sk, [](uint8_t b) { return b == 0; });
    crypto::SecureZeroBuffer(sk);
    sk_mapping_ = base::WritableSharedMemoryMapping();
    if (!wiped) {
      LOG(ERROR) << "ZCash core did not wipe the spending key";
      Fail();
      return;
    }
  }
  if (!transaction) {
    OnTransactionFinalized(base::unexpected(error.value_or(std::string())));
    return;
  }
  auto extracted = FromMojomExtractedTransaction(*transaction);
  if (!extracted) {
    OnTransactionFinalized(
        base::unexpected(std::string("malformed transaction")));
    return;
  }
  OnTransactionFinalized(std::move(*extracted));
}

}  // namespace brave_wallet
