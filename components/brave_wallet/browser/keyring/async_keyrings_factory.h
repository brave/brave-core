/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_ASYNC_KEYRINGS_FACTORY_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_ASYNC_KEYRINGS_FACTORY_H_

#include <memory>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"

namespace brave_wallet {

struct KeyringsBundle;
class ZCashKeyring;

// Creates keyrings whose initialization may complete asynchronously.
// Work is queued and processed one keyring at a time.
class AsyncKeyringsFactory {
 public:
  // `bundle` is null if any keyring failed to initialize.
  using CreatedKeyringsCallback =
      base::OnceCallback<void(std::unique_ptr<KeyringsBundle> bundle)>;

  AsyncKeyringsFactory();
  ~AsyncKeyringsFactory();

  AsyncKeyringsFactory(const AsyncKeyringsFactory&) = delete;
  AsyncKeyringsFactory& operator=(const AsyncKeyringsFactory&) = delete;

  void Start(
      base::span<const uint8_t> seed,
      base::RepeatingCallback<bool(const std::string&)> is_address_allowed,
      std::vector<mojom::KeyringId> keyring_ids,
      CreatedKeyringsCallback callback);

  void Cancel();
  bool IsCreating() const;

 private:
  void ProcessNext();
  void OnKeyringInitialized(bool success);
  void Finish();
  void ClearState();

  bool creating_ = false;
  std::vector<uint8_t> seed_;
  base::RepeatingCallback<bool(const std::string&)> is_address_allowed_;
  std::vector<mojom::KeyringId> pending_keyring_ids_;
  std::unique_ptr<KeyringsBundle> bundle_;
  std::unique_ptr<ZCashKeyring> current_keyring_;
  CreatedKeyringsCallback callback_;

  base::WeakPtrFactory<AsyncKeyringsFactory> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_ASYNC_KEYRINGS_FACTORY_H_
