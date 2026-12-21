// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"

#include <optional>
#include <utility>

#include "base/check.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/browser/background_web_contents/background_web_contents_factory.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_page_binding.h"
#include "brave/components/background_web_contents/content/background_web_contents_impl.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/web_contents.h"
#include "services/network/public/cpp/features.h"
#include "url/gurl.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

ZCashCoreHostController::ZCashCoreHostController() = default;

ZCashCoreHostController::~ZCashCoreHostController() {
  Shutdown();
}

void ZCashCoreHostController::Launch(BoundCallback on_bound) {
  Shutdown();
  // Without Connection-Allowlist, the browser does not block the page's
  // WebRTC, navigations or redirects. Dropping `on_bound` fails the launch.
  if (!base::FeatureList::IsEnabled(network::features::kConnectionAllowlists)) {
    return;
  }
  on_bound_ = std::move(on_bound);

  background_web_contents::CreateBackgroundWebContents(
      GURL(kUntrustedZCashCoreURL), IDS_ZCASH_CORE_TASK_MANAGER_TITLE,
      /*sandbox_flags=*/std::nullopt, weak_ptr_factory_.GetWeakPtr(),
      base::BindOnce(&ZCashCoreHostController::OnBackgroundContentsCreated,
                     weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCoreHostController::Shutdown() {
  // Cancel this launch's factory reply and deferred shutdown before a relaunch.
  weak_ptr_factory_.InvalidateWeakPtrs();
  on_bound_.Reset();
  host_receiver_.reset();
  background_web_contents_.reset();
  otr_profile_observation_.Reset();
  otr_profile_ = nullptr;
}

content::WebContents* ZCashCoreHostController::GetWebContentsForTesting() {
  auto* impl = static_cast<background_web_contents::BackgroundWebContentsImpl*>(
      background_web_contents_.get());
  return impl ? impl->web_contents() : nullptr;
}

void ZCashCoreHostController::OnBackgroundContentsCreated(
    std::unique_ptr<background_web_contents::BackgroundWebContents>
        background_web_contents,
    Profile* otr_profile) {
  // Shutdown() invalidates this reply, and BindCore() can't run before the
  // page binding is attached below.
  CHECK(on_bound_);
  // Guest-profile creation failed or this delegate went away.
  if (!background_web_contents || !otr_profile) {
    on_bound_.Reset();
    return;
  }

  background_web_contents_ = std::move(background_web_contents);
  otr_profile_ = otr_profile;
  otr_profile_observation_.Observe(otr_profile_);

  // Attach before the page finishes loading so BindInterface can find it.
  auto* impl = static_cast<background_web_contents::BackgroundWebContentsImpl*>(
      background_web_contents_.get());
  ZCashCorePageBinding::CreateForWebContents(
      impl->web_contents(),
      base::BindRepeating(&ZCashCoreHostController::BindHost,
                          weak_ptr_factory_.GetWeakPtr()));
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
    mojo::PendingRemote<mojom::ZCashCore> core) {
  if (!on_bound_) {
    host_receiver_.ReportBadMessage("BindCore called twice");
    return;
  }
  std::move(on_bound_).Run(std::move(core));
}

void ZCashCoreHostController::OnBackgroundContentsDestroyed(
    background_web_contents::BackgroundWebContents::DestroyReason reason) {
  // Defer teardown until WebContents finishes notifying its observers.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ZCashCoreHostController::Shutdown,
                                weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCoreHostController::OnProfileWillBeDestroyed(Profile* profile) {
  if (profile == otr_profile_) {
    Shutdown();
  }
}

}  // namespace brave_wallet
