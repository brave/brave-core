/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/url_sanitizer/core/browser/url_sanitizer_service.h"

#include <optional>
#include <vector>

#include "base/check.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "brave/components/url_filtering/stripper.h"
#include "extensions/common/url_pattern.h"
#include "url/gurl.h"

namespace brave {

namespace {
std::optional<extensions::URLPatternSet> CreateURLPatternSetFromList(
    const base::ListValue* value) {
  if (!value) {
    return std::nullopt;
  }
  extensions::URLPatternSet result;
  std::string error;
  bool valid = result.Populate(
      *value, URLPattern::SCHEME_HTTP | URLPattern::SCHEME_HTTPS, false,
      &error);
  if (!valid) {
    VLOG(1) << "Unable to create url pattern:" << error;
    return std::nullopt;
  }
  return result;
}

URLSanitizerService::Config ParseConfig(
    const URLSanitizerComponentInstaller::RawConfig& raw_config) {
  auto parsed_json = base::JSONReader::ReadAndReturnValueWithError(
      raw_config.matchers, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!parsed_json.has_value()) {
    VLOG(1) << "Error parsing feature JSON [matchers]: "
            << parsed_json.error().message;
    return {};
  }
  const base::ListValue* list = parsed_json->GetIfList();
  if (!list) {
    return {};
  }

  URLSanitizerService::Config config;
  config.rules.reserve(list->size());
  for (const auto& rule_raw : *list) {
    auto rule = url_filtering::schema::Rule::FromValue(rule_raw);
    if (!rule.has_value()) {
      VLOG(1) << "Error parsing rule [matchers]: " << rule.error();
      continue;
    }
    config.rules.push_back(std::move(rule.value()));
  }

  parsed_json = base::JSONReader::ReadAndReturnValueWithError(
      raw_config.permissions, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!parsed_json.has_value()) {
    VLOG(1) << "Error parsing feature JSON [permission]: "
            << parsed_json.error().message;
    return config;
  }

  const auto* permissions = parsed_json->GetIfDict();
  if (!permissions) {
    return config;
  }

  config.permissions.js_api =
      CreateURLPatternSetFromList(parsed_json->GetDict().FindList("js_api"))
          .value_or(extensions::URLPatternSet());

  return config;
}

}  // namespace

URLSanitizerService::Permissions::Permissions() = default;
URLSanitizerService::Permissions::Permissions(Permissions&&) = default;
URLSanitizerService::Permissions::~Permissions() = default;
URLSanitizerService::Permissions& URLSanitizerService::Permissions::operator=(
    Permissions&&) = default;

URLSanitizerService::Config::Config() = default;
URLSanitizerService::Config::Config(Config&&) = default;
URLSanitizerService::Config::~Config() = default;
URLSanitizerService::Config& URLSanitizerService::Config::operator=(Config&&) =
    default;

URLSanitizerService::URLSanitizerService() = default;

URLSanitizerService::~URLSanitizerService() = default;

#if BUILDFLAG(IS_ANDROID)
mojo::PendingRemote<url_sanitizer::mojom::UrlSanitizerService>
URLSanitizerService::MakeRemote() {
  mojo::PendingRemote<url_sanitizer::mojom::UrlSanitizerService> remote;
  receivers_.Add(this, remote.InitWithNewPipeAndPassReceiver());
  return remote;
}
#endif  // # BUILDFLAG(IS_ANDROID)

void URLSanitizerService::SanitizeURL(const std::string& url,
                                      SanitizeURLCallback callback) {
  const auto& sanitized_url = SanitizeURL(GURL(url));
  std::move(callback).Run(sanitized_url.spec());
}

void URLSanitizerService::UpdateConfig(Config config) {
  config_ = std::move(config);
  if (initialization_callback_for_testing_) {
    std::move(initialization_callback_for_testing_).Run();
  }
}

GURL URLSanitizerService::SanitizeURL(const GURL& initial_url) {
  if (config_.rules.empty() || !initial_url.SchemeIsHTTPOrHTTPS()) {
    return initial_url;
  }
  return url_filtering::StripQueryParameter(
             initial_url, config_.rules,
             url_filtering::UrlStrippingClient::kUrlSanitizer)
      .value_or(initial_url);
}

bool URLSanitizerService::CheckJsPermission(const GURL& page_url) {
  for (const auto& p : config_.permissions.js_api) {
    if (p.MatchesURL(page_url)) {
      return true;
    }
  }
  return false;
}

void URLSanitizerService::OnConfigReady(
    const URLSanitizerComponentInstaller::RawConfig& config) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()}, base::BindOnce(&ParseConfig, config),
      base::BindOnce(&URLSanitizerService::UpdateConfig,
                     weak_factory_.GetWeakPtr()));
}

}  // namespace brave
