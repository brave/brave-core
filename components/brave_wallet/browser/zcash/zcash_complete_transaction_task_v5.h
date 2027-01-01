// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_COMPLETE_TRANSACTION_TASK_V5_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_COMPLETE_TRANSACTION_TASK_V5_H_

#include <optional>
#include <string>

#include "brave/components/brave_wallet/browser/zcash/zcash_action_context.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_transaction.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"

namespace brave_wallet {

class KeyringService;
class ZCashWalletService;

// Completes a transparent-only v5 transaction. Shielded transactions (including
// legacy Orchard -> Ironwood / Transparent spends) use v6 via
// ZCashCompleteTransactionTaskV6.
class ZCashCompleteTransactionTaskV5 {
 public:
  using ZCashCompleteTransactionTaskV5Callback =
      base::OnceCallback<void(base::expected<ZCashTransaction, std::string>)>;
  ZCashCompleteTransactionTaskV5(base::PassKey<ZCashWalletService> pass_key,
                                 ZCashWalletService& zcash_wallet_service,
                                 ZCashActionContext context,
                                 KeyringService& keyring_service,
                                 const ZCashTransaction& transaction);
  ~ZCashCompleteTransactionTaskV5();

  void Start(ZCashCompleteTransactionTaskV5Callback callback);

 private:
  void ScheduleWorkOnTask();
  void WorkOnTask();

  void GetLightdInfo();
  void OnGetLightdInfo(
      base::expected<zcash::mojom::LightdInfoPtr, std::string> result);

  void GetLatestBlock();
  void OnGetLatestBlockHeight(
      base::expected<zcash::mojom::BlockIDPtr, std::string> result);

  void SignTransparentPart();

  raw_ref<ZCashWalletService> zcash_wallet_service_;
  ZCashActionContext context_;
  raw_ref<KeyringService> keyring_service_;
  ZCashTransaction transaction_;
  ZCashCompleteTransactionTaskV5Callback callback_;

  std::optional<std::string> error_;
  std::optional<uint32_t> consensus_branch_id_;
  std::optional<uint32_t> chain_tip_height_;

  base::WeakPtrFactory<ZCashCompleteTransactionTaskV5> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_COMPLETE_TRANSACTION_TASK_V5_H_
