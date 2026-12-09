/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_RESPONSE_BODY_REWRITER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_RESPONSE_BODY_REWRITER_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "brave/components/brave_shields/core/common/ad_block_replace_rules.mojom.h"

namespace brave_shields {

// Applies |rules| to |body| in order, with V8's String.prototype.replace.
//
// Returns nullopt if the current thread has no V8 isolate. The caller then
// keeps the original body. A rule that is invalid or fails to run is skipped.
std::optional<std::string> RewriteResponseBody(
    const std::vector<mojom::ReplaceRulePtr>& rules,
    std::string_view body);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_RENDERER_RESPONSE_BODY_REWRITER_H_
