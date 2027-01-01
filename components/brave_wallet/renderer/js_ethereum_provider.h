/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_JS_ETHEREUM_PROVIDER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_JS_ETHEREUM_PROVIDER_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "gin/wrappable.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "v8/include/cppgc/prefinalizer.h"
#include "v8/include/v8-forward.h"

namespace brave_wallet {

// Backs window.ethereum and window.braveEthereum. None of this is reachable
// from the page's main world, which only gets a facade
// (ethereum_provider_main_world.js) that holds no wallet capabilities. The
// facade posts requests to the window as JSON strings, and this object, bound
// in a dedicated isolated world, posts back the responses, the events and the
// state that the facade's synchronous properties return. The page can read
// and forge these messages, so they only carry what the page may see, and the
// browser process still checks every request.
class JSEthereumProvider final : public gin::Wrappable<JSEthereumProvider>,
                                 public content::RenderFrameObserver,
                                 public mojom::EventsListener {
  // Stops observing the frame before the GC frees this object.
  CPPGC_USING_PRE_FINALIZER(JSEthereumProvider, Cleanup);

 public:
  static constexpr gin::WrapperInfo kWrapperInfo = {{gin::kEmbedderNativeGin},
                                                    gin::kEthereumProvider};

  JSEthereumProvider(content::RenderFrame* render_frame,
                     int32_t isolated_world_id);
  ~JSEthereumProvider() override;
  JSEthereumProvider(const JSEthereumProvider&) = delete;
  JSEthereumProvider& operator=(const JSEthereumProvider&) = delete;

  // Must be called when the main world's script context is created, before
  // any page script can run in it. `isolated_world_id` must only be used by
  // this provider.
  static void Install(bool install_ethereum_provider,
                      bool allow_overwrite_window_ethereum_provider,
                      int32_t isolated_world_id,
                      base::WeakPtr<content::RenderFrame> weak_render_frame);

  // gin::WrappableBase
  gin::ObjectTemplateBuilder GetObjectTemplateBuilder(
      v8::Isolate* isolate) override;
  const gin::WrapperInfo* wrapper_info() const override;

  // mojom::EventsListener
  void AccountsChangedEvent(const std::vector<std::string>& accounts) override;
  void ChainChangedEvent(const std::string& chain_id) override;
  void MessageEvent(const std::string& subscription_id,
                    base::Value result) override;

 private:
  void Cleanup();

  // content::RenderFrameObserver
  void OnDestruct() override;
  void WillReleaseScriptContext(v8::Local<v8::Context>,
                                int32_t world_id) override;
  void DidDispatchDOMContentLoadedEvent() override;
  void DidFinishLoad() override;

  bool EnsureConnected();

  // Listens in the isolated world for requests from the facade.
  bool StartListening();
  v8::Local<v8::Object> CreateFacadeConfig(
      v8::Local<v8::Context> context,
      bool install_ethereum_provider,
      bool allow_overwrite_window_ethereum_provider);

  // Called from the isolated world with the strings that the window posted to
  // itself and that start with {"braveEthereumRequest":. The rest of the
  // string is unvalidated page input.
  void OnMessage(const std::string& message);
  void HandleRequest(int id, std::string_view op, base::ListValue args);
  void OnResponse(int id, mojom::EthereumProviderResponsePtr response);
  void OnIsLocked(int id, bool locked);
  void OnInitialChainId(const std::string& chain_id);
  void OnGetChainId(const std::string& chain_id);

  void SendResponse(int id, bool success, base::Value result);
  void SendEvent(std::string_view name, base::Value args);
  bool PostUpdate(base::DictValue update);
  base::DictValue GetState() const;
  std::optional<std::string> GetNetworkVersion() const;

  const int32_t isolated_world_id_;
  // Tells this provider's messages apart. Not a secret: the page sees it.
  const std::string channel_;

  mojo::Remote<mojom::EthereumProvider> ethereum_provider_;
  mojo::Receiver<mojom::EventsListener> receiver_{this};
  base::flat_set<int> pending_requests_;

  // The facade's copy of these is only replaced by a newer revision.
  int state_revision_ = 0;
  bool is_connected_ = false;
  // The chain id from an event is newer than the one GetChainId() returns.
  bool chain_id_changed_ = false;
  std::string chain_id_;
  std::string first_allowed_account_;

  base::WeakPtrFactory<JSEthereumProvider> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_JS_ETHEREUM_PROVIDER_H_
