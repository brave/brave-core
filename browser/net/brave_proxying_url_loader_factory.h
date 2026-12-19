/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_NET_BRAVE_PROXYING_URL_LOADER_FACTORY_H_
#define BRAVE_BROWSER_NET_BRAVE_PROXYING_URL_LOADER_FACTORY_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/unique_ptr_adapters.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/ref_counted_delete_on_sequence.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/elapsed_timer.h"
#include "brave/browser/net/resource_context_data.h"
#include "brave/browser/net/url_context.h"
#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/base/completion_once_callback.h"
#include "net/base/net_errors.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/http_request_headers_update_params.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/early_hints.mojom-forward.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {
class BrowserContext;
class RenderFrameHost;
class NavigationHandle;
}  // namespace content

// Cargoculted from WebRequestProxyingURLLoaderFactory and
// signin::ProxyingURLLoaderFactory.
//
// NOTE: FollowRedirect()'s validation against an unsolicited/malformed call
// (see `deferred_redirect_url_` and `RejectFollowRedirect()` below) is ported
// from WebRequestProxyingURLLoaderFactory::InProgressRequest::FollowRedirect()
// (crbug.com/497494634). Re-diff against it when rebasing.
template <template <typename> class T>
class BraveProxyingURLLoaderFactory : public network::mojom::URLLoaderFactory {
 public:
  using DisconnectCallback =
      base::OnceCallback<void(BraveProxyingURLLoaderFactory*)>;

