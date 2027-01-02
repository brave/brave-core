/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_

#include <concepts>
#include <functional>
#include <list>
#include <string>
#include <type_traits>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "base/types/expected_macros.h"
#include "brave/components/brave_account/brave_account_encryption.h"
#include "brave/components/brave_account/brave_account_state_prefs.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/endpoint_client/client.h"
#include "brave/components/endpoint_client/request_handle.h"
#include "mojo/public/cpp/bindings/struct_ptr.h"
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
  // If `handler` takes the endpoint's success body as its last parameter,
  // its first parameter must match the Mojo callback passed first in `args`.
  //
  // The success body is unwrapped and validated by
  // `Flow::IsValidSuccessBody()`, which `Flow` must overload for each success
  // body type it handles. Missing, erroneous or invalid bodies are reported
  // through the Mojo callback without invoking `handler`.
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
            typename Callback,
            typename... Params,
            typename Response,
            typename Result,
            typename Error,
            typename... Args>
  static void UnwrapSuccessBody(
      Flow* self,
      void (Flow::*handler)(Callback, Params...),
      Response response,
      base::OnceCallback<void(base::expected<Result, mojo::StructPtr<Error>>)>
          callback,
      Args&&... args)
    requires std::same_as<Callback, decltype(callback)>
  {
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

  void RemoveRequestHandle(
      std::list<endpoint_client::RequestHandle>::iterator slot);

  const scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  const BraveAccountEncryption encryption_;
  std::list<endpoint_client::RequestHandle> in_flight_;
  base::WeakPtrFactory<FlowBase> weak_factory_{this};
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_FLOWS_FLOW_BASE_H_
