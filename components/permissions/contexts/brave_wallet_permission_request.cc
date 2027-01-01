/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/permissions/contexts/brave_wallet_permission_request.h"

#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/functional/callback_helpers.h"
#include "components/permissions/request_type.h"

namespace permissions {

BraveWalletPermissionRequest::BraveWalletPermissionRequest(
    std::unique_ptr<PermissionRequestData> request_data,
    std::vector<brave_wallet::mojom::AccountIdPtr> account_ids,
    PermissionDecidedCallback permission_decided_callback)
    : PermissionRequest(std::move(request_data),
                        std::move(permission_decided_callback),
                        base::DoNothing(),
                        /*uses_automatic_embargo=*/false),
      account_ids_(std::move(account_ids)) {
  CHECK_EQ(request_type(), RequestType::kBraveWalletAccount);
  CHECK(!account_ids_.empty());
}

BraveWalletPermissionRequest::~BraveWalletPermissionRequest() = default;

void BraveWalletPermissionRequest::SetSelectedAccountIds(
    std::vector<brave_wallet::mojom::AccountIdPtr> selected_account_ids) {
  selected_account_ids_ = std::move(selected_account_ids);
}

bool BraveWalletPermissionRequest::IsDuplicateOf(
    PermissionRequest* /*other_request*/) const {
  return false;
}

}  // namespace permissions
