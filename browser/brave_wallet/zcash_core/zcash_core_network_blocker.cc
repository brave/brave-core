// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_wallet/zcash_core/zcash_core_network_blocker.h"

#include <utility>

#include "base/memory/self_deleting.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/base/net_errors.h"
#include "services/network/public/cpp/self_deleting_url_loader_factory.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

namespace {

class BlockedURLLoaderFactory final
    : public network::SelfDeletingURLLoaderFactory {
 public:
  BlockedURLLoaderFactory(
      mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
      base::SelfDeletingPassKey key)
      : SelfDeletingURLLoaderFactory(std::move(receiver), key) {}

 private:
  ~BlockedURLLoaderFactory() override = default;

  // network::mojom::URLLoaderFactory:
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation)
      override {
    mojo::Remote<network::mojom::URLLoaderClient>(std::move(client))
        ->OnComplete(
            network::URLLoaderCompletionStatus(net::ERR_BLOCKED_BY_CLIENT));
  }
};

}  // namespace

bool IsZCashCoreOrigin(const url::Origin& origin) {
  return origin.IsSameOriginWith(GURL(kUntrustedZCashCoreURL));
}

bool MaybeBlockZCashCoreNetworkFactory(
    const url::Origin& request_initiator,
    bool is_for_network_service,
    network::URLLoaderFactoryBuilder& factory_builder) {
  // Non-network factories serve the page's own chrome-untrusted:// resources.
  if (!is_for_network_service || !IsZCashCoreOrigin(request_initiator)) {
    return false;
  }
  // Dropping the downstream remote leaves nothing reachable past this factory.
  auto [receiver, downstream] = factory_builder.Append();
  base::MakeSelfDeleting<BlockedURLLoaderFactory>(std::move(receiver));
  return true;
}

}  // namespace brave_wallet
