/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESET_PASSWORD_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESET_PASSWORD_H_

#include <string>

#include "base/types/expected.h"
#include "brave/components/brave_account/endpoints/password_finalize.h"
#include "brave/components/brave_account/endpoints/password_init.h"
#include "brave/components/brave_account/endpoints/verify_complete.h"
#include "brave/components/brave_account/endpoints/verify_init.h"
#include "brave/components/brave_account/flows/wrapping_key_flow_base.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/mojom/reset_password.mojom.h"

namespace brave_account {

// Owns the password-reset half of the logged-out `mojom::Authentication`
// surface. `LoggedOutState` holds a `ResetPassword` member and forwards the
// four mojom `ResetPasswordStep*` methods to the matching step here. The four
// steps map one-to-one onto backend endpoints:
//
//   Step1 -> /v2/verify/init
//   Step2 -> /v2/verify/complete
//   Step3 -> /v2/accounts/password/init
//   Step4 -> /v2/accounts/password/finalize
//
// Requests are sent through the inherited `FlowBase` helpers, so their
// lifetime is tied to this flow (see `FlowBase::SendFlowOwnedRequest`).
class ResetPassword : public WrappingKeyFlowBase {
 public:
  using WrappingKeyFlowBase::WrappingKeyFlowBase;

  void Step1(const std::string& email,
             mojom::Authentication::ResetPasswordStep1Callback callback);

  void Step2(const std::string& code,
             mojom::Authentication::ResetPasswordStep2Callback callback);

  void Step3(const std::string& blinded_message,
             mojom::Authentication::ResetPasswordStep3Callback callback);

  void Step4(const std::string& serialized_record,
             const std::string& email,
             const std::string& export_key,
             mojom::Authentication::ResetPasswordStep4Callback callback);

 private:
  friend class FlowBase;

  using Step1SuccessBody = endpoints::VerifyInit::Response::SuccessBody;
  using Step2SuccessBody = endpoints::VerifyComplete::Response::SuccessBody;
  using Step3SuccessBody = endpoints::PasswordInit::Response::SuccessBody;
  using Step4SuccessBody = endpoints::PasswordFinalize::Response::SuccessBody;

  static bool IsValidSuccessBody(const Step1SuccessBody& success_body);
  void OnStep1(mojom::Authentication::ResetPasswordStep1Callback callback,
               Step1SuccessBody success_body);

  static bool IsValidSuccessBody(const Step2SuccessBody& success_body);
  void OnStep2(mojom::Authentication::ResetPasswordStep2Callback callback,
               Step2SuccessBody success_body);

  static bool IsValidSuccessBody(const Step3SuccessBody& success_body);
  void OnStep3(mojom::Authentication::ResetPasswordStep3Callback callback,
               Step3SuccessBody success_body);

  static bool IsValidSuccessBody(const Step4SuccessBody& success_body);
  void OnStep4(mojom::Authentication::ResetPasswordStep4Callback callback,
               const std::string& email,
               const Key& key_encryption_key,
               Step4SuccessBody success_body);

  void OnWrappingKey(mojom::Authentication::ResetPasswordStep4Callback callback,
                     const std::string& email,
                     const std::string& encrypted_authentication_token,
                     base::expected<std::string, mojom::ResetPasswordErrorPtr>
                         encrypted_wrapping_key);
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESET_PASSWORD_H_
