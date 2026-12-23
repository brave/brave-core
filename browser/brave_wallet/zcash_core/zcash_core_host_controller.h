// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_H_
#define BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/background_web_contents/core/background_web_contents.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace brave_wallet {

// Hosts the ZCash core in a hidden WebContents loading
// chrome-untrusted://zcash-core/, in the guest profile's primary OTR profile
// (no history, cookies or storage shared with the user's profile).
class ZCashCoreHostController
    : public ZCashCoreLauncher,
      public background_web_contents::BackgroundWebContents::Delegate,
      public mojom::ZCashCoreHost,
      public ProfileObserver {
 public:
  ZCashCoreHostController();
  ZCashCoreHostController(const ZCashCoreHostController&) = delete;
  ZCashCoreHostController& operator=(const ZCashCoreHostController&) = delete;
  ~ZCashCoreHostController() override;

  // ZCashCoreLauncher:
  void Launch(BoundCallback on_bound) override;
  void Shutdown() override;

  content::WebContents* GetWebContentsForTesting();

 private:
  void OnBackgroundContentsCreated(
      std::unique_ptr<background_web_contents::BackgroundWebContents>
          background_web_contents,
      Profile* otr_profile);
  void BindHost(mojo::PendingReceiver<mojom::ZCashCoreHost> receiver);

  // mojom::ZCashCoreHost:
  void BindCore(mojo::PendingRemote<mojom::ZCashCore> core) override;

  // BackgroundWebContents::Delegate:
  void OnBackgroundContentsDestroyed(
      background_web_contents::BackgroundWebContents::DestroyReason reason)
      override;

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  std::unique_ptr<background_web_contents::BackgroundWebContents>
      background_web_contents_;
  mojo::Receiver<mojom::ZCashCoreHost> host_receiver_{this};
  BoundCallback on_bound_;
  base::ScopedObservation<Profile, ProfileObserver> otr_profile_observation_{
      this};
  raw_ptr<Profile> otr_profile_ = nullptr;

  base::WeakPtrFactory<ZCashCoreHostController> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_BRAVE_WALLET_ZCASH_CORE_ZCASH_CORE_HOST_CONTROLLER_H_
