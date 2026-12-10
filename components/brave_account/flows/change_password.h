/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_CHANGE_PASSWORD_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_CHANGE_PASSWORD_H_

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
#include "brave/components/brave_account/mojom/change_password.mojom.h"

namespace network {
class SharedURLLoaderFactory;
}  // namespace network

namespace os_crypt_async {
class Encryptor;
}  // namespace os_crypt_async

namespace brave_account {

// Owns the password-change half of the logged-in `mojom::Authentication`
// surface. `LoggedInState` holds a `ChangePassword` member and forwards the
// four mojom `ChangePasswordStep*` methods to the matching step here. The four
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
class ChangePassword : public FlowBase {
 public:
  ChangePassword(
      AccountStatePrefs& account_state_prefs,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      const os_crypt_async::Encryptor& encryptor);

  ChangePassword(const ChangePassword&) = delete;
  ChangePassword& operator=(const ChangePassword&) = delete;

  ~ChangePassword();

  void Step1(const std::string& email,
             mojom::Authentication::ChangePasswordStep1Callback callback);

  void Step2(const std::string& code,
             mojom::Authentication::ChangePasswordStep2Callback callback);

  void Step3(const std::string& blinded_message,
             mojom::Authentication::ChangePasswordStep3Callback callback);

  void Step4(const std::string& serialized_record,
             const std::string& export_key,
             mojom::Authentication::ChangePasswordStep4Callback callback);

 private:
  void OnStep1(mojom::Authentication::ChangePasswordStep1Callback callback,
               endpoints::VerifyInit::Response response);

  void OnStep2(mojom::Authentication::ChangePasswordStep2Callback callback,
               endpoints::VerifyComplete::Response response);

  void OnStep3(mojom::Authentication::ChangePasswordStep3Callback callback,
               endpoints::PasswordInit::Response response);

  void OnStep4(mojom::Authentication::ChangePasswordStep4Callback callback,
               const std::string& authentication_token,
               const Key& key_encryption_key,
               const Key& wrapping_key,
               endpoints::PasswordFinalize::Response response);

  void OnWrappingKey(
      mojom::Authentication::ChangePasswordStep4Callback callback,
      base::expected<std::string, mojom::ChangePasswordErrorPtr>
          encrypted_wrapping_key);

  base::WeakPtrFactory<ChangePassword> weak_factory_{this};
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_CHANGE_PASSWORD_H_
