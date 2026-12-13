/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_AD_BLOCK_REPLACE_BODY_HANDLER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_AD_BLOCK_REPLACE_BODY_HANDLER_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/types/optional_ref.h"
#include "brave/components/body_sniffer/body_sniffer_url_loader.h"
#include "brave/components/brave_shields/core/common/ad_block_replace_rules.mojom.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "third_party/blink/public/common/tokens/tokens.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace network {
struct ResourceRequest;
}  // namespace network

namespace brave_shields {

// Rewrites the body of a subresource according to the `$replace` rules of the
// adblock engine. The engine lives in the browser process, so the handler asks
// it for the rules that apply to the request as soon as the request starts,
// which is long before the response is received. The handler does not decide
// which rules apply; it only executes the ones it is given.
//
// Lives on the main thread, like the frame whose browser connection it uses.
class AdBlockReplaceBodyHandler final : public body_sniffer::BodyHandler {
 public:
  explicit AdBlockReplaceBodyHandler(
      const blink::LocalFrameToken& local_frame_token);
  ~AdBlockReplaceBodyHandler() override;

  AdBlockReplaceBodyHandler(const AdBlockReplaceBodyHandler&) = delete;
  AdBlockReplaceBodyHandler& operator=(const AdBlockReplaceBodyHandler&) =
      delete;

  // body_sniffer::BodyHandler:
  bool OnRequest(network::ResourceRequest* request) override;
  bool ShouldProcess(const GURL& response_url,
                     network::mojom::URLResponseHead* response_head,
                     bool* defer) override;
  void OnBeforeSending() override;
  void OnComplete() override;
  Action OnBodyUpdated(const std::string& body, bool is_complete) override;
  bool IsTransformer() const override;
  void Transform(std::string body,
                 base::OnceCallback<void(std::string)> on_complete) override;
  void UpdateResponseHead(
      network::mojom::URLResponseHead* response_head) override;

 private:
  void QueryReplaceRules(const GURL& url);
  void OnReceiveReplaceRules(std::vector<mojom::ReplaceRulePtr> rules);

  const blink::LocalFrameToken local_frame_token_;
  int resource_type_ = 0;
  std::string method_;
  std::optional<url::Origin> request_initiator_;

  // The URL |rules_| was asked for. It differs from the URL of the response
  // if the request was redirected.
  GURL queried_url_;
  bool rules_received_ = false;
  std::vector<mojom::ReplaceRulePtr> rules_;
  // Set if the body was received before the rules.
  base::OnceClosure on_rules_received_;
  bool body_too_large_ = false;

  base::WeakPtrFactory<AdBlockReplaceBodyHandler> weak_factory_{this};
};

// Returns the throttle that rewrites the bodies of the subresources of a frame.
// Returns null for any other request: documents are not rewritten, and the
// frame's connection to the browser is only available on the main thread.
std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateAdBlockReplaceThrottle(
    base::optional_ref<const blink::LocalFrameToken> local_frame_token,
    const network::ResourceRequest& request);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_AD_BLOCK_REPLACE_BODY_HANDLER_H_
