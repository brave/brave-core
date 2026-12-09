/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_THROTTLING_URL_LOADER_FACTORY_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_THROTTLING_URL_LOADER_FACTORY_H_

#include <memory>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"

namespace net {
struct MutableNetworkTrafficAnnotationTag;
}  // namespace net

namespace network {
class URLLoaderFactoryBuilder;
struct ResourceRequest;
}  // namespace network

namespace brave_shields {

// Runs blink::URLLoaderThrottles in the browser process for the requests that
// go through it. The content layer only runs browser-side throttles for
// navigations and workers; this factory does it for requests of a factory
// created by ContentBrowserClient::WillCreateURLLoaderFactory(), e.g. document
// subresources.
class ThrottlingURLLoaderFactory final
    : public network::mojom::URLLoaderFactory {
 public:
  // Returns the throttles for |request|. A request with no throttles is passed
  // to the target factory unchanged.
  using ThrottlesGetter = base::RepeatingCallback<
      std::vector<std::unique_ptr<blink::URLLoaderThrottle>>(
          const network::ResourceRequest& request)>;

  // Adds the factory to |factory_builder|. Must be called on the sequence that
  // |task_runner| runs on, which is also where the factory and its requests
  // live. A null |task_runner| means the current default.
  static void Append(network::URLLoaderFactoryBuilder& factory_builder,
                     scoped_refptr<base::SequencedTaskRunner> task_runner,
                     ThrottlesGetter throttles_getter);

  ~ThrottlingURLLoaderFactory() override;

  ThrottlingURLLoaderFactory(const ThrottlingURLLoaderFactory&) = delete;
  ThrottlingURLLoaderFactory& operator=(const ThrottlingURLLoaderFactory&) =
      delete;

 private:
  ThrottlingURLLoaderFactory(
      scoped_refptr<network::SharedURLLoaderFactory> target_factory,
      scoped_refptr<base::SequencedTaskRunner> task_runner,
      ThrottlesGetter throttles_getter);

  // The instance is owned by |receiver| and is deleted when it disconnects.
  static void Bind(
      mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
      scoped_refptr<network::SharedURLLoaderFactory> target_factory,
      scoped_refptr<base::SequencedTaskRunner> task_runner,
      ThrottlesGetter throttles_getter);

  // network::mojom::URLLoaderFactory:
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation)
      override;
  void Clone(mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver)
      override;

  scoped_refptr<network::SharedURLLoaderFactory> target_factory_;
  scoped_refptr<base::SequencedTaskRunner> task_runner_;
  ThrottlesGetter throttles_getter_;
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_THROTTLING_URL_LOADER_FACTORY_H_
