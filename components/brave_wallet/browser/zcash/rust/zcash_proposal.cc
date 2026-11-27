// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proposal.h"

#include <algorithm>
#include <iterator>
#include <utility>
#include <variant>

#include "brave/components/brave_wallet/browser/zcash/rust/lib.rs.h"
#include "third_party/rust/cxx/v1/cxx.h"

namespace brave_wallet::orchard {

namespace {

::rust::Vec<uint8_t> ToRustVec(const std::vector<uint8_t>& data) {
  ::rust::Vec<uint8_t> result;
  result.reserve(data.size());
  std::ranges::copy(data, std::back_inserter(result));
  return result;
}

}  // namespace

ZCashProposeRequest::Utxo::Utxo() = default;
ZCashProposeRequest::Utxo::~Utxo() = default;
ZCashProposeRequest::Utxo::Utxo(const Utxo&) = default;
ZCashProposeRequest::Utxo& ZCashProposeRequest::Utxo::operator=(const Utxo&) =
    default;

ZCashProposeRequest::ZCashProposeRequest() = default;
ZCashProposeRequest::~ZCashProposeRequest() = default;
ZCashProposeRequest::ZCashProposeRequest(const ZCashProposeRequest&) = default;
ZCashProposeRequest& ZCashProposeRequest::operator=(
    const ZCashProposeRequest&) = default;

ZCashProposal::ZCashProposal() = default;
ZCashProposal::~ZCashProposal() = default;
ZCashProposal::ZCashProposal(const ZCashProposal&) = default;
ZCashProposal& ZCashProposal::operator=(const ZCashProposal&) = default;

base::expected<ZCashProposal, std::string> ProposeZCashTransaction(
    const ZCashProposeRequest& request) {
  CxxProposeRequest cxx_request;
  cxx_request.is_testnet = request.is_testnet;
  cxx_request.target_height = request.target_height;
  cxx_request.anchor_height = request.anchor_height;
  cxx_request.fvk = request.fvk;
  cxx_request.source_pool = static_cast<uint8_t>(request.source_pool);
  cxx_request.recipient_addr = {};
  if (const auto* script =
          std::get_if<std::vector<uint8_t>>(&request.recipient)) {
    cxx_request.recipient_is_transparent = true;
    cxx_request.recipient_script = ToRustVec(*script);
  } else {
    cxx_request.recipient_is_transparent = false;
    cxx_request.recipient_addr =
        std::get<OrchardAddrRawPart>(request.recipient);
  }
  cxx_request.has_amount = request.amount.has_value();
  cxx_request.amount = request.amount.value_or(0);
  cxx_request.has_memo = request.memo.has_value();
  cxx_request.memo = request.memo.value_or(OrchardMemo());
  for (const auto& note : request.notes) {
    cxx_request.notes.push_back(CxxSpendableNote{
        note.id, static_cast<uint8_t>(note.pool), note.note.addr,
        note.note.amount, note.note.rho, note.note.seed,
        static_cast<uint8_t>(note.note.note_version),
        note.note.orchard_commitment_tree_position, note.note.block_id});
  }
  for (const auto& utxo : request.utxos) {
    cxx_request.utxos.push_back(
        CxxSpendableUtxo{utxo.txid, utxo.index, utxo.value,
                         ToRustVec(utxo.script_pubkey), utxo.mined_height});
  }

  auto result = propose_transaction(cxx_request);
  if (!result->is_ok()) {
    return base::unexpected(std::string(result->error_message()));
  }
  auto value = result->value();
  ZCashProposal proposal;
  proposal.fee = value.fee;
  proposal.note_ids.assign(value.note_ids.begin(), value.note_ids.end());
  proposal.utxo_indices.assign(value.utxo_indices.begin(),
                               value.utxo_indices.end());
  proposal.payment_pool = static_cast<ZCashProposalPool>(value.payment_pool);
  proposal.payment_value = value.payment_value;
  for (const auto& change : value.change) {
    proposal.change.push_back(ZCashProposal::Change{
        static_cast<ZCashProposalPool>(change.pool), change.value});
  }
  if (value.has_ironwood_min_actions) {
    proposal.ironwood_min_actions = value.ironwood_min_actions;
  }
  return proposal;
}

}  // namespace brave_wallet::orchard
