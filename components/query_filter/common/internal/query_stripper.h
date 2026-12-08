// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_QUERY_FILTER_COMMON_INTERNAL_QUERY_STRIPPER_H_
#define BRAVE_COMPONENTS_QUERY_FILTER_COMMON_INTERNAL_QUERY_STRIPPER_H_

#include <optional>
#include <string_view>

#include "base/containers/span.h"
#include "base/functional/function_ref.h"
#include "brave/components/query_filter/common/schema.h"
#include "url/gurl.h"

namespace query_filter {

// Extra check for a non-empty |param| that no rule blocks. Returns true if
// |param| should be stripped.
using ShouldStripParamCallback =
    base::FunctionRef<bool(std::string_view param)>;

// Removes from the query of |url| the params that |rules| block for |url|, and
// those for which |should_strip| returns true. Other parts of |url| are kept
// untouched. Returns the new URL or std::nullopt if nothing was stripped.
std::optional<GURL> StripQueryParameter(
    const GURL& url,
    base::span<const schema::Rule> rules,
    std::optional<ShouldStripParamCallback> should_strip = std::nullopt);

}  // namespace query_filter

#endif  // BRAVE_COMPONENTS_QUERY_FILTER_COMMON_INTERNAL_QUERY_STRIPPER_H_
