/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/initializing_state.h"

#include <utility>

namespace brave_account {

InitializingState::InitializingState() = default;

InitializingState::~InitializingState() = default;

void InitializingState::AddReceiver(
    mojo::PendingReceiver<mojom::Authentication> receiver) {
  pending_receivers_.push_back(std::move(receiver));
}

std::vector<mojo::PendingReceiver<mojom::Authentication>>
InitializingState::TakeReceivers() {
  return std::exchange(pending_receivers_, {});
}

}  // namespace brave_account
