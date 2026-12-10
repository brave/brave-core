/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/login.h"

#include <array>
#include <cstdint>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/mojom/login.mojom.h"
#include "brave/components/brave_account/state_internal.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using internal::MakeClientError;
using internal::MakeRequest;
using internal::MakeServerError;

Login::Login(AccountStatePrefs& account_state_prefs,
             scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
             const os_crypt_async::Encryptor& encryptor)
    : FlowBase(account_state_prefs, std::move(url_loader_factory), encryptor) {}

Login::~Login() = default;

void Login::Step1(const std::string& email,
                  const std::string& serialized_ke1,
                  mojom::Authentication::LoginStep1Callback callback) {
  CHECK(!email.empty());
  CHECK(!serialized_ke1.empty());

  auto request = MakeRequest<endpoints::LoginInit::Request>();
  request.body.email = email;
  request.body.serialized_ke1 = serialized_ke1;

  SendFlowOwnedRequest<endpoints::LoginInit>(
      std::move(request),
      base::BindOnce(&Login::OnStep1, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void Login::Step2(const std::string& encrypted_login_token,
                  const std::string& client_mac,
                  const std::string& export_key,
                  mojom::Authentication::LoginStep2Callback callback) {
  CHECK(!encrypted_login_token.empty());
  CHECK(!client_mac.empty());

  std::array<uint8_t, kExportKeySize> export_key_bytes;
  CHECK(base::HexStringToSpan(export_key, export_key_bytes));

  const std::string login_token = Decrypt(encrypted_login_token);
  if (login_token.empty()) {
    return std::move(callback).Run(
        base::unexpected(MakeClientError<mojom::LoginError>(
            mojom::LoginClientErrorCode::kLoginTokenDecryptionFailed)));
  }

  auto request = MakeRequest<WithHeaders<endpoints::LoginFinalize::Request>>();
  SetBearerToken(request, login_token);
  request.body.client_mac = client_mac;

  SendFlowOwnedRequest<endpoints::LoginFinalize>(
      std::move(request),
      base::BindOnce(&Login::OnStep2, weak_factory_.GetWeakPtr(),
                     std::move(callback),
                     DeriveKeyFromExportKey(export_key_bytes)));
}

void Login::OnStep1(mojom::Authentication::LoginStep1Callback callback,
                    endpoints::LoginInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::LoginError>(
            response.status_code.value_or(response.net_error),
            mojom::LoginServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody    ]> ==>
          // expected<SuccessBody, [LoginErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::LoginError>(status_code,
                                                      std::move(error_body));
          })
          // expected<[SuccessBody        ], LoginErrorPtr> ==>
          // expected<[LoginStep1ResultPtr], LoginErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::LoginStep1ResultPtr,
                                          mojom::LoginErrorPtr> {
            if (success_body.login_token.empty() ||
                success_body.serialized_ke2.empty()) {
              return base::unexpected(MakeServerError<mojom::LoginError>(
                  status_code, mojom::LoginServerErrorCode::kInvalidResponse));
            }

            std::string encrypted_login_token =
                Encrypt(success_body.login_token);
            if (encrypted_login_token.empty()) {
              return base::unexpected(MakeClientError<mojom::LoginError>(
                  mojom::LoginClientErrorCode::kLoginTokenEncryptionFailed));
            }

            return mojom::LoginStep1Result::New(
                std::move(encrypted_login_token),
                std::move(success_body.serialized_ke2));
          });

  std::move(callback).Run(std::move(result));
}

void Login::OnStep2(mojom::Authentication::LoginStep2Callback callback,
                    const Key& key_encryption_key,
                    endpoints::LoginFinalize::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::LoginError>(
            response.status_code.value_or(response.net_error),
            mojom::LoginServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  std::string email;
  std::string authentication_token;
  std::string encrypted_authentication_token;

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody    ]> ==>
          // expected<SuccessBody, [LoginErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::LoginError>(status_code,
                                                      std::move(error_body));
          })
          // expected<[SuccessBody], LoginErrorPtr> ==>
          // expected<[void       ], LoginErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<void, mojom::LoginErrorPtr> {
            if (success_body.auth_token.empty() || success_body.email.empty()) {
              return base::unexpected(MakeServerError<mojom::LoginError>(
                  status_code, mojom::LoginServerErrorCode::kInvalidResponse));
            }

            if (encrypted_authentication_token =
                    Encrypt(success_body.auth_token);
                encrypted_authentication_token.empty()) {
              return base::unexpected(MakeClientError<mojom::LoginError>(
                  mojom::LoginClientErrorCode::
                      kAuthenticationTokenEncryptionFailed));
            }

            email = std::move(success_body.email);
            authentication_token = std::move(success_body.auth_token);

            return base::ok();
          });

  if (!result.has_value()) {
    return std::move(callback).Run(base::unexpected(std::move(result).error()));
  }

  GetOrCreateWrappingKey<mojom::LoginError>(
      authentication_token, key_encryption_key,
      base::BindOnce(&Login::OnWrappingKey, weak_factory_.GetWeakPtr(),
                     std::move(callback), std::move(email),
                     std::move(encrypted_authentication_token)));
}

void Login::OnWrappingKey(
    mojom::Authentication::LoginStep2Callback callback,
    const std::string& email,
    const std::string& encrypted_authentication_token,
    base::expected<std::string, mojom::LoginErrorPtr> encrypted_wrapping_key) {
  if (!encrypted_wrapping_key.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(encrypted_wrapping_key).error()));
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedOut ==> LoggedIn (state swap).
  std::move(callback).Run(mojom::LoginStep2Result::New());

  CHECK(!email.empty());
  CHECK(!encrypted_authentication_token.empty());
  account_state_prefs_->SetLoggedIn(email, encrypted_authentication_token,
                                    *encrypted_wrapping_key);
}

}  // namespace brave_account
