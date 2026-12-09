// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/containers/to_vector.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/shared_memory_mapping.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "base/numerics/safe_conversions.h"
#include "base/time/time.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "build/build_config.h"
#include "crypto/secure_util.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/message.h"

namespace brave_wallet {

namespace {

std::optional<std::string> UnavailableError() {
  return std::string(ZCashCoreClient::kCoreUnavailableError);
}

constexpr char kLogPrefix[] = "ZCash wasm core: ";

// The `error` argument of a reply, for logging.
template <typename T>
const std::optional<std::string>* AsError(const T&) {
  return nullptr;
}
const std::optional<std::string>* AsError(
    const std::optional<std::string>& error) {
  return &error;
}

// A secret for the core. With shared memory the region goes to the core and
// the mapping stays here to check the core zeroed it. On iOS MojoFacade
// (ios/web/webui/mojo_facade.mm) passes no shared memory, so the secret goes
// as bytes: the page wipes them, but nothing here can check.
struct SharedSecret {
  mojom::ZCashCoreSecretPtr secret;
  base::WritableSharedMemoryMapping mapping;
};

std::optional<SharedSecret> ShareSecret(base::span<const uint8_t> secret) {
  SharedSecret shared;
#if BUILDFLAG(IS_IOS)
  shared.secret = mojom::ZCashCoreSecret::NewBytes(base::ToVector(secret));
#else
  auto region = base::UnsafeSharedMemoryRegion::Create(secret.size());
  shared.mapping = region.Map();
  if (!shared.mapping.IsValid()) {
    return std::nullopt;
  }
  shared.mapping.GetMemoryAsSpan<uint8_t>().copy_from(secret);
  shared.secret = mojom::ZCashCoreSecret::NewRegion(std::move(region));
#endif
  return shared;
}

// Holds a secret until its call is sent, and wipes bytes that never were
// (the core not binding). Once sent, mojo frees its copies unwiped.
class PendingSecret {
 public:
  explicit PendingSecret(mojom::ZCashCoreSecretPtr secret)
      : secret_(std::move(secret)) {}
  PendingSecret(PendingSecret&&) = default;
  PendingSecret& operator=(PendingSecret&&) = default;
  ~PendingSecret() {
    if (secret_ && secret_->is_bytes()) {
      crypto::SecureZeroBuffer(secret_->get_bytes());
    }
  }

  mojom::ZCashCoreSecretPtr Take() { return std::move(secret_); }

 private:
  mojom::ZCashCoreSecretPtr secret_;
};

// Wipes this side of the secret; returns whether the core had zeroed it.
bool WipeSecret(base::WritableSharedMemoryMapping mapping) {
  if (!mapping.IsValid()) {
    return true;
  }
  auto bytes = mapping.GetMemoryAsSpan<uint8_t>();
  const bool wiped =
      std::ranges::all_of(bytes, [](uint8_t byte) { return byte == 0; });
  crypto::SecureZeroBuffer(bytes);
  return wiped;
}

// Reply to a call carrying a secret. Checks the secret was wiped before
// passing the reply on; if the reply never comes (host lost, call dropped)
// it wipes this side and replies with `kCoreUnavailableError`.
template <typename Result>
class SecretReply {
 public:
  using Callback =
      base::OnceCallback<void(Result, const std::optional<std::string>&)>;

  SecretReply(base::WritableSharedMemoryMapping mapping,
              Callback callback,
              base::OnceClosure on_not_wiped)
      : mapping_(std::move(mapping)),
        callback_(std::move(callback)),
        on_not_wiped_(std::move(on_not_wiped)) {}
  SecretReply(const SecretReply&) = delete;
  SecretReply& operator=(const SecretReply&) = delete;
  ~SecretReply() {
    if (callback_) {
      WipeSecret(std::move(mapping_));
      std::move(callback_).Run(Result(), UnavailableError());
    }
  }

  static Callback Wrap(base::WritableSharedMemoryMapping mapping,
                       Callback callback,
                       base::OnceClosure on_not_wiped) {
    return base::BindOnce(
        &SecretReply::Run,
        std::make_unique<SecretReply>(std::move(mapping), std::move(callback),
                                      std::move(on_not_wiped)));
  }

 private:
  static void Run(std::unique_ptr<SecretReply> reply,
                  Result result,
                  const std::optional<std::string>& error) {
    auto callback = std::move(reply->callback_);
    if (!WipeSecret(std::move(reply->mapping_))) {
      LOG(ERROR) << ZCashCoreClient::kSecretNotWipedError;
      if (mojo::IsInMessageDispatch()) {
        mojo::ReportBadMessage(ZCashCoreClient::kSecretNotWipedError);
      }
      std::move(reply->on_not_wiped_).Run();
      std::move(callback).Run(
          Result(), std::string(ZCashCoreClient::kSecretNotWipedError));
      return;
    }
    std::move(callback).Run(std::move(result), error);
  }

