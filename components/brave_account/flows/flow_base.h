/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_

#include <concepts>
#include <list>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/brave_account_encryption.h"
#include "brave/components/brave_account/brave_account_state_prefs.h"
#include "brave/components/brave_account/endpoints/keys_get.h"
#include "brave/components/brave_account/endpoints/keys_post.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/state_internal.h"
#include "brave/components/endpoint_client/client.h"
#include "brave/components/endpoint_client/request_handle.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "crypto/random.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace os_crypt_async {
class Encryptor;
}  // namespace os_crypt_async

namespace brave_account {

// Shared plumbing for the `mojom::Authentication` flow helpers. Each flow
// (`Login`, `LogOut`, `Register`, ...) derives `FlowBase` and reaches
// `Encrypt()`/`Decrypt()`, `GetDecrypted*Token()`, `account_state_prefs_`, and
// the `Send*Request()` helpers by inheritance.
//
// Request lifetime: flow-owned requests are parked in `in_flight_` and
// cancelled by `~FlowBase`. A flow is a member of its owning state, so the
// chain is: `BraveAccountService::EnsureState()` replaces a state -> the old
// state is destroyed -> its flows are destroyed -> their pending requests are
// cancelled.
//
// Cancelling is synchronous, so a cancelled request's callback never runs, and
// response handlers can be bound with `base::Unretained(this)`.
// `SendFlowOwnedRequest()` binds the slot-erase through `weak_factory_` here,
// since a response handler's pref write can destroy this flow before the
// `.Then()` continuation runs.
//
// Rules for flow implementers:
//
//   - State-mutating pref writes must be the *last* thing a method does -
//     this applies to every method that writes, including each `On*` response
//     handler. A pref write re-enters
//     `BraveAccountService::OnAccountStateChanged()` synchronously; if it
//     changes which `mojom::AccountState` alternative is active,
//     `BraveAccountService::EnsureState()` migrates the receivers via
//     `StateBase::TakeReceivers()` and destroys the outgoing state - and with
//     it this flow.
//   - Callback-bearing methods must invoke `callback` *before* the pref write;
//     otherwise the response sender held by `callback` becomes invalid when
//     receivers unbind (see `mojo::Receiver::Unbind()` in receiver.h). The
//     rule applies uniformly even for same-alternative writes - the
//     `Authentication` response and `AuthenticationObserver` notifications are
//     on separate pipes, so their relative arrival order at the renderer was
//     never guaranteed in the first place.
class FlowBase {
 public:
  FlowBase(AccountStatePrefs& account_state_prefs,
           scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
           const os_crypt_async::Encryptor& encryptor);

  FlowBase(const FlowBase&) = delete;
  FlowBase& operator=(const FlowBase&) = delete;

 protected:
  ~FlowBase();

  std::string Encrypt(const std::string& plain_text) const;
  std::string Decrypt(const std::string& base64) const;

  template <typename Error = void>
  auto GetDecryptedVerificationToken(
      mojom::VerificationIntentPtr intent) const {
    if constexpr (std::is_void_v<Error>) {
      return Decrypt(
          account_state_prefs_->GetVerificationToken(std::move(intent)));
    } else {
      using Expected =
          base::expected<std::string, decltype(Error::NewClientError(nullptr))>;

      const auto encrypted_verification_token =
          account_state_prefs_->GetVerificationToken(std::move(intent));
      if (encrypted_verification_token.empty()) {
        return Expected(internal::MakeCalledInWrongStateError<Error>());
      }

      auto verification_token = Decrypt(encrypted_verification_token);
      if (verification_token.empty()) {
        return Expected(
            internal::MakeVerificationTokenDecryptionFailedError<Error>());
      }

      return Expected(std::move(verification_token));
    }
  }

