/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_LOGIN_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_LOGIN_H_

#include <string>

#include "base/types/expected.h"
#include "brave/components/brave_account/endpoints/login_finalize.h"
#include "brave/components/brave_account/endpoints/login_init.h"
#include "brave/components/brave_account/flows/wrapping_key_flow_base.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/mojom/login.mojom.h"

namespace brave_account {

// Owns the login half of the logged-out `mojom::Authentication` surface.
// `LoggedOutState` holds a `Login` member and forwards the two mojom
// `LoginStep*` methods to the matching step here. The two steps map
// one-to-one onto backend endpoints:
//
//   Step1 -> /v2/auth/login/init
//   Step2 -> /v2/auth/login/finalize
//
// Requests are sent through the inherited `FlowBase` helpers, so their
// lifetime is tied to this flow (see `FlowBase::SendFlowOwnedRequest`).
class Login : public WrappingKeyFlowBase {
 public:
  using WrappingKeyFlowBase::WrappingKeyFlowBase;

  void Step1(const std::string& email,
             const std::string& serialized_ke1,
             mojom::Authentication::LoginStep1Callback callback);

  void Step2(const std::string& encrypted_login_token,
             const std::string& client_mac,
             const std::string& export_key,
             mojom::Authentication::LoginStep2Callback callback);

 private:
  friend class FlowBase;

  using Step1SuccessBody = endpoints::LoginInit::Response::SuccessBody;
  using Step2SuccessBody = endpoints::LoginFinalize::Response::SuccessBody;

  static bool IsValidSuccessBody(const Step1SuccessBody& success_body);
  void OnStep1(mojom::Authentication::LoginStep1Callback callback,
               Step1SuccessBody success_body);

  static bool IsValidSuccessBody(const Step2SuccessBody& success_body);
  void OnStep2(mojom::Authentication::LoginStep2Callback callback,
               const Key& key_encryption_key,
               Step2SuccessBody success_body);

  void OnWrappingKey(
      mojom::Authentication::LoginStep2Callback callback,
      const std::string& email,
      const std::string& encrypted_authentication_token,
      base::expected<std::string, mojom::LoginErrorPtr> encrypted_wrapping_key);
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_LOGIN_H_
