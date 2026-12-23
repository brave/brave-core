// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/functional/bind.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

namespace {

std::optional<std::string> UnavailableError() {
  return std::string(ZCashCoreClient::kCoreUnavailableError);
}

}  // namespace

ZCashCoreClient::ZCashCoreClient(std::unique_ptr<ZCashCoreLauncher> launcher)
    : launcher_(std::move(launcher)) {
  CHECK(launcher_);
}

ZCashCoreClient::~ZCashCoreClient() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Dropping pending replies must not call back into the dying client.
  weak_ptr_factory_.InvalidateWeakPtrs();
  Stop();
}

void ZCashCoreClient::MockCall(std::string_view input,
                               mojom::ZCashCore::MockCallCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  EnsureLaunched();
  core_->MockCall(std::string(input),
                  TrackCall(std::move(callback), std::optional<std::string>(),
                            UnavailableError()));
}

void ZCashCoreClient::PlaceholderCallForTesting(
    mojom::ZCashCore::PlaceholderCallForTestingCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  EnsureLaunched();
  core_->PlaceholderCallForTesting(TrackCall(  // IN-TEST
      std::move(callback), std::optional<std::string>(), UnavailableError()));
}

void ZCashCoreClient::EnsureLaunched() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (core_.is_bound()) {
    return;
  }

  // Mojo buffers calls until OnBound joins this pipe to the page's pipe.
  auto receiver = core_.BindNewPipeAndPassReceiver();
  core_.set_disconnect_handler(
      base::BindOnce(&ZCashCoreClient::Stop, weak_ptr_factory_.GetWeakPtr()));
  launch_timer_.Start(
      FROM_HERE, kLaunchTimeout,
      base::BindOnce(&ZCashCoreClient::Stop, weak_ptr_factory_.GetWeakPtr()));
  launcher_->Launch(base::BindOnce(&ZCashCoreClient::OnBound,
                                   weak_ptr_factory_.GetWeakPtr(),
                                   std::move(receiver)));
}

void ZCashCoreClient::OnBound(mojo::PendingReceiver<mojom::ZCashCore> receiver,
                              mojo::PendingRemote<mojom::ZCashCore> core) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Failed fusion closes the receiver and triggers the disconnect handler.
  if (core && mojo::FusePipes(std::move(receiver), std::move(core))) {
    launch_timer_.Stop();
  }
}

void ZCashCoreClient::OnCallDone() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DCHECK_GT(pending_calls_, 0u);
  --pending_calls_;
  if (pending_calls_ == 0 && core_.is_bound()) {
    Stop();
  }
}

void ZCashCoreClient::Stop() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  launch_timer_.Stop();
  launcher_->Shutdown();
  // Reset last: dropped replies can synchronously start a new launch.
  core_.reset();
}

template <typename... Args, typename... Defaults>
base::OnceCallback<void(Args...)> ZCashCoreClient::TrackCall(
    base::OnceCallback<void(Args...)> callback,
    Defaults&&... defaults) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  ++pending_calls_;
  auto tracked =
      base::BindOnce(&ZCashCoreClient::RunTrackedCall<Args...>,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback));
  return mojo::WrapCallbackWithDefaultInvokeIfNotRun(
      std::move(tracked), std::forward<Defaults>(defaults)...);
}

template <typename... Args>
void ZCashCoreClient::RunTrackedCall(base::WeakPtr<ZCashCoreClient> client,
                                     base::OnceCallback<void(Args...)> callback,
                                     Args... args) {
  if (client) {
    client->OnCallDone();
  }
  std::move(callback).Run(std::forward<Args>(args)...);
}

}  // namespace brave_wallet
