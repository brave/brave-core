/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_RENDERER_BRAVE_WALLET_BRAVE_WALLET_RENDER_FRAME_OBSERVER_H_
#define BRAVE_RENDERER_BRAVE_WALLET_BRAVE_WALLET_RENDER_FRAME_OBSERVER_H_

#include "base/memory/weak_ptr.h"
#include "brave/common/brave_renderer_configuration.mojom.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"

namespace brave_wallet {

class BraveWalletRenderFrameObserver : public content::RenderFrameObserver {
 public:
  using GetDynamicParamsCallback =
      base::RepeatingCallback<const brave::mojom::DynamicParams&()>;

  // `ethereum_isolated_world_id` is where the Ethereum provider's native
  // bindings live. Nothing else may use it.
  BraveWalletRenderFrameObserver(
      content::RenderFrame* render_frame,
      int32_t ethereum_isolated_world_id,
      GetDynamicParamsCallback get_dynamic_params_callback);
  ~BraveWalletRenderFrameObserver() override;

  // RenderFrameObserver implementation.
  // Installs the Ethereum provider, whose facade runs in the main world, so it
  // must be installed before page script can change the builtins.
  void DidCreateScriptContext(v8::Local<v8::Context> context,
                              int32_t world_id) override;
  void DidClearWindowObject() override;

 private:
  // RenderFrameObserver implementation.
  void OnDestruct() override;

  bool CanCreateProviders();

  // Static, and owns |dynamic_params|, because installing must keep working if
  // the frame removal deletes the observer.
  static void InstallProviders(
      base::WeakPtr<content::RenderFrame> weak_render_frame,
      brave::mojom::DynamicParams dynamic_params);

  const int32_t ethereum_isolated_world_id_;
  GetDynamicParamsCallback get_dynamic_params_callback_;
};

}  // namespace brave_wallet

#endif  // BRAVE_RENDERER_BRAVE_WALLET_BRAVE_WALLET_RENDER_FRAME_OBSERVER_H_
