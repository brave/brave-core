/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/renderer/ad_block_replace_body_handler.h"

#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/values.h"
#include "brave/components/brave_shields/content/renderer/response_body_rewriter.h"
#include "services/network/public/mojom/url_response_head.mojom.h"

namespace brave_shields {

namespace {

constexpr size_t kMaxBodySize = 10 * 1024 * 1024;

std::string Rewrite(base::ListValue rules, std::string body) {
  if (std::optional<std::string> rewritten = RewriteResponseBody(rules, body)) {
    return std::move(*rewritten);
  }
  return body;
}

}  // namespace

AdBlockReplaceBodyHandler::AdBlockReplaceBodyHandler(
    scoped_refptr<base::SequencedTaskRunner> main_thread_task_runner)
    : main_thread_task_runner_(std::move(main_thread_task_runner)) {}

AdBlockReplaceBodyHandler::~AdBlockReplaceBodyHandler() = default;

bool AdBlockReplaceBodyHandler::OnRequest(network::ResourceRequest* request) {
  return true;
}

bool AdBlockReplaceBodyHandler::ShouldProcess(
    const GURL& response_url,
    network::mojom::URLResponseHead* response_head,
    bool* defer) {
  if (!response_head || !response_head->brave_body_replace_rules ||
      response_head->brave_body_replace_rules->empty()) {
    return false;
  }
  rules_ = response_head->brave_body_replace_rules->Clone();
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
  return is_complete ? Action::kComplete : Action::kContinue;
}

bool AdBlockReplaceBodyHandler::IsTransformer() const {
  // A transformer can only complete once the entire body is received. Once the
  // body is too large it won't be rewritten, so stop being one to let the
  // sniffer pass the body through without buffering the rest.
  return !body_too_large_;
}

void AdBlockReplaceBodyHandler::Transform(
    std::string body,
    base::OnceCallback<void(std::string)> on_complete) {
  base::OnceCallback<std::string()> rewrite =
      base::BindOnce(&Rewrite, std::move(rules_), std::move(body));
  if (!main_thread_task_runner_ ||
      main_thread_task_runner_->RunsTasksInCurrentSequence()) {
    std::move(on_complete).Run(std::move(rewrite).Run());
    return;
  }
  main_thread_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, std::move(rewrite), std::move(on_complete));
}

void AdBlockReplaceBodyHandler::UpdateResponseHead(
    network::mojom::URLResponseHead* response_head) {
  response_head->brave_body_replace_rules.reset();
}

}  // namespace brave_shields
