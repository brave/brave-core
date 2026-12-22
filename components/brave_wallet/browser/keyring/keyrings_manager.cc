/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/keyrings_manager.h"

#include <utility>

#include "base/functional/bind.h"

namespace brave_wallet {

KeyringsManager::KeyringsManager() = default;
KeyringsManager::~KeyringsManager() = default;

bool KeyringsManager::Create(
    const KeyringSeed& keyring_seed,
    base::span<const mojom::KeyringId> enabled_keyrings) {
  if (IsCreating()) {
    return false;
  }

  Cancel();
  return keyrings_factory_.Create(
      keyring_seed, enabled_keyrings,
      base::BindOnce(&KeyringsManager::OnKeyringsCreated,
                     weak_ptr_factory_.GetWeakPtr()));
}

void KeyringsManager::Subscribe(FinishCallback callback) {
  if (IsFinished()) {
    std::move(callback).Run(!!bundle_);
    return;
  }
  finish_callbacks_.push_back(std::move(callback));
}

void KeyringsManager::Cancel() {
  weak_ptr_factory_.InvalidateWeakPtrs();
  keyrings_factory_.Cancel();
  finish_callbacks_.clear();
  finished_ = false;
  bundle_.reset();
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
  auto callbacks = std::move(finish_callbacks_);
  for (auto& callback : callbacks) {
    std::move(callback).Run(success);
  }
}

}  // namespace brave_wallet
