/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_WRAPPING_KEY_FLOW_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_WRAPPING_KEY_FLOW_BASE_H_

#include <concepts>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/strings/string_number_conversions.h"
#include "brave/components/brave_account/endpoints/keys_get.h"
#include "brave/components/brave_account/endpoints/keys_post.h"
#include "brave/components/brave_account/flows/flow_base.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "crypto/random.h"
#include "net/http/http_status_code.h"

namespace brave_account {

class WrappingKeyFlowBase : public FlowBase {
 public:
  using FlowBase::FlowBase;

 protected:
  ~WrappingKeyFlowBase();

  std::string EncryptKey(const Key& key) const;
  std::optional<Key> DecryptKey(const std::string& encrypted_key) const;

  static Key DeriveKeyEncryptionKey(std::string_view export_key);

  template <typename Flow, typename... Params, typename... Args>
    requires std::derived_from<Flow, WrappingKeyFlowBase>
  void GetOrCreateWrappingKey(const std::string& authentication_token,
                              const Key& key_encryption_key,
                              void (Flow::*handler)(Params...),
                              Args&&... args) {
    GetOrCreateWrappingKey(
        authentication_token, key_encryption_key,
        base::BindOnce(handler, base::Unretained(static_cast<Flow*>(this)),
                       std::forward<Args>(args)...));
  }

  template <typename Flow, typename... Params, typename... Args>
    requires std::derived_from<Flow, WrappingKeyFlowBase>
  void PostWrappingKey(const std::string& authentication_token,
                       const Key& key_encryption_key,
                       const Key& wrapping_key,
                       void (Flow::*handler)(Params...),
                       Args&&... args) {
    PostWrappingKey(
        authentication_token, key_encryption_key, wrapping_key,
        base::BindOnce(handler, base::Unretained(static_cast<Flow*>(this)),
                       std::forward<Args>(args)...));
  }

 private:
  template <typename Error>
  using EncryptedWrappingKeyCallback =
      base::OnceCallback<void(StringOr<Error>)>;

  template <typename Error>
  void GetOrCreateWrappingKey(const std::string& authentication_token,
                              const Key& key_encryption_key,
                              EncryptedWrappingKeyCallback<Error> callback) {
    SendFlowOwnedRequest<endpoints::KeysGet>(
        MakeKeysGetRequest(authentication_token),
        &WrappingKeyFlowBase::OnGetWrappingKey<Error>, authentication_token,
        key_encryption_key, std::move(callback));
  }

  template <typename Error>
  void PostWrappingKey(const std::string& authentication_token,
                       const Key& key_encryption_key,
                       const Key& wrapping_key,
                       EncryptedWrappingKeyCallback<Error> callback) {
    SendFlowOwnedRequest<endpoints::KeysPost>(
        MakeKeysPostRequest(authentication_token, key_encryption_key,
                            wrapping_key),
        &WrappingKeyFlowBase::OnPostWrappingKey<Error>, wrapping_key,
        std::move(callback));
  }

  static endpoint_client::WithHeaders<endpoints::KeysGet::Request>
  MakeKeysGetRequest(const std::string& authentication_token);

  static endpoint_client::WithHeaders<endpoints::KeysPost::Request>
  MakeKeysPostRequest(const std::string& authentication_token,
                      const Key& key_encryption_key,
                      const Key& wrapping_key);

  static std::optional<Key> UnwrapWrappingKey(
      const Key& key_encryption_key,
      const WrappedKey& wrapped_wrapping_key);

  template <typename Error, typename Response>
  static auto MakeKeysError(Response response) {
    if (!response.body || response.body->has_value()) {
      return internal::MakeServerError<Error>(
          response.status_code.value_or(response.net_error),
          internal::ServerErrorCodeOf<Error>::kInvalidResponse);
    }

    return internal::MakeServerError<Error>(CHECK_DEREF(response.status_code),
                                            response.body->error());
  }

  template <typename Error>
  void OnGetWrappingKey(const std::string& authentication_token,
                        const Key& key_encryption_key,
                        EncryptedWrappingKeyCallback<Error> callback,
                        endpoints::KeysGet::Response response) {
    if (response.status_code == net::HTTP_NOT_FOUND) {
      return PostWrappingKey(authentication_token, key_encryption_key,
                             crypto::RandBytesAsArray<kKeySize>(),
                             std::move(callback));
    }

    if (!response.body || !response.body->has_value()) {
      return std::move(callback).Run(MakeKeysError<Error>(std::move(response)));
    }

    WrappedKey wrapped_wrapping_key;
    if (!base::HexStringToSpan(response.body->value().key_material,
                               wrapped_wrapping_key)) {
      return std::move(callback).Run(internal::MakeServerError<Error>(
          CHECK_DEREF(response.status_code),
          internal::ServerErrorCodeOf<Error>::kInvalidResponse));
    }

    const auto wrapping_key =
        UnwrapWrappingKey(key_encryption_key, wrapped_wrapping_key);
    if (!wrapping_key) {
      return std::move(callback).Run(internal::MakeClientError<Error>(
          internal::ClientErrorCodeOf<Error>::kWrappingKeyUnwrapFailed));
    }

    std::move(callback).Run(EncryptWrappingKey<Error>(*wrapping_key));
  }

  template <typename Error>
  void OnPostWrappingKey(const Key& wrapping_key,
                         EncryptedWrappingKeyCallback<Error> callback,
                         endpoints::KeysPost::Response response) {
    if (response.status_code != net::HTTP_NO_CONTENT) {
      return std::move(callback).Run(MakeKeysError<Error>(std::move(response)));
    }

    std::move(callback).Run(EncryptWrappingKey<Error>(wrapping_key));
  }

  template <typename Error>
  StringOr<Error> EncryptWrappingKey(const Key& wrapping_key) const {
    std::string encrypted_wrapping_key = EncryptKey(wrapping_key);
    if (encrypted_wrapping_key.empty()) {
      return internal::MakeClientError<Error>(
          internal::ClientErrorCodeOf<Error>::kWrappingKeyEncryptionFailed);
    }

    return encrypted_wrapping_key;
  }
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_WRAPPING_KEY_FLOW_BASE_H_
