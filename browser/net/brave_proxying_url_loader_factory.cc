/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/net/brave_proxying_url_loader_factory.h"

#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "base/byte_size.h"
#include "base/check.h"
#include "base/check_op.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/metrics/histogram_macros.h"
#include "brave/browser/net/brave_request_handler.h"
#include "brave/browser/net/resource_context_data.h"
#include "brave/browser/net/url_context.h"
#include "brave/components/brave_shields/content/browser/adblock_stub_response.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/common/url_utils.h"
#include "mojo/public/cpp/system/data_pipe_producer.h"
#include "mojo/public/cpp/system/string_data_source.h"
#include "net/base/completion_repeating_callback.h"
#include "net/cookies/site_for_cookies.h"
#include "net/http/http_util.h"
#include "net/url_request/redirect_info.h"
#include "net/url_request/redirect_util.h"
#include "net/url_request/url_request.h"
#include "services/network/public/cpp/parsed_headers.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/mojom/early_hints.mojom.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "third_party/blink/public/common/loader/throttling_url_loader.h"
#include "url/origin.h"

namespace {

// Helper struct for crafting responses.
struct WriteData {
  base::WeakPtr<network::mojom::URLLoaderClient> client;
  std::string data;
  std::unique_ptr<mojo::DataPipeProducer> producer;
};

void OnWrite(std::unique_ptr<WriteData> write_data, MojoResult result) {
  if (result != MOJO_RESULT_OK || !write_data->client) {
    return;
  }

  network::URLLoaderCompletionStatus status(net::OK);
  status.encoded_data_length = base::ByteSize(write_data->data.size());
  status.encoded_body_length = base::ByteSize(write_data->data.size());
  status.decoded_body_length = base::ByteSize(write_data->data.size());
  write_data->client->OnComplete(status);
}

// Creates simulated net::RedirectInfo when an extension redirects a request,
// behaving like a redirect response was actually returned by the remote server.
net::RedirectInfo CreateRedirectInfo(
    const network::ResourceRequest& original_request,
    const GURL& new_url,
    int response_code,
    const std::optional<std::string>& referrer_policy_header) {
  // Workaround for a bug in Chromium (crbug.com/1097681).
  // download_utils.cc do not set update_first_party_url_on_redirect to true
  // for new ResourceRequests, but we can mitigate it by looking at
  // |is_outermost_main_frame| which is true for navigations and downloads.
  const bool update_first_party_url_on_redirect =
      (original_request.update_first_party_url_on_redirect ||
       original_request.is_outermost_main_frame);
  return net::RedirectInfo::ComputeRedirectInfo(
      original_request.method, original_request.url,
      original_request.site_for_cookies,
      update_first_party_url_on_redirect
          ? net::RedirectInfo::FirstPartyURLPolicy::UPDATE_URL_ON_REDIRECT
          : net::RedirectInfo::FirstPartyURLPolicy::NEVER_CHANGE_URL,
      original_request.referrer_policy, original_request.referrer.spec(),
      original_request.request_initiator, response_code, new_url,
      referrer_policy_header, false /* insecure_scheme_was_upgraded */,
      false /* copy_fragment */,
      false /* is_signed_exchange_fallback_redirect */);
}

}  // namespace

template <template <typename> class T>
BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::FollowRedirectParams::FollowRedirectParams() =
    default;
template <template <typename> class T>
BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::FollowRedirectParams::~FollowRedirectParams() =
    default;

template <template <typename> class T>
BraveProxyingURLLoaderFactory<T>::InProgressRequest::InProgressRequest(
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
    scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner)
    : factory_(factory),
      request_(request),
      original_initiator_(request.request_initiator),
      request_id_(request_id),
      network_service_request_id_(network_service_request_id),
      render_frame_token_(render_frame_token),
      options_(options),
      browser_context_(browser_context),
      traffic_annotation_(traffic_annotation),
      proxied_loader_receiver_(this,
                               std::move(loader_receiver),
                               navigation_response_task_runner),
      target_client_(std::move(client)),
      proxied_client_receiver_(this),
      navigation_response_task_runner_(navigation_response_task_runner),
      weak_factory_(this) {
  // If there is a client error, clean up the request.
  target_client_.set_disconnect_handler(base::BindOnce(
      &BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnRequestError,
      weak_factory_.GetWeakPtr(),
      network::URLLoaderCompletionStatus(net::ERR_ABORTED)));
  proxied_loader_receiver_.set_disconnect_with_reason_handler(
      base::BindOnce(&BraveProxyingURLLoaderFactory<
                         T>::InProgressRequest::OnLoaderDisconnected,
                     weak_factory_.GetWeakPtr()));
}