  class InProgressRequest : public network::mojom::URLLoader,
                            public network::mojom::URLLoaderClient {
   public:
    InProgressRequest(
        BraveProxyingURLLoaderFactory& factory,
        uint64_t request_id,
        int32_t network_service_request_id,
        content::GlobalRenderFrameHostToken render_frame_token,
        uint32_t options,
        const network::ResourceRequest& request,
        content::BrowserContext* browser_context,
        const net::MutableNetworkTrafficAnnotationTag& traffic_annotation,
        mojo::PendingReceiver<network::mojom::URLLoader> loader_receiver,
        mojo::PendingRemote<network::mojom::URLLoaderClient> client,
        scoped_refptr<base::SequencedTaskRunner>
            navigation_response_task_runner);
    InProgressRequest(const InProgressRequest&) = delete;
    InProgressRequest& operator=(const InProgressRequest&) = delete;
    ~InProgressRequest() override;

    void Restart();

    // Records on the navigation's NavigationHandle (if this request belongs to
    // one) that its next redirect was authorized by us, so the eventual
    // navigation loader doesn't reject it as unsafe.
    void AuthorizeBypassRedirectChecks();

    // True when the redirect we are about to forward was already authorized on
    // the navigation's NavigationHandle by an inner proxy, i.e. the WebRequest
    // proxy synthesizing an extension or DNR redirect. Those redirects are
    // trusted and must not be re-checked here, as the authorization is
    // consumed further up by the navigation loader.
    bool IsBypassRedirectChecksAuthorized() const;

    // Called when ThrottlingURLLoader disconnects our proxied_loader_receiver_.
    // For redirect-restart disconnects (kFollowRedirectReason), we forward the
    // same disconnect reason to target_loader_ so that any inner proxy layer
    // (e.g. WebRequestProxyingURLLoaderFactory) also receives the signal and
    // can clean up its request-ID bookkeeping before the restarted loader
    // registers the same ID. Without this propagation the inner proxy's
    // AssociateProxyWithRequestId check fails on the new request, causing the
    // navigation to hang. See
    // https://github.com/brave/brave-browser/issues/56271.
    void OnLoaderDisconnected(uint32_t custom_reason,
                              const std::string& description);

    // network::mojom::URLLoader:
    void FollowRedirect(
        network::HttpRequestHeadersUpdateParams headers_update_params,
        const std::optional<GURL>& new_url) override;
    void SetPriority(net::RequestPriority priority,
                     int32_t intra_priority_value) override;

    // network::mojom::URLLoaderClient:
    void OnReceiveEarlyHints(
        network::mojom::EarlyHintsPtr early_hints) override;
    void OnReceiveResponse(
        network::mojom::URLResponseHeadPtr response_head,
        mojo::ScopedDataPipeConsumerHandle body,
        std::optional<mojo_base::BigBuffer> cached_metadata) override;
    void OnReceiveRedirect(
        const net::RedirectInfo& redirect_info,
        network::mojom::URLResponseHeadPtr response_head) override;
    void OnUploadProgress(int64_t current_position,
                          int64_t total_size,
                          OnUploadProgressCallback callback) override;
    void OnTransferSizeUpdated(int32_t transfer_size_diff) override;
    void OnComplete(const network::URLLoaderCompletionStatus& status) override;

   private:
    void CreateBraveRequestInfo();
    // These two methods combined form the implementation of Restart().
    void UpdateRequestInfo();
    void RestartInternal();

    void ContinueToBeforeSendHeaders(int error_code);
    void ContinueToSendHeaders(int error_code);
    void ContinueToStartRequest(int error_code);
    void ContinueToResponseStarted(int error_code);
    void ContinueToBeforeRedirect(const net::RedirectInfo& redirect_info,
                                  int error_code);
    void HandleResponseOrRedirectHeaders(
        net::CompletionOnceCallback continuation);
    void OnRequestError(const network::URLLoaderCompletionStatus& status);
    void HandleBeforeRequestRedirect();

    // Terminates a request whose client violated the URLLoader contract for
    // FollowRedirect(), and reports `reason` as a bad message if the client is
    // a renderer process. Deletes `this`.
    void RejectFollowRedirect(
        std::string_view reason,
        net::Error error_code = net::ERR_INVALID_ARGUMENT);

    base::ElapsedTimer elapsed_timer_;

    std::unique_ptr<brave::BraveRequestInfo> ctx_owned_;
    T<brave::BraveRequestInfo> ctx_;
    const raw_ref<BraveProxyingURLLoaderFactory> factory_;
    network::ResourceRequest request_;
    brave_shields::ShieldsSettingsOrigin settings_origin_;
    const std::optional<url::Origin> original_initiator_;
    const uint64_t request_id_;
    const int32_t network_service_request_id_;

    const content::GlobalRenderFrameHostToken render_frame_token_;
    const uint32_t options_;

    raw_ptr<content::BrowserContext> browser_context_ = nullptr;
    const net::MutableNetworkTrafficAnnotationTag traffic_annotation_;

    // This is our proxy's receiver that will talk to the original client. It
    // will take over the passed in PendingReceiver.
    mojo::Receiver<network::mojom::URLLoader> proxied_loader_receiver_;
    // This is the original client.
    mojo::Remote<network::mojom::URLLoaderClient> target_client_;

    // This is our proxy's client that will talk to originally targeted loader.
    mojo::Receiver<network::mojom::URLLoaderClient> proxied_client_receiver_;
    // This is the original receiver the original client meant to talk to.
    mojo::Remote<network::mojom::URLLoader> target_loader_;

    // NOTE: This is state which ExtensionWebRequestEventRouter needs to have
    // persisted across some phases of this request -- namely between
    // |OnHeadersReceived()| and request completion or restart. Pointers to
    // these fields are stored in a |BlockedRequest| (created and owned by
    // ExtensionWebRequestEventRouter) through much of the request's lifetime.
    // That code supports both Network Service and non-Network Service behavior,
    // which is why this weirdness exists here.
    std::optional<mojo_base::BigBuffer> cached_metadata_;
    network::mojom::URLResponseHeadPtr current_response_head_;
    mojo::ScopedDataPipeConsumerHandle current_response_body_;
    scoped_refptr<net::HttpResponseHeaders> override_headers_;
    // A redirect *requested by an extension/onHeadersReceived handler*, which
    // this class then synthesizes. Not to be confused with
    // `deferred_redirect_url_` below.
    GURL redirect_url_;

    // The target of a redirect already forwarded to `target_client_` via
    // OnReceiveRedirect(), but not yet followed. Must be set for a legitimate
    // call to FollowRedirect(). See RejectFollowRedirect().
    std::optional<GURL> deferred_redirect_url_;

    // This stores the parameters to FollowRedirect that came from
    // the client. That way we can combine it with any other changes that
    // extensions made to headers in their callbacks.
    struct FollowRedirectParams {
      FollowRedirectParams();
      FollowRedirectParams(const FollowRedirectParams&) = delete;
      FollowRedirectParams& operator=(const FollowRedirectParams&) = delete;
      ~FollowRedirectParams();
      std::vector<std::string> removed_headers;
      net::HttpRequestHeaders modified_headers;
      net::HttpRequestHeaders modified_cors_exempt_headers;
      std::optional<GURL> new_url;
    };
    std::unique_ptr<FollowRedirectParams> pending_follow_redirect_params_;

    // A task runner that should be used for the request when non-null. Non-null
    // for a navigation request, or for a main frame's subresource request under
    // content's `kSubresourceLoaderProxyTaskQueue`.
    scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner_;

    base::WeakPtrFactory<InProgressRequest> weak_factory_;
  };

