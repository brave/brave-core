// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/query_filter/common/internal/query_stripper.h"

#include <string>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "brave/components/query_filter/common/internal/schema_utils.h"

namespace query_filter {

std::optional<GURL> StripQueryParameter(
    const GURL& url,
    base::span<const schema::Rule> rules,
    std::optional<ShouldStripParamCallback> should_strip) {
  if (!url.has_query()) {
    return std::nullopt;
  }

  const base::flat_set<std::string> blocked_params =
      GetBlocklistedParamsForSpec(rules, url.spec());
  if (blocked_params.empty() && !should_strip) {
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
        (should_strip && (*should_strip)(param))) {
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

}  // namespace query_filter
