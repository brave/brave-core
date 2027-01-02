/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_RENDERER_BRAVE_RENDER_THREAD_OBSERVER_H_
#define BRAVE_RENDERER_BRAVE_RENDER_THREAD_OBSERVER_H_

#include <cstdint>
#include <string_view>

#include "base/memory/read_only_shared_memory_region.h"
#include "brave/common/brave_renderer_configuration.mojom.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "content/public/renderer/render_thread_observer.h"
#include "mojo/public/cpp/bindings/associated_receiver_set.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"

namespace blink {
class AssociatedInterfaceRegistry;
}

class BraveRenderThreadObserver
    : public content::RenderThreadObserver,
      public brave::mojom::BraveRendererConfiguration {
 public:
  BraveRenderThreadObserver(const BraveRenderThreadObserver&) = delete;
  BraveRenderThreadObserver& operator=(const BraveRenderThreadObserver&) =
      delete;
  BraveRenderThreadObserver();
  ~BraveRenderThreadObserver() override;

  bool IsOnionAllowed() const;
  bool IsBackupResultsProcess() const;

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  bool IsBraveWalletAvailable() const;
#endif

  // Return the dynamic parameters - those that may change while the
  // render process is running.
  static const brave::mojom::DynamicParams& GetDynamicParams();

  // Consult the current mapping on the render thread at end of body.
  static bool ContentHashMayMatchSize(uint64_t size);
  static bool ContentHashMayMatchPrefix(std::string_view body);

 private:
  // content::RenderThreadObserver:
  void RegisterMojoInterfaces(
      blink::AssociatedInterfaceRegistry* associated_interfaces) override;
  void UnregisterMojoInterfaces(
      blink::AssociatedInterfaceRegistry* associated_interfaces) override;

  // brave::mojom::BraveRendererConfiguration:
  void SetInitialConfiguration(bool is_tor_process,
                               bool is_brave_wallet_available,
                               bool is_backup_results_process) override;
  void SetConfiguration(brave::mojom::DynamicParamsPtr params,
                        base::ReadOnlySharedMemoryRegion size_filter) override;

  void OnRendererConfigurationAssociatedRequest(
      mojo::PendingAssociatedReceiver<brave::mojom::BraveRendererConfiguration>
          receiver);

  bool is_tor_process_ = false;
  bool is_backup_results_process_ = false;
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  bool is_brave_wallet_available_ = false;
#endif
  mojo::AssociatedReceiverSet<brave::mojom::BraveRendererConfiguration>
      renderer_configuration_receivers_;
};

#endif  // BRAVE_RENDERER_BRAVE_RENDER_THREAD_OBSERVER_H_
