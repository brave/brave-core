// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_converters.h"

#include <utility>
#include <variant>
#include <vector>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/numerics/safe_conversions.h"

namespace brave_wallet {

namespace {

constexpr size_t kMaxRawTxSize = 2 * 1024 * 1024;

mojom::ZCashCorePool ToMojomPool(orchard::ZCashProposalPool pool) {
  switch (pool) {
    case orchard::ZCashProposalPool::kTransparent:
      return mojom::ZCashCorePool::kTransparent;
    case orchard::ZCashProposalPool::kOrchard:
      return mojom::ZCashCorePool::kOrchard;
    case orchard::ZCashProposalPool::kIronwood:
      return mojom::ZCashCorePool::kIronwood;
  }
}

orchard::ZCashProposalPool FromMojomPool(mojom::ZCashCorePool pool) {
  switch (pool) {
    case mojom::ZCashCorePool::kTransparent:
      return orchard::ZCashProposalPool::kTransparent;
    case mojom::ZCashCorePool::kOrchard:
      return orchard::ZCashProposalPool::kOrchard;
    case mojom::ZCashCorePool::kIronwood:
      return orchard::ZCashProposalPool::kIronwood;
  }
}

uint8_t NoteVersion(uint32_t version) {
  // Stored versions are 0 (pool default), 2 or 3.
  return base::saturated_cast<uint8_t>(version);
}

mojom::ZCashCorePoolRequestPtr ToMojomPoolRequest(
    const orchard::ZCashTxBuildRequest::Pool& pool) {
  auto result = mojom::ZCashCorePoolRequest::New();
  result->tree_state = pool.tree_state;
  for (const auto& input : pool.inputs) {
    auto spend = mojom::ZCashCoreShieldedSpend::New();
    spend->addr = base::ToVector(input.note.addr);
    spend->value = input.note.amount;
    spend->rho = base::ToVector(input.note.rho);
    spend->rseed = base::ToVector(input.note.seed);
    spend->note_version = NoteVersion(input.note.note_version);
    if (input.witness) {
      spend->position = input.witness->position;
      for (const auto& hash : input.witness->merkle_path) {
        spend->auth_path.push_back(base::ToVector(hash));
      }
    }
    result->spends.push_back(std::move(spend));
  }
  for (const auto& output : pool.outputs) {
    auto out = mojom::ZCashCoreShieldedOutput::New();
    out->addr = base::ToVector(output.addr);
    out->value = output.value;
    if (output.memo) {
      out->memo = base::ToVector(*output.memo);
    }
    result->outputs.push_back(std::move(out));
  }
  return result;
}

}  // namespace

mojom::ZCashCoreProposeRequestPtr ToMojomProposeRequest(
    const orchard::ZCashProposeRequest& request) {
  auto result = mojom::ZCashCoreProposeRequest::New();
  result->testnet = request.is_testnet;
  result->target_height = request.target_height;
  result->anchor_height = request.anchor_height;
  result->fvk = base::ToVector(request.fvk);
  result->source_pool = ToMojomPool(request.source_pool);
  if (const auto* script =
          std::get_if<std::vector<uint8_t>>(&request.recipient)) {
    result->recipient =
        mojom::ZCashCoreRecipient::NewTransparentScript(*script);
  } else {
    result->recipient = mojom::ZCashCoreRecipient::NewShieldedAddress(
        base::ToVector(std::get<OrchardAddrRawPart>(request.recipient)));
  }
  result->amount = request.amount;
  if (request.memo) {
    result->memo = base::ToVector(*request.memo);
  }
  for (const auto& note : request.notes) {
    auto out = mojom::ZCashCoreSpendableNote::New();
    out->id = note.id;
    out->pool = ToMojomPool(note.pool);
    out->addr = base::ToVector(note.note.addr);
    out->value = note.note.amount;
    out->rho = base::ToVector(note.note.rho);
    out->rseed = base::ToVector(note.note.seed);
    out->note_version = NoteVersion(note.note.note_version);
    out->position = note.note.orchard_commitment_tree_position;
    out->mined_height = note.note.block_id;
    result->notes.push_back(std::move(out));
  }
  for (const auto& utxo : request.utxos) {
    auto out = mojom::ZCashCoreSpendableUtxo::New();
    out->txid = base::ToVector(utxo.txid);
    out->index = utxo.index;
    out->value = utxo.value;
    out->script_pubkey = utxo.script_pubkey;
    out->mined_height = utxo.mined_height;
    result->utxos.push_back(std::move(out));
  }
  return result;
}

std::optional<orchard::ZCashProposal> FromMojomProposal(
    const mojom::ZCashCoreProposal& proposal) {
  orchard::ZCashProposal result;
  result.fee = proposal.fee;
  result.note_ids = proposal.note_ids;
  result.utxo_indices = proposal.utxo_indices;
  result.payment_pool = FromMojomPool(proposal.payment_pool);
  result.payment_value = proposal.payment_value;
  for (const auto& change : proposal.change) {
    if (!change) {
      return std::nullopt;
    }
    result.change.push_back(orchard::ZCashProposal::Change{
        FromMojomPool(change->pool), change->value});
  }
  result.ironwood_min_actions = proposal.ironwood_min_actions;
  return result;
}

mojom::ZCashCoreTxRequestPtr ToMojomTxRequest(
    const orchard::ZCashTxBuildRequest& request) {
  auto result = mojom::ZCashCoreTxRequest::New();
  result->testnet = request.is_testnet;
  result->target_height = request.target_height;
  result->expiry_height = request.expiry_height;
  result->lock_time = request.lock_time;
  result->expected_branch_id = request.consensus_branch_id;
  result->tx_version = request.is_v6 ? 6 : 5;
  result->fee = request.fee;
  result->fvk = base::ToVector(request.fvk);
  for (const auto& input : request.transparent_inputs) {
    auto out = mojom::ZCashCoreTransparentInput::New();
    out->txid = base::ToVector(input.txid);
    out->index = input.index;
    out->value = input.value;
    out->script_pubkey = input.script_pubkey;
    out->pubkey = input.pubkey;
    result->transparent_inputs.push_back(std::move(out));
  }
  for (const auto& output : request.transparent_outputs) {
    auto out = mojom::ZCashCoreTransparentOutput::New();
    out->script_pubkey = output.script_pubkey;
    out->value = output.value;
    result->transparent_outputs.push_back(std::move(out));
  }
  result->orchard = ToMojomPoolRequest(request.orchard);
  result->ironwood = ToMojomPoolRequest(request.ironwood);
  return result;
}

std::optional<orchard::ZCashExtractedTransaction> FromMojomExtractedTransaction(
    const mojom::ZCashCoreExtractedTransaction& transaction) {
  orchard::ZCashExtractedTransaction result;
  if (transaction.raw_tx.empty() || transaction.raw_tx.size() > kMaxRawTxSize ||
      transaction.txid.size() != result.txid.size()) {
    return std::nullopt;
  }
  result.raw_tx = transaction.raw_tx;
  base::span(result.txid).copy_from(transaction.txid);
  return result;
}

}  // namespace brave_wallet
