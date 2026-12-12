/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/renderer/ad_block_replace_body_handler.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/fixed_flat_set.h"
#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/body_sniffer/body_sniffer_throttle.h"
#include "brave/components/brave_shields/content/renderer/response_body_rewriter.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "content/public/renderer/render_frame_observer_tracker.h"
#include "content/public/renderer/render_thread.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/blink/public/common/loader/resource_type_util.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom-shared.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
#include "third_party/blink/public/web/web_local_frame.h"

namespace brave_shields {

namespace {

constexpr size_t kMaxBodySize = 10 * 1024 * 1024;

// Keeps the connection to the browser process, one per frame, so that it is
// not set up for every request.
class ReplaceRulesFrameObserver final
    : public content::RenderFrameObserver,
      public content::RenderFrameObserverTracker<ReplaceRulesFrameObserver> {
 public:
  static mojom::AdBlockReplaceRules* GetRemote(
      content::RenderFrame* render_frame) {
    ReplaceRulesFrameObserver* observer = Get(render_frame);
    if (!observer) {
      observer = new ReplaceRulesFrameObserver(render_frame);
    }
    if (!observer->remote_.is_bound()) {
      render_frame->GetBrowserInterfaceBroker().GetInterface(
          observer->remote_.BindNewPipeAndPassReceiver());
    }
    return observer->remote_.get();
  }

 private:
  explicit ReplaceRulesFrameObserver(content::RenderFrame* render_frame)
      : content::RenderFrameObserver(render_frame),
        content::RenderFrameObserverTracker<ReplaceRulesFrameObserver>(
            render_frame) {}

  ~ReplaceRulesFrameObserver() override = default;

  // content::RenderFrameObserver:
  void OnDestruct() override { delete this; }

  mojo::Remote<mojom::AdBlockReplaceRules> remote_;
};

// Like uBlock Origin, binary resources and methods other than GET and POST are
// never rewritten.
bool IsRewritableRequest(const network::ResourceRequest& request) {
  switch (static_cast<blink::mojom::ResourceType>(request.resource_type)) {
    case blink::mojom::ResourceType::kImage:
    case blink::mojom::ResourceType::kFontResource:
    case blink::mojom::ResourceType::kMedia:
    case blink::mojom::ResourceType::kFavicon:
      return false;
    default:
      break;
  }
  return request.method == net::HttpRequestHeaders::kGetMethod ||
         request.method == net::HttpRequestHeaders::kPostMethod;
}

bool IsRewritableMimeType(std::string_view mime_type) {
  static constexpr auto kOtherValidMimeTypes =
      base::MakeFixedFlatSet<std::string_view>({
          "application/dash+xml",
          "application/javascript",
          "application/json",
          "application/mpegurl",
          "application/vnd.api+json",
          "application/vnd.apple.mpegurl",
          "application/vnd.apple.mpegurl.audio",
          "application/x-javascript",
          "application/x-mpegurl",
          "application/xhtml+xml",
          "application/xml",
          "audio/mpegurl",
          "audio/x-mpegurl",
      });
  return mime_type.starts_with("text/") ||
         kOtherValidMimeTypes.contains(mime_type);
}

// Like uBlock Origin, only responses that are text, and not a download, are
// rewritten.
bool IsRewritableResponse(blink::mojom::ResourceType resource_type,
                          const network::mojom::URLResponseHead& head) {
  if (!head.headers || head.headers->response_code() == 0) {
    return false;
  }

  if (std::optional<std::string> disposition =
          head.headers->GetNormalizedHeader("Content-Disposition");
      disposition && !disposition->empty() &&
      !base::StartsWith(*disposition, "inline")) {
    return false;
  }

  std::string mime_type;
  if (!head.headers->GetMimeType(&mime_type)) {
    // The type is inferred from the resource type when there is no header.
    switch (resource_type) {
      case blink::mojom::ResourceType::kScript:
        mime_type = "text/javascript";
        break;
      case blink::mojom::ResourceType::kStylesheet:
        mime_type = "text/css";
        break;
      default:
        mime_type = "text/plain";
        break;
    }
  }
  return IsRewritableMimeType(mime_type);
}

std::string Rewrite(const std::vector<mojom::ReplaceRulePtr>& rules,
                    std::string body) {
  if (std::optional<std::string> rewritten = RewriteResponseBody(rules, body)) {
    return std::move(*rewritten);
  }
  return body;
}

}  // namespace

AdBlockReplaceBodyHandler::AdBlockReplaceBodyHandler(
    const blink::LocalFrameToken& local_frame_token)
    : local_frame_token_(local_frame_token) {}

AdBlockReplaceBodyHandler::~AdBlockReplaceBodyHandler() = default;

bool AdBlockReplaceBodyHandler::OnRequest(network::ResourceRequest* request) {
  if (!request->url.SchemeIsHTTPOrHTTPS() || !IsRewritableRequest(*request)) {
    return false;
  }
  resource_type_ = request->resource_type;
  method_ = request->method;
  request_initiator_ = request->request_initiator;
  QueryReplaceRules(request->url);
  return true;
}

void AdBlockReplaceBodyHandler::QueryReplaceRules(const GURL& url) {
  queried_url_ = url;
  rules_received_ = false;
  rules_.clear();
  // The reply of an earlier query is not valid for this URL.
  weak_factory_.InvalidateWeakPtrs();

  // The frame is looked up now, it may be gone since the request started.
  blink::WebLocalFrame* web_frame =
      blink::WebLocalFrame::FromFrameToken(local_frame_token_);
  content::RenderFrame* render_frame =
      web_frame ? content::RenderFrame::FromWebFrame(web_frame) : nullptr;
  if (!render_frame) {
    rules_received_ = true;
    return;
  }

  // The callback runs with no rules if the connection is lost.
  ReplaceRulesFrameObserver::GetRemote(render_frame)
      ->GetReplaceRules(
          url, resource_type_, method_, request_initiator_,
          mojo::WrapCallbackWithDefaultInvokeIfNotRun(
              base::BindOnce(&AdBlockReplaceBodyHandler::OnReceiveReplaceRules,
                             weak_factory_.GetWeakPtr()),
              std::vector<mojom::ReplaceRulePtr>()));
}

void AdBlockReplaceBodyHandler::OnReceiveReplaceRules(
    std::vector<mojom::ReplaceRulePtr> rules) {
  rules_ = std::move(rules);
  rules_received_ = true;
  if (on_rules_received_) {
    std::move(on_rules_received_).Run();
  }
}

bool AdBlockReplaceBodyHandler::ShouldProcess(
    const GURL& response_url,
    network::mojom::URLResponseHead* response_head,
    bool* defer) {
  if (!response_head || !response_url.SchemeIsHTTPOrHTTPS() ||
      !IsRewritableResponse(
          static_cast<blink::mojom::ResourceType>(resource_type_),
          *response_head)) {
    return false;
  }

  // For now, only explicit utf-8 bodies are considered for replacement.
  if (!response_head->charset.empty() &&
      !base::EqualsCaseInsensitiveASCII(response_head->charset, "utf-8")) {
    return false;
  }

  if (response_url != queried_url_) {
    // The request was redirected.
    QueryReplaceRules(response_url);
  }

  // The reply normally arrives before the response, as the request has to go
  // over the network. If it did not, the response is processed to not block
  // it, and the body is only rewritten, or passed through, once it is known.
  if (rules_received_ && rules_.empty()) {
    return false;
  }
  *defer = true;
  return true;
}

void AdBlockReplaceBodyHandler::OnBeforeSending() {}

void AdBlockReplaceBodyHandler::OnComplete() {}

AdBlockReplaceBodyHandler::Action AdBlockReplaceBodyHandler::OnBodyUpdated(
    const std::string& body,
    bool is_complete) {
  if (body.size() > kMaxBodySize) {
    body_too_large_ = true;
    return Action::kComplete;
  }
  if (rules_received_ && rules_.empty()) {
    // Nothing to rewrite.
    return Action::kComplete;
  }
  return is_complete ? Action::kComplete : Action::kContinue;
}

bool AdBlockReplaceBodyHandler::IsTransformer() const {
  // A transformer can only complete once the entire body is received. Once the
  // body is too large, or known to need no rewriting, it won't be rewritten,
  // so stop being one to let the sniffer pass the body through without
  // buffering the rest.
  return !body_too_large_ && !(rules_received_ && rules_.empty());
}

void AdBlockReplaceBodyHandler::Transform(
    std::string body,
    base::OnceCallback<void(std::string)> on_complete) {
  auto rewrite = base::BindOnce(
      [](base::WeakPtr<AdBlockReplaceBodyHandler> handler, std::string body,
         base::OnceCallback<void(std::string)> on_complete) {
        if (handler) {
          body = Rewrite(handler->rules_, std::move(body));
        }
        std::move(on_complete).Run(std::move(body));
      },
      weak_factory_.GetWeakPtr(), std::move(body), std::move(on_complete));
  if (rules_received_) {
    std::move(rewrite).Run();
    return;
  }
  on_rules_received_ = std::move(rewrite);
}

void AdBlockReplaceBodyHandler::UpdateResponseHead(
    network::mojom::URLResponseHead* response_head) {}

std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateAdBlockReplaceThrottle(
    base::optional_ref<const blink::LocalFrameToken> local_frame_token,
    const network::ResourceRequest& request) {
  if (!local_frame_token.has_value() ||
      !content::RenderThread::IsMainThread() ||
      blink::IsRequestDestinationFrame(request.destination)) {
    return nullptr;
  }
  auto throttle = std::make_unique<body_sniffer::BodySnifferThrottle>(
      base::SequencedTaskRunner::GetCurrentDefault());
  throttle->AddHandler(
      std::make_unique<AdBlockReplaceBodyHandler>(local_frame_token.value()));
  return throttle;
}

}  // namespace brave_shields
