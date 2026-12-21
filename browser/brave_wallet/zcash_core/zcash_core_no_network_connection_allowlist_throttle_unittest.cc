// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_wallet/zcash_core/zcash_core_no_network_connection_allowlist_throttle.h"

#include "base/memory/scoped_refptr.h"
#include "base/test/scoped_feature_list.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "net/http/http_response_headers.h"
#include "services/network/public/cpp/connection_allowlist.h"
#include "services/network/public/cpp/features.h"
#include "services/network/public/cpp/parsed_headers.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

namespace {

GURL CoreUrl() {
  return GURL(kUntrustedZCashCoreURL);
}

network::mojom::URLResponseHeadPtr MakeWebUIResponse() {
  auto head = network::mojom::URLResponseHead::New();
  head->headers =
      base::MakeRefCounted<net::HttpResponseHeaders>("HTTP/1.1 200 OK");
  head->headers->SetHeader("Cross-Origin-Embedder-Policy", "require-corp");
  head->parsed_headers =
      network::PopulateParsedHeaders(head->headers.get(), CoreUrl());
  return head;
}

}  // namespace

class ZCashCoreNoNetworkConnectionAllowlistThrottleTest : public testing::Test {
 protected:
  base::test::ScopedFeatureList feature_list_{
      network::features::kConnectionAllowlists};
};

TEST_F(ZCashCoreNoNetworkConnectionAllowlistThrottleTest,
       CreatedForZCashCoreOrigin) {
  EXPECT_TRUE(
      ZCashCoreNoNetworkConnectionAllowlistThrottle::MaybeCreateThrottleFor(
          CoreUrl()));
  EXPECT_TRUE(
      ZCashCoreNoNetworkConnectionAllowlistThrottle::MaybeCreateThrottleFor(
          CoreUrl().Resolve("app.bundle.js")));
}

TEST_F(ZCashCoreNoNetworkConnectionAllowlistThrottleTest,
       NotCreatedForOtherOrigins) {
  EXPECT_FALSE(
      ZCashCoreNoNetworkConnectionAllowlistThrottle::MaybeCreateThrottleFor(
          GURL("chrome-untrusted://other-page/")));
  GURL::Replacements https;
  https.SetSchemeStr("https");
  EXPECT_FALSE(
      ZCashCoreNoNetworkConnectionAllowlistThrottle::MaybeCreateThrottleFor(
          CoreUrl().ReplaceComponents(https)));
}

TEST_F(ZCashCoreNoNetworkConnectionAllowlistThrottleTest,
       NotCreatedWhenFeatureDisabled) {
  feature_list_.Reset();
  feature_list_.InitAndDisableFeature(network::features::kConnectionAllowlists);
  EXPECT_FALSE(
      ZCashCoreNoNetworkConnectionAllowlistThrottle::MaybeCreateThrottleFor(
          CoreUrl()));
}

TEST_F(ZCashCoreNoNetworkConnectionAllowlistThrottleTest,
       AddsEmptyEnforcedAllowlist) {
  ZCashCoreNoNetworkConnectionAllowlistThrottle throttle;
  auto head = MakeWebUIResponse();
  bool defer = false;

  throttle.WillProcessResponse(CoreUrl(), head.get(), &defer);

  EXPECT_EQ(head->headers->GetNormalizedHeader("Connection-Allowlist"),
            "();redirects=block;webrtc=block");
  EXPECT_TRUE(head->parsed_headers.Equals(
      network::PopulateParsedHeaders(head->headers.get(), CoreUrl())));

  const auto& enforced = head->parsed_headers->connection_allowlists.enforced;
  ASSERT_TRUE(enforced.has_value());
  EXPECT_TRUE(enforced->allowlist.empty());
  EXPECT_EQ(enforced->webrtc_behavior,
            network::ConnectionAllowlist::WebRtcBehavior::kBlock);
}

}  // namespace brave_wallet
