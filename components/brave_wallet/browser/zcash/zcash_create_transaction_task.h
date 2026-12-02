// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CREATE_TRANSACTION_TASK_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CREATE_TRANSACTION_TASK_H_

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proposal.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_action_context.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_transaction.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"

namespace brave_wallet {

// Creates an unsigned ZCashTransaction spending from a single pool. Inputs,
// fee and change are chosen by zcash_client_backend (see zcash_wallet_core
// propose); this task only gathers the wallet state.
class ZCashCreateTransactionTask {
 public:
  using Callback = ZCashWalletService::CreateTransactionCallback;
  using SourcePool = orchard::ZCashProposalPool;
  // Transparent address or raw Orchard receiver.
  using Recipient = std::variant<std::string, OrchardAddrRawPart>;

  ZCashCreateTransactionTask(ZCashWalletService& zcash_wallet_service,
                             ZCashActionContext context,
                             SourcePool source_pool,
                             const std::string& address_to,
                             Recipient recipient,
                             uint64_t amount,
                             std::optional<OrchardMemo> memo);
  ~ZCashCreateTransactionTask();

  void Start(Callback callback);

 private:
  void ScheduleWorkOnTask();
  void WorkOnTask();
  void SetError(std::string error);

  void OnGetChainHeight(
      base::expected<zcash::mojom::BlockIDPtr, std::string> result);
  void OnGetChangeAddress(
      base::expected<mojom::ZCashAddressPtr, std::string> result);
  void OnGetUtxos(
      base::expected<ZCashWalletService::UtxoMap, std::string> result);
  void OnGetSpendableNotes(
      base::expected<std::optional<OrchardSyncState::SpendableNotesBundle>,
                     OrchardStorage::Error> result);

  std::optional<orchard::ZCashProposeRequest> BuildProposeRequest();
  void OnCoreProposal(mojom::ZCashCoreProposalPtr proposal,
                      const std::optional<std::string>& error);
  void OnProposal(base::expected<orchard::ZCashProposal, std::string> proposal);
  std::optional<ZCashTransaction> TransactionFromProposal(
      const orchard::ZCashProposal& proposal);
  bool IsTestnet() const;

  raw_ref<ZCashWalletService> zcash_wallet_service_;
  ZCashActionContext context_;
  SourcePool source_pool_;
  std::string address_to_;
  Recipient recipient_;
  uint64_t amount_;
  std::optional<OrchardMemo> memo_;
  Callback callback_;

  std::optional<std::string> error_;
  // A proposal from the wasm core is pending.
  bool proposing_ = false;
  std::optional<uint32_t> chain_height_;
  std::optional<mojom::ZCashAddressPtr> change_address_;
  // Flattened (address, utxo) pairs in a stable order.
  std::optional<std::vector<std::pair<std::string, zcash::mojom::ZCashUtxoPtr>>>
      utxos_;
  std::optional<OrchardSyncState::SpendableNotesBundle> spendable_notes_;

  base::WeakPtrFactory<ZCashCreateTransactionTask> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_CREATE_TRANSACTION_TASK_H_
