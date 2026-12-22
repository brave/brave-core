/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/async_keyrings_factory.h"

#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/containers/to_vector.h"
#include "base/functional/bind.h"
#include "base/notreached.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/brave_wallet/browser/keyring/keyrings_bundle.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_keyring.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "crypto/secure_util.h"

namespace brave_wallet {

namespace {

std::unique_ptr<ZCashKeyring> CreateZCashKeyring(
    mojom::KeyringId keyring_id,
    base::RepeatingCallback<bool(const std::string&)> is_address_allowed) {
  CHECK(IsZCashKeyring(keyring_id));
  return std::make_unique<ZCashKeyring>(keyring_id,
                                        std::move(is_address_allowed));
}

}  // namespace

AsyncKeyringsFactory::AsyncKeyringsFactory() = default;

AsyncKeyringsFactory::~AsyncKeyringsFactory() {
  Cancel();
}

void AsyncKeyringsFactory::Start(
    base::span<const uint8_t> seed,
    base::RepeatingCallback<bool(const std::string&)> is_address_allowed,
    std::vector<mojom::KeyringId> keyring_ids,
    CreatedKeyringsCallback callback) {
  Cancel();

  creating_ = true;
  bundle_ = std::make_unique<KeyringsBundle>();
  seed_ = base::ToVector(seed);
  is_address_allowed_ = std::move(is_address_allowed);
  pending_keyring_ids_ = std::move(keyring_ids);
  callback_ = std::move(callback);

  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&AsyncKeyringsFactory::ProcessNext,
                                weak_ptr_factory_.GetWeakPtr()));
}

void AsyncKeyringsFactory::Cancel() {
  weak_ptr_factory_.InvalidateWeakPtrs();
  ClearState();
}

bool AsyncKeyringsFactory::IsCreating() const {
  return creating_;
}

void AsyncKeyringsFactory::ProcessNext() {
  if (pending_keyring_ids_.empty()) {
    Finish();
    return;
  }

  const mojom::KeyringId keyring_id = pending_keyring_ids_.front();
  pending_keyring_ids_.erase(pending_keyring_ids_.begin());

  if (IsZCashKeyring(keyring_id)) {
    current_keyring_ = CreateZCashKeyring(keyring_id, is_address_allowed_);
    current_keyring_->Init(
        seed_, base::BindOnce(&AsyncKeyringsFactory::OnKeyringInitialized,
                              weak_ptr_factory_.GetWeakPtr()));
    return;
  }

  NOTREACHED();
}

void AsyncKeyringsFactory::OnKeyringInitialized(bool success) {
  CHECK(current_keyring_);
  if (!success) {
    bundle_.reset();
    Finish();
    return;
  }
  CHECK(bundle_);
  if (current_keyring_->keyring_id() == mojom::KeyringId::kZCashMainnet) {
    bundle_->zcash_hd_mainnet_keyring = std::move(current_keyring_);
  } else {
    CHECK_EQ(current_keyring_->keyring_id(), mojom::KeyringId::kZCashTestnet);
    bundle_->zcash_hd_testnet_keyring = std::move(current_keyring_);
  }

  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&AsyncKeyringsFactory::ProcessNext,
                                weak_ptr_factory_.GetWeakPtr()));
}

void AsyncKeyringsFactory::Finish() {
  auto callback = std::move(callback_);
  auto bundle = std::move(bundle_);
  ClearState();
  if (callback) {
    std::move(callback).Run(std::move(bundle));
  }
}

void AsyncKeyringsFactory::ClearState() {
  creating_ = false;
  crypto::SecureZeroBuffer(seed_);
  seed_.clear();
  is_address_allowed_.Reset();
  pending_keyring_ids_.clear();
  bundle_.reset();
  current_keyring_.reset();
  callback_.Reset();
}

}  // namespace brave_wallet
