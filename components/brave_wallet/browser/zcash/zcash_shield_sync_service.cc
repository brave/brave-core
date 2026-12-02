/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/zcash/zcash_shield_sync_service.h"

#include <utility>

#include "base/check.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_scan_blocks_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_verify_chain_state_task.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet {

namespace {

int GetCode(ZCashShieldSyncService::ErrorCode error) {
  return static_cast<size_t>(error);
}

}  // namespace

struct ZCashShieldSyncService::OrchardBlockScannerProxy::CoreScan {
  OrchardTreeState tree_state;
  std::optional<OrchardTreeState> ironwood_tree_state;
  std::vector<zcash::mojom::CompactBlockPtr> blocks;
  base::OnceCallback<void(base::expected<OrchardBlockScanner::Result,
                                         OrchardBlockScanner::ErrorCode>)>
      callback;
  OrchardBlockScanner::Result result;
};

ZCashShieldSyncService::OrchardBlockScannerProxy::OrchardBlockScannerProxy(
    OrchardFullViewKey full_view_key,
    ZCashCoreClient* core_client)
    : full_view_key_(full_view_key), core_client_(core_client) {
  task_runner_ = base::ThreadPool::CreateTaskRunner(
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT});
}

ZCashShieldSyncService::OrchardBlockScannerProxy::~OrchardBlockScannerProxy() =
    default;

// static
base::expected<OrchardBlockScanner::Result, OrchardBlockScanner::ErrorCode>
ZCashShieldSyncService::OrchardBlockScannerProxy::ScanBlocksInBackground(
    OrchardFullViewKey full_view_key,
    OrchardTreeState tree_state,
    std::optional<OrchardTreeState> ironwood_tree_state,
    std::vector<zcash::mojom::CompactBlockPtr> blocks) {
  OrchardBlockScanner scanner(full_view_key);
  return scanner.ScanBlocks(
      tree_state, std::move(blocks),
      ironwood_tree_state ? &ironwood_tree_state.value() : nullptr);
}

void ZCashShieldSyncService::OrchardBlockScannerProxy::ScanBlocks(
    OrchardTreeState tree_state,
    std::optional<OrchardTreeState> ironwood_tree_state,
    std::vector<zcash::mojom::CompactBlockPtr> blocks,
    base::OnceCallback<void(base::expected<OrchardBlockScanner::Result,
                                           OrchardBlockScanner::ErrorCode>)>
        callback) {
  if (core_client_) {
    if (blocks.empty()) {
      std::move(callback).Run(
          base::unexpected(OrchardBlockScanner::ErrorCode::kInputError));
      return;
    }
    auto scan = std::make_unique<CoreScan>();
    scan->tree_state = std::move(tree_state);
    if (IsZCashIronwoodEnabled()) {
      scan->ironwood_tree_state = std::move(ironwood_tree_state);
    }
    scan->blocks = std::move(blocks);
    scan->callback = std::move(callback);
    DecodeWithCore(std::move(scan), OrchardPool::kOrchard);
    return;
  }
  task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&OrchardBlockScannerProxy::ScanBlocksInBackground,
                     full_view_key_, std::move(tree_state),
                     std::move(ironwood_tree_state), std::move(blocks)),
      std::move(callback));
}

void ZCashShieldSyncService::OrchardBlockScannerProxy::DecodeWithCore(
    std::unique_ptr<CoreScan> scan,
    OrchardPool pool) {
  const auto& tree_state = pool == OrchardPool::kIronwood
                               ? *scan->ironwood_tree_state
                               : scan->tree_state;
  auto request = OrchardBlockScanner::MakeCoreDecodeRequest(
      full_view_key_, tree_state, scan->blocks, pool);
  if (!request) {
    std::move(scan->callback)
        .Run(base::unexpected(OrchardBlockScanner::ErrorCode::kInputError));
    return;
  }
  core_client_->DecodeActions(
      std::move(request),
      base::BindOnce(&OrchardBlockScannerProxy::OnCoreDecoded,
                     weak_ptr_factory_.GetWeakPtr(), std::move(scan), pool));
}

