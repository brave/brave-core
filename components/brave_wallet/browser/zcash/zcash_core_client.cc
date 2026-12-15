// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/containers/to_vector.h"
#include "base/functional/bind.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "crypto/secure_util.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"

namespace brave_wallet {

namespace {

std::optional<std::string> UnavailableError() {
  return std::string(ZCashCoreClient::kCoreUnavailableError);
}

// Our copy of a secret for the core, wiped when the call has been sent or
// dropped. Copies made by mojo for the message are freed unwiped.
class SecretBytes {
 public:
  explicit SecretBytes(base::span<const uint8_t> secret)
      : bytes_(base::ToVector(secret)) {}
  SecretBytes(SecretBytes&&) = default;
  SecretBytes& operator=(SecretBytes&&) = default;
  ~SecretBytes() { crypto::SecureZeroBuffer(bytes_); }

  const std::vector<uint8_t>& bytes() const { return bytes_; }

 private:
  std::vector<uint8_t> bytes_;
};

}  // namespace

ZCashCoreClient::ZCashCoreClient(std::unique_ptr<ZCashCoreLauncher> launcher)
    : launcher_(std::move(launcher)) {
  CHECK(launcher_);
}

ZCashCoreClient::~ZCashCoreClient() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Queued tasks own wrapped reply callbacks; dropping them replies with an
  // error. Keep `this` out of those replies.
  weak_ptr_factory_.InvalidateWeakPtrs();
  queued_.clear();
  core_.reset();
  launcher_->Shutdown();
}

template <typename... Args, typename... Defaults>
base::OnceCallback<void(Args...)> ZCashCoreClient::TrackCall(
    base::OnceCallback<void(Args...)> callback,
    Defaults&&... defaults) {
  ++pending_calls_;
  idle_timer_.Stop();
  auto tracked = base::BindOnce(
      [](base::WeakPtr<ZCashCoreClient> client,
         base::OnceCallback<void(Args...)> callback, Args... args) {
        if (client) {
          client->OnCallDone();
        }
        std::move(callback).Run(std::forward<Args>(args)...);
      },
      weak_ptr_factory_.GetWeakPtr(), std::move(callback));
  return mojo::WrapCallbackWithDefaultInvokeIfNotRun(
      std::move(tracked), std::forward<Defaults>(defaults)...);
}

void ZCashCoreClient::Run(Task task) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (core_.is_bound()) {
    std::move(task).Run(core_.get());
    return;
  }
  queued_.push_back(std::move(task));
  EnsureLaunched();
}

void ZCashCoreClient::EnsureLaunched() {
  if (core_.is_bound() || launching_) {
    return;
  }
  launching_ = true;
  launch_timer_.Start(FROM_HERE, kLaunchTimeout,
                      base::BindOnce(&ZCashCoreClient::OnLaunchTimeout,
                                     weak_ptr_factory_.GetWeakPtr()));
  launcher_->Launch(base::BindOnce(&ZCashCoreClient::OnBound,
                                   weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCoreClient::OnBound(mojo::PendingRemote<mojom::ZCashCore> core) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  launching_ = false;
  launch_timer_.Stop();
  core_.Bind(std::move(core));
  core_.set_disconnect_handler(base::BindOnce(&ZCashCoreClient::OnDisconnected,
                                              weak_ptr_factory_.GetWeakPtr()));

  auto queued = std::move(queued_);
  for (auto& task : queued) {
    std::move(task).Run(core_.get());
  }
  if (pending_calls_ == 0) {
    idle_timer_.Start(FROM_HERE, kIdleTimeout,
                      base::BindOnce(&ZCashCoreClient::OnIdle,
                                     weak_ptr_factory_.GetWeakPtr()));
  }
}

void ZCashCoreClient::OnLaunchTimeout() {
  // Fail what is waiting rather than retrying a host that does not come up.
  Stop();
  queued_.clear();
}

void ZCashCoreClient::OnDisconnected() {
  // In-flight replies are dropped by mojo and answered with errors.
  core_.reset();
  launcher_->Shutdown();
  if (!queued_.empty()) {
    EnsureLaunched();
  }
}

void ZCashCoreClient::OnCallDone() {
  DCHECK_GT(pending_calls_, 0u);
  if (--pending_calls_ == 0 && core_.is_bound()) {
    idle_timer_.Start(FROM_HERE, kIdleTimeout,
                      base::BindOnce(&ZCashCoreClient::OnIdle,
                                     weak_ptr_factory_.GetWeakPtr()));
  }
}

void ZCashCoreClient::OnIdle() {
  if (pending_calls_ == 0 && queued_.empty()) {
    Stop();
  }
}

void ZCashCoreClient::Stop() {
  launching_ = false;
  launch_timer_.Stop();
  idle_timer_.Stop();
  core_.reset();
  launcher_->Shutdown();
}

void ZCashCoreClient::DeriveOrchardAccounts(
    base::span<const uint8_t> seed,
    bool testnet,
    std::vector<uint32_t> accounts,
    mojom::ZCashCore::DeriveOrchardAccountsCallback callback) {
  using Keys =
      std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>;
  if (seed.empty()) {
    std::move(callback).Run(Keys(), UnavailableError());
    return;
  }
  Run(base::BindOnce(
      [](SecretBytes seed, bool testnet, std::vector<uint32_t> accounts,
         mojom::ZCashCore::DeriveOrchardAccountsCallback callback,
         mojom::ZCashCore* core) {
        core->DeriveOrchardAccounts(seed.bytes(), testnet, std::move(accounts),
                                    std::move(callback));
      },
      SecretBytes(seed), testnet, std::move(accounts),
      TrackCall(std::move(callback), Keys(), UnavailableError())));
}

}  // namespace brave_wallet
