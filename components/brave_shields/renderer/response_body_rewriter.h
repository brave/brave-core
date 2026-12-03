/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_RENDERER_RESPONSE_BODY_REWRITER_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_RENDERER_RESPONSE_BODY_REWRITER_H_

#include <optional>
#include <string>
#include <string_view>

namespace base {
class ListValue;
}  // namespace base

namespace brave_shields {

// Applies |rules| to |body| in order, with V8's String.prototype.replace.
// |rules| comes from network::mojom::URLResponseHead::brave_body_replace_rules
// and is a list of dicts with the keys "pattern", "flags" and "replacement".
// The body is matched as bytes (each byte is one Latin-1 character), so the
// patterns and replacements must be ASCII.
//
// Returns nullopt if the current thread has no V8 isolate. The caller then
// keeps the original body. A rule that is invalid or fails to run is skipped.
std::optional<std::string> RewriteResponseBody(const base::ListValue& rules,
                                               std::string_view body);

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_RENDERER_RESPONSE_BODY_REWRITER_H_