void ZCashShieldSyncService::OrchardBlockScannerProxy::OnCoreDecoded(
    std::unique_ptr<CoreScan> scan,
    OrchardPool pool,
    mojom::ZCashCoreDecodeResultPtr result,
    const std::optional<std::string>& error) {
  if (!result) {
    LOG(ERROR) << "ZCash core decoding failed: " << error.value_or("");
    std::move(scan->callback)
        .Run(base::unexpected(OrchardBlockScanner::ErrorCode::kDecoderError));
    return;
  }
  const auto& tree_state = pool == OrchardPool::kIronwood
                               ? *scan->ironwood_tree_state
                               : scan->tree_state;
  auto pool_result = OrchardBlockScanner::PoolResultFromCore(
      *result, tree_state, scan->blocks, pool);
  if (!pool_result.has_value()) {
    std::move(scan->callback).Run(base::unexpected(pool_result.error()));
    return;
  }
  if (pool == OrchardPool::kOrchard) {
    scan->result.orchard = std::move(*pool_result);
    if (scan->ironwood_tree_state) {
      DecodeWithCore(std::move(scan), OrchardPool::kIronwood);
      return;
    }
  } else {
    scan->result.ironwood = std::move(*pool_result);
  }
  std::move(scan->callback).Run(std::move(scan->result));
}

ZCashShieldSyncService::ZCashShieldSyncService(
    ZCashWalletService& zcash_wallet_service,
    ZCashActionContext context,
    const mojom::ZCashAccountShieldBirthdayPtr& account_birthday,
    const OrchardFullViewKey& fvk,
    base::WeakPtr<Observer> observer)
    : zcash_wallet_service_(zcash_wallet_service),
      context_(std::move(context)),
      account_birthday_(account_birthday.Clone()),
      observer_(std::move(observer)) {
  block_scanner_ = std::make_unique<OrchardBlockScannerProxy>(
      fvk, zcash_wallet_service.zcash_core_client());
}

ZCashShieldSyncService::~ZCashShieldSyncService() = default;

void ZCashShieldSyncService::SetOrchardBlockScannerProxyForTesting(
    std::unique_ptr<OrchardBlockScannerProxy> block_scanner) {
  block_scanner_ = std::move(block_scanner);
}

void ZCashShieldSyncService::StartSyncing(std::optional<uint32_t> to) {
  to_ = to;
  ScheduleWorkOnTask();
  if (observer_) {
    observer_->OnSyncStart(context_.account_id);
  }
}

mojom::ZCashShieldSyncStatusPtr ZCashShieldSyncService::GetSyncStatus() {
  return current_sync_status_.Clone();
}

void ZCashShieldSyncService::ScheduleWorkOnTask() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ZCashShieldSyncService::WorkOnTask,
                                weak_ptr_factory_.GetWeakPtr()));
}

void ZCashShieldSyncService::WorkOnTask() {
  if (error_) {
    verify_chain_state_task_.reset();
    scan_blocks_task_.reset();

    if (observer_) {
      observer_->OnSyncError(
          context_.account_id,
          base::NumberToString(GetCode(error_->code)) + ": " + error_->message);
    }
    zcash_wallet_service_->OnSyncFinished(context_.account_id);
    return;
  }

  if (!account_meta_) {
    GetOrCreateAccount();
    return;
  }

  if (!chain_state_verified_) {
    VerifyChainState();
    return;
  } else {
    verify_chain_state_task_.reset();
  }

  if (!scan_blocks_task_) {
    StartBlockScanning();
    return;
  }

  if (latest_scanned_block_result_ &&
      latest_scanned_block_result_->IsFinished()) {
    scan_blocks_task_.reset();
    if (observer_) {
      observer_->OnSyncStop(context_.account_id);
    }
    zcash_wallet_service_->OnSyncFinished(context_.account_id);
  }
}

