/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_DELETE_ACCOUNT_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_DELETE_ACCOUNT_H_

#include "brave/components/brave_account/endpoints/accounts_delete.h"
#include "brave/components/brave_account/flows/flow_base.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"

namespace brave_account {

// Owns the account deletion of the logged-in `mojom::Authentication` surface.
// `LoggedInState` holds a `DeleteAccount` member and forwards the mojom
// `DeleteAccount` method to `operator()()` here:
//
//   operator()() -> /v2/accounts
//
// Requests are sent through the inherited `FlowBase` helpers, so their
// lifetime is tied to this flow (see `FlowBase::SendFlowOwnedRequest`).
class DeleteAccount : public FlowBase {
 public:
  using FlowBase::FlowBase;

  void operator()(mojom::Authentication::DeleteAccountCallback callback);

 private:
  void OnResponse(mojom::Authentication::DeleteAccountCallback callback,
                  endpoints::AccountsDelete::Response response);
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_DELETE_ACCOUNT_H_
