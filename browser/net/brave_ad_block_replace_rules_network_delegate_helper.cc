/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/net/brave_ad_block_replace_rules_network_delegate_helper.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/net/url_context.h"
#include "brave/components/brave_shields/content/browser/ad_block_request_type_util.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine_wrapper.h"
#include "brave/components/brave_shields/core/browser/ad_block_replace_rule.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "content/public/browser/browser_thread.h"
#include "net/base/net_errors.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave {

namespace {

std::optional<base::ListValue> GetReplaceRulesOnTaskRunner(
    const url::Origin& first_party_origin,
    const GURL& request_url,
    blink::mojom::ResourceType resource_type,
    const std::string& method,
    brave_shields::AdBlockEngineWrapper* engine_wrapper) {
  const std::vector<adblock::ReplaceRule> rules =
      engine_wrapper->GetReplaceRules(
          request_url, brave_shields::ToAdBlockRequestType(resource_type),
          first_party_origin, method);
  if (rules.empty()) {
    return std::nullopt;
  }

  base::ListValue result;
  for (const auto& rule : rules) {
    base::DictValue dict;
    dict.Set("pattern", rule.pattern);
    dict.Set("replacement", rule.replacement);
    dict.Set("flags", rule.flags);
    result.Append(std::move(dict));
  }
  return result;
}

template <template <typename> class T>
void OnReceiveReplaceRules(const ResponseCallback& next_callback,
                           T<BraveRequestInfo> ctx,
                           std::optional<base::ListValue> replace_rules) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  if (ctx) {
    ctx->set_replace_rules(std::move(replace_rules));
  }

  next_callback.Run();
}

}  // namespace

template <template <typename> class T>
int OnHeadersReceived_AdBlockReplaceRulesWork(
    const net::HttpResponseHeaders* response_headers,
    scoped_refptr<net::HttpResponseHeaders>* override_response_headers,
    GURL* allowed_unsafe_redirect_url,
    const brave::ResponseCallback& next_callback,
    T<brave::BraveRequestInfo> ctx) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  DCHECK(ctx);

  // Drop the rules found for a previous response of this request (redirect).
  ctx->set_replace_rules(std::nullopt);

  if (!response_headers || !ctx->allow_brave_shields() || ctx->allow_ads()) {
    return net::OK;
  }

  // Use request initiator as the first party origin if it's not a main frame
  // request or it's opaque.
  const bool use_initiator_origin =
      ctx->request_initiator() &&
      (ctx->resource_type() != blink::mojom::ResourceType::kMainFrame ||
       ctx->request_initiator()->opaque());
  const url::Origin first_party_origin =
      use_initiator_origin ? *ctx->request_initiator()
                           : url::Origin::Create(ctx->request_url());

  auto* ad_block_service = g_brave_browser_process->ad_block_service();
  ad_block_service->AsyncCallAndReplyWithResult<std::optional<base::ListValue>>(
      base::BindOnce(&GetReplaceRulesOnTaskRunner, first_party_origin,
                     ctx->request_url(), ctx->resource_type(), ctx->method()),
      base::BindOnce(&OnReceiveReplaceRules<T>, next_callback, ctx));
  return net::ERR_IO_PENDING;
}

template int OnHeadersReceived_AdBlockReplaceRulesWork<std::shared_ptr>(
    const net::HttpResponseHeaders*,
    scoped_refptr<net::HttpResponseHeaders>*,
    GURL*,
    const brave::ResponseCallback&,
    std::shared_ptr<brave::BraveRequestInfo>);

template int OnHeadersReceived_AdBlockReplaceRulesWork<base::WeakPtr>(
    const net::HttpResponseHeaders*,
    scoped_refptr<net::HttpResponseHeaders>*,
    GURL*,
    const brave::ResponseCallback&,
    base::WeakPtr<brave::BraveRequestInfo>);

}  // namespace brave