void ZCashShieldSyncService::GetOrCreateAccount() {
  if (account_birthday_->value < kNu5BlockUpdate) {
    error_ =
        Error{ErrorCode::kFailedToInitAccount, "Wrong birthday block height"};
    ScheduleWorkOnTask();
    return;
  }
  sync_state()
      .AsyncCall(&OrchardSyncState::GetAccountMeta)
      .WithArgs(context_.account_id.Clone())
      .Then(base::BindOnce(&ZCashShieldSyncService::OnGetAccountMeta,
                           weak_ptr_factory_.GetWeakPtr()));
}

void ZCashShieldSyncService::OnGetAccountMeta(
    base::expected<std::optional<OrchardStorage::AccountMeta>,
                   OrchardStorage::Error> result) {
  if (!result.has_value()) {
    error_ = Error{ErrorCode::kFailedToInitAccount, "Database error"};
    ScheduleWorkOnTask();
    return;
  }
  if (!result.value()) {
    InitAccount();
    return;
  }
  account_meta_ = **result;
  if (account_meta_->latest_scanned_block_id &&
      (account_meta_->latest_scanned_block_id.value() <
       account_meta_->account_birthday)) {
    error_ = Error{ErrorCode::kFailedToRetrieveAccount, ""};
  }
  ScheduleWorkOnTask();
}

void ZCashShieldSyncService::InitAccount() {
  sync_state()
      .AsyncCall(&OrchardSyncState::RegisterAccount)
      .WithArgs(context_.account_id.Clone(), account_birthday_->value)
      .Then(base::BindOnce(&ZCashShieldSyncService::OnAccountInit,
                           weak_ptr_factory_.GetWeakPtr()));
}

void ZCashShieldSyncService::OnAccountInit(
    base::expected<OrchardStorage::Result, OrchardStorage::Error> result) {
  if (!result.has_value()) {
    error_ = Error{ErrorCode::kFailedToInitAccount, result.error().message};
  } else if (result.value() != OrchardStorage::Result::kSuccess) {
    error_ = Error{ErrorCode::kFailedToInitAccount, "Failed to init account"};
  } else {
    OrchardStorage::AccountMeta account_meta;
    account_meta.account_birthday = account_birthday_->value;
    account_meta_ = account_meta;
  }
  ScheduleWorkOnTask();
}

void ZCashShieldSyncService::VerifyChainState() {
  CHECK(!verify_chain_state_task_.get());
  verify_chain_state_task_ = std::make_unique<ZCashVerifyChainStateTask>(
      context_, base::BindOnce(&ZCashShieldSyncService::OnChainStateVerified,
                               weak_ptr_factory_.GetWeakPtr()));
  verify_chain_state_task_->Start();
}

void ZCashShieldSyncService::OnChainStateVerified(
    base::expected<bool, ZCashShieldSyncService::Error> result) {
  if (!result.has_value()) {
    error_ = result.error();
    ScheduleWorkOnTask();
    return;
  }

  if (!result.value()) {
    error_ = Error{ErrorCode::kFailedToVerifyChainState, ""};
    ScheduleWorkOnTask();
    return;
  }

  chain_state_verified_ = true;
  ScheduleWorkOnTask();
}

void ZCashShieldSyncService::StartBlockScanning() {
  CHECK(!scan_blocks_task_);
  scan_blocks_task_ = std::make_unique<ZCashScanBlocksTask>(
      context_, *block_scanner_,
      base::BindRepeating(&ZCashShieldSyncService::OnScanRangeResult,
                          weak_ptr_factory_.GetWeakPtr()),
      to_);
  scan_blocks_task_->Start();
}

void ZCashShieldSyncService::OnScanRangeResult(
    base::expected<ScanRangeResult, ZCashShieldSyncService::Error> result) {
  if (!result.has_value()) {
    error_ = result.error();
    ScheduleWorkOnTask();
    return;
  }

  UpdateSpendableNotes(result.value());
}