  // Constructor public for testing purposes. New instances should be created
  // by calling MaybeProxyRequest().
  BraveProxyingURLLoaderFactory(
      BraveRequestHandler<T>& request_handler,
      content::BrowserContext* browser_context,
      content::GlobalRenderFrameHostToken render_frame_token,
      network::URLLoaderFactoryBuilder& factory_builder,
      content::ContentBrowserClient::URLLoaderFactoryType
          url_loader_factory_type,
      const url::Origin& request_initiator,
      const net::IsolationInfo& isolation_info,
      std::optional<int64_t> navigation_id,
      scoped_refptr<RequestIDGenerator> request_id_generator,
      DisconnectCallback on_disconnect,
      scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner,
      content::NavigationHandle* committing_document = nullptr,
      const base::SupportsUserData::Data* worker_context = nullptr);

  BraveProxyingURLLoaderFactory(const BraveProxyingURLLoaderFactory&) = delete;
  BraveProxyingURLLoaderFactory& operator=(
      const BraveProxyingURLLoaderFactory&) = delete;

  ~BraveProxyingURLLoaderFactory() override;

  // Returns the created proxy, if any.
  static BraveProxyingURLLoaderFactory* MaybeProxyRequest(
      content::BrowserContext* browser_context,
      content::RenderFrameHost* render_frame_host,
      network::URLLoaderFactoryBuilder& factory_builder,
      content::ContentBrowserClient::URLLoaderFactoryType
          url_loader_factory_type,
      const url::Origin& request_initiator,
      const net::IsolationInfo& isolation_info,
      std::optional<int64_t> navigation_id,
      scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner,
      content::NavigationHandle* committing_document = nullptr,
      const base::SupportsUserData::Data* worker_context = nullptr);

  // network::mojom::URLLoaderFactory:
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> loader_receiver,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation)
      override;
  void Clone(mojo::PendingReceiver<network::mojom::URLLoaderFactory>
                 loader_receiver) override;

  // Set when an inner proxy (e.g. WebRequest) may authorize redirects that
  // would otherwise be unsafe. Navigations use NavigationHandle instead.
  void set_bypass_redirect_checks(bool bypass) {
    bypass_redirect_checks_ = bypass;
  }

 private:
  friend class base::DeleteHelper<BraveProxyingURLLoaderFactory>;
  friend class base::RefCountedDeleteOnSequence<BraveProxyingURLLoaderFactory>;

  void OnTargetFactoryError();
  void OnProxyBindingError();
  void RemoveRequest(InProgressRequest* request);

  void MaybeRemoveProxy();

  const raw_ref<BraveRequestHandler<T>> request_handler_;
  raw_ptr<content::BrowserContext> browser_context_ = nullptr;
  const content::GlobalRenderFrameHostToken render_frame_token_;
  const content::ContentBrowserClient::URLLoaderFactoryType
      url_loader_factory_type_;
  const url::Origin request_initiator_;
  const net::IsolationInfo isolation_info_;
  const std::optional<brave_shields::ShieldsSettingsOrigin> settings_origin_;
  const std::optional<int64_t> navigation_id_;
  bool bypass_redirect_checks_ = false;

  mojo::ReceiverSet<network::mojom::URLLoaderFactory> proxy_receivers_;
  mojo::Remote<network::mojom::URLLoaderFactory> target_factory_;

  std::set<std::unique_ptr<InProgressRequest>, base::UniquePtrComparator>
      requests_;

  scoped_refptr<RequestIDGenerator> request_id_generator_;

  DisconnectCallback disconnect_callback_;

  // A task runner that should be used for requests when non-null. Non-null for
  // a navigation factory, or for a main frame's subresource factory under
  // content's `kSubresourceLoaderProxyTaskQueue`.
  scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner_;

  base::WeakPtrFactory<BraveProxyingURLLoaderFactory> weak_factory_;
};

#endif  // BRAVE_BROWSER_NET_BRAVE_PROXYING_URL_LOADER_FACTORY_H_
