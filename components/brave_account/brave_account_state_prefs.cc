/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/brave_account_state_prefs.h"

#include <optional>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/json/values_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_account/brave_account_service_constants.h"
#include "brave/components/brave_account/pref_names.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace brave_account {

namespace {

template <typename VerificationPtr>
auto MakeVerification(std::optional<int> verification_intent,
                      const std::string* verification_verified_email) {
  VerificationPtr verification;

  if (verification_intent) {
    if (const auto intent =
            static_cast<decltype(verification->intent)>(*verification_intent);
        mojom::IsKnownEnumValue(intent)) {
      verification = VerificationPtr::Struct::New(
          intent,
          verification_verified_email ? *verification_verified_email : "");
    }
  }

  return verification;
}

}  // namespace

void AccountStatePrefs::StartObserving(base::RepeatingClosure on_change) {
  pref_change_registrar_.Init(&*pref_service_);
  pref_change_registrar_.Add(prefs::kBraveAccountState, std::move(on_change));
}

void AccountStatePrefs::SetLoggedOut() {
  pref_service_->SetDict(prefs::kBraveAccountState,
                         base::DictValue().Set(prefs::keys::kKind,
                                               prefs::state_kinds::kLoggedOut));
}

void AccountStatePrefs::SetLoggedIn(
    const std::string& email,
    const std::string& encrypted_authentication_token,
    const std::string& encrypted_wrapping_key) {
  CHECK(!email.empty());
  CHECK(!encrypted_authentication_token.empty());
  CHECK(!encrypted_wrapping_key.empty());

  pref_service_->SetDict(
      prefs::kBraveAccountState,
      base::DictValue()
          .Set(prefs::keys::kKind, prefs::state_kinds::kLoggedIn)
          .Set(prefs::keys::kEmail, email)
          .Set(prefs::keys::kAuthenticationToken,
               encrypted_authentication_token)
          .Set(prefs::keys::kWrappingKey, encrypted_wrapping_key));
}

void AccountStatePrefs::AddVerification(
    const std::string& encrypted_verification_token,
    mojom::VerificationIntentPtr intent,
    const std::string& encrypted_key_encryption_key) {
  CHECK(!encrypted_verification_token.empty());
  CHECK(intent);

  const int intent_value = [&] {
    const auto account_state = GetAccountState();

    switch (intent->which()) {
      case mojom::VerificationIntent::Tag::kLoggedOutIntent:
        CHECK(account_state->is_logged_out());
        return static_cast<int>(intent->get_logged_out_intent());
      case mojom::VerificationIntent::Tag::kLoggedInIntent:
        CHECK(account_state->is_logged_in());
        return static_cast<int>(intent->get_logged_in_intent());
    }
  }();

  auto verification =
      base::DictValue()
          .Set(prefs::keys::kVerificationToken, encrypted_verification_token)
          .Set(prefs::keys::kVerificationIntent, intent_value);
  if (!encrypted_key_encryption_key.empty()) {
    verification.Set(prefs::keys::kVerificationKeyEncryptionKey,
                     encrypted_key_encryption_key);
  }

  ScopedDictPrefUpdate(&*pref_service_, prefs::kBraveAccountState)
      ->Set(prefs::keys::kVerification, std::move(verification));
}

void AccountStatePrefs::SetVerificationVerifiedEmail(
    const std::string& verification_verified_email) {
  CHECK(!verification_verified_email.empty());

  // The verification slot can be cleared concurrently from another surface,
  // e.g. by clicking the cancel button in a `brave://settings` tab while a
  // verification step is still in flight in a different tab showing the
  // `brave://account` WebUI. `ClearVerification()` is a same-alternative
  // transition, so the in-flight request and its callback survive and may still
  // arrive here after the slot is gone. Drop the write in that case rather than
  // crashing: the cancel won, so there is no slot left to record the verified
  // email on.
  if (!pref_service_->GetDict(prefs::kBraveAccountState)
           .FindDict(prefs::keys::kVerification)) {
    return;
  }

  CHECK_DEREF(ScopedDictPrefUpdate(&*pref_service_, prefs::kBraveAccountState)
                  ->FindDict(prefs::keys::kVerification))
      .Set(prefs::keys::kVerificationVerifiedEmail,
           verification_verified_email);
}

void AccountStatePrefs::SetWrappingKey(
    const std::string& encrypted_wrapping_key) {
  CHECK(!encrypted_wrapping_key.empty());
  CHECK(GetAccountState()->is_logged_in());

  ScopedDictPrefUpdate(&*pref_service_, prefs::kBraveAccountState)
      ->Set(prefs::keys::kWrappingKey, encrypted_wrapping_key);
}

void AccountStatePrefs::ClearVerification() {
  ScopedDictPrefUpdate(&*pref_service_, prefs::kBraveAccountState)
      ->Remove(prefs::keys::kVerification);
}

