/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_RENDERER_BRAVE_SHIELDS_CONTENT_HASH_THROTTLE_H_
#define BRAVE_RENDERER_BRAVE_SHIELDS_CONTENT_HASH_THROTTLE_H_

#include <memory>

#include "base/types/optional_ref.h"
#include "third_party/blink/public/common/tokens/tokens.h"

namespace blink {
class URLLoaderThrottle;
}  // namespace blink

namespace network {
struct ResourceRequest;
}  // namespace network

namespace brave_shields {

// Returns a content-aware resource blocking (CARB) throttle for frame script
// requests when CARB applies, else null. The check goes to the frame's
// mojom::ContentHashChecker in the browser. Must be called on the render
// thread.
std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateContentHashThrottle(
    base::optional_ref<const blink::LocalFrameToken> local_frame_token,
    const network::ResourceRequest& request);

}  // namespace brave_shields

#endif  // BRAVE_RENDERER_BRAVE_SHIELDS_CONTENT_HASH_THROTTLE_H_
