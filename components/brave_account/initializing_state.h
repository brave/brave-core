/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_INITIALIZING_STATE_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_INITIALIZING_STATE_H_

#include <vector>

#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

namespace brave_account {

// Queues receivers until `FinishInitialization()` installs the encryptor.
class InitializingState {
 public:
  InitializingState();

  InitializingState(const InitializingState&) = delete;
  InitializingState& operator=(const InitializingState&) = delete;

  ~InitializingState();

  void AddReceiver(mojo::PendingReceiver<mojom::Authentication> receiver);

  std::vector<mojo::PendingReceiver<mojom::Authentication>> TakeReceivers();

 private:
  std::vector<mojo::PendingReceiver<mojom::Authentication>> pending_receivers_;
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_INITIALIZING_STATE_H_
