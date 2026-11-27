// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proven_transaction.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "base/check_is_test.h"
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

std::vector<uint8_t> FromRustVec(const ::rust::Vec<uint8_t>& data) {
  return std::vector<uint8_t>(data.begin(), data.end());
}

CxxShieldedPoolRequest ToCxxPool(const ZCashTxBuildRequest::Pool& pool) {
  CxxShieldedPoolRequest result;
  result.tree_state = ToRustVec(pool.tree_state);
  for (const auto& input : pool.inputs) {
    CxxShieldedSpend spend;
    spend.addr = input.note.addr;
    spend.value = input.note.amount;
    spend.rho = input.note.rho;
    spend.rseed = input.note.seed;
    spend.note_version = static_cast<uint8_t>(input.note.note_version);
    if (input.witness) {
      spend.position = input.witness->position;
      for (const auto& hash : input.witness->merkle_path) {
        spend.auth_path.push_back(CxxMerkleHash{hash});
      }
    }
    result.spends.push_back(std::move(spend));
  }
  for (const auto& output : pool.outputs) {
    result.outputs.push_back(CxxOrchardOutput{
        output.value, output.addr, output.memo.value_or(OrchardMemo()),
        output.memo.has_value()});
  }
  return result;
}

CxxTxRequest ToCxxRequest(const ZCashTxBuildRequest& request) {
  CxxTxRequest result;
  result.is_testnet = request.is_testnet;
  result.target_height = request.target_height;
  result.expiry_height = request.expiry_height;
  result.lock_time = request.lock_time;
  result.consensus_branch_id = request.consensus_branch_id;
  result.is_v6 = request.is_v6;
  result.fee = request.fee;
  result.fvk = request.fvk;
  for (const auto& input : request.transparent_inputs) {
    result.transparent_inputs.push_back(CxxTransparentInput{
        input.txid, input.index, input.value, ToRustVec(input.script_pubkey),
        ToRustVec(input.pubkey)});
  }
  for (const auto& output : request.transparent_outputs) {
    result.transparent_outputs.push_back(
        CxxTransparentOutput{ToRustVec(output.script_pubkey), output.value});
  }
  result.orchard = ToCxxPool(request.orchard);
  result.ironwood = ToCxxPool(request.ironwood);
  return result;
}

class ZCashProvenTransactionImpl : public ZCashProvenTransaction {
 public:
  ZCashProvenTransactionImpl(::rust::Box<CxxProvenTransaction> tx,
                             std::optional<uint64_t> rng_seed_for_testing)
      : tx_(std::move(tx)), rng_seed_for_testing_(rng_seed_for_testing) {}
  ~ZCashProvenTransactionImpl() override = default;

  base::expected<std::vector<std::array<uint8_t, kZCashDigestSize>>,
                 std::string>
  GetTransparentSighashes() const override {
    auto result = tx_->transparent_sighashes();
    if (!result->is_ok()) {
      return base::unexpected(std::string(result->error_message()));
    }
    std::vector<std::array<uint8_t, kZCashDigestSize>> sighashes;
    for (const auto& sighash : result->value()) {
      sighashes.push_back(sighash.hash);
    }
    return sighashes;
  }

  base::expected<ZCashExtractedTransaction, std::string> Finalize(
      const std::vector<std::vector<uint8_t>>& transparent_signatures,
      const std::optional<OrchardSpendingKey>& orchard_sk) const override {
    ::rust::Vec<CxxTransparentSignature> signatures;
    for (const auto& signature : transparent_signatures) {
      signatures.push_back(CxxTransparentSignature{ToRustVec(signature)});
    }
    const OrchardSpendingKey sk = orchard_sk.value_or(OrchardSpendingKey());
    auto result =
        rng_seed_for_testing_
            ? tx_->finalize_for_testing(std::move(signatures), sk,
                                        orchard_sk.has_value(),
                                        *rng_seed_for_testing_)
            : tx_->finalize(std::move(signatures), sk, orchard_sk.has_value());
    if (!result->is_ok()) {
      return base::unexpected(std::string(result->error_message()));
    }
    auto value = result->value();
    ZCashExtractedTransaction extracted;
    extracted.raw_tx = FromRustVec(value.raw_tx);
    extracted.txid = value.txid;
    return extracted;
  }

 private:
  ::rust::Box<CxxProvenTransaction> tx_;
  std::optional<uint64_t> rng_seed_for_testing_;
};

}  // namespace

ZCashTxBuildRequest::TransparentInput::TransparentInput() = default;
ZCashTxBuildRequest::TransparentInput::~TransparentInput() = default;
ZCashTxBuildRequest::TransparentInput::TransparentInput(
    const TransparentInput&) = default;
ZCashTxBuildRequest::TransparentInput&
ZCashTxBuildRequest::TransparentInput::operator=(const TransparentInput&) =
    default;

ZCashTxBuildRequest::TransparentOutput::TransparentOutput() = default;
ZCashTxBuildRequest::TransparentOutput::~TransparentOutput() = default;
ZCashTxBuildRequest::TransparentOutput::TransparentOutput(
    const TransparentOutput&) = default;
ZCashTxBuildRequest::TransparentOutput&
ZCashTxBuildRequest::TransparentOutput::operator=(const TransparentOutput&) =
    default;

ZCashTxBuildRequest::Pool::Pool() = default;
ZCashTxBuildRequest::Pool::~Pool() = default;
ZCashTxBuildRequest::Pool::Pool(const Pool&) = default;
ZCashTxBuildRequest::Pool& ZCashTxBuildRequest::Pool::operator=(const Pool&) =
    default;

ZCashTxBuildRequest::ZCashTxBuildRequest() = default;
ZCashTxBuildRequest::~ZCashTxBuildRequest() = default;
ZCashTxBuildRequest::ZCashTxBuildRequest(const ZCashTxBuildRequest&) = default;
ZCashTxBuildRequest& ZCashTxBuildRequest::operator=(
    const ZCashTxBuildRequest&) = default;

ZCashExtractedTransaction::ZCashExtractedTransaction() = default;
ZCashExtractedTransaction::~ZCashExtractedTransaction() = default;
ZCashExtractedTransaction::ZCashExtractedTransaction(
    const ZCashExtractedTransaction&) = default;
ZCashExtractedTransaction& ZCashExtractedTransaction::operator=(
    const ZCashExtractedTransaction&) = default;

std::optional<uint64_t> CalculateZip317Fee(const Zip317FeeShape& shape) {
  uint64_t fee = 0;
  if (!calculate_zip317_fee(shape.transparent_inputs, shape.transparent_outputs,
                            shape.orchard_spends, shape.orchard_outputs,
                            shape.ironwood_spends, shape.ironwood_outputs,
                            fee)) {
    return std::nullopt;
  }
  return fee;
}

// static
base::expected<std::unique_ptr<ZCashProvenTransaction>, std::string>
ZCashProvenTransaction::Create(const ZCashTxBuildRequest& request,
                               std::optional<uint64_t> rng_seed_for_testing) {
  auto cxx_request = ToCxxRequest(request);
  auto result = rng_seed_for_testing ? create_testing_proven_transaction(
                                           cxx_request, *rng_seed_for_testing)
                                     : create_proven_transaction(cxx_request);
  if (rng_seed_for_testing) {
    CHECK_IS_TEST();
  }
  if (!result->is_ok()) {
    return base::unexpected(std::string(result->error_message()));
  }
  return std::make_unique<ZCashProvenTransactionImpl>(result->unwrap(),
                                                      rng_seed_for_testing);
}

}  // namespace brave_wallet::orchard
