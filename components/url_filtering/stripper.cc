// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/url_filtering/stripper.h"

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/fixed_flat_map.h"
#include "base/containers/flat_set.h"
#include "base/containers/map_util.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "brave/components/url_filtering/schema_utils.h"
#include "third_party/re2/src/re2/re2.h"

namespace url_filtering {

namespace {

// The "key" is the parameter to remove from the url. This would only get
// removed if the "value" was NOT found in the url.
static constexpr auto kConditionalQueryStringTrackers =
    base::MakeFixedFlatMap<std::string_view, std::string_view>({
        // https://github.com/brave/brave-browser/issues/44341
        {"ck_subscriber_id", "/unsubscribe"},
        // https://github.com/brave/brave-browser/issues/30731
        {"h_sid", "/email/"},
        {"h_slt", "/email/"},
        // https://github.com/brave/brave-browser/issues/9018
        {"mkt_tok", "([uU]nsubscribe|emailWebview)"},
    });

bool IsConditionalTracker(std::string_view param, std::string_view spec) {
  const auto* pattern =
      base::FindOrNull(kConditionalQueryStringTrackers, param);
  return pattern && !re2::RE2::PartialMatch(spec, pattern->data());
}

}  // namespace

std::optional<GURL> StripQueryParameter(const GURL& url,
                                        base::span<const schema::Rule> rules,
                                        UrlStrippingClient client) {
  if (!url.has_query()) {
    return std::nullopt;
  }

  const std::string& spec = url.spec();
  const base::flat_set<std::string> blocked_params =
      GetBlocklistedParamsForSpec(rules, spec);
  const bool strip_conditional_trackers =
      client == UrlStrippingClient::kQueryFilter;
  if (blocked_params.empty() && !strip_conditional_trackers) {
    return std::nullopt;
  }

  // We are using custom query string parsing code here. See
  // https://github.com/brave/brave-core/pull/13726#discussion_r897712350
  // for more information on why this approach was selected.
  //
  // Split query string by ampersands, remove tracking parameters,
  // then join the remaining query parameters, untouched, back into
  // a single query string.
  const std::vector<std::string_view> tokens = base::SplitStringPiece(
      url.query(), "&", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  std::vector<std::string_view> output_tokens;
  bool did_strip = false;

  // Iterate over all tokens sequentially maintaining their order in the URL.
  for (const auto token : tokens) {
    // Try to parse the token as param=value.
    const auto param_value = base::SplitStringOnce(token, "=");

    // Not a param=value type string, so put it back as it is.
    if (!param_value.has_value()) {
      output_tokens.emplace_back(token);
      continue;
    }

    const auto [param, value] = param_value.value();
    // For cases like "https://example.com/?fbclid=&foo=1",
    // which would have the first |token| set as "fbclid=" which when split
    // around '=' would have an empty value string. Similarly for param and
    // value with a URL like "https://example.com/?=&foo=1".
    if (param.empty() || value.empty()) {
      output_tokens.emplace_back(token);
      continue;
    }

    if (blocked_params.contains(param) ||
        (strip_conditional_trackers && IsConditionalTracker(param, spec))) {
      did_strip = true;
      continue;  // Not adding to output_tokens
    }

    output_tokens.emplace_back(token);
  }

  if (!did_strip) {
    return std::nullopt;
  }

  const std::string clean_query = base::JoinString(output_tokens, "&");
  GURL::Replacements replacements;
  if (clean_query.empty()) {
    replacements.ClearQuery();
  } else {
    replacements.SetQueryStr(clean_query);
  }
  return url.ReplaceComponents(replacements);
}

}  // namespace url_filtering
