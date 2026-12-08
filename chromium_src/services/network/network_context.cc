/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <string>

#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/notreached.h"
#include "net/http/http_auth.h"
#include "net/http/http_auth_preferences.h"
#include "net/http/http_auth_scheme.h"
#include "net/url_request/url_request_context.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "url/scheme_host_port.h"

namespace network {
namespace {

// Converts NetworkContextParams.tor_mode for the request context, which the
// host resolver reads to block .onion lookups. Called from the plaster in the
// NetworkContext constructor.
net::URLRequestContext::TorMode ToURLRequestContextTorMode(
    mojom::TorMode tor_mode) {
  switch (tor_mode) {
    case mojom::TorMode::kEnabled:
      return net::URLRequestContext::TorMode::kEnabled;
    case mojom::TorMode::kDisabled:
      return net::URLRequestContext::TorMode::kDisabled;
  }
  NOTREACHED();
}

// Allows only Basic and Digest, so no page can start Negotiate or NTLM, which
// run in the OS outside the Tor proxy. Called from the plaster in
// NetworkContext::OnHttpAuthDynamicParamsChanged().
void RestrictHttpAuthSchemesForTor(net::HttpAuthPreferences& preferences) {
  preferences.SetAllowedSchemes(base::flat_set<std::string>(
      {net::kBasicAuthScheme, net::kDigestAuthScheme}));
  preferences.set_http_auth_scheme_filter(base::BindRepeating(
      [](const url::SchemeHostPort&, net::HttpAuth::Target) { return false; }));
}

}  // namespace
}  // namespace network

#include <services/network/network_context.cc>
