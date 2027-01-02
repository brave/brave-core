/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/common/content_hash_body_handler.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/metrics/histogram_functions.h"
#include "base/strings/strcat.h"
#include "brave/components/body_sniffer/body_sniffer_throttle.h"
#include "brave/components/brave_shields/core/common/content_hash_size_filter.h"
#include "net/base/net_errors.h"
#include "net/http/http_response_headers.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_response_head.mojom.h"

namespace brave_shields {

namespace {

// Recorded once per held body. Persisted to logs; don't renumber.
enum class ContentHashResult {
  kOversize = 0,
  kAllowed = 1,
  kBlocked = 2,
  kReplaced = 3,
  kSizeMismatch = 4,
  kPrefixMismatch = 5,
  kMaxValue = kPrefixMismatch,
};

}  // namespace

ContentHashBodyHandler::CheckRequest::CheckRequest() = default;
ContentHashBodyHandler::CheckRequest::CheckRequest(CheckRequest&&) = default;
ContentHashBodyHandler::CheckRequest&
ContentHashBodyHandler::CheckRequest::operator=(CheckRequest&&) = default;
ContentHashBodyHandler::CheckRequest::~CheckRequest() = default;

ContentHashBodyHandler::ContentHashBodyHandler(
    base::WeakPtr<body_sniffer::BodySnifferThrottle> throttle,
    CheckCallback check,
    uint64_t max_size,
    MayMatchSize may_match_size,
    std::string_view histogram_prefix,
    MayMatchPrefix may_match_prefix)
    : throttle_(std::move(throttle)),
      check_(std::move(check)),
      max_size_(max_size),
      may_match_size_(may_match_size),
      may_match_prefix_(may_match_prefix),
      histogram_prefix_(histogram_prefix) {}

ContentHashBodyHandler::~ContentHashBodyHandler() = default;

bool ContentHashBodyHandler::OnRequest(network::ResourceRequest* request) {
  url_ = request->url;
  devtools_request_id_ = request->devtools_request_id;
  return true;
}

bool ContentHashBodyHandler::ShouldProcess(
    const GURL& response_url,
    network::mojom::URLResponseHead* response_head,
    bool* defer) {
  // Error pages aren't the script we'd be matching.
  if (response_head && response_head->headers &&
      response_head->headers->response_code() / 100 != 2) {
    return false;
  }
  url_ = response_url;
  if (VLOG_IS_ON(1)) {
    hold_start_ = base::TimeTicks::Now();
  }
  *defer = true;
  return true;
}

body_sniffer::BodyHandler::Action ContentHashBodyHandler::OnBodyUpdated(
    const std::string& body,
    bool is_complete) {
  if (!hold_body_) {
    return Action::kComplete;
  }
  held_bytes_ = body.size();
  if (body.size() > max_size_) {
    // Can't match anything on the list; stop holding and stream the rest.
    hold_body_ = false;
    base::UmaHistogramEnumeration(base::StrCat({histogram_prefix_, ".Result"}),
                                  ContentHashResult::kOversize);
    return Action::kComplete;
  }
  if (!is_complete) {
    // Consult the current snapshot once. A possible match follows the usual
    // completed-size, full digest and browser policy checks.
    if (may_match_prefix_ &&
        body.size() >= ContentHashSizeFilter::kPrefixSize) {
      const auto may_match = std::exchange(may_match_prefix_, nullptr);
      if (!may_match(body)) {
        hold_body_ = false;
        prefix_miss_ = true;
        base::UmaHistogramEnumeration(
            base::StrCat({histogram_prefix_, ".Result"}),
            ContentHashResult::kPrefixMismatch);
        return Action::kComplete;
      }
    }
    return Action::kContinue;
  }
  if (body.empty()) {
    hold_body_ = false;
  } else if (!may_match_size_(body.size())) {
    // Only the complete decoded bytes have a comparable length. Neither a
    // partial buffer nor the response's Content-Length is sufficient.
    hold_body_ = false;
    base::UmaHistogramEnumeration(base::StrCat({histogram_prefix_, ".Result"}),
                                  ContentHashResult::kSizeMismatch);
  }
  return Action::kComplete;
}

void ContentHashBodyHandler::OnBeforeSending() {
  if (!hold_start_.is_null()) {
    const auto elapsed = base::TimeTicks::Now() - hold_start_;
    VLOG(1) << "CARB: release " << (prefix_miss_ ? "prefix" : "normal")
            << " bytes=" << held_bytes_ << " us=" << elapsed.InMicroseconds();
  }
}

bool ContentHashBodyHandler::IsTransformer() const {
  return hold_body_;
}

void ContentHashBodyHandler::Transform(
    std::string body,
    base::OnceCallback<void(std::string)> on_complete) {
  const base::TimeTicks hash_start = base::TimeTicks::Now();
  CheckRequest request;
  request.sha256 = crypto::hash::Sha256(body);
  const base::TimeTicks check_start = base::TimeTicks::Now();
  base::UmaHistogramMicrosecondsTimes(
      base::StrCat({histogram_prefix_, ".HashTime"}), check_start - hash_start);

  request.url = url_;
  request.size = body.size();
  request.devtools_request_id = devtools_request_id_;
  VLOG(1) << "CARB: checking " << url_ << " (" << request.size << " bytes)";
  check_.Run(std::move(request),
             base::BindOnce(&ContentHashBodyHandler::OnChecked,
                            weak_factory_.GetWeakPtr(), std::move(body),
                            std::move(on_complete), check_start));
}

void ContentHashBodyHandler::OnChecked(
    std::string body,
    base::OnceCallback<void(std::string)> on_complete,
    base::TimeTicks check_start,
    mojom::ContentHashAction action,
    const std::optional<std::string>& replacement) {
  // Hash + check (IPC, engine lookup): the latency CARB adds to a held body.
  base::UmaHistogramMicrosecondsTimes(
      base::StrCat({histogram_prefix_, ".CheckTime"}),
      base::TimeTicks::Now() - check_start);
  VLOG(1) << "CARB: " << url_ << " -> " << action;
  const std::string result_histogram =
      base::StrCat({histogram_prefix_, ".Result"});
  switch (action) {
    case mojom::ContentHashAction::kBlock:
      base::UmaHistogramEnumeration(result_histogram,
                                    ContentHashResult::kBlocked);
      if (throttle_) {
        // Fails the load like a network error; `on_complete` is dropped.
        throttle_->CancelWithError(net::ERR_BLOCKED_BY_CLIENT);
        return;
      }
      break;
    case mojom::ContentHashAction::kReplace:
      if (replacement) {
        base::UmaHistogramEnumeration(result_histogram,
                                      ContentHashResult::kReplaced);
        std::move(on_complete).Run(*replacement);
        return;
      }
      break;
    case mojom::ContentHashAction::kAllow:
      break;
  }
  base::UmaHistogramEnumeration(result_histogram, ContentHashResult::kAllowed);
  std::move(on_complete).Run(std::move(body));
}

}  // namespace brave_shields
