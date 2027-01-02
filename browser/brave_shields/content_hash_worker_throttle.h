/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_SHIELDS_CONTENT_HASH_WORKER_THROTTLE_H_
#define BRAVE_BROWSER_BRAVE_SHIELDS_CONTENT_HASH_WORKER_THROTTLE_H_

#include <memory>

namespace blink {
class URLLoaderThrottle;
}  // namespace blink

namespace content {
class BrowserContext;
}  // namespace content

namespace network {
struct ResourceRequest;
}  // namespace network

namespace brave_shields {

// Returns a content-aware resource blocking (CARB) throttle for service,
// dedicated and shared worker main scripts, which the browser fetches, when
// CARB applies; else null. UI thread only.
std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateContentHashWorkerThrottle(
    const network::ResourceRequest& request,
    content::BrowserContext* browser_context);

}  // namespace brave_shields

#endif  // BRAVE_BROWSER_BRAVE_SHIELDS_CONTENT_HASH_WORKER_THROTTLE_H_
