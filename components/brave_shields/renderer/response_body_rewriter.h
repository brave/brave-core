/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_RENDERER_RESPONSE_BODY_REWRITER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_RENDERER_RESPONSE_BODY_REWRITER_H_

#include <optional>
#include <string>
#include <string_view>

namespace brave_shields {

// Applies the rules from |rules_json| to |body| in order, with V8's
// String.prototype.replace. |rules_json| comes from
// network::mojom::URLResponseHead::brave_body_replace_rules and has the shape
//   {"rules": [{"pattern": "...", "flags": "g", "replacement": "..."}]}
//
// Returns nullopt if |rules_json| is invalid or the current thread has no V8
// isolate. The caller then keeps the original body. A rule that is invalid or
// fails to run is skipped.
std::optional<std::string> RewriteResponseBody(std::string_view rules_json,
                                               std::string_view body);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_RENDERER_RESPONSE_BODY_REWRITER_H_
