/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/net/dns/secure_dns_endpoints.h"

#include <net/base/features.cc>

namespace net::features {

// Kill switch for the CookieJar shared-memory fast path. When disabled,
// RestrictedCookieManager does not hand the renderer a version region, so
// document.cookie always takes the sync IPC path.
BASE_FEATURE(kBraveCookieJarSharedVersion, base::FEATURE_ENABLED_BY_DEFAULT);

BASE_FEATURE(kBraveEphemeralStorageKeepAlive,
             base::FEATURE_ENABLED_BY_DEFAULT);

const base::FeatureParam<int> kBraveEphemeralStorageKeepAliveTimeInSeconds = {
    &kBraveEphemeralStorageKeepAlive,
    "BraveEphemeralStorageKeepAliveTimeInSeconds", 30};

BASE_FEATURE(kBraveFirstPartyEphemeralStorage,
             base::FEATURE_ENABLED_BY_DEFAULT);

// When enabled, Device Bound Sessions (DBSC) are disabled for requests served
// from third-party ephemeral storage. This prevents a device-bound session
// id/key (whose store is keyed only by the embedded site, not the top-level
// site) from being shared across every top-level site a resource is embedded
// in.
BASE_FEATURE(kBlockDeviceBoundSessionInThirdParty,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Partition HSTS state storage by top frame site.
BASE_FEATURE(kBravePartitionHSTS,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Enables HTTPS-Only Mode in Private Windows with Tor by default.
BASE_FEATURE(kBraveTorWindowsHttpsOnly,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Enabled HTTPS by Default.
BASE_FEATURE(kBraveHttpsByDefault,
             "HttpsByDefault",
             base::FEATURE_ENABLED_BY_DEFAULT);

// When enabled, use a fallback DNS over HTTPS (DoH)
// provider when the current DNS provider does not offer Secure DNS.
BASE_FEATURE(kBraveFallbackDoHProvider,
             base::FEATURE_DISABLED_BY_DEFAULT);

constexpr base::FeatureParam<DohFallbackEndpointType>::Option
    kBraveFallbackDoHProviderEndpointOptions[] = {
        {DohFallbackEndpointType::kNone, "none"},
        {DohFallbackEndpointType::kQuad9, "quad9"},
        {DohFallbackEndpointType::kWikimedia, "wikimedia"},
        {DohFallbackEndpointType::kCloudflare, "cloudflare"}};
constexpr base::FeatureParam<DohFallbackEndpointType>
    kBraveFallbackDoHProviderEndpoint{
        &kBraveFallbackDoHProvider, "BraveFallbackDoHProviderEndpoint",
        DohFallbackEndpointType::kNone,
        &kBraveFallbackDoHProviderEndpointOptions};

// Add "Forget by default" cookie blocking mode which cleanups storage after a
// website is closed.
BASE_FEATURE(kBraveForgetFirstPartyStorage,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Ephemeralize third party cookies set during redirects.
BASE_FEATURE(kBraveProvisionalTLDEphemeralLifetime,
             base::FEATURE_ENABLED_BY_DEFAULT);

const base::FeatureParam<int>
    kBraveForgetFirstPartyStorageStartupCleanupDelayInSeconds = {
        &kBraveForgetFirstPartyStorage,
        "BraveForgetFirstPartyStorageStartupCleanupDelayInSeconds", 5};

const base::FeatureParam<bool> kBraveForgetFirstPartyStorageByDefault = {
    &kBraveForgetFirstPartyStorage, "BraveForgetFirstPartyStorageByDefault",
    false};

}  // namespace net::features
