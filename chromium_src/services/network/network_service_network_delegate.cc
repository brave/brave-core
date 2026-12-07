/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "services/network/network_service_network_delegate.h"

#include "base/feature_list.h"
#include "net/base/features.h"
#include "net/base/isolation_info.h"
#include "net/url_request/device_bound_session_mode.h"
#include "net/url_request/url_request.h"
#include "services/network/cookie_settings.h"

namespace network {
namespace {

// Device Bound Sessions (DBSC) must follow Brave's real third-party cookie
// policy, not the ephemeral-storage allowance. Brave serves third-party cookies
// from ephemeral storage, so the DBSC bound-cookie checks (which go through the
// network delegate's cookie methods) would otherwise see cookies as allowed and
// let a device-bound session be registered, queried, and refreshed in a
// third-party context. Because the DBSC session store is keyed only by the
// embedded site (not the top-level site), that session id/key would be shared
// across every top-level site the resource is embedded in. When the request
// resolves to ephemeral storage we disable DBSC for it entirely, which matches
// upstream behavior when third-party cookies are blocked.
void MaybeDisableDeviceBoundSessionForEphemeralStorage(
    net::URLRequest* request,
    const CookieSettings& cookie_settings) {
  if (!request) {
    return;
  }
  if (!base::FeatureList::IsEnabled(
          net::features::kBlockDeviceBoundSessionInThirdParty)) {
    return;
  }
  if (cookie_settings.ShouldUseEphemeralStorage(
          request->url(), request->site_for_cookies(),
          request->isolation_info().top_frame_origin())) {
    request->set_device_bound_session_mode(
        net::DeviceBoundSessionMode::kDisabled);
  }
}

}  // namespace
}  // namespace network

#define IsCookieAccessible IsEphemeralCookieAccessible
#define IsPrivacyModeEnabled IsEphemeralPrivacyModeEnabled
#define AnnotateAndMoveUserBlockedCookies \
  AnnotateAndMoveUserBlockedEphemeralCookies

#include <services/network/network_service_network_delegate.cc>

#undef AnnotateAndMoveUserBlockedCookies
#undef IsPrivacyModeEnabled
#undef IsCookieAccessible