  base::WritableSharedMemoryMapping mapping_;
  Callback callback_;
  base::OnceClosure on_not_wiped_;
};

}  // namespace

ZCashCoreClient::ZCashCoreClient(std::unique_ptr<ZCashCoreLauncher> launcher)
    : launcher_(std::move(launcher)) {
  CHECK(launcher_);
  launcher_->SetStopIfIdleCallback(base::BindRepeating(
      &ZCashCoreClient::OnIdle, weak_ptr_factory_.GetWeakPtr()));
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
    const char* method,
    base::OnceCallback<void(Args...)> callback,
    Defaults&&... defaults) {
  ++pending_calls_;
  idle_timer_.Stop();
  LOG(ERROR) << kLogPrefix << "-> " << method
             << (core_.is_bound() ? "" : " (queued until the page binds)");
  auto tracked = base::BindOnce(
      [](base::WeakPtr<ZCashCoreClient> client, const char* method,
         base::TimeTicks start, base::OnceCallback<void(Args...)> callback,
         Args... args) {
        const std::optional<std::string>* error = nullptr;
        ((error = AsError(args) ? AsError(args) : error), ...);
        LOG(ERROR) << kLogPrefix << "<- " << method << " in "
                   << (base::TimeTicks::Now() - start).InMilliseconds() << " ms"
                   << (error && *error ? " error: " + **error : "");
        if (client) {
          client->OnCallDone();
        }
        std::move(callback).Run(std::forward<Args>(args)...);
      },
      weak_ptr_factory_.GetWeakPtr(), method, base::TimeTicks::Now(),
      std::move(callback));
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
  LOG(ERROR) << kLogPrefix << "launching the host page";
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
  LOG(ERROR) << kLogPrefix << "page bound the core, sync storage "
             << (launcher_->SupportsSyncStorage() ? "on" : "off (snapshots)")
             << ", " << queued_.size() << " queued calls";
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
  LOG(ERROR) << kLogPrefix << "launch timed out, failing " << queued_.size()
             << " queued calls";
  // Fail what is waiting rather than retrying a host that does not come up.
  Stop();
  queued_.clear();
}

void ZCashCoreClient::OnDisconnected() {
  LOG(ERROR) << kLogPrefix << "page disconnected, " << pending_calls_
             << " calls in flight";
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
    LOG(ERROR) << kLogPrefix << "idle, stopping the host";
    Stop();
  }
}

void ZCashCoreClient::OnSecretNotWiped() {
  // Drop the renderer and whatever it kept; the next call relaunches.
  Stop();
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
      TrackCall("Warmup", base::OnceClosure(base::DoNothing()))));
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
      TrackCall("CalculateFee", std::move(callback), std::optional<uint64_t>(),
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
      TrackCall("Propose", std::move(callback), mojom::ZCashCoreProposalPtr(),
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
      TrackCall("CreateProvenTransaction", std::move(callback),
                mojom::ZCashCoreProvenTransactionPtr(), UnavailableError())));
}

void ZCashCoreClient::Finalize(
    std::vector<uint8_t> proven_tx,
    std::vector<std::vector<uint8_t>> transparent_signatures,
    base::span<const uint8_t> orchard_sk,
    mojom::ZCashCore::FinalizeCallback callback) {
  SharedSecret secret;
  if (!orchard_sk.empty()) {
    auto shared = ShareSecret(orchard_sk);
    if (!shared) {
      std::move(callback).Run(nullptr, UnavailableError());
      return;
    }
    secret = std::move(*shared);
  }
  auto reply = SecretReply<mojom::ZCashCoreExtractedTransactionPtr>::Wrap(
      std::move(secret.mapping),
      TrackCall("Finalize", std::move(callback),
                mojom::ZCashCoreExtractedTransactionPtr(), UnavailableError()),
      base::BindOnce(&ZCashCoreClient::OnSecretNotWiped,
                     weak_ptr_factory_.GetWeakPtr()));
  Run(base::BindOnce(
      [](std::vector<uint8_t> proven_tx,
         std::vector<std::vector<uint8_t>> transparent_signatures,
         PendingSecret orchard_sk, mojom::ZCashCore::FinalizeCallback callback,
         mojom::ZCashCore* core) {
        core->Finalize(std::move(proven_tx), std::move(transparent_signatures),
                       orchard_sk.Take(), std::move(callback));
      },
      std::move(proven_tx), std::move(transparent_signatures),
      PendingSecret(std::move(secret.secret)), std::move(reply)));
}

