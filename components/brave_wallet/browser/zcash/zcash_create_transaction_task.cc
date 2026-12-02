// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_create_transaction_task.h"

#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/numerics/checked_math.h"
#include "base/numerics/safe_conversions.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_converters.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_rpc.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet {

namespace {

using Pool = orchard::ZCashProposalPool;

}  // namespace

ZCashCreateTransactionTask::ZCashCreateTransactionTask(
    ZCashWalletService& zcash_wallet_service,
    ZCashActionContext context,
    SourcePool source_pool,
    const std::string& address_to,
    Recipient recipient,
    uint64_t amount,
    std::optional<OrchardMemo> memo)
    : zcash_wallet_service_(zcash_wallet_service),
      context_(std::move(context)),
      source_pool_(source_pool),
      address_to_(address_to),
      recipient_(std::move(recipient)),
      amount_(amount),
      memo_(std::move(memo)) {}

ZCashCreateTransactionTask::~ZCashCreateTransactionTask() = default;

void ZCashCreateTransactionTask::Start(Callback callback) {
  CHECK(!callback_);
  callback_ = std::move(callback);
  ScheduleWorkOnTask();
}

void ZCashCreateTransactionTask::ScheduleWorkOnTask() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ZCashCreateTransactionTask::WorkOnTask,
                                weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCreateTransactionTask::SetError(std::string error) {
  error_ = std::move(error);
  ScheduleWorkOnTask();
}

bool ZCashCreateTransactionTask::IsTestnet() const {
  return IsZCashTestnetKeyring(context_.account_id->keyring_id);
}

void ZCashCreateTransactionTask::WorkOnTask() {
  if (!callback_) {
    return;
  }
  if (error_) {
    std::move(callback_).Run(base::unexpected(*error_));
    return;
  }

  if (!chain_height_) {
    context_.zcash_rpc->GetLatestBlock(
        context_.chain_id,
        base::BindOnce(&ZCashCreateTransactionTask::OnGetChainHeight,
                       weak_ptr_factory_.GetWeakPtr()));
    return;
  }

  if (source_pool_ == Pool::kTransparent) {
    // Change can only be transparent for fully transparent flows; shielded
    // change goes to the account's internal Orchard address.
    const bool needs_change_address =
        amount_ != kZCashFullAmount &&
        std::holds_alternative<std::string>(recipient_);
    if (needs_change_address && !change_address_) {
      zcash_wallet_service_->DiscoverNextUnusedAddress(
          context_.account_id.Clone(), /*change=*/true,
          base::BindOnce(&ZCashCreateTransactionTask::OnGetChangeAddress,
                         weak_ptr_factory_.GetWeakPtr()));
      return;
    }
    if (!utxos_) {
      zcash_wallet_service_->GetUtxos(
          context_.account_id.Clone(),
          base::BindOnce(&ZCashCreateTransactionTask::OnGetUtxos,
                         weak_ptr_factory_.GetWeakPtr()));
      return;
    }
  } else if (!spendable_notes_) {
    if (!context_.account_internal_addr) {
      SetError(WalletInternalErrorMessage());
      return;
    }
    context_.sync_state->AsyncCall(&OrchardSyncState::GetSpendableNotes)
        .WithArgs(source_pool_ == Pool::kIronwood ? OrchardPool::kIronwood
                                                  : OrchardPool::kOrchard,
                  context_.account_id.Clone(),
                  context_.account_internal_addr.value())
        .Then(base::BindOnce(&ZCashCreateTransactionTask::OnGetSpendableNotes,
                             weak_ptr_factory_.GetWeakPtr()));
    return;
  }

  if (proposing_) {
    return;
  }
  auto request = BuildProposeRequest();
  if (!request) {
    SetError(WalletInternalErrorMessage());
    return;
  }

  if (auto* core = zcash_wallet_service_->zcash_core_client()) {
    proposing_ = true;
    core->Propose(ToMojomProposeRequest(*request),
                  base::BindOnce(&ZCashCreateTransactionTask::OnCoreProposal,
                                 weak_ptr_factory_.GetWeakPtr()));
    return;
  }
  OnProposal(orchard::ProposeZCashTransaction(*request));
}

void ZCashCreateTransactionTask::OnCoreProposal(
    mojom::ZCashCoreProposalPtr proposal,
    const std::optional<std::string>& error) {
  proposing_ = false;
  if (!proposal) {
    OnProposal(base::unexpected(error.value_or(WalletInternalErrorMessage())));
    return;
  }
  auto result = FromMojomProposal(*proposal);
  if (!result) {
    OnProposal(base::unexpected(std::string("malformed proposal")));
    return;
  }
  OnProposal(std::move(*result));
}

