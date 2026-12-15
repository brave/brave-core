// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_H_
#define BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_H_

#include <cstdint>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/background_web_contents/core/background_web_contents.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"

class Profile;

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace brave_wallet {

// Hosts the ZCash wasm core in a hidden WebContents loading
// chrome-untrusted://zcash-core/, in an off-the-record profile of its own
// (no history, cookies or storage shared with the user's profile).
class ZCashCoreHostController
    : public ZCashCoreLauncher,
      public background_web_contents::BackgroundWebContents::Delegate,
      public mojom::ZCashCoreHost,
      public ProfileObserver {
 public:
  explicit ZCashCoreHostController(content::BrowserContext* context);
  ZCashCoreHostController(const ZCashCoreHostController&) = delete;
  ZCashCoreHostController& operator=(const ZCashCoreHostController&) = delete;
  ~ZCashCoreHostController() override;

  // ZCashCoreLauncher:
  void Launch(BoundCallback on_bound) override;
  void Shutdown() override;

  content::WebContents* GetWebContentsForTesting();

 private:
  void BindHost(mojo::PendingReceiver<mojom::ZCashCoreHost> receiver);
  void ShutdownLaunch(uint64_t launch_id);

  // mojom::ZCashCoreHost:
  void BindCore(mojo::PendingRemote<mojom::ZCashCore> core) override;

  // BackgroundWebContents::Delegate:
  void OnBackgroundContentsDestroyed(
      background_web_contents::BackgroundWebContents::DestroyReason reason)
      override;

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  raw_ptr<Profile> profile_;
  raw_ptr<Profile> otr_profile_ = nullptr;
  std::unique_ptr<background_web_contents::BackgroundWebContents>
      background_web_contents_;
  mojo::Receiver<mojom::ZCashCoreHost> host_receiver_{this};
  BoundCallback on_bound_;
  // Incremented by every Launch(), so deferred teardown of a dead host does
  // not hit a newer one.
  uint64_t launch_id_ = 0;
  base::ScopedObservation<Profile, ProfileObserver> otr_profile_observation_{
      this};

  base::WeakPtrFactory<ZCashCoreHostController> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_H_
