// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_wallet/zcash_core/zcash_core_network_blocker.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/memory/scoped_refptr.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "net/base/net_errors.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

namespace {

constexpr char kTestUrl[] = "https://example.com/";

url::Origin CoreOrigin() {
  return url::Origin::Create(GURL(kUntrustedZCashCoreURL));
}

}  // namespace

class ZCashCoreNetworkBlockerTest : public testing::Test {
 protected:
  void SetUp() override { test_factory_.AddResponse(kTestUrl, "ok"); }

  // Runs the blocker on a factory chained to `test_factory_` and returns the
  // net error of a request made through the result.
  int Fetch(const url::Origin& initiator,
            bool is_for_network_service,
            bool expect_blocked) {
    network::URLLoaderFactoryBuilder builder;
    EXPECT_EQ(MaybeBlockZCashCoreNetworkFactory(
                  initiator, is_for_network_service, builder),
              expect_blocked);
    scoped_refptr<network::SharedURLLoaderFactory> factory =
        std::move(builder).Finish(test_factory_.GetSafeWeakWrapper());

    auto request = std::make_unique<network::ResourceRequest>();
    request->url = GURL(kTestUrl);
    auto loader = network::SimpleURLLoader::Create(
        std::move(request), TRAFFIC_ANNOTATION_FOR_TESTS);
    base::test::TestFuture<std::optional<std::string>> body;
    loader->DownloadToString(factory.get(), body.GetCallback(),
                             /*max_body_size=*/1024);
    EXPECT_TRUE(body.Wait());
    return loader->NetError();
  }

  base::test::TaskEnvironment task_environment_;
  network::TestURLLoaderFactory test_factory_;
};

TEST_F(ZCashCoreNetworkBlockerTest, IsZCashCoreOrigin) {
  EXPECT_TRUE(IsZCashCoreOrigin(CoreOrigin()));
  EXPECT_FALSE(
      IsZCashCoreOrigin(url::Origin::Create(GURL(kUntrustedLedgerURL))));
  EXPECT_FALSE(IsZCashCoreOrigin(url::Origin::Create(GURL(kTestUrl))));
  EXPECT_FALSE(IsZCashCoreOrigin(url::Origin()));
}

TEST_F(ZCashCoreNetworkBlockerTest, BlocksNetworkFactoryForCoreOrigin) {
  EXPECT_EQ(Fetch(CoreOrigin(), /*is_for_network_service=*/true,
                  /*expect_blocked=*/true),
            net::ERR_BLOCKED_BY_CLIENT);
  EXPECT_EQ(test_factory_.total_requests(), 0u);
}

TEST_F(ZCashCoreNetworkBlockerTest, IgnoresOtherOrigins) {
  EXPECT_EQ(Fetch(url::Origin::Create(GURL(kTestUrl)),
                  /*is_for_network_service=*/true, /*expect_blocked=*/false),
            net::OK);
  EXPECT_EQ(test_factory_.total_requests(), 1u);
}

// The page's own chrome-untrusted:// resources load through these.
TEST_F(ZCashCoreNetworkBlockerTest, IgnoresNonNetworkFactories) {
  EXPECT_EQ(Fetch(CoreOrigin(), /*is_for_network_service=*/false,
                  /*expect_blocked=*/false),
            net::OK);
  EXPECT_EQ(test_factory_.total_requests(), 1u);
}

}  // namespace brave_wallet