void ZCashCreateTransactionTask::OnProposal(
    base::expected<orchard::ZCashProposal, std::string> proposal) {
  if (!proposal.has_value()) {
    LOG(ERROR) << "ZCash input selection failed: " << proposal.error();
    SetError(WalletInternalErrorMessage());
    return;
  }
  auto transaction = TransactionFromProposal(*proposal);
  if (!transaction) {
    SetError(WalletInternalErrorMessage());
    return;
  }
  std::move(callback_).Run(std::move(*transaction));
}

void ZCashCreateTransactionTask::OnGetChainHeight(
    base::expected<zcash::mojom::BlockIDPtr, std::string> result) {
  if (!result.has_value() || !result.value()) {
    SetError(result.has_value() ? WalletInternalErrorMessage()
                                : result.error());
    return;
  }
  chain_height_ = result.value()->height;
  ScheduleWorkOnTask();
}

void ZCashCreateTransactionTask::OnGetChangeAddress(
    base::expected<mojom::ZCashAddressPtr, std::string> result) {
  if (!result.has_value()) {
    SetError(result.error());
    return;
  }
  change_address_ = std::move(result.value());
  ScheduleWorkOnTask();
}

void ZCashCreateTransactionTask::OnGetUtxos(
    base::expected<ZCashWalletService::UtxoMap, std::string> result) {
  if (!result.has_value()) {
    SetError(result.error());
    return;
  }
  utxos_.emplace();
  for (auto& [address, utxos] : result.value()) {
    for (auto& utxo : utxos) {
      utxos_->emplace_back(address, std::move(utxo));
    }
  }
  ScheduleWorkOnTask();
}

void ZCashCreateTransactionTask::OnGetSpendableNotes(
    base::expected<std::optional<OrchardSyncState::SpendableNotesBundle>,
                   OrchardStorage::Error> result) {
  if (!result.has_value()) {
    SetError(result.error().message);
    return;
  }
  if (!result.value() || !result.value()->anchor_block_id) {
    SetError(WalletInternalErrorMessage());
    return;
  }
  spendable_notes_ = std::move(*result.value());
  ScheduleWorkOnTask();
}

std::optional<orchard::ZCashProposeRequest>
ZCashCreateTransactionTask::BuildProposeRequest() {
  auto target_height = base::CheckAdd<uint32_t>(chain_height_.value(), 1);
  if (!target_height.IsValid()) {
    return std::nullopt;
  }
  auto fvk = zcash_wallet_service_->keyring_service().GetOrchardFullViewKey(
      context_.account_id);

  orchard::ZCashProposeRequest request;
  request.is_testnet = IsTestnet();
  request.target_height = target_height.ValueOrDie();
  request.anchor_height = spendable_notes_
                              ? spendable_notes_->anchor_block_id.value()
                              : chain_height_.value();
  request.fvk = fvk.value_or(OrchardFullViewKey());
  request.source_pool = source_pool_;
  if (const auto* address = std::get_if<std::string>(&recipient_)) {
    auto script = ZCashAddressToScriptPubkey(*address, IsTestnet());
    if (!script) {
      return std::nullopt;
    }
    request.recipient = std::move(*script);
  } else {
    if (!fvk) {
      return std::nullopt;
    }
    request.recipient = std::get<OrchardAddrRawPart>(recipient_);
  }
  if (amount_ != kZCashFullAmount) {
    request.amount = amount_;
  }
  request.memo = memo_;

  if (utxos_) {
    for (const auto& [address, utxo] : *utxos_) {
      orchard::ZCashProposeRequest::Utxo request_utxo;
      if (utxo->tx_id.size() != request_utxo.txid.size()) {
        return std::nullopt;
      }
      base::span(request_utxo.txid).copy_from(base::span(utxo->tx_id));
      if (!base::CheckedNumeric<uint32_t>(utxo->index)
               .AssignIfValid(&request_utxo.index)) {
        return std::nullopt;
      }
      if (!base::CheckedNumeric<uint64_t>(utxo->value_zat)
               .AssignIfValid(&request_utxo.value)) {
        return std::nullopt;
      }
      request_utxo.script_pubkey = utxo->script;
      request_utxo.mined_height = utxo->height;
      request.utxos.push_back(std::move(request_utxo));
    }
  }
  if (spendable_notes_) {
    for (size_t i = 0; i < spendable_notes_->spendable_notes.size(); ++i) {
      orchard::ZCashProposeRequest::Note note;
      note.id = base::checked_cast<uint32_t>(i);
      note.pool = source_pool_;
      note.note = spendable_notes_->spendable_notes[i];
      request.notes.push_back(std::move(note));
    }
  }

  return request;
}