template <template <typename> class T>
BraveProxyingURLLoaderFactory<T>::InProgressRequest::~InProgressRequest() {
  if (ctx_) {
    factory_->request_handler_->OnURLRequestDestroyed(ctx_);
  }
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::Restart() {
  UpdateRequestInfo();
  RestartInternal();
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::AuthorizeBypassRedirectChecks() {
  if (!factory_->navigation_id_) {
    return;
  }
  if (auto* rfh =
          content::RenderFrameHost::FromFrameToken(render_frame_token_)) {
    content::NavigationHandle::SetBypassRedirectChecksForNextRedirect(
        rfh->GetFrameTreeNodeId(), *factory_->navigation_id_);
  }
}

template <template <typename> class T>
bool BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::IsBypassRedirectChecksAuthorized() const {
  if (!factory_->navigation_id_) {
    return factory_->bypass_redirect_checks_;
  }
  auto* rfh = content::RenderFrameHost::FromFrameToken(render_frame_token_);
  return rfh &&
         content::NavigationHandle::HasBypassRedirectChecksForNextRedirect(
             rfh->GetFrameTreeNodeId(), *factory_->navigation_id_);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnLoaderDisconnected(
    uint32_t custom_reason,
    const std::string& description) {
  if (deferred_redirect_url_ && deferred_redirect_url_->is_valid() &&
      custom_reason == network::mojom::URLLoader::kClientDisconnectReason &&
      description == blink::ThrottlingURLLoader::kFollowRedirectReason) {
    // Propagate the redirect-restart signal to the inner loader
    // (WebRequestProxyingURLLoaderFactory) so it can call
    // DisassociateProxyWithRequestId and allow the next loader to register.
    if (target_loader_.is_bound()) {
      target_loader_.ResetWithReason(custom_reason, description);
    }
    factory_->RemoveRequest(this);
  } else {
    OnRequestError(network::URLLoaderCompletionStatus(net::ERR_ABORTED));
  }
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::UpdateRequestInfo() {
  // TODO(iefremov): Update |ctx_| here and get rid of multiple spots where
  // it is refilled.
}

template <>
void BraveProxyingURLLoaderFactory<
    std::shared_ptr>::InProgressRequest::CreateBraveRequestInfo() {
  ctx_ = brave::BraveRequestInfo::MakeCTX(
      request_, render_frame_token_, request_id_, browser_context_, ctx_.get(),
      original_initiator_, factory_->url_loader_factory_type_,
      factory_->request_initiator_, factory_->isolation_info_);
}

template <>
void BraveProxyingURLLoaderFactory<
    base::WeakPtr>::InProgressRequest::CreateBraveRequestInfo() {
  if (ctx_) {
    factory_->request_handler_->OnURLRequestDestroyed(ctx_);
  }
  ctx_owned_ = brave::BraveRequestInfo::MakeCTX(
      request_, render_frame_token_, request_id_, browser_context_,
      ctx_owned_.get(), original_initiator_, factory_->url_loader_factory_type_,
      factory_->request_initiator_, factory_->isolation_info_);
  ctx_ = ctx_owned_->AsWeakPtr();
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::RestartInternal() {
  elapsed_timer_ = {};

  base::RepeatingCallback<void(int)> continuation =
      base::BindRepeating(&InProgressRequest::ContinueToBeforeSendHeaders,
                          weak_factory_.GetWeakPtr());
  redirect_url_ = GURL();
  CreateBraveRequestInfo();
  int result = factory_->request_handler_->OnBeforeURLRequest(
      ctx_, continuation, &redirect_url_);

  if (result == net::ERR_BLOCKED_BY_CLIENT) {
    // The request was cancelled synchronously. Dispatch an error notification
    // and terminate the request.
    network::URLLoaderCompletionStatus status(result);
    OnRequestError(status);
    return;
  }

  if (result == net::ERR_IO_PENDING) {
    // One or more listeners is blocking, so the request must be paused until
    // they respond. |continuation| above will be invoked asynchronously to
    // continue or cancel the request.
    //
    // We pause the binding here to prevent further client message processing.
    if (proxied_client_receiver_.is_bound()) {
      proxied_client_receiver_.Pause();
    }

    return;
  }
  DCHECK_EQ(net::OK, result);

  continuation.Run(net::OK);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::FollowRedirect(
    network::HttpRequestHeadersUpdateParams headers_update_params,
    const std::optional<GURL>& new_url) {
  // Only follow a redirect this class actually forwarded to the client. A
  // compromised renderer could send an unexpected "FollowRedirect()", which
  // would otherwise swap `request_.url` for the new URL. See
  // crbug.com/497494634.
  //
  // NOTE: RejectFollowRedirect() deletes `this`, so every call site below must
  // return immediately without touching any member state.
  if (!deferred_redirect_url_) {
    RejectFollowRedirect("Unexpected FollowRedirect");
    return;
  }

  // `new_url` lets throttles adjust the redirect destination, but per the
  // network::mojom::URLLoader contract it must be same-origin, same-scheme and
  // credential-free. Kept in sync with CorsURLLoader::FollowRedirect().
  if (new_url && (!new_url->is_valid() ||
                  new_url->scheme() != deferred_redirect_url_->scheme() ||
                  !url::IsSameOriginWith(*new_url, *deferred_redirect_url_))) {
    RejectFollowRedirect("Unexpected new_url in FollowRedirect");
    return;
  }
  if (new_url && (new_url->has_username() || new_url->has_password())) {
    RejectFollowRedirect("new_url with credentials in FollowRedirect");
    return;
  }

  deferred_redirect_url_.reset();

  if (new_url) {
    request_.url = new_url.value();
  }

  for (const std::string& header : headers_update_params.removed_headers) {
    request_.headers.RemoveHeader(header);
  }
  request_.headers.MergeFrom(headers_update_params.modified_headers);

  UpdateRequestInfo();

  if (target_loader_.is_bound()) {
    auto params = std::make_unique<FollowRedirectParams>();
    params->removed_headers = std::move(headers_update_params.removed_headers);
    params->modified_headers =
        std::move(headers_update_params.modified_headers);
    params->modified_cors_exempt_headers =
        std::move(headers_update_params.modified_cors_exempt_headers);
    params->new_url = new_url;
    pending_follow_redirect_params_ = std::move(params);
  }

  RestartInternal();
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::RejectFollowRedirect(
    std::string_view reason,
    net::Error error_code) {
  // This proxy is also used for navigations, service worker script loads and
  // browser-initiated prefetches, whose client lives in the browser process.
  // Reporting a bad message there would take down the browser for what would be
  // a Brave-side bug, so only fail the request in that case. This matches
  // WebRequestProxyingURLLoaderFactory::InProgressRequest::
  // RejectFollowRedirect().
  using URLLoaderFactoryType =
      content::ContentBrowserClient::URLLoaderFactoryType;
  const URLLoaderFactoryType type = factory_->url_loader_factory_type_;
  if (type != URLLoaderFactoryType::kNavigation &&
      type != URLLoaderFactoryType::kServiceWorkerScript &&
      type != URLLoaderFactoryType::kPrefetch) {
    proxied_loader_receiver_.ReportBadMessage(reason);
  }

  // Deletes |this|.
  OnRequestError(network::URLLoaderCompletionStatus(error_code));
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::SetPriority(
    net::RequestPriority priority,
    int32_t intra_priority_value) {
  if (target_loader_.is_bound()) {
    target_loader_->SetPriority(priority, intra_priority_value);
  }
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnReceiveEarlyHints(
    network::mojom::EarlyHintsPtr early_hints) {
  target_client_->OnReceiveEarlyHints(std::move(early_hints));
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnReceiveResponse(
    network::mojom::URLResponseHeadPtr head,
    mojo::ScopedDataPipeConsumerHandle body,
    std::optional<mojo_base::BigBuffer> cached_metadata) {
  current_response_head_ = std::move(head);
  current_response_body_ = std::move(body);
  cached_metadata_ = std::move(cached_metadata);
  ctx_->set_internal_redirect(false);
  HandleResponseOrRedirectHeaders(
      base::BindRepeating(&InProgressRequest::ContinueToResponseStarted,
                          weak_factory_.GetWeakPtr()));
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnReceiveRedirect(
    const net::RedirectInfo& redirect_info,
    network::mojom::URLResponseHeadPtr head) {
  if (!IsBypassRedirectChecksAuthorized() &&
      !content::IsSafeRedirectTarget(request_.url, redirect_info.new_url)) {
    OnRequestError(
        network::URLLoaderCompletionStatus(net::ERR_UNSAFE_REDIRECT));
    return;
  }

  current_response_head_ = std::move(head);
  DCHECK(ctx_);
  ctx_->set_internal_redirect(false);
  HandleResponseOrRedirectHeaders(
      base::BindRepeating(&InProgressRequest::ContinueToBeforeRedirect,
                          weak_factory_.GetWeakPtr(), redirect_info));
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnUploadProgress(
    int64_t current_position,
    int64_t total_size,
    OnUploadProgressCallback callback) {
  target_client_->OnUploadProgress(current_position, total_size,
                                   std::move(callback));
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnTransferSizeUpdated(
    int32_t transfer_size_diff) {
  target_client_->OnTransferSizeUpdated(transfer_size_diff);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnComplete(
    const network::URLLoaderCompletionStatus& status) {
  UMA_HISTOGRAM_TIMES("Brave.ProxyingURLLoader.TotalRequestTime",
                      elapsed_timer_.Elapsed());
  if (status.error_code != net::OK) {
    OnRequestError(status);
    return;
  }
  target_client_->OnComplete(status);

  // Deletes |this|.
  factory_->RemoveRequest(this);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::HandleBeforeRequestRedirect() {
  // The listener requested a redirect. Close the connection with the current
  // URLLoader and inform the URLLoaderClient redirect was generated.
  // To load |redirect_url_|, a new URLLoader will be recreated
  // after receiving FollowRedirect().

  // Forgetting to close the connection with the current URLLoader caused
  // bugs. The latter doesn't know anything about the redirect. Continuing
  // the load with it gives unexpected results. See
  // https://crbug.com/882661#c72.
  proxied_client_receiver_.reset();
  target_loader_.reset();

  constexpr int kInternalRedirectStatusCode = 307;

  net::RedirectInfo redirect_info =
      CreateRedirectInfo(request_, redirect_url_, kInternalRedirectStatusCode,
                         std::nullopt /* referrer_policy_header */);

  network::mojom::URLResponseHeadPtr head =
      network::mojom::URLResponseHead::New();
  std::string headers = absl::StrFormat(
      "HTTP/1.1 %i Internal Redirect\n"
      "Location: %s\n"
      "Non-Authoritative-Reason: WebRequest API\n\n",
      kInternalRedirectStatusCode, redirect_url_.spec());

  // Cross-origin requests need to modify the Origin header to 'null'. Since
  // CorsURLLoader sets |request_initiator| to the Origin request header in
  // NetworkService, we need to modify |request_initiator| here to craft the
  // Origin header indirectly.
  // Following checks implement the step 10 of "4.4. HTTP-redirect fetch",
  // https://fetch.spec.whatwg.org/#http-redirect-fetch
  if (request_.request_initiator &&
      (!url::Origin::Create(redirect_url_)
            .IsSameOriginWith(url::Origin::Create(request_.url)) &&
       !request_.request_initiator->IsSameOriginWith(
           url::Origin::Create(request_.url)))) {
    // Reset the initiator to pretend tainted origin flag of the spec is set.
    request_.request_initiator = url::Origin();
  }
  head->headers = base::MakeRefCounted<net::HttpResponseHeaders>(
      net::HttpUtil::AssembleRawHeaders(headers));
  head->encoded_data_length = 0;
  AuthorizeBypassRedirectChecks();

  current_response_head_ = std::move(head);
  ctx_->set_internal_redirect(true);
  ContinueToBeforeRedirect(redirect_info, net::OK);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::ContinueToBeforeSendHeaders(int error_code) {
  if (error_code != net::OK) {
    OnRequestError(network::URLLoaderCompletionStatus(error_code));
    return;
  }

  if (!redirect_url_.is_empty()) {
    HandleBeforeRequestRedirect();
    return;
  }

  DCHECK(ctx_);
  if (ctx_->new_referrer().has_value()) {
    request_.referrer = ctx_->new_referrer().value();
  }

  if (proxied_client_receiver_.is_bound()) {
    proxied_client_receiver_.Resume();
  }

  // TODO(iefremov): Shorten
  if (ctx_->blocked_by() != brave::kNotBlocked) {
    if (!ctx_->ShouldMockRequest()) {
      OnRequestError(
          network::URLLoaderCompletionStatus(net::ERR_BLOCKED_BY_CLIENT));
      return;
    }

    auto response = network::mojom::URLResponseHead::New();
    std::string response_data;
    brave_shields::MakeStubResponse(ctx_->mock_data_url(), request_, &response,
                                    &response_data);

    // Create a data pipe for transmitting the response.
    mojo::ScopedDataPipeProducerHandle producer;
    mojo::ScopedDataPipeConsumerHandle consumer;
    if (CreateDataPipe(nullptr, producer, consumer) != MOJO_RESULT_OK) {
      OnRequestError(
          network::URLLoaderCompletionStatus(net::ERR_INSUFFICIENT_RESOURCES));
      return;
    }

    // Craft the response.
    target_client_->OnReceiveResponse(std::move(response), std::move(consumer),
                                      std::move(cached_metadata_));

    auto write_data = std::make_unique<WriteData>();
    write_data->client = weak_factory_.GetWeakPtr();
    write_data->data = response_data;
    write_data->producer =
        std::make_unique<mojo::DataPipeProducer>(std::move(producer));

    std::string_view string_piece(write_data->data);
    WriteData* write_data_ptr = write_data.get();
    write_data_ptr->producer->Write(
        std::make_unique<mojo::StringDataSource>(
            string_piece, mojo::StringDataSource::AsyncWritingMode::
                              STRING_STAYS_VALID_UNTIL_COMPLETION),
        base::BindOnce(OnWrite, std::move(write_data)));
    return;
  }

  if (request_.url.SchemeIsHTTPOrHTTPS()) {
    auto continuation = base::BindRepeating(
        &InProgressRequest::ContinueToSendHeaders, weak_factory_.GetWeakPtr());

    CreateBraveRequestInfo();
    int result = factory_->request_handler_->OnBeforeStartTransaction(
        ctx_, continuation, &request_.headers);

    if (result == net::ERR_BLOCKED_BY_CLIENT) {
      // The request was cancelled synchronously. Dispatch an error notification
      // and terminate the request.
      OnRequestError(network::URLLoaderCompletionStatus(result));
      return;
    }

    if (result == net::ERR_IO_PENDING) {
      // One or more listeners is blocking, so the request must be paused until
      // they respond. |continuation| above will be invoked asynchronously to
      // continue or cancel the request.
      //
      // We pause the binding here to prevent further client message processing.
      if (proxied_client_receiver_.is_bound()) {
        proxied_client_receiver_.Pause();
      }
      return;
    }
    DCHECK_EQ(net::OK, result);
  }

  ContinueToSendHeaders(net::OK);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::ContinueToStartRequest(int error_code) {
  if (error_code != net::OK) {
    OnRequestError(network::URLLoaderCompletionStatus(error_code));
    return;
  }

  if (proxied_client_receiver_.is_bound()) {
    proxied_client_receiver_.Resume();
  }

  if (!target_loader_.is_bound() && factory_->target_factory_.is_bound()) {
    // Nothing has cancelled us up to this point, so it's now OK to
    // initiate the real network request.
    uint32_t options = options_;
    factory_->target_factory_->CreateLoaderAndStart(
        target_loader_.BindNewPipeAndPassReceiver(
            navigation_response_task_runner_),
        network_service_request_id_, options, request_,
        proxied_client_receiver_.BindNewPipeAndPassRemote(
            navigation_response_task_runner_),
        traffic_annotation_);
  }

  // From here the lifecycle of this request is driven by subsequent events on
  // either |proxied_loader_receiver_|, |proxied_client_receiver_|.
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::ContinueToSendHeaders(
    int error_code) {
  if (error_code != net::OK) {
    OnRequestError(network::URLLoaderCompletionStatus(error_code));
    return;
  }
  const std::set<std::string>& removed_headers = ctx_->removed_headers();
  const std::set<std::string>& modified_headers = ctx_->modified_headers();

  if (pending_follow_redirect_params_) {
    pending_follow_redirect_params_->removed_headers.insert(
        pending_follow_redirect_params_->removed_headers.end(),
        removed_headers.begin(), removed_headers.end());

    for (auto& modified_header : modified_headers) {
      std::optional<std::string> header_value =
          request_.headers.GetHeader(modified_header);
      CHECK(header_value);
      pending_follow_redirect_params_->modified_headers.SetHeader(
          modified_header, *header_value);
    }

    if (target_loader_.is_bound()) {
      network::HttpRequestHeadersUpdateParams headers_update_params;
      headers_update_params.removed_headers =
          std::move(pending_follow_redirect_params_->removed_headers);
      headers_update_params.modified_headers =
          std::move(pending_follow_redirect_params_->modified_headers);
      headers_update_params.modified_cors_exempt_headers = std::move(
          pending_follow_redirect_params_->modified_cors_exempt_headers);
      target_loader_->FollowRedirect(std::move(headers_update_params),
                                     pending_follow_redirect_params_->new_url);
    }

    // This `.reset()` makes it safe for us to use `std::move` just in the
    // previous block. Bear this in mind when touching this code.
    pending_follow_redirect_params_.reset();
  }

  if (proxied_client_receiver_.is_bound()) {
    proxied_client_receiver_.Resume();
  }
  ContinueToStartRequest(net::OK);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<
    T>::InProgressRequest::ContinueToResponseStarted(int error_code) {
  if (error_code != net::OK) {
    OnRequestError(network::URLLoaderCompletionStatus(error_code));
    return;
  }

  if (override_headers_) {
    current_response_head_->headers = override_headers_;
    // Since we overrode headers we should reparse them:
    // NavigationRequest::ComputePoliciesToCommit uses parsed headers to set
    // CSP, so if we don't reparse our CSP header changes won't work.
    // Clear-Site-Data is stripped from headers sent over mojo, so reparsing
    // can't see it. Keep the network service's decision to ignore
    // Accept-CH/Critical-CH.
    const bool client_hints_ignored =
        current_response_head_->parsed_headers &&
        current_response_head_->parsed_headers
            ->client_hints_ignored_due_to_clear_site_data_header;
    current_response_head_->parsed_headers = network::PopulateParsedHeaders(
        current_response_head_->headers.get(), request_.url);
    if (client_hints_ignored) {
      auto& parsed_headers = current_response_head_->parsed_headers;
      parsed_headers->client_hints_ignored_due_to_clear_site_data_header = true;
      parsed_headers->accept_ch = std::nullopt;
      parsed_headers->critical_ch = std::nullopt;
    }
  }

  std::string redirect_location;
  if (override_headers_ && override_headers_->IsRedirect(&redirect_location)) {
    // The response headers may have been overridden by an |onHeadersReceived|
    // handler and may have been changed to a redirect. We handle that here
    // instead of acting like regular request completion.
    //
    // Note that we can't actually change how the Network Service handles the
    // original request at this point, so our "redirect" is really just
    // generating an artificial |onBeforeRedirect| event and starting a new
    // request to the Network Service. Our client shouldn't know the difference.
    GURL new_url(redirect_location);

    net::RedirectInfo redirect_info = CreateRedirectInfo(
        request_, new_url, override_headers_->response_code(),
        net::RedirectUtil::GetReferrerPolicyHeader(override_headers_.get()));
    AuthorizeBypassRedirectChecks();

    // These will get re-bound if a new request is initiated by
    // |FollowRedirect()|.
    proxied_client_receiver_.reset();
    target_loader_.reset();

    ctx_->set_internal_redirect(true);
    ContinueToBeforeRedirect(redirect_info, net::OK);
    return;
  }

  proxied_client_receiver_.Resume();
  target_client_->OnReceiveResponse(std::move(current_response_head_),
                                    std::move(current_response_body_),
                                    std::move(cached_metadata_));
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::
    ContinueToBeforeRedirect(const net::RedirectInfo& redirect_info,
                             int error_code) {
  if (error_code != net::OK) {
    OnRequestError(network::URLLoaderCompletionStatus(error_code));
    return;
  }

  if (proxied_client_receiver_.is_bound()) {
    proxied_client_receiver_.Resume();
  }

  if (ctx_->internal_redirect()) {
    ctx_->set_redirect_source(GURL());
  } else {
    ctx_->set_redirect_source(request_.url);
  }
  deferred_redirect_url_ = redirect_info.new_url;
  target_client_->OnReceiveRedirect(redirect_info,
                                    std::move(current_response_head_));
  request_.UpdateOnRedirect(redirect_info);

  // The request method can be changed to "GET". In this case we need to
  // reset the request body manually.
  if (request_.method == net::HttpRequestHeaders::kGetMethod) {
    request_.request_body = nullptr;
  }
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::
    HandleResponseOrRedirectHeaders(net::CompletionOnceCallback continuation) {
  override_headers_ = nullptr;
  redirect_url_ = GURL();

  auto split_once_callback = base::SplitOnceCallback(std::move(continuation));
  if (request_.url.SchemeIsHTTPOrHTTPS()) {
    CreateBraveRequestInfo();
    int result = factory_->request_handler_->OnHeadersReceived(
        ctx_, std::move(split_once_callback.first),
        current_response_head_->headers.get(), &override_headers_,
        &redirect_url_);

    if (result == net::ERR_BLOCKED_BY_CLIENT) {
      OnRequestError(network::URLLoaderCompletionStatus(result));
      return;
    }

    if (result == net::ERR_IO_PENDING) {
      // One or more listeners is blocking, so the request must be paused until
      // they respond. |continuation| above will be invoked asynchronously to
      // continue or cancel the request.
      //
      // We pause the binding here to prevent further client message processing.
      proxied_client_receiver_.Pause();
      return;
    }

    DCHECK_EQ(net::OK, result);
  }

  std::move(split_once_callback.second).Run(net::OK);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::InProgressRequest::OnRequestError(
    const network::URLLoaderCompletionStatus& status) {
  // Make a non-const copy of status so that |should_collapse_initiator| can be
  // modified.
  network::URLLoaderCompletionStatus collapse_status(status);

  if (base::FeatureList::IsEnabled(
          ::brave_shields::features::kBraveAdblockCollapseBlockedElements) &&
      ctx_->blocked_by() == brave::kAdBlocked) {
    collapse_status.should_collapse_initiator = true;
  }

  target_client_->OnComplete(collapse_status);

  // Deletes |this|.
  factory_->RemoveRequest(this);
}

template <template <typename> class T>
BraveProxyingURLLoaderFactory<T>::BraveProxyingURLLoaderFactory(
    BraveRequestHandler<T>& request_handler,
    content::BrowserContext* browser_context,
    content::GlobalRenderFrameHostToken render_frame_token,
    network::URLLoaderFactoryBuilder& factory_builder,
    content::ContentBrowserClient::URLLoaderFactoryType url_loader_factory_type,
    const url::Origin& request_initiator,
    const net::IsolationInfo& isolation_info,
    std::optional<int64_t> navigation_id,
    scoped_refptr<RequestIDGenerator> request_id_generator,
    DisconnectCallback on_disconnect,
    scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner)
    : request_handler_(request_handler),
      browser_context_(browser_context),
      render_frame_token_(render_frame_token),
      url_loader_factory_type_(url_loader_factory_type),
      request_initiator_(request_initiator),
      isolation_info_(isolation_info),
      navigation_id_(navigation_id),
      request_id_generator_(request_id_generator),
      disconnect_callback_(std::move(on_disconnect)),
      navigation_response_task_runner_(
          std::move(navigation_response_task_runner)),
      weak_factory_(this) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  DCHECK(proxy_receivers_.empty());
  DCHECK(!target_factory_.is_bound());

  auto [receiver, target_factory] = factory_builder.Append();

  target_factory_.Bind(std::move(target_factory));
  target_factory_.set_disconnect_handler(
      base::BindOnce(&BraveProxyingURLLoaderFactory::OnTargetFactoryError,
                     base::Unretained(this)));

  proxy_receivers_.Add(this, std::move(receiver),
                       navigation_response_task_runner_);
  proxy_receivers_.set_disconnect_handler(
      base::BindRepeating(&BraveProxyingURLLoaderFactory::OnProxyBindingError,
                          base::Unretained(this)));
}

template <template <typename> class T>
BraveProxyingURLLoaderFactory<T>::~BraveProxyingURLLoaderFactory() = default;

// static
template <template <typename> class T>
BraveProxyingURLLoaderFactory<T>*
BraveProxyingURLLoaderFactory<T>::MaybeProxyRequest(
    content::BrowserContext* browser_context,
    content::RenderFrameHost* render_frame_host,
    network::URLLoaderFactoryBuilder& factory_builder,
    content::ContentBrowserClient::URLLoaderFactoryType url_loader_factory_type,
    const url::Origin& request_initiator,
    const net::IsolationInfo& isolation_info,
    std::optional<int64_t> navigation_id,
    scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  return ResourceContextData<T>::StartProxying(
      browser_context,
      render_frame_host ? render_frame_host->GetGlobalFrameToken()
                        : content::GlobalRenderFrameHostToken(),
      factory_builder, url_loader_factory_type, request_initiator,
      isolation_info, navigation_id, navigation_response_task_runner);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::CreateLoaderAndStart(
    mojo::PendingReceiver<network::mojom::URLLoader> loader_receiver,
    int32_t request_id,
    uint32_t options,
    const network::ResourceRequest& request,
    mojo::PendingRemote<network::mojom::URLLoaderClient> client,
    const net::MutableNetworkTrafficAnnotationTag& traffic_annotation) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  // The request ID doesn't really matter in the Network Service path. It just
  // needs to be unique per-BrowserContext so request handlers can make sense of
  // it. Note that |network_service_request_id_| by contrast is not necessarily
  // unique, so we don't use it for identity here.
  const uint64_t brave_request_id = request_id_generator_->Generate();

  auto result = requests_.emplace(std::make_unique<InProgressRequest>(
      *this, brave_request_id, request_id, render_frame_token_, options,
      request, browser_context_, traffic_annotation, std::move(loader_receiver),
      std::move(client), navigation_response_task_runner_));
  (*result.first)->Restart();
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::Clone(
    mojo::PendingReceiver<network::mojom::URLLoaderFactory> loader_receiver) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  // As upstream's `WebRequestProxyingURLLoaderFactory`, clones of a subresource
  // factory stay on its task runner, so they don't wait behind the UI thread's
  // default queue.
  proxy_receivers_.Add(this, std::move(loader_receiver),
                       url_loader_factory_type_ ==
                               content::ContentBrowserClient::
                                   URLLoaderFactoryType::kDocumentSubResource
                           ? navigation_response_task_runner_
                           : nullptr);
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::OnTargetFactoryError() {
  // Stop calls to CreateLoaderAndStart() when |target_factory_| is invalid.
  target_factory_.reset();
  proxy_receivers_.Clear();
  MaybeRemoveProxy();
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::OnProxyBindingError() {
  MaybeRemoveProxy();
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::RemoveRequest(
    InProgressRequest* request) {
  auto it = requests_.find(request);
  DCHECK(it != requests_.end());
  requests_.erase(it);

  MaybeRemoveProxy();
}

template <template <typename> class T>
void BraveProxyingURLLoaderFactory<T>::MaybeRemoveProxy() {
  // We can delete this factory only when there are no active requests and no
  // remaining URLLoaderFactory receivers. Active requests may be waiting on
  // asynchronous Shields callbacks; keep |target_factory_| alive so they can
  // resume and create their target URLLoader even after the last factory
  // receiver disconnects.
  if (!requests_.empty() || !proxy_receivers_.empty()) {
    return;
  }

  // Deletes |this|.
  std::move(disconnect_callback_).Run(this);
}

template class BraveProxyingURLLoaderFactory<std::shared_ptr>;
template class BraveProxyingURLLoaderFactory<base::WeakPtr>;
