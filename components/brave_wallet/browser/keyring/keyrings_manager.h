/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_MANAGER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_MANAGER_H_

#include <memory>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/brave_wallet/browser/keyring/keyrings_factory.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"

namespace brave_wallet {

// Owns the keyrings of a wallet session and notifies the subscriber once all of
// them are created.
class KeyringsManager {
 public:
  using FinishCallback = base::OnceCallback<void(bool success)>;

  KeyringsManager();
  ~KeyringsManager();

  KeyringsManager(const KeyringsManager&) = delete;
  KeyringsManager& operator=(const KeyringsManager&) = delete;

  // Discards the current bundle and starts creation. `callback` is the only
  // allowed subscriber and runs with the result. Returns false if creation is
  // already in progress; `callback` is not run in that case.
  bool Create(KeyringSeed keyring_seed,
              base::span<const mojom::KeyringId> enabled_keyrings,
              FinishCallback callback);

  // Cancels in-flight creation, runs the subscriber with failure if one is
  // pending, and destroys the bundle.
  void Cancel();

  bool IsCreating() const;
  bool IsFinished() const;

  // Null until creation succeeds, and after failure or Cancel().
  KeyringsBundle* bundle();
  const KeyringsBundle* bundle() const;

 private:
  void OnKeyringsCreated(std::unique_ptr<KeyringsBundle> bundle);

  bool finished_ = false;
  std::unique_ptr<KeyringsBundle> bundle_;
  FinishCallback finish_callback_;
  KeyringsFactory keyrings_factory_;

  base::WeakPtrFactory<KeyringsManager> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_MANAGER_H_