  template <typename Error = void>
  auto GetDecryptedAuthenticationToken() const {
    const auto encrypted_authentication_token =
        account_state_prefs_->GetAuthenticationToken();
    CHECK(!encrypted_authentication_token.empty());

    auto authentication_token = Decrypt(encrypted_authentication_token);
    if constexpr (std::is_void_v<Error>) {
      return authentication_token;
    } else {
      using Expected =
          base::expected<std::string, decltype(Error::NewClientError(nullptr))>;

      if (authentication_token.empty()) {
        return Expected(
            internal::MakeAuthenticationTokenDecryptionFailedError<Error>());
      }

      return Expected(std::move(authentication_token));
    }
  }

  template <typename Error, typename Flow, typename... Params, typename... Args>
    requires std::derived_from<Flow, FlowBase>
  void GetOrCreateWrappingKey(const std::string& authentication_token,
                              const Key& key_encryption_key,
                              void (Flow::*handler)(Params...),
                              Args&&... args) {
    GetOrCreateWrappingKey<Error>(
        authentication_token, key_encryption_key,
        base::BindOnce(handler, base::Unretained(static_cast<Flow*>(this)),
                       std::forward<Args>(args)...));
  }

  template <typename Error, typename Flow, typename... Params, typename... Args>
    requires std::derived_from<Flow, FlowBase>
  void PostWrappingKey(const std::string& authentication_token,
                       const Key& key_encryption_key,
                       const Key& wrapping_key,
                       void (Flow::*handler)(Params...),
                       Args&&... args) {
    PostWrappingKey<Error>(
        authentication_token, key_encryption_key, wrapping_key,
        base::BindOnce(handler, base::Unretained(static_cast<Flow*>(this)),
                       std::forward<Args>(args)...));
  }

  // Caller-owned: the returned handle cancels the request when destroyed.
  // Use when the request's lifetime is tied to something other than
  // `~FlowBase` (e.g. replaced by the next scheduled attempt).
  template <typename Endpoint, typename Request, typename Response>
  [[nodiscard]] endpoint_client::RequestHandle SendCallerOwnedRequest(
      Request request,
      base::OnceCallback<void(Response)> callback) {
    return endpoint_client::Client<Endpoint>::template Send<
        endpoint_client::RequestCancelability::kCancelable>(
        *url_loader_factory_, std::move(request), std::move(callback));
  }

  // Flow-owned: the handle is parked in `in_flight_` and cancelled by
  // `~FlowBase`, so `handler` is bound with `base::Unretained<>()`. The
  // default for response-driven flows.
  template <typename Endpoint,
            typename Request,
            typename Flow,
            typename... Params,
            typename... Args>
    requires std::derived_from<Flow, FlowBase>
  void SendFlowOwnedRequest(Request request,
                            void (Flow::*handler)(Params...),
                            Args&&... args) {
    auto slot = in_flight_.emplace(in_flight_.end());
    *slot = SendCallerOwnedRequest<Endpoint>(
        std::move(request),
        base::BindOnce(handler, base::Unretained(static_cast<Flow*>(this)),
                       std::forward<Args>(args)...)
            .Then(base::BindOnce(&FlowBase::RemoveRequestHandle,
                                 weak_factory_.GetWeakPtr(), slot)));
  }

  // Unowned: fire-and-forget, no callback, not cancelable. Use only for
  // best-effort notifications whose response is intentionally ignored.
  template <typename Endpoint, typename Request>
  void SendUnownedRequest(Request request) {
    endpoint_client::Client<Endpoint>::Send(
        *url_loader_factory_, std::move(request),
        base::BindOnce([](typename Endpoint::Response) {}));
  }

  const raw_ref<AccountStatePrefs> account_state_prefs_;

 private:
  template <typename Error>
  using EncryptedWrappingKeyCallback = base::OnceCallback<void(
      base::expected<std::string, decltype(Error::NewClientError(nullptr))>)>;

  template <typename Error>
  void GetOrCreateWrappingKey(const std::string& authentication_token,
                              const Key& key_encryption_key,
                              EncryptedWrappingKeyCallback<Error> callback) {
    SendFlowOwnedRequest<endpoints::KeysGet>(
        MakeKeysGetRequest(authentication_token),
        &FlowBase::OnGetWrappingKey<Error>, authentication_token,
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
        &FlowBase::OnPostWrappingKey<Error>, wrapping_key, std::move(callback));
  }