std::optional<ZCashTransaction>
ZCashCreateTransactionTask::TransactionFromProposal(
    const orchard::ZCashProposal& proposal) {
  ZCashTransaction transaction;
  const bool fully_transparent = source_pool_ == Pool::kTransparent &&
                                 proposal.payment_pool == Pool::kTransparent;
  if (fully_transparent) {
    transaction.init_v5_part();
  } else {
    transaction.init_v6_part();
  }
  auto shielded_pool = [&](Pool pool) -> ZCashTransaction::ShieldedPool* {
    if (!transaction.is_v6()) {
      return nullptr;
    }
    if (pool == Pool::kIronwood) {
      return &transaction.v6_part().ironwood;
    }
    if (pool == Pool::kOrchard) {
      return &transaction.v6_part().legacy_orchard;
    }
    return nullptr;
  };

  // Inputs.
  for (auto index : proposal.utxo_indices) {
    if (index >= utxos_->size()) {
      return std::nullopt;
    }
    const auto& [address, utxo] = utxos_->at(index);
    auto input = ZCashTransaction::TxInput::FromRpcUtxo(address, *utxo);
    if (!input) {
      return std::nullopt;
    }
    transaction.transparent_part().inputs.push_back(std::move(*input));
  }
  if (!proposal.note_ids.empty()) {
    auto* pool = shielded_pool(source_pool_);
    if (!pool) {
      return std::nullopt;
    }
    for (auto id : proposal.note_ids) {
      if (id >= spendable_notes_->spendable_notes.size()) {
        return std::nullopt;
      }
      OrchardInput input;
      input.note = spendable_notes_->spendable_notes[id];
      pool->inputs.push_back(std::move(input));
    }
  }

  // Outputs.
  auto add_transparent_output = [&](const std::string& address,
                                    uint64_t value) {
    auto script = ZCashAddressToScriptPubkey(address, IsTestnet());
    if (!script) {
      return false;
    }
    auto& output = transaction.transparent_part().outputs.emplace_back();
    output.address = address;
    output.amount = value;
    output.script_pubkey = std::move(*script);
    return true;
  };
  auto add_shielded_output = [&](Pool pool, const OrchardAddrRawPart& addr,
                                 uint64_t value,
                                 const std::optional<OrchardMemo>& memo) {
    auto* shielded = shielded_pool(pool);
    if (!shielded) {
      return false;
    }
    auto& output = shielded->outputs.emplace_back();
    output.addr = addr;
    output.value = value;
    output.memo = memo;
    return true;
  };

  // Output order matches the previous per-flow tasks: shielded change, then
  // the payment, then transparent change.
  for (const auto& change : proposal.change) {
    if (change.value == 0 || change.pool == Pool::kTransparent) {
      continue;
    }
    if (!context_.account_internal_addr ||
        !add_shielded_output(change.pool, *context_.account_internal_addr,
                             change.value, std::nullopt)) {
      return std::nullopt;
    }
  }

  std::string to = address_to_;
  if (proposal.payment_pool == Pool::kTransparent) {
    const auto* address = std::get_if<std::string>(&recipient_);
    if (!address || !add_transparent_output(*address, proposal.payment_value)) {
      return std::nullopt;
    }
  } else {
    const auto* addr = std::get_if<OrchardAddrRawPart>(&recipient_);
    if (!addr || !add_shielded_output(proposal.payment_pool, *addr,
                                      proposal.payment_value, memo_)) {
      return std::nullopt;
    }
    auto unified_address = GetOrchardUnifiedAddress(*addr, IsTestnet());
    if (!unified_address) {
      return std::nullopt;
    }
    to = std::move(*unified_address);
  }

  for (const auto& change : proposal.change) {
    if (change.value == 0 || change.pool != Pool::kTransparent) {
      continue;
    }
    if (!change_address_ ||
        !add_transparent_output((*change_address_)->address_string,
                                change.value)) {
      return std::nullopt;
    }
  }

  // Anchors: spends use the snapshot's anchor, output-only pools use the tip.
  for (Pool pool : {Pool::kOrchard, Pool::kIronwood}) {
    auto* shielded = shielded_pool(pool);
    if (!shielded || (shielded->inputs.empty() && shielded->outputs.empty())) {
      continue;
    }
    shielded->anchor_block_height = shielded->inputs.empty()
                                        ? chain_height_.value()
                                        : spendable_notes_->anchor_block_id;
  }

  transaction.set_fee(proposal.fee);
  transaction.set_amount(proposal.payment_value);
  transaction.set_to(to);
  transaction.set_memo(memo_);
  transaction.set_locktime(chain_height_.value());
  if (!transaction.ValidateAmounts()) {
    return std::nullopt;
  }
  return transaction;
}

}  // namespace brave_wallet
