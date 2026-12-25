/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_NET_BRAVE_AD_BLOCK_REPLACE_RULES_NETWORK_DELEGATE_HELPER_H_
#define BRAVE_BROWSER_NET_BRAVE_AD_BLOCK_REPLACE_RULES_NETWORK_DELEGATE_HELPER_H_

#include "base/memory/scoped_refptr.h"
#include "brave/browser/net/url_context.h"

namespace net {
class HttpResponseHeaders;
}  // namespace net

class GURL;

namespace brave {

// Looks up the adblock `$replace` rules for the response and stores them in
// |ctx| (see BraveRequestInfo::TakeReplaceRules()), so they can be attached to
// the response head sent to the renderer.
template <template <typename> class T>
int OnHeadersReceived_AdBlockReplaceRulesWork(
    const net::HttpResponseHeaders* original_response_headers,
    scoped_refptr<net::HttpResponseHeaders>* override_response_headers,
    GURL* allowed_unsafe_redirect_url,
    const brave::ResponseCallback& next_callback,
    T<brave::BraveRequestInfo> ctx);

}  // namespace brave

#endif  // BRAVE_BROWSER_NET_BRAVE_AD_BLOCK_REPLACE_RULES_NETWORK_DELEGATE_HELPER_H_
