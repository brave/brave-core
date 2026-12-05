/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/throttling_url_loader_factory.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"
#include "net/base/request_priority.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/http_request_headers_update_params.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/cpp/wrapper_shared_url_loader_factory.h"
#include "services/network/public/mojom/early_hints.mojom.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/blink/public/common/loader/throttling_url_loader.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

// Runs the throttles of one request and forwards the result to the client
// that issued it.
class ThrottledRequest final : public network::mojom::URLLoader,
                               public network::mojom::URLLoaderClient {
 public:
  explicit ThrottledRequest(
      mojo::PendingRemote<network::mojom::URLLoaderClient> client) {
    client_.Bind(std::move(client));
    client_.set_disconnect_handler(base::BindOnce(
        &ThrottledRequest::OnClientDisconnected, base::Unretained(this)));
  }

  ~ThrottledRequest() override = default;

  void Start(
      mojo::SelfOwnedReceiverRef<network::mojom::URLLoader> self,
      scoped_refptr<network::SharedURLLoaderFactory> target_factory,
      std::vector<std::unique_ptr<blink::URLLoaderThrottle>> throttles,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation) {
    self_ = std::move(self);
    network::ResourceRequest mutable_request(request);
    // The loader may call back into |this| synchronously, so it is created
    // first and started once it is stored.
    throttling_loader_ = blink::ThrottlingURLLoader::CreateLoader(
        std::move(throttles), this,
        static_cast<net::NetworkTrafficAnnotationTag>(traffic_annotation),
        /*client_receiver_delegate=*/nullptr);
    throttling_loader_->Start(std::move(target_factory), request_id, options,
                              &mutable_request,
                              base::SequencedTaskRunner::GetCurrentDefault(),
                              /*cors_exempt_header_list=*/std::nullopt);
  }

 private:
  // network::mojom::URLLoader:
  void FollowRedirect(network::HttpRequestHeadersUpdateParams headers_update,
                      const std::optional<GURL>& new_url) override {
    if (new_url) {
      self_->ReportBadMessage("Unexpected `new_url` in FollowRedirect()");
      return;
    }
    throttling_loader_->FollowRedirect(std::move(headers_update));
  }

  void SetPriority(net::RequestPriority priority,
                   int32_t intra_priority_value) override {
    throttling_loader_->SetPriority(priority, intra_priority_value);
  }

  // network::mojom::URLLoaderClient:
  void OnReceiveEarlyHints(network::mojom::EarlyHintsPtr early_hints) override {
    client_->OnReceiveEarlyHints(std::move(early_hints));
  }

  void OnReceiveResponse(
      network::mojom::URLResponseHeadPtr head,
      mojo::ScopedDataPipeConsumerHandle body,
      std::optional<mojo_base::BigBuffer> cached_metadata) override {
    client_->OnReceiveResponse(std::move(head), std::move(body),
                               std::move(cached_metadata));
  }

  void OnReceiveRedirect(const net::RedirectInfo& redirect_info,
                         network::mojom::URLResponseHeadPtr head) override {
    client_->OnReceiveRedirect(redirect_info, std::move(head));
  }

  void OnUploadProgress(int64_t current_position,
                        int64_t total_size,
                        OnUploadProgressCallback callback) override {
    client_->OnUploadProgress(current_position, total_size,
                              std::move(callback));
  }

  void OnTransferSizeUpdated(int32_t transfer_size_diff) override {
    client_->OnTransferSizeUpdated(transfer_size_diff);
  }

  void OnComplete(const network::URLLoaderCompletionStatus& status) override {
    client_->OnComplete(status);
  }

  void OnClientDisconnected() {
    // Deletes |this|.
    self_->Close();
  }

  mojo::Remote<network::mojom::URLLoaderClient> client_;
  mojo::SelfOwnedReceiverRef<network::mojom::URLLoader> self_;
  std::unique_ptr<blink::ThrottlingURLLoader> throttling_loader_;
};

}  // namespace

// static
void ThrottlingURLLoaderFactory::Append(
    network::URLLoaderFactoryBuilder& factory_builder,
    scoped_refptr<base::SequencedTaskRunner> task_runner,
    ThrottlesGetter throttles_getter) {
  auto [receiver, target_remote] = factory_builder.Append();
  Bind(std::move(receiver),
       base::MakeRefCounted<network::WrapperSharedURLLoaderFactory>(
           std::move(target_remote)),
       std::move(task_runner), std::move(throttles_getter));
}

ThrottlingURLLoaderFactory::ThrottlingURLLoaderFactory(
    scoped_refptr<network::SharedURLLoaderFactory> target_factory,
    scoped_refptr<base::SequencedTaskRunner> task_runner,
    ThrottlesGetter throttles_getter)
    : target_factory_(std::move(target_factory)),
      task_runner_(std::move(task_runner)),
      throttles_getter_(std::move(throttles_getter)) {}

ThrottlingURLLoaderFactory::~ThrottlingURLLoaderFactory() = default;

// static
void ThrottlingURLLoaderFactory::Bind(
    mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
    scoped_refptr<network::SharedURLLoaderFactory> target_factory,
    scoped_refptr<base::SequencedTaskRunner> task_runner,
    ThrottlesGetter throttles_getter) {
  auto factory = base::WrapUnique(new ThrottlingURLLoaderFactory(
      std::move(target_factory), task_runner, std::move(throttles_getter)));
  mojo::MakeSelfOwnedReceiver(std::move(factory), std::move(receiver),
                              std::move(task_runner));
}

void ThrottlingURLLoaderFactory::CreateLoaderAndStart(
    mojo::PendingReceiver<network::mojom::URLLoader> loader,
    int32_t request_id,
    uint32_t options,
    const network::ResourceRequest& request,
    mojo::PendingRemote<network::mojom::URLLoaderClient> client,
    const net::MutableNetworkTrafficAnnotationTag& traffic_annotation) {
  auto throttles = throttles_getter_.Run(request);
  if (throttles.empty()) {
    target_factory_->CreateLoaderAndStart(std::move(loader), request_id,
                                          options, request, std::move(client),
                                          traffic_annotation);
    return;
  }

  auto throttled_request =
      std::make_unique<ThrottledRequest>(std::move(client));
  ThrottledRequest* raw_request = throttled_request.get();
  auto self = mojo::MakeSelfOwnedReceiver(std::move(throttled_request),
                                          std::move(loader), task_runner_);
  raw_request->Start(std::move(self), target_factory_, std::move(throttles),
                     request_id, options, request, traffic_annotation);
}

void ThrottlingURLLoaderFactory::Clone(
    mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver) {
  Bind(std::move(receiver), target_factory_, task_runner_, throttles_getter_);
}

}  // namespace brave_shields