// Firewall against tampered prefs: enforce on the way out the same
// invariants the setters enforce on the way in, so downstream code can
// trust the returned variant matches the underlying prefs without
// re-checking pref shape.
mojom::AccountStatePtr AccountStatePrefs::GetAccountState() const {
  const auto& account_state = pref_service_->GetDict(prefs::kBraveAccountState);

  const auto* authentication_token =
      account_state.FindString(prefs::keys::kAuthenticationToken);
  const auto* email = account_state.FindString(prefs::keys::kEmail);
  const auto* kind = account_state.FindString(prefs::keys::kKind);
  const auto* verification = account_state.FindDict(prefs::keys::kVerification);
  const auto verification_intent =
      verification ? verification->FindInt(prefs::keys::kVerificationIntent)
                   : std::nullopt;
  const auto* verification_token =
      verification ? verification->FindString(prefs::keys::kVerificationToken)
                   : nullptr;
  const auto* verification_verified_email =
      verification
          ? verification->FindString(prefs::keys::kVerificationVerifiedEmail)
          : nullptr;

  CHECK((!verification && !verification_intent && !verification_token &&
         !verification_verified_email) ||
        (verification && verification_intent && verification_token &&
         !verification_token->empty() &&
         (!verification_verified_email ||
          !verification_verified_email->empty())));

  CHECK(kind);
  if (*kind == prefs::state_kinds::kLoggedIn) {
    CHECK(authentication_token && !authentication_token->empty());
    CHECK(email && !email->empty());
    auto logged_in_verification =
        MakeVerification<mojom::LoggedInVerificationPtr>(
            verification_intent, verification_verified_email);
    CHECK(!verification == !logged_in_verification);
    return mojom::AccountState::NewLoggedIn(
        mojom::LoggedInState::New(*email, std::move(logged_in_verification)));
  }

  CHECK_EQ(*kind, prefs::state_kinds::kLoggedOut);
  auto logged_out_verification =
      MakeVerification<mojom::LoggedOutVerificationPtr>(
          verification_intent, verification_verified_email);
  CHECK(!verification == !logged_out_verification);
  return mojom::AccountState::NewLoggedOut(
      mojom::LoggedOutState::New(std::move(logged_out_verification)));
}

std::string AccountStatePrefs::GetAuthenticationToken() const {
  const auto* token = pref_service_->GetDict(prefs::kBraveAccountState)
                          .FindString(prefs::keys::kAuthenticationToken);
  return token ? *token : "";
}

std::string AccountStatePrefs::GetWrappingKey() const {
  return std::string(pref_service_->GetDict(prefs::kBraveAccountState)
                         .FindStr(prefs::keys::kWrappingKey)
                         .value_or(""));
}

std::string AccountStatePrefs::GetVerificationToken(
    mojom::VerificationIntentPtr intent) const {
  CHECK(intent);

  const auto* verification = FindVerification(*intent);
  if (!verification) {
    return "";
  }

  return std::string(
      verification->FindStr(prefs::keys::kVerificationToken).value_or(""));
}

std::string AccountStatePrefs::GetVerificationKeyEncryptionKey(
    mojom::VerificationIntentPtr intent) const {
  CHECK(intent);

  const auto* verification = FindVerification(*intent);
  if (!verification) {
    return "";
  }

  return std::string(
      verification->FindStr(prefs::keys::kVerificationKeyEncryptionKey)
          .value_or(""));
}

std::string AccountStatePrefs::GetCachedServiceToken(
    const std::string& service_name) const {
  CHECK(!service_name.empty());

  const auto* service_tokens = pref_service_->GetDict(prefs::kBraveAccountState)
                                   .FindDict(prefs::keys::kServiceTokens);
  const auto* service =
      service_tokens ? service_tokens->FindDict(service_name) : nullptr;
  if (!service) {
    return "";
  }

  const auto* encrypted_service_token =
      service->FindString(prefs::keys::kServiceToken);
  const auto* last_fetched_value = service->Find(prefs::keys::kLastFetched);

  if (!encrypted_service_token || !last_fetched_value) {
    return "";
  }

  const auto last_fetched_time = base::ValueToTime(*last_fetched_value);
  if (!last_fetched_time) {
    return "";
  }

  if (base::Time::Now() - *last_fetched_time >= kServiceTokenMaxAge) {
    return "";
  }

  return *encrypted_service_token;
}

void AccountStatePrefs::UpdateEmail(const std::string& email) {
  CHECK(!email.empty());

  ScopedDictPrefUpdate(&*pref_service_, prefs::kBraveAccountState)
      ->Set(prefs::keys::kEmail, email);
}

void AccountStatePrefs::CacheServiceToken(const std::string& service_name,
                                          std::string encrypted_service_token) {
  CHECK(!service_name.empty());
  CHECK(!encrypted_service_token.empty());

  ScopedDictPrefUpdate(&*pref_service_, prefs::kBraveAccountState)
      ->EnsureDict(prefs::keys::kServiceTokens)
      ->Set(service_name, base::DictValue()
                              .Set(prefs::keys::kServiceToken,
                                   std::move(encrypted_service_token))
                              .Set(prefs::keys::kLastFetched,
                                   base::TimeToValue(base::Time::Now())));
}

const base::DictValue* AccountStatePrefs::FindVerification(
    const mojom::VerificationIntent& intent) const {
  const bool has_matching_verification = [&] {
    const auto account_state = GetAccountState();

    switch (intent.which()) {
      case mojom::VerificationIntent::Tag::kLoggedOutIntent:
        return account_state->is_logged_out() &&
               account_state->get_logged_out()->verification &&
               account_state->get_logged_out()->verification->intent ==
                   intent.get_logged_out_intent();
      case mojom::VerificationIntent::Tag::kLoggedInIntent:
        return account_state->is_logged_in() &&
               account_state->get_logged_in()->verification &&
               account_state->get_logged_in()->verification->intent ==
                   intent.get_logged_in_intent();
    }
  }();

  if (!has_matching_verification) {
    return nullptr;
  }

  return &CHECK_DEREF(pref_service_->GetDict(prefs::kBraveAccountState)
                          .FindDict(prefs::keys::kVerification));
}

}  // namespace brave_account
