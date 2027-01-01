/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_PERMISSIONS_CONTEXTS_BRAVE_WALLET_PERMISSION_REQUEST_H_
#define BRAVE_COMPONENTS_PERMISSIONS_CONTEXTS_BRAVE_WALLET_PERMISSION_REQUEST_H_

#include <memory>
#include <optional>
#include <vector>

#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_request_data.h"

namespace permissions {

// A prompt to connect Brave Wallet accounts to the requesting site. Accepting
// it grants the subset of `account_ids()` that the user selected. Its request
// type is `RequestType::kBraveWalletAccount`, and it asks about accounts of one
// coin.
class BraveWalletPermissionRequest : public PermissionRequest {
 public:
  BraveWalletPermissionRequest(
      std::unique_ptr<PermissionRequestData> request_data,
      std::vector<brave_wallet::mojom::AccountIdPtr> account_ids,
      PermissionDecidedCallback permission_decided_callback);
  ~BraveWalletPermissionRequest() override;

  BraveWalletPermissionRequest(const BraveWalletPermissionRequest&) = delete;
  BraveWalletPermissionRequest& operator=(const BraveWalletPermissionRequest&) =
      delete;

  // The accounts the prompt asks about.
  const std::vector<brave_wallet::mojom::AccountIdPtr>& account_ids() const {
    return account_ids_;
  }
  // The coin of the accounts the prompt asks about.
  brave_wallet::mojom::CoinType coin() const {
    return account_ids_.front()->coin;
  }
  // The accounts the user accepted. Without an explicit selection, accepting
  // the request accepts every account it asks about. That covers acceptance
  // that does not go through AcceptOrCancel(), such as auto-approval.
  const std::vector<brave_wallet::mojom::AccountIdPtr>& selected_account_ids()
      const {
    return selected_account_ids_ ? *selected_account_ids_ : account_ids_;
  }
  void SetSelectedAccountIds(
      std::vector<brave_wallet::mojom::AccountIdPtr> selected_account_ids);

  // PermissionRequest:
  // Always false. A duplicate is decided with the original's decision, so its
  // selection would be empty.
  bool IsDuplicateOf(PermissionRequest* other_request) const override;

 private:
  const std::vector<brave_wallet::mojom::AccountIdPtr> account_ids_;
  std::optional<std::vector<brave_wallet::mojom::AccountIdPtr>>
      selected_account_ids_;
};

}  // namespace permissions

#endif  // BRAVE_COMPONENTS_PERMISSIONS_CONTEXTS_BRAVE_WALLET_PERMISSION_REQUEST_H_
