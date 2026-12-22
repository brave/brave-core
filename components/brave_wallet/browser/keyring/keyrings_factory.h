/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_FACTORY_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_FACTORY_H_

#include <memory>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/brave_wallet/browser/keyring/keyrings_bundle.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"

namespace brave_wallet {

class AsyncKeyringsFactory;

// Creates enabled keyrings from a wallet seed. Sync and async keyrings are
// merged into one bundle, which is handed over once all of them are created.
class KeyringsFactory {
 public:
  using FinishCallback =
      base::OnceCallback<void(std::unique_ptr<KeyringsBundle> bundle)>;

  KeyringsFactory();
  ~KeyringsFactory();

  KeyringsFactory(const KeyringsFactory&) = delete;
  KeyringsFactory& operator=(const KeyringsFactory&) = delete;

  // `callback` runs synchronously if no async keyring is enabled and receives
  // null if any keyring failed to initialize. Returns false if creation is
  // already in progress.
  bool Create(const KeyringSeed& keyring_seed,
              base::span<const mojom::KeyringId> enabled_keyrings,
              FinishCallback callback);
  void Cancel();

  bool IsCreating() const;

 private:
  void CreateSyncKeyrings(
      const KeyringSeed& keyring_seed,
      base::span<const mojom::KeyringId> enabled_keyrings,
      base::RepeatingCallback<bool(const std::string&)> is_address_allowed,
      KeyringsBundle& bundle);
  std::vector<mojom::KeyringId> GetEnabledAsyncKeyringIds(
      base::span<const mojom::KeyringId> enabled_keyrings) const;
  void OnAsyncKeyringsCreated(std::unique_ptr<KeyringsBundle> async_bundle);
  void Finish();

  // Set only while creation is in progress.
  std::unique_ptr<KeyringsBundle> bundle_;
  FinishCallback finish_callback_;
  std::unique_ptr<AsyncKeyringsFactory> async_keyrings_factory_;

  base::WeakPtrFactory<KeyringsFactory> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_FACTORY_H_