base::CheckedNumeric<uint64_t> ZCashShieldSyncService::GetSpendableBalance() {
  CHECK(orchard_spendable_notes_bundle_.has_value());
  CHECK(!IsZCashIronwoodEnabled() ||
        ironwood_spendable_notes_bundle_.has_value());
  base::CheckedNumeric<uint64_t> balance = 0;
  for (const auto& note : orchard_spendable_notes_bundle_->spendable_notes) {
    balance += note.amount;
  }
  if (ironwood_spendable_notes_bundle_) {
    for (const auto& note : ironwood_spendable_notes_bundle_->spendable_notes) {
      balance += note.amount;
    }
  }
  return balance;
}

void ZCashShieldSyncService::UpdateSpendableNotes(
    const ScanRangeResult& scan_range_result) {
  if (!context_.account_internal_addr) {
    error_ = Error{ErrorCode::kFailedToRetrieveSpendableNotes,
                   "Internal address error"};
    ScheduleWorkOnTask();
    return;
  }
  sync_state()
      .AsyncCall(&OrchardSyncState::GetSpendableNotes)
      .WithArgs(OrchardPool::kOrchard, context_.account_id.Clone(),
                context_.account_internal_addr.value())
      .Then(base::BindOnce(&ZCashShieldSyncService::OnGetSpendableNotes,
                           weak_ptr_factory_.GetWeakPtr(),
                           OrchardPool::kOrchard, scan_range_result));
}

void ZCashShieldSyncService::OnGetSpendableNotes(
    OrchardPool pool,
    const ScanRangeResult& scan_range_result,
    base::expected<std::optional<OrchardSyncState::SpendableNotesBundle>,
                   OrchardStorage::Error> result) {
  if (!result.has_value()) {
    error_ = Error{ErrorCode::kFailedToRetrieveSpendableNotes,
                   result.error().message};
    ScheduleWorkOnTask();
    return;
  }

  if (!result.value().has_value()) {
    error_ = Error{ErrorCode::kFailedToRetrieveSpendableNotes,
                   "Failed to retrieve spendable bundle"};
    ScheduleWorkOnTask();
    return;
  }

  if (pool == OrchardPool::kIronwood) {
    ironwood_spendable_notes_bundle_ = std::move(result.value());
  } else {
    orchard_spendable_notes_bundle_ = std::move(result.value());
  }

  if (pool == OrchardPool::kOrchard && IsZCashIronwoodEnabled()) {
    sync_state()
        .AsyncCall(&OrchardSyncState::GetSpendableNotes)
        .WithArgs(OrchardPool::kIronwood, context_.account_id.Clone(),
                  context_.account_internal_addr.value())
        .Then(base::BindOnce(&ZCashShieldSyncService::OnGetSpendableNotes,
                             weak_ptr_factory_.GetWeakPtr(),
                             OrchardPool::kIronwood, scan_range_result));
    return;
  }

  latest_scanned_block_result_ = scan_range_result;

  uint32_t notes_found = orchard_spendable_notes_bundle_->all_notes.size();
  if (ironwood_spendable_notes_bundle_) {
    notes_found += ironwood_spendable_notes_bundle_->all_notes.size();
  }

  current_sync_status_ = mojom::ZCashShieldSyncStatus::New(
      latest_scanned_block_result_->start_block,
      latest_scanned_block_result_->end_block,
      latest_scanned_block_result_->total_ranges,
      latest_scanned_block_result_->ready_ranges, notes_found,
      GetSpendableBalance().ValueOrDie());

  if (observer_) {
    observer_->OnSyncStatusUpdate(context_.account_id,
                                  current_sync_status_.Clone());
  }

  ScheduleWorkOnTask();
}

ZCashRpc& ZCashShieldSyncService::zcash_rpc() {
  return context_.zcash_rpc.get();
}

OrchardSyncState::SequenceBound& ZCashShieldSyncService::sync_state() {
  return context_.sync_state.get();
}

}  // namespace brave_wallet
