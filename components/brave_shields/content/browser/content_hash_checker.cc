/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/content_hash_checker.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/metrics/histogram_functions.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "brave/components/brave_shields/content/browser/ad_block_request_type_util.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine_wrapper.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "net/base/data_url.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom-shared.h"

namespace brave_shields {

namespace {

using Action = mojom::ContentHashAction;

// Replaces a listed service worker. Valid, and does nothing.
constexpr char kServiceWorkerStub[] =
    "// Brave Shields replaced this service worker: its content matches a "
    "known tracker.\n";

std::optional<content::devtools_instrumentation::AdblockFilterRuleInfo>
ToAdblockFilterRuleInfo(const adblock::FilterRuleInfo* info) {
  if (!info) {
    return std::nullopt;
  }
  content::devtools_instrumentation::AdblockFilterRuleInfo result;
  result.raw_line = std::string(info->raw_line);
  result.source_index = info->source_index;
  result.line_number = info->line_number;
  result.source_title = std::string(info->list_title);
  return result;
}

// Runs on the adblock engine's sequence.
ContentHashChecker::Result CheckOnEngineSequence(
    ContentHashChecker::Request request,
    GURL canonical_url,
    bool force_block,
    AdBlockEngineWrapper* engine) {
  // `previously_matched_rule = true` is the spec's `did_match`: the hash match
  // stands in for a blocking rule, so only exceptions, $important and
  // $redirect rules are evaluated. Always aggressive: a listed copy is acted on
  // whether or not it's first-party (standard mode's 1p unblocking is a URL
  // blocking policy that CARB doesn't adopt for now).
  const auto query = [&](const GURL& url) {
    return engine->ShouldStartRequest(
        url, ToAdBlockRequestType(blink::mojom::ResourceType::kScript),
        request.initiator, "GET", /*aggressive_blocking=*/true,
        /*previously_matched_rule=*/true,
        /*previously_matched_exception=*/false,
        /*previously_matched_important=*/false);
  };

  GURL checked_url = canonical_url;
  adblock::BlockerResult result = query(canonical_url);
  // An exception on the URL the copy was fetched from (often a site fix)
  // still applies unless the canonical URL has an $important rule.
  if (!result.important) {
    adblock::BlockerResult original = query(request.url);
    if (original.has_exception) {
      checked_url = request.url;
      result = std::move(original);
    }
  }

  ContentHashChecker::Result out;
  out.canonical_url = canonical_url;
  if (result.important || (result.matched && !result.has_exception)) {
    std::string mime_type, charset;
    if (force_block) {
      out.action = Action::kBlock;
    } else if (result.redirect.has_value &&
               net::DataURL::Parse(GURL(std::string(result.redirect.value)),
                                   &mime_type, &charset, &out.replacement)) {
      out.action = Action::kReplace;
    } else if (request.kind == ContentHashResourceKind::kServiceWorker) {
      out.action = Action::kReplace;
      out.replacement = kServiceWorkerStub;
    } else {
      out.action = Action::kBlock;
    }
  }

  if (request.want_devtools_info) {
    // Same shape as network-level reports; `checked_url` plays the role it
    // does for CNAME uncloaking.
    content::devtools_instrumentation::AdblockInfo info;
    info.request_url = request.url;
    info.checked_url = checked_url;
    info.source_host = request.initiator.host();
    info.resource_type = blink::mojom::ResourceType::kScript;
    info.aggressive = true;
    info.blocked = out.action != Action::kAllow;
    info.did_match_important_rule = result.important;
    // The hash match stands in for a blocking rule.
    info.did_match_rule = true;
    info.did_match_exception = result.has_exception;
    info.has_mock_data = out.action == Action::kReplace;
    info.filter = ToAdblockFilterRuleInfo(result.filter.get());
    info.exception = ToAdblockFilterRuleInfo(result.exception.get());
    info.content_hash = base::HexEncodeLower(request.sha256);
    out.devtools_info = std::move(info);
  }
  return out;
}

}  // namespace

ContentHashChecker::Request::Request() = default;
ContentHashChecker::Request::Request(const Request&) = default;
ContentHashChecker::Request& ContentHashChecker::Request::operator=(
    const Request&) = default;
ContentHashChecker::Request::~Request() = default;

ContentHashChecker::Result::Result() = default;
ContentHashChecker::Result::Result(Result&&) = default;
ContentHashChecker::Result& ContentHashChecker::Result::operator=(Result&&) =
    default;
ContentHashChecker::Result::~Result() = default;

ContentHashChecker::ContentHashChecker(
    AdBlockService* ad_block_service,
    const ContentHashList* list,
    scoped_refptr<HostContentSettingsMap> settings_map,
    scoped_refptr<content_settings::CookieSettings> cookie_settings)
    : ad_block_service_(ad_block_service),
      list_(list),
      settings_map_(std::move(settings_map)),
      cookie_settings_(std::move(cookie_settings)) {
  CHECK(list_);
}

ContentHashChecker::~ContentHashChecker() = default;

void ContentHashChecker::Check(const Request& request, Callback callback) {
  const GURL& url = request.url;
  const ContentHashList::Entry* entry = list_->Find(request.sha256);
  // Until rules load, `did_match` would find no exceptions and block
  // outright; fail open like URL-based blocking does.
  const bool engine_loaded =
      ad_block_service_ && ad_block_service_->IsDefaultEngineLoaded();
  if (!entry || entry->size != request.size || !engine_loaded ||
      !url.SchemeIsHTTPOrHTTPS()) {
    VLOG(1) << "CARB: allow " << url << " entry=" << !!entry
            << " engine_loaded=" << engine_loaded;
    std::move(callback).Run(Result());
    return;
  }

  const GURL& top_frame_url = request.top_frame_url;
  if (!IsContentHashBlockingEnabled(settings_map_.get(), cookie_settings_.get(),
                                    top_frame_url)) {
    VLOG(1) << "CARB: allow " << url << ": off for " << top_frame_url;
    std::move(callback).Run(Result());
    return;
  }

  // Same scheme and query as the original request. A path-only entry keeps the
  // origin (and partiness); a host+path entry swaps in its host, so partiness
  // is judged against that host.
  GURL::Replacements replacements;
  if (!entry->canonical_host.empty()) {
    replacements.SetHostStr(entry->canonical_host);
    replacements.ClearPort();
  }
  replacements.SetPathStr(entry->canonical_path);
  replacements.ClearRef();
  GURL canonical_url = url.ReplaceComponents(replacements);

  ad_block_service_->AsyncCallAndReplyWithResult<Result>(
      base::BindOnce(&CheckOnEngineSequence, request, canonical_url,
                     features::kContentHashForceBlock.Get()),
      base::BindOnce(
          [](base::WeakPtr<ContentHashChecker> self, GURL url,
             base::TimeTicks start, Callback callback, Result result) {
            base::UmaHistogramMicrosecondsTimes(
                "Brave.Shields.ContentHash.EngineTime",
                base::TimeTicks::Now() - start);
            VLOG(1) << "CARB: engine " << url << " -> " << result.action;
            if (self) {
              std::move(callback).Run(std::move(result));
            }
          },
          weak_factory_.GetWeakPtr(), url, base::TimeTicks::Now(),
          std::move(callback)));
}

}  // namespace brave_shields
