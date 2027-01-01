/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESEND_VERIFICATION_EMAIL_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESEND_VERIFICATION_EMAIL_H_

#include "brave/components/brave_account/endpoints/verify_resend.h"
#include "brave/components/brave_account/flows/flow_base.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"

namespace brave_account {

// Owns the verification-email resend of the `mojom::Authentication` surface.
// Like `CancelVerification`, and unlike the other flow helpers, this one is
// duplicated across both states, since `ResendVerificationEmail()` is valid in
// both the logged-out and logged-in states: `LoggedOutState` and
// `LoggedInState` each hold their own `ResendVerificationEmail` member and
// forward their `ResendVerificationEmail` override to `operator()()` here,
// which maps onto one backend endpoint:
//
//   operator()() -> /v2/verify/resend
//
// Requests are sent through the inherited `FlowBase` helpers, so their
// lifetime is tied to this flow (see `FlowBase::SendFlowOwnedRequest`).
class ResendVerificationEmail : public FlowBase {
 public:
  using FlowBase::FlowBase;

  void operator()(
      mojom::VerificationIntentPtr intent,
      mojom::Authentication::ResendVerificationEmailCallback callback);

 private:
  void OnResponse(
      mojom::Authentication::ResendVerificationEmailCallback callback,
      endpoints::VerifyResend::Response response);
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESEND_VERIFICATION_EMAIL_H_
