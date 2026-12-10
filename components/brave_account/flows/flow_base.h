/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_

#include <concepts>
#include <functional>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/types/expected.h"
#include "base/types/expected_macros.h"
#include "brave/components/brave_account/brave_account_encryption.h"
#include "brave/components/brave_account/brave_account_state_prefs.h"
#include "brave/components/brave_account/endpoints/keys_get.h"
#include "brave/components/brave_account/endpoints/keys_post.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/endpoint_client/client.h"
#include "brave/components/endpoint_client/request_handle.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "crypto/random.h"
#include "mojo/public/cpp/bindings/struct_ptr.h"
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

  std::string EncryptKey(const Key& key) const;
  std::optional<Key> DecryptKey(const std::string& encrypted_key) const;

  static Key DeriveKeyEncryptionKey(std::string_view export_key);

  template <typename Error>
  using StringOr = base::expected<std::string, mojo::StructPtr<Error>>;

  std::string GetDecryptedVerificationToken(
      mojom::VerificationIntentPtr intent) const;

  template <typename Error>
  StringOr<Error> GetDecryptedVerificationToken(
      mojom::VerificationIntentPtr intent) const {
    using Code = internal::ClientErrorCodeOf<Error>;

    const auto encrypted_verification_token =
        account_state_prefs_->GetVerificationToken(std::move(intent));
    if (encrypted_verification_token.empty()) {
      return internal::MakeClientError<Error>(Code::kCalledInWrongState);
    }

    auto verification_token = Decrypt(encrypted_verification_token);
    if (verification_token.empty()) {
      return internal::MakeClientError<Error>(
          Code::kVerificationTokenDecryptionFailed);
    }

    return verification_token;
  }

  std::string GetDecryptedAuthenticationToken() const;

  template <typename Error>
  StringOr<Error> GetDecryptedAuthenticationToken() const {
    auto authentication_token = GetDecryptedAuthenticationToken();
    if (authentication_token.empty()) {
      using Code = internal::ClientErrorCodeOf<Error>;
      return internal::MakeClientError<Error>(
          Code::kAuthenticationTokenDecryptionFailed);
    }

    return authentication_token;
  }

  template <typename SuccessBody>
  static bool IsValidSuccessBody(const SuccessBody& success_body) = delete;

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
  //
  // A `handler` whose last parameter is the success body rather than the
  // response receives the success body unwrapped and validated by
  // `Flow::IsValidSuccessBody()`. Missing, erroneous and invalid bodies are
  // reported through its Mojo callback without calling `handler`.
  template <typename Endpoint,
            typename Request,
            typename Flow,
            typename... Params,
            typename... Args>
    requires std::derived_from<Flow, FlowBase>
  void SendFlowOwnedRequest(Request request,
                            void (Flow::*handler)(Params...),
                            Args&&... args) {
    auto response_handler = [&] {
      using LastParam =
          typename decltype((std::type_identity<Params>{}, ...))::type;
      using Response = typename Endpoint::Response;

      if constexpr (std::same_as<LastParam, typename Response::SuccessBody>) {
        return base::BindOnce(
            [](void (Flow::*handler)(Params...), Flow* self,
               std::decay_t<Args>... args, Response response) {
              UnwrapSuccessBody(self, handler, std::move(response),
                                std::move(args)...);
            },
            handler);
      } else {
        return handler;
      }
    }();

    auto slot = in_flight_.emplace(in_flight_.end());
    *slot = SendCallerOwnedRequest<Endpoint>(
        std::move(request),
        base::BindOnce(std::move(response_handler),
                       base::Unretained(static_cast<Flow*>(this)),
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
  template <typename Flow,
            typename... Params,
            typename Response,
            typename Result,
            typename Error,
            typename... Args>
  static void UnwrapSuccessBody(
      Flow* self,
      void (Flow::*handler)(Params...),
      Response response,
      base::OnceCallback<void(base::expected<Result, mojo::StructPtr<Error>>)>
          callback,
      Args&&... args) {
    using internal::ServerErrorCodeOf<Error>::kInvalidResponse;

    const auto fail_with = [&](const auto& error) {
      std::move(callback).Run(internal::MakeServerError<Error>(
          response.status_code.value_or(response.net_error), error));
    };

    if (!response.body) {
      return fail_with(kInvalidResponse);
    }

    ASSIGN_OR_RETURN(auto success_body, std::move(*response.body), fail_with);

    if (!Flow::IsValidSuccessBody(success_body)) {
      return fail_with(kInvalidResponse);
    }

    std::invoke(handler, self, std::move(callback), std::forward<Args>(args)...,
                std::move(success_body));
  }

  template <typename Error>
  using EncryptedWrappingKeyCallback =
      base::OnceCallback<void(StringOr<Error>)>;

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
      return PostWrappingKey<Error>(authentication_token, key_encryption_key,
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

  void RemoveRequestHandle(
      std::list<endpoint_client::RequestHandle>::iterator slot);

  const scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  const BraveAccountEncryption encryption_;
  std::list<endpoint_client::RequestHandle> in_flight_;
  base::WeakPtrFactory<FlowBase> weak_factory_{this};
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_
