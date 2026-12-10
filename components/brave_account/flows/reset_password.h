/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESET_PASSWORD_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESET_PASSWORD_H_

#include <string>

#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/brave_account_state_prefs.h"
#include "brave/components/brave_account/endpoints/password_finalize.h"
#include "brave/components/brave_account/endpoints/password_init.h"
#include "brave/components/brave_account/endpoints/verify_complete.h"
#include "brave/components/brave_account/endpoints/verify_init.h"
#include "brave/components/brave_account/flows/flow_base.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/mojom/reset_password.mojom.h"

namespace network {
class SharedURLLoaderFactory;
}  // namespace network

namespace os_crypt_async {
class Encryptor;
}  // namespace os_crypt_async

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
//            /v2/keys (POST)
//
// Requests are sent through the inherited `FlowBase` helpers, so their
// lifetime is tied to this flow (see `FlowBase::SendFlowOwnedRequest`).
class ResetPassword : public FlowBase {
 public:
  ResetPassword(
      AccountStatePrefs& account_state_prefs,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      const os_crypt_async::Encryptor& encryptor);

  ResetPassword(const ResetPassword&) = delete;
  ResetPassword& operator=(const ResetPassword&) = delete;

  ~ResetPassword();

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
  void OnStep1(mojom::Authentication::ResetPasswordStep1Callback callback,
               endpoints::VerifyInit::Response response);

  void OnStep2(mojom::Authentication::ResetPasswordStep2Callback callback,
               endpoints::VerifyComplete::Response response);

  void OnStep3(mojom::Authentication::ResetPasswordStep3Callback callback,
               endpoints::PasswordInit::Response response);

  void OnStep4(mojom::Authentication::ResetPasswordStep4Callback callback,
               const std::string& email,
               const Key& key_encryption_key,
               endpoints::PasswordFinalize::Response response);

  void OnWrappingKey(mojom::Authentication::ResetPasswordStep4Callback callback,
                     const std::string& email,
                     const std::string& encrypted_authentication_token,
                     base::expected<std::string, mojom::ResetPasswordErrorPtr>
                         encrypted_wrapping_key);

  base::WeakPtrFactory<ResetPassword> weak_factory_{this};
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_RESET_PASSWORD_H_
