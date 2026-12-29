/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/keyrings_manager.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"

namespace brave_wallet {

KeyringsManager::KeyringsManager() = default;

KeyringsManager::~KeyringsManager() {
  Cancel();
}

bool KeyringsManager::Create(
    KeyringSeed keyring_seed,
    base::span<const mojom::KeyringId> enabled_keyrings,
    FinishCallback callback) {
  if (IsCreating()) {
    return false;
  }

  Cancel();
  finish_callback_ = std::move(callback);
  // Only fails while creating, which is rejected above.
  CHECK(keyrings_factory_.Create(
      std::move(keyring_seed), enabled_keyrings,
      base::BindOnce(&KeyringsManager::OnKeyringsCreated,
                     weak_ptr_factory_.GetWeakPtr())));
  return true;
}

void KeyringsManager::Cancel() {
  auto callback = std::move(finish_callback_);
  weak_ptr_factory_.InvalidateWeakPtrs();
  keyrings_factory_.Cancel();
  finished_ = false;
  bundle_.reset();
  if (callback) {
    std::move(callback).Run(false);
  }
}

bool KeyringsManager::IsCreating() const {
  return keyrings_factory_.IsCreating();
}

bool KeyringsManager::IsFinished() const {
  return finished_;
}

KeyringsBundle* KeyringsManager::bundle() {
  return bundle_.get();
}

const KeyringsBundle* KeyringsManager::bundle() const {
  return bundle_.get();
}

void KeyringsManager::OnKeyringsCreated(
    std::unique_ptr<KeyringsBundle> bundle) {
  finished_ = true;
  bundle_ = std::move(bundle);
  const bool success = !!bundle_;
  // A callback may destroy `this`.
  if (finish_callback_) {
    std::move(finish_callback_).Run(success);
  }
}

}  // namespace brave_wallet
