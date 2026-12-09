// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/brave_wallet/zcash_core/zcash_core_host_controller_ios.h"

#import <UIKit/UIKit.h>

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/background_web_contents/ios/background_web_state.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/ios/browser/brave_wallet/zcash_core/zcash_core_page_binding_ios.h"
#include "ios/web/public/web_state.h"
#include "url/gurl.h"

namespace brave_wallet {

namespace {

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

ZCashCoreHostControllerIOS::ZCashCoreHostControllerIOS(
    web::BrowserState* browser_state)
    : browser_state_(browser_state) {
  base::WeakPtr<ZCashCoreHostControllerIOS> weak =
      weak_ptr_factory_.GetWeakPtr();
  background_observer_ = [NSNotificationCenter.defaultCenter
      addObserverForName:UIApplicationDidEnterBackgroundNotification
                  object:nil
                   queue:nil
              usingBlock:^(NSNotification*) {
                if (weak) {
                  weak->OnAppDidEnterBackground();
                }
              }];
}

ZCashCoreHostControllerIOS::~ZCashCoreHostControllerIOS() {
  [NSNotificationCenter.defaultCenter removeObserver:background_observer_];
  Shutdown();
}

void ZCashCoreHostControllerIOS::Launch(BoundCallback on_bound) {
  Shutdown();
  ++launch_id_;
  LOG(ERROR) << kLogPrefix << "launch " << launch_id_ << ": loading "
             << kUntrustedZCashCoreURL << " in a hidden WebState";
  on_bound_ = std::move(on_bound);
  background_ = std::make_unique<background_web_contents::BackgroundWebState>(
      browser_state_, GURL(kUntrustedZCashCoreURL), this,
      base::BindOnce(
          [](base::WeakPtr<ZCashCoreHostControllerIOS> controller,
             web::WebState* web_state) {
            if (!controller) {
              return;
            }
            ZCashCorePageBindingIOS::CreateForWebState(
                web_state,
                base::BindRepeating(&ZCashCoreHostControllerIOS::BindHost,
                                    controller));
          },
          weak_ptr_factory_.GetWeakPtr()));
}

void ZCashCoreHostControllerIOS::Shutdown() {
  on_bound_.Reset();
  host_receiver_.reset();
  background_.reset();
}

bool ZCashCoreHostControllerIOS::SupportsSyncStorage() const {
  // WKWebView never makes a chrome-untrusted:// page cross-origin isolated,
  // so the page has no SharedArrayBuffer.
  return false;
}

void ZCashCoreHostControllerIOS::SetStopIfIdleCallback(
    base::RepeatingClosure stop_if_idle) {
  stop_if_idle_ = std::move(stop_if_idle);
}

web::WebState* ZCashCoreHostControllerIOS::GetWebStateForTesting() {
  return background_ ? background_->web_state() : nullptr;
}

void ZCashCoreHostControllerIOS::BindHost(
    mojo::PendingReceiver<mojom::ZCashCoreHost> receiver) {
  // One page per launch; a reload must not hand out a second core.
  if (host_receiver_.is_bound() || !on_bound_) {
    return;
  }
  host_receiver_.Bind(std::move(receiver));
}

void ZCashCoreHostControllerIOS::BindCore(
    mojo::PendingRemote<mojom::ZCashCore> core,
    mojo::PendingReceiver<mojom::ZCashShardStore> shard_store) {
  if (!on_bound_) {
    host_receiver_.ReportBadMessage("BindCore called twice");
    return;
  }
  LOG(ERROR) << kLogPrefix << "launch " << launch_id_ << ": page bound";
  std::move(on_bound_).Run(std::move(core), std::move(shard_store));
}

void ZCashCoreHostControllerIOS::OnBackgroundContentsDestroyed(
    background_web_contents::BackgroundWebContents::DestroyReason reason) {
  LOG(ERROR) << kLogPrefix << "launch " << launch_id_ << ": page "
             << DescribeReason(reason);
  // Called from a WebState observer; tear down once it returns. The core's
  // pipes close with the page, which the client handles (it may relaunch
  // before this runs, hence the launch id).
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ZCashCoreHostControllerIOS::ShutdownLaunch,
                                weak_ptr_factory_.GetWeakPtr(), launch_id_));
}

void ZCashCoreHostControllerIOS::ShutdownLaunch(uint64_t launch_id) {
  if (launch_id == launch_id_) {
    Shutdown();
  }
}

void ZCashCoreHostControllerIOS::OnAppDidEnterBackground() {
  if (background_ && stop_if_idle_) {
    LOG(ERROR) << kLogPrefix << "app backgrounded, stopping if idle";
    stop_if_idle_.Run();
  }
}

}  // namespace brave_wallet
