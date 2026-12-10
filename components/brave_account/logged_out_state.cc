/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/logged_out_state.h"

#include <utility>

#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

LoggedOutState::LoggedOutState(
    AccountStatePrefs& account_state_prefs,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    const os_crypt_async::Encryptor& encryptor,
    AddObserverCallback add_observer)
    : StateBase(std::move(add_observer)),
      cancel_verification_(account_state_prefs, url_loader_factory, encryptor),
      login_(account_state_prefs, url_loader_factory, encryptor),
      register_(account_state_prefs, url_loader_factory, encryptor),
      resend_verification_email_(account_state_prefs,
                                 url_loader_factory,
                                 encryptor),
      reset_password_(account_state_prefs,
                      std::move(url_loader_factory),
                      encryptor) {}

LoggedOutState::~LoggedOutState() = default;

void LoggedOutState::CancelVerification(mojom::VerificationIntentPtr intent) {
  cancel_verification_(std::move(intent));
}

void LoggedOutState::LoginStep1(const std::string& email,
                                const std::string& serialized_ke1,
                                LoginStep1Callback callback) {
  login_.Step1(email, serialized_ke1, std::move(callback));
}

void LoggedOutState::LoginStep2(const std::string& encrypted_login_token,
                                const std::string& client_mac,
                                const std::string& export_key,
                                LoginStep2Callback callback) {
  login_.Step2(encrypted_login_token, client_mac, export_key,
               std::move(callback));
}

void LoggedOutState::RegisterStep1(const std::string& email,
                                   const std::string& blinded_message,
                                   RegisterStep1Callback callback) {
  register_.Step1(email, blinded_message, std::move(callback));
}

void LoggedOutState::RegisterStep2(
    const std::string& encrypted_verification_token,
    const std::string& serialized_record,
    const std::string& export_key,
    RegisterStep2Callback callback) {
  register_.Step2(encrypted_verification_token, serialized_record, export_key,
                  std::move(callback));
}

void LoggedOutState::RegisterStep3(const std::string& code,
                                   RegisterStep3Callback callback) {
  register_.Step3(code, std::move(callback));
}

void LoggedOutState::ResendVerificationEmail(
    mojom::VerificationIntentPtr intent,
    ResendVerificationEmailCallback callback) {
  resend_verification_email_(std::move(intent), std::move(callback));
}

void LoggedOutState::ResetPasswordStep1(const std::string& email,
                                        ResetPasswordStep1Callback callback) {
  reset_password_.Step1(email, std::move(callback));
}

void LoggedOutState::ResetPasswordStep2(const std::string& code,
                                        ResetPasswordStep2Callback callback) {
  reset_password_.Step2(code, std::move(callback));
}

void LoggedOutState::ResetPasswordStep3(const std::string& blinded_message,
                                        ResetPasswordStep3Callback callback) {
  reset_password_.Step3(blinded_message, std::move(callback));
}

void LoggedOutState::ResetPasswordStep4(const std::string& serialized_record,
                                        const std::string& email,
                                        const std::string& export_key,
                                        ResetPasswordStep4Callback callback) {
  reset_password_.Step4(serialized_record, email, export_key,
                        std::move(callback));
}

}  // namespace brave_account