void ZCashCoreClient::DeriveOrchardAccounts(
    base::span<const uint8_t> seed,
    bool testnet,
    std::vector<uint32_t> accounts,
    mojom::ZCashCore::DeriveOrchardAccountsCallback callback) {
  using Keys =
      std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>;
  auto secret = ShareSecret(seed);
  if (seed.empty() || !secret) {
    std::move(callback).Run(Keys(), UnavailableError());
    return;
  }
  auto reply = SecretReply<Keys>::Wrap(
      std::move(secret->mapping),
      TrackCall("DeriveOrchardAccounts", std::move(callback), Keys(),
                UnavailableError()),
      base::BindOnce(&ZCashCoreClient::OnSecretNotWiped,
                     weak_ptr_factory_.GetWeakPtr()));
  Run(base::BindOnce(
      [](PendingSecret seed, uint32_t seed_size, bool testnet,
         std::vector<uint32_t> accounts,
         mojom::ZCashCore::DeriveOrchardAccountsCallback callback,
         mojom::ZCashCore* core) {
        core->DeriveOrchardAccounts(seed.Take(), seed_size, testnet,
                                    std::move(accounts), std::move(callback));
      },
      PendingSecret(std::move(secret->secret)),
      base::checked_cast<uint32_t>(seed.size()), testnet, std::move(accounts),
      std::move(reply)));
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
      TrackCall("DecodeActions", std::move(callback),
                mojom::ZCashCoreDecodeResultPtr(), UnavailableError())));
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
      TrackCall("TreeInsert", std::move(callback), UnavailableError())));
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
      TrackCall("TreeWitness", std::move(callback),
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
      TrackCall("TreeTruncate", std::move(callback), false,
                UnavailableError())));
}

bool ZCashCoreClient::SupportsSyncStorage() const {
  return launcher_->SupportsSyncStorage();
}

void ZCashCoreClient::TreeInsertWithSnapshot(
    mojom::ZCashCoreTreeSnapshotPtr snapshot,
    mojom::ZCashCoreTreeInsertRequestPtr request,
    mojom::ZCashCore::TreeInsertWithSnapshotCallback callback) {
  using Writes = std::optional<std::vector<mojom::ZCashCoreTreeWritePtr>>;
  Run(base::BindOnce(
      [](mojom::ZCashCoreTreeSnapshotPtr snapshot,
         mojom::ZCashCoreTreeInsertRequestPtr request,
         mojom::ZCashCore::TreeInsertWithSnapshotCallback callback,
         mojom::ZCashCore* core) {
        core->TreeInsertWithSnapshot(std::move(snapshot), std::move(request),
                                     std::move(callback));
      },
      std::move(snapshot), std::move(request),
      TrackCall("TreeInsertWithSnapshot", std::move(callback), Writes(), false,
                UnavailableError())));
}

void ZCashCoreClient::TreeWitnessWithSnapshot(
    mojom::ZCashCoreTreeSnapshotPtr snapshot,
    uint32_t position,
    uint32_t checkpoint,
    mojom::ZCashCore::TreeWitnessWithSnapshotCallback callback) {
  Run(base::BindOnce(
      [](mojom::ZCashCoreTreeSnapshotPtr snapshot, uint32_t position,
         uint32_t checkpoint,
         mojom::ZCashCore::TreeWitnessWithSnapshotCallback callback,
         mojom::ZCashCore* core) {
        core->TreeWitnessWithSnapshot(std::move(snapshot), position, checkpoint,
                                      std::move(callback));
      },
      std::move(snapshot), position, checkpoint,
      TrackCall("TreeWitnessWithSnapshot", std::move(callback),
                std::optional<std::vector<std::vector<uint8_t>>>(), false,
                UnavailableError())));
}

void ZCashCoreClient::TreeTruncateWithSnapshot(
    mojom::ZCashCoreTreeSnapshotPtr snapshot,
    uint32_t checkpoint,
    mojom::ZCashCore::TreeTruncateWithSnapshotCallback callback) {
  using Writes = std::optional<std::vector<mojom::ZCashCoreTreeWritePtr>>;
  Run(base::BindOnce(
      [](mojom::ZCashCoreTreeSnapshotPtr snapshot, uint32_t checkpoint,
         mojom::ZCashCore::TreeTruncateWithSnapshotCallback callback,
         mojom::ZCashCore* core) {
        core->TreeTruncateWithSnapshot(std::move(snapshot), checkpoint,
                                       std::move(callback));
      },
      std::move(snapshot), checkpoint,
      TrackCall("TreeTruncateWithSnapshot", std::move(callback), false,
                Writes(), false, UnavailableError())));
}

}  // namespace brave_wallet
