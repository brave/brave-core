/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_CHROMIUM_SRC_THIRD_PARTY_BLINK_RENDERER_PLATFORM_LOADER_FETCH_RESPONSE_BODY_REWRITER_H_
#define BRAVE_CHROMIUM_SRC_THIRD_PARTY_BLINK_RENDERER_PLATFORM_LOADER_FETCH_RESPONSE_BODY_REWRITER_H_

#include "mojo/public/cpp/system/data_pipe.h"

namespace base {
class ListValue;
}  // namespace base

namespace blink {

// |rules| comes from network::mojom::URLResponseHead::brave_body_replace_rules,
// see brave_shields::RewriteResponseBody() for its format. The browser process
// decides whether a response is rewritten; this only executes that decision.
//
// Returns |body| untouched if |rules_json| is empty. Otherwise buffers the
// whole |body|, applies the rules and returns a new data pipe yielding the
// result. A body that is larger than 10 MiB is passed through unmodified.
//
// Must be called on a sequence with a current default task runner.
mojo::ScopedDataPipeConsumerHandle MaybeRewriteResponseBody(
    const base::ListValue& rules,
    mojo::ScopedDataPipeConsumerHandle body);

}  // namespace blink

#endif  // BRAVE_CHROMIUM_SRC_THIRD_PARTY_BLINK_RENDERER_PLATFORM_LOADER_FETCH_RESPONSE_BODY_REWRITER_H_
