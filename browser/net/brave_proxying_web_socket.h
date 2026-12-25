/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_NET_BRAVE_PROXYING_WEB_SOCKET_H_
#define BRAVE_BROWSER_NET_BRAVE_PROXYING_WEB_SOCKET_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "brave/browser/net/resource_context_data.h"
#include "brave/browser/net/url_context.h"
#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"
#include "content/public/browser/content_browser_client.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "services/network/public/mojom/websocket.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {
class BrowserContext;
}  // namespace content

// Ensures that all web socket requests go through Brave network request
// handling framework. Cargoculted from |WebRequestProxyingWebSocket|.
template <template <typename> class T>
class BraveProxyingWebSocket
    : public network::mojom::WebSocketHandshakeClient,
      public network::mojom::WebSocketAuthenticationHandler,
      public network::mojom::TrustedHeaderClient {
 public:
  using WebSocketFactory = content::ContentBrowserClient::WebSocketFactory;
  using DisconnectCallback = base::OnceCallback<void(BraveProxyingWebSocket*)>;

  BraveProxyingWebSocket(WebSocketFactory factory,
                         const network::ResourceRequest& request,
                         content::GlobalRenderFrameHostToken render_frame_token,
                         content::BrowserContext* browser_context,
                         scoped_refptr<RequestIDGenerator> request_id_generator,
                         BraveRequestHandler<T>& handler,
                         DisconnectCallback on_disconnect,
                         std::optional<brave_shields::ShieldsSettingsOrigin>
                             document_settings_origin = std::nullopt);
  BraveProxyingWebSocket(const BraveProxyingWebSocket&) = delete;
  BraveProxyingWebSocket& operator=(const BraveProxyingWebSocket&) = delete;
  ~BraveProxyingWebSocket() override;

  // `render_frame_token` is default-constructed when the initiator is a shared
  // or service worker (no frame). In that case `initiator_origin` is the only
  // origin source. `document_settings_origin` is the key of the document that
  // opened the WebSocket, unset without a frame.
  static BraveProxyingWebSocket* ProxyWebSocket(
      content::BrowserContext* browser_context,
      content::GlobalRenderFrameHostToken render_frame_token,
      const url::Origin& initiator_origin,
      content::ContentBrowserClient::WebSocketFactory factory,
      const GURL& url,
      const net::SiteForCookies& site_for_cookies,
      const std::optional<std::string>& user_agent,
      std::optional<brave_shields::ShieldsSettingsOrigin>
          document_settings_origin);

  void Start(mojo::PendingRemote<network::mojom::WebSocketHandshakeClient>
                 handshake_client,
             mojo::PendingRemote<network::mojom::TrustedHeaderClient>
                 trusted_header_client = mojo::NullRemote());

  content::ContentBrowserClient::WebSocketFactory CreateWebSocketFactory();
  bool proxy_has_extra_headers();

  // network::mojom::WebSocketHandshakeClient methods:
  void OnOpeningHandshakeStarted(
      network::mojom::WebSocketHandshakeRequestPtr request) override;
  void OnFailure(const std::string& message,
                 int32_t net_error,
                 int32_t response_code) override;
  void OnConnectionEstablished(
      mojo::PendingRemote<network::mojom::WebSocket> websocket,
      mojo::PendingReceiver<network::mojom::WebSocketClient> client_receiver,
      network::mojom::WebSocketHandshakeResponsePtr response,
      mojo::ScopedDataPipeConsumerHandle readable,
      mojo::ScopedDataPipeProducerHandle writable) override;

  // network::mojom::WebSocketAuthenticationHandler method:
  void OnAuthRequired(const net::AuthChallengeInfo& auth_info,
                      const scoped_refptr<net::HttpResponseHeaders>& headers,
                      const net::IPEndPoint& remote_endpoint,
                      OnAuthRequiredCallback callback) override;

  // network::mojom::TrustedHeaderClient methods:
  void OnBeforeSendHeaders(const GURL& request_url,
                           const net::HttpRequestHeaders& headers,
                           OnBeforeSendHeadersCallback callback) override;
  void OnHeadersReceived(const std::string& headers,
                         const ::net::IPEndPoint& remote_endpoint,
                         const std::optional<net::SSLInfo>& ssl_info,
                         OnHeadersReceivedCallback callback) override;

 private:
  void CreateBraveRequestInfo();
  void WebSocketFactoryRun(
      const GURL& url,
      std::vector<network::mojom::HttpHeaderPtr> additional_headers,
      mojo::PendingRemote<network::mojom::WebSocketHandshakeClient>
          handshake_client,
      mojo::PendingRemote<network::mojom::WebSocketAuthenticationHandler>
          auth_handler,
      mojo::PendingRemote<network::mojom::TrustedHeaderClient>
          trusted_header_client);

  void OnBeforeSendHeadersComplete(int error_code);
  void OnBeforeRequestComplete(int error_code);
  void ContinueToStartRequest(int error_code);
  void OnHeadersReceivedComplete(int error_code);
  void ContinueToHeadersReceived();
  void ContinueToCompleted();
  void OnBeforeSendHeadersCompleteFromProxy(
      int error_code,
      const std::optional<net::HttpRequestHeaders>& headers,
      std::optional<base::DictValue> extended_net_log_events = std::nullopt);
  void OnHeadersReceivedCompleteFromProxy(
      int error_code,
      const std::optional<std::string>& headers,
      const std::optional<GURL>& url);

  void PauseIncomingMethodCallProcessing();
  void ResumeIncomingMethodCallProcessing();
  void OnError(int result);
  void OnMojoConnectionError(uint32_t custom_reason,
                             const std::string& description);

  const raw_ref<BraveRequestHandler<T>> request_handler_;
  // Ownership of BraveRequestInfo when T is WeakPtr
  std::unique_ptr<brave::BraveRequestInfo> ctx_owned_;
  T<brave::BraveRequestInfo> ctx_;

  const content::GlobalRenderFrameHostToken render_frame_token_;
  const std::optional<brave_shields::ShieldsSettingsOrigin>
      document_settings_origin_;
  content::ContentBrowserClient::WebSocketFactory factory_;
  const raw_ptr<content::BrowserContext> browser_context_;
  scoped_refptr<RequestIDGenerator> request_id_generator_;
  mojo::Remote<network::mojom::WebSocketHandshakeClient>
      forwarding_handshake_client_;
  mojo::Receiver<network::mojom::WebSocketHandshakeClient>
      receiver_as_handshake_client_;
  mojo::Receiver<network::mojom::WebSocketAuthenticationHandler>
      receiver_as_auth_handler_;
  mojo::Receiver<network::mojom::TrustedHeaderClient>
      receiver_as_header_client_;

  network::ResourceRequest request_;
  network::mojom::URLResponseHead response_;
  scoped_refptr<net::HttpResponseHeaders> override_headers_;
  mojo::PendingRemote<network::mojom::WebSocket> websocket_;
  mojo::PendingReceiver<network::mojom::WebSocketClient> client_receiver_;
  network::mojom::WebSocketHandshakeResponsePtr handshake_response_;
  mojo::ScopedDataPipeConsumerHandle readable_;
  mojo::ScopedDataPipeProducerHandle writable_;

  GURL redirect_url_;
  bool is_done_ = false;
  uint64_t request_id_ = 0;

  // chrome websocket proxy
  GURL proxy_url_;
  mojo::Remote<network::mojom::WebSocketAuthenticationHandler>
      proxy_auth_handler_;
  mojo::Remote<network::mojom::TrustedHeaderClient>
      proxy_trusted_header_client_;

  OnHeadersReceivedCallback on_headers_received_callback_;
  OnBeforeSendHeadersCallback on_before_send_headers_callback_;
  DisconnectCallback on_disconnect_;

  base::WeakPtrFactory<BraveProxyingWebSocket> weak_factory_{this};
};

#endif  // BRAVE_BROWSER_NET_BRAVE_PROXYING_WEB_SOCKET_H_
