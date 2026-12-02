// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"

#include <optional>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"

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
  // Queued tasks own wrapped reply callbacks; dropping them replies with an
  // error. Keep `this` out of those replies.
  weak_ptr_factory_.InvalidateWeakPtrs();
  queued_.clear();
  core_.reset();
  launcher_->Shutdown();
}

void ZCashCoreClient::SetShardStoreBinder(ShardStoreBinder binder) {
  shard_store_binder_ = std::move(binder);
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

void ZCashCoreClient::OnBound(
    mojo::PendingRemote<mojom::ZCashCore> core,
    mojo::PendingReceiver<mojom::ZCashShardStore> shard_store) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  launching_ = false;
  launch_timer_.Stop();
  core_.Bind(std::move(core));
  core_.set_disconnect_handler(base::BindOnce(&ZCashCoreClient::OnDisconnected,
                                              weak_ptr_factory_.GetWeakPtr()));
  if (shard_store_binder_) {
    shard_store_binder_.Run(std::move(shard_store));
  }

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

void ZCashCoreClient::Warmup() {
  Run(base::BindOnce(
      [](base::OnceClosure done, mojom::ZCashCore* core) {
        core->Warmup(std::move(done));
      },
      TrackCall(base::OnceClosure(base::DoNothing()))));
}

void ZCashCoreClient::CalculateFee(
    mojom::ZCashCoreFeeShapePtr shape,
    mojom::ZCashCore::CalculateFeeCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreFeeShapePtr shape,
         mojom::ZCashCore::CalculateFeeCallback callback,
         mojom::ZCashCore* core) {
        core->CalculateFee(std::move(shape), std::move(callback));
      },
      std::move(shape),
      TrackCall(std::move(callback), std::optional<uint64_t>(),
                UnavailableError())));
}

void ZCashCoreClient::Propose(mojom::ZCashCoreProposeRequestPtr request,
                              mojom::ZCashCore::ProposeCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreProposeRequestPtr request,
         mojom::ZCashCore::ProposeCallback callback, mojom::ZCashCore* core) {
        core->Propose(std::move(request), std::move(callback));
      },
      std::move(request),
      TrackCall(std::move(callback), mojom::ZCashCoreProposalPtr(),
                UnavailableError())));
}

void ZCashCoreClient::CreateProvenTransaction(
    mojom::ZCashCoreTxRequestPtr request,
    mojom::ZCashCore::CreateProvenTransactionCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreTxRequestPtr request,
         mojom::ZCashCore::CreateProvenTransactionCallback callback,
         mojom::ZCashCore* core) {
        core->CreateProvenTransaction(std::move(request), std::move(callback));
      },
      std::move(request),
      TrackCall(std::move(callback), mojom::ZCashCoreProvenTransactionPtr(),
                UnavailableError())));
}

void ZCashCoreClient::Finalize(
    std::vector<uint8_t> proven_tx,
    std::vector<std::vector<uint8_t>> transparent_signatures,
    base::UnsafeSharedMemoryRegion orchard_sk,
    mojom::ZCashCore::FinalizeCallback callback) {
  Run(base::BindOnce(
      [](std::vector<uint8_t> proven_tx,
         std::vector<std::vector<uint8_t>> transparent_signatures,
         base::UnsafeSharedMemoryRegion orchard_sk,
         mojom::ZCashCore::FinalizeCallback callback, mojom::ZCashCore* core) {
        core->Finalize(std::move(proven_tx), std::move(transparent_signatures),
                       std::move(orchard_sk), std::move(callback));
      },
      std::move(proven_tx), std::move(transparent_signatures),
      std::move(orchard_sk),
      TrackCall(std::move(callback), mojom::ZCashCoreExtractedTransactionPtr(),
                UnavailableError())));
}

void ZCashCoreClient::DeriveOrchardAccounts(
    base::UnsafeSharedMemoryRegion seed,
    uint32_t seed_size,
    bool testnet,
    std::vector<uint32_t> accounts,
    mojom::ZCashCore::DeriveOrchardAccountsCallback callback) {
  Run(base::BindOnce(
      [](base::UnsafeSharedMemoryRegion seed, uint32_t seed_size, bool testnet,
         std::vector<uint32_t> accounts,
         mojom::ZCashCore::DeriveOrchardAccountsCallback callback,
         mojom::ZCashCore* core) {
        core->DeriveOrchardAccounts(std::move(seed), seed_size, testnet,
                                    std::move(accounts), std::move(callback));
      },
      std::move(seed), seed_size, testnet, std::move(accounts),
      TrackCall(
          std::move(callback),
          std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>(),
          UnavailableError())));
}

void ZCashCoreClient::DecodeActions(
    mojom::ZCashCoreDecodeRequestPtr request,
    mojom::ZCashCore::DecodeActionsCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreDecodeRequestPtr request,
         mojom::ZCashCore::DecodeActionsCallback callback,
         mojom::ZCashCore* core) {
        core->DecodeActions(std::move(request), std::move(callback));
      },
      std::move(request),
      TrackCall(std::move(callback), mojom::ZCashCoreDecodeResultPtr(),
                UnavailableError())));
}

void ZCashCoreClient::TreeInsert(
    mojom::ZCashCoreTreeIdPtr tree,
    mojom::ZCashCoreTreeInsertRequestPtr request,
    mojom::ZCashCore::TreeInsertCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreTreeIdPtr tree,
         mojom::ZCashCoreTreeInsertRequestPtr request,
         mojom::ZCashCore::TreeInsertCallback callback,
         mojom::ZCashCore* core) {
        core->TreeInsert(std::move(tree), std::move(request),
                         std::move(callback));
      },
      std::move(tree), std::move(request),
      TrackCall(std::move(callback), UnavailableError())));
}

void ZCashCoreClient::TreeWitness(
    mojom::ZCashCoreTreeIdPtr tree,
    uint32_t position,
    uint32_t checkpoint,
    mojom::ZCashCore::TreeWitnessCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreTreeIdPtr tree, uint32_t position, uint32_t checkpoint,
         mojom::ZCashCore::TreeWitnessCallback callback,
         mojom::ZCashCore* core) {
        core->TreeWitness(std::move(tree), position, checkpoint,
                          std::move(callback));
      },
      std::move(tree), position, checkpoint,
      TrackCall(std::move(callback),
                std::optional<std::vector<std::vector<uint8_t>>>(),
                UnavailableError())));
}

void ZCashCoreClient::TreeTruncate(
    mojom::ZCashCoreTreeIdPtr tree,
    uint32_t checkpoint,
    mojom::ZCashCore::TreeTruncateCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreTreeIdPtr tree, uint32_t checkpoint,
         mojom::ZCashCore::TreeTruncateCallback callback,
         mojom::ZCashCore* core) {
        core->TreeTruncate(std::move(tree), checkpoint, std::move(callback));
      },
      std::move(tree), checkpoint,
      TrackCall(std::move(callback), false, UnavailableError())));
}

}  // namespace brave_wallet
