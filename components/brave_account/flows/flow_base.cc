/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/flow_base.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_view_util.h"
#include "brave/components/brave_account/brave_account_service_constants.h"
#include "brave/components/brave_account/brave_account_utils.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using internal::MakeRequest;

namespace {

std::string_view AccountsServiceName() {
  return kServiceToString.at(mojom::Service::kAccounts);
}

std::string WrappingKeyAdditionalData() {
  return base::StrCat({AccountsServiceName(), "/", kWrappingKeyName});
}

}  // namespace

FlowBase::FlowBase(
    AccountStatePrefs& account_state_prefs,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    const os_crypt_async::Encryptor& encryptor)
    : account_state_prefs_(account_state_prefs),
      url_loader_factory_(std::move(url_loader_factory)),
      encryption_(encryptor) {
  CHECK(url_loader_factory_);
}

FlowBase::~FlowBase() = default;

std::string FlowBase::Encrypt(const std::string& plain_text) const {
  return encryption_.Encrypt(plain_text);
}

std::string FlowBase::Decrypt(const std::string& base64) const {
  return encryption_.Decrypt(base64);
}

std::string FlowBase::EncryptKey(const Key& key) const {
  return Encrypt(std::string(base::as_string_view(key)));
}

std::optional<Key> FlowBase::DecryptKey(
    const std::string& encrypted_key) const {
  const std::string key = Decrypt(encrypted_key);
  const auto key_bytes = base::as_byte_span(key).to_fixed_extent<kKeySize>();
  if (!key_bytes) {
    return std::nullopt;
  }

  Key result;
  base::span(result).copy_from(*key_bytes);
  return result;
}

// static
Key FlowBase::DeriveKeyEncryptionKey(std::string_view export_key) {
  std::array<uint8_t, kExportKeySize> export_key_bytes;
  CHECK(base::HexStringToSpan(export_key, export_key_bytes));
  return DeriveKeyFromExportKey(export_key_bytes);
}

std::string FlowBase::GetDecryptedVerificationToken(
    mojom::VerificationIntentPtr intent) const {
  return Decrypt(account_state_prefs_->GetVerificationToken(std::move(intent)));
}

std::string FlowBase::GetDecryptedAuthenticationToken() const {
  const auto encrypted_authentication_token =
      account_state_prefs_->GetAuthenticationToken();
  CHECK(!encrypted_authentication_token.empty());

  return Decrypt(encrypted_authentication_token);
}

// static
WithHeaders<endpoints::KeysGet::Request> FlowBase::MakeKeysGetRequest(
    const std::string& authentication_token) {
  auto request = MakeRequest<WithHeaders<endpoints::KeysGet::Request>>();
  SetBearerToken(request, authentication_token);
  request.url_replacements.SetPath(
      base::StrCat({endpoints::KeysGet::URL().path(), "/",
                    AccountsServiceName(), "/", kWrappingKeyName}));
  return request;
}

// static
WithHeaders<endpoints::KeysPost::Request> FlowBase::MakeKeysPostRequest(
    const std::string& authentication_token,
    const Key& key_encryption_key,
    const Key& wrapping_key) {
  auto request = MakeRequest<WithHeaders<endpoints::KeysPost::Request>>();
  SetBearerToken(request, authentication_token);
  request.body.service = AccountsServiceName();
  request.body.key_name = kWrappingKeyName;
  request.body.key_material = base::HexEncodeLower(
      WrapKey(key_encryption_key, wrapping_key, WrappingKeyAdditionalData()));
  return request;
}

// static
std::optional<Key> FlowBase::UnwrapWrappingKey(
    const Key& key_encryption_key,
    const WrappedKey& wrapped_wrapping_key) {
  return UnwrapKey(key_encryption_key, wrapped_wrapping_key,
                   WrappingKeyAdditionalData());
}

void FlowBase::RemoveRequestHandle(
    std::list<endpoint_client::RequestHandle>::iterator slot) {
  in_flight_.erase(slot);
}

}  // namespace brave_account
