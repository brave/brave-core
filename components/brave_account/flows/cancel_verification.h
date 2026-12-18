/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_CANCEL_VERIFICATION_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_CANCEL_VERIFICATION_H_

#include "brave/components/brave_account/flows/flow_base.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"

namespace brave_account {

// Owns the verification cancellation of the `mojom::Authentication` surface.
// Like `ResendVerificationEmail`, and unlike the other flow helpers, this one
// is duplicated across both states, since `CancelVerification()` is valid in
// both the logged-out and logged-in states: `LoggedOutState` and
// `LoggedInState` each hold their own `CancelVerification` member and forward
// their `CancelVerification` override to `operator()()` here, which
// best-effort notifies one backend endpoint before dropping the verification
// slot:
//
//   operator()() -> /v2/verify/delete
//
// The request is deliberately unowned: it is fire-and-forget, so it is not
// parked in `in_flight_` and outlives this flow rather than being cancelled by
// `~FlowBase` (see `FlowBase::SendUnownedRequest`). That is safe because its
// response callback is a no-op that touches no state.
class CancelVerification : public FlowBase {
 public:
  using FlowBase::FlowBase;

  void operator()(mojom::VerificationIntentPtr intent);
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_CANCEL_VERIFICATION_H_
