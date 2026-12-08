// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_IOS_H_
#define BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_IOS_H_

#import <Foundation/Foundation.h>

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/background_web_contents/core/background_web_contents.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "mojo/public/cpp/bindings/receiver.h"

namespace background_web_contents {
class BackgroundWebState;
}  // namespace background_web_contents

namespace web {
class BrowserState;
class WebState;
}  // namespace web

namespace brave_wallet {

// Hosts the ZCash wasm core in a hidden WebState loading
// chrome-untrusted://zcash-core/, as ZCashCoreHostController does on desktop.
// It uses the regular profile: iOS has a single off-the-record profile, the
// user's private browsing. The page runs in its own WebContent process and
// has no SharedArrayBuffer, so tree calls use snapshots.
class ZCashCoreHostControllerIOS
    : public ZCashCoreLauncher,
      public background_web_contents::BackgroundWebContents::Delegate,
      public mojom::ZCashCoreHost {
 public:
  explicit ZCashCoreHostControllerIOS(web::BrowserState* browser_state);
  ZCashCoreHostControllerIOS(const ZCashCoreHostControllerIOS&) = delete;
  ZCashCoreHostControllerIOS& operator=(const ZCashCoreHostControllerIOS&) =
      delete;
  ~ZCashCoreHostControllerIOS() override;

  // ZCashCoreLauncher:
  void Launch(BoundCallback on_bound) override;
  void Shutdown() override;
  bool SupportsSyncStorage() const override;
  void SetStopIfIdleCallback(base::RepeatingClosure stop_if_idle) override;

  web::WebState* GetWebStateForTesting();

 private:
  void BindHost(mojo::PendingReceiver<mojom::ZCashCoreHost> receiver);
  void ShutdownLaunch(uint64_t launch_id);
  // Frees the WebContent process (and the secrets it may still hold) unless
  // calls are in flight; iOS may suspend or kill it in the background anyway.
  void OnAppDidEnterBackground();

  // mojom::ZCashCoreHost:
  void BindCore(
      mojo::PendingRemote<mojom::ZCashCore> core,
      mojo::PendingReceiver<mojom::ZCashShardStore> shard_store) override;

  // BackgroundWebContents::Delegate:
  void OnBackgroundContentsDestroyed(
      background_web_contents::BackgroundWebContents::DestroyReason reason)
      override;

  raw_ptr<web::BrowserState> browser_state_;
  std::unique_ptr<background_web_contents::BackgroundWebState> background_;
  mojo::Receiver<mojom::ZCashCoreHost> host_receiver_{this};
  BoundCallback on_bound_;
  // Incremented by every Launch(), so deferred teardown of a dead host does
  // not hit a newer one.
  uint64_t launch_id_ = 0;
  base::RepeatingClosure stop_if_idle_;
  id<NSObject> background_observer_ = nil;

  base::WeakPtrFactory<ZCashCoreHostControllerIOS> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_IOS_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_IOS_H_
