/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_LOG_OUT_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_LOG_OUT_H_

#include "brave/components/brave_account/flows/flow_base.h"

namespace brave_account {

// Owns the log-out of the logged-in `mojom::Authentication` surface.
// `LoggedInState` holds a `LogOut` member and forwards the single mojom
// `LogOut` method to `operator()()` here, which best-effort notifies one
// backend endpoint before swapping the state to logged-out:
//
//   operator()() -> /v2/auth/logout
//
// The request is deliberately unowned: it is fire-and-forget, so it is not
// parked in `in_flight_` and outlives this flow rather than being cancelled by
// `~FlowBase` (see `FlowBase::SendUnownedRequest`). That is safe because its
// response callback is a no-op that touches no state.
class LogOut : public FlowBase {
 public:
  using FlowBase::FlowBase;

  void operator()();
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_LOG_OUT_H_
