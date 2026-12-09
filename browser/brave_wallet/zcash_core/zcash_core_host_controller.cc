// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_page_binding.h"
#include "brave/components/background_web_contents/content/background_web_contents_impl.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_destroyer.h"
#include "content/public/browser/web_contents.h"
#include "services/network/public/mojom/web_sandbox_flags.mojom-shared.h"
#include "url/gurl.h"

namespace brave_wallet {

namespace {

constexpr char kOtrProfileIdPrefix[] = "BraveWallet::ZCashCore";
constexpr char kLogPrefix[] = "ZCash wasm core host: ";

const char* DescribeReason(
    background_web_contents::BackgroundWebContents::DestroyReason reason) {
  using Reason = background_web_contents::BackgroundWebContents::DestroyReason;
  switch (reason) {
    case Reason::kClose:
      return "closed";
    case Reason::kInvalidUrl:
      return "left its URL";
    case Reason::kRendererGone:
      return "renderer gone";
  }
  return "?";
}

}  // namespace

ZCashCoreHostController::ZCashCoreHostController(
    content::BrowserContext* context)
    : profile_(Profile::FromBrowserContext(context)->GetOriginalProfile()) {}

ZCashCoreHostController::~ZCashCoreHostController() {
  Shutdown();
}

void ZCashCoreHostController::Launch(BoundCallback on_bound) {
  Shutdown();
  ++launch_id_;
  LOG(ERROR) << kLogPrefix << "launch " << launch_id_ << ": loading "
             << kUntrustedZCashCoreURL << " in a background WebContents";
  on_bound_ = std::move(on_bound);

  otr_profile_ = profile_->GetOffTheRecordProfile(
      Profile::OTRProfileID::CreateUnique(kOtrProfileIdPrefix),
      /*create_if_needed=*/true);
  otr_profile_observation_.Observe(otr_profile_);

  background_web_contents_ =
      std::make_unique<background_web_contents::BackgroundWebContentsImpl>(
          otr_profile_, GURL(kUntrustedZCashCoreURL), this,
          base::BindOnce(
              [](base::WeakPtr<ZCashCoreHostController> controller,
                 content::WebContents* web_contents) {
                if (!controller) {
                  return;
                }
                ZCashCorePageBinding::CreateForWebContents(
                    web_contents,
                    base::BindRepeating(&ZCashCoreHostController::BindHost,
                                        controller));
              },
              weak_ptr_factory_.GetWeakPtr()),
          // A sandboxed document can't be cross-origin isolated, which the
          // page needs for SharedArrayBuffer.
          network::mojom::WebSandboxFlags::kNone);
}

void ZCashCoreHostController::Shutdown() {
  on_bound_.Reset();
  host_receiver_.reset();
  background_web_contents_.reset();
  if (otr_profile_) {
    otr_profile_observation_.Reset();
    ProfileDestroyer::DestroyOTRProfileWhenAppropriate(
        otr_profile_.ExtractAsDangling());
  }
}

content::WebContents* ZCashCoreHostController::GetWebContentsForTesting() {
  auto* impl = static_cast<background_web_contents::BackgroundWebContentsImpl*>(
      background_web_contents_.get());
  return impl ? impl->web_contents() : nullptr;
}

void ZCashCoreHostController::BindHost(
    mojo::PendingReceiver<mojom::ZCashCoreHost> receiver) {
  // One page per launch; a reload must not hand out a second core.
  if (host_receiver_.is_bound() || !on_bound_) {
    return;
  }
  host_receiver_.Bind(std::move(receiver));
}

void ZCashCoreHostController::BindCore(
    mojo::PendingRemote<mojom::ZCashCore> core,
    mojo::PendingReceiver<mojom::ZCashShardStore> shard_store) {
  if (!on_bound_) {
    host_receiver_.ReportBadMessage("BindCore called twice");
    return;
  }
  LOG(ERROR) << kLogPrefix << "launch " << launch_id_ << ": page bound";
  std::move(on_bound_).Run(std::move(core), std::move(shard_store));
}

void ZCashCoreHostController::OnBackgroundContentsDestroyed(
    background_web_contents::BackgroundWebContents::DestroyReason reason) {
  LOG(ERROR) << kLogPrefix << "launch " << launch_id_ << ": page "
             << DescribeReason(reason);
  // The BackgroundWebContents is still notifying its observers; tear down
  // once it returns. The core's mojo pipes disconnect with the renderer, which
  // the client handles.
  // The client may already have relaunched by then (it sees the pipe close
  // first), so only tear down this launch.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ZCashCoreHostController::ShutdownLaunch,
                                weak_ptr_factory_.GetWeakPtr(), launch_id_));
}

void ZCashCoreHostController::ShutdownLaunch(uint64_t launch_id) {
  if (launch_id == launch_id_) {
    Shutdown();
  }
}

void ZCashCoreHostController::OnProfileWillBeDestroyed(Profile* profile) {
  if (profile != otr_profile_) {
    return;
  }
  on_bound_.Reset();
  host_receiver_.reset();
  background_web_contents_.reset();
  otr_profile_observation_.Reset();
  otr_profile_ = nullptr;
}

}  // namespace brave_wallet