  static endpoint_client::WithHeaders<endpoints::KeysGet::Request>
  MakeKeysGetRequest(const std::string& authentication_token);

  static endpoint_client::WithHeaders<endpoints::KeysPost::Request>
  MakeKeysPostRequest(const std::string& authentication_token,
                      const Key& key_encryption_key,
                      const Key& wrapping_key);

  static std::optional<Key> UnwrapWrappingKey(
      const Key& key_encryption_key,
      const std::vector<uint8_t>& wrapped_wrapping_key);

  template <typename Error, typename Response>
  static auto MakeKeysError(Response response) {
    if (!response.body || response.body->has_value()) {
      return internal::MakeServerError<Error>(
          response.status_code.value_or(response.net_error),
          internal::ServerErrorCodeOf<Error>::kInvalidResponse);
    }

    return internal::MakeServerError<Error>(CHECK_DEREF(response.status_code),
                                            std::move(response.body->error()));
  }

  template <typename Error>
  void OnGetWrappingKey(const std::string& authentication_token,
                        const Key& key_encryption_key,
                        EncryptedWrappingKeyCallback<Error> callback,
                        endpoints::KeysGet::Response response) {
    if (response.status_code == net::HTTP_NOT_FOUND) {
      return PostWrappingKey<Error>(authentication_token, key_encryption_key,
                                    crypto::RandBytesAsArray<kKeySize>(),
                                    std::move(callback));
    }

    if (!response.body || !response.body->has_value()) {
      return std::move(callback).Run(
          base::unexpected(MakeKeysError<Error>(std::move(response))));
    }

    std::vector<uint8_t> wrapped_wrapping_key;
    if (!base::HexStringToBytes(response.body->value().key_material,
                                &wrapped_wrapping_key)) {
      return std::move(callback).Run(
          base::unexpected(internal::MakeServerError<Error>(
              CHECK_DEREF(response.status_code),
              internal::ServerErrorCodeOf<Error>::kInvalidResponse)));
    }

    const auto wrapping_key =
        UnwrapWrappingKey(key_encryption_key, wrapped_wrapping_key);
    if (!wrapping_key) {
      return std::move(callback).Run(
          base::unexpected(internal::MakeClientError<Error>(
              internal::ClientErrorCodeOf<Error>::kWrappingKeyUnwrapFailed)));
    }

    std::move(callback).Run(EncryptWrappingKey<Error>(*wrapping_key));
  }

  template <typename Error>
  void OnPostWrappingKey(const Key& wrapping_key,
                         EncryptedWrappingKeyCallback<Error> callback,
                         endpoints::KeysPost::Response response) {
    if (response.status_code != net::HTTP_NO_CONTENT) {
      return std::move(callback).Run(
          base::unexpected(MakeKeysError<Error>(std::move(response))));
    }

    std::move(callback).Run(EncryptWrappingKey<Error>(wrapping_key));
  }

  template <typename Error>
  base::expected<std::string, decltype(Error::NewClientError(nullptr))>
  EncryptWrappingKey(const Key& wrapping_key) const {
    std::string encrypted_wrapping_key =
        Encrypt(std::string(wrapping_key.begin(), wrapping_key.end()));
    if (encrypted_wrapping_key.empty()) {
      return base::unexpected(internal::MakeClientError<Error>(
          internal::ClientErrorCodeOf<Error>::kWrappingKeyEncryptionFailed));
    }

    return encrypted_wrapping_key;
  }

  void RemoveRequestHandle(
      std::list<endpoint_client::RequestHandle>::iterator slot);

  const scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  const BraveAccountEncryption encryption_;
  std::list<endpoint_client::RequestHandle> in_flight_;
  base::WeakPtrFactory<FlowBase> weak_factory_{this};
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_
