// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/result_codes.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

using FeeFuture = base::test::TestFuture<std::optional<uint64_t>,
                                         const std::optional<std::string>&>;

mojom::ZCashCoreFeeShapePtr TransparentShape() {
  auto shape = mojom::ZCashCoreFeeShape::New();
  shape->transparent_inputs = 1;
  shape->transparent_outputs = 1;
  return shape;
}

}  // namespace

class ZCashCoreBrowserTest : public InProcessBrowserTest {
 public:
  ZCashCoreBrowserTest() {
    feature_list_.InitAndEnableFeature(
        features::kBraveWalletZCashWasmCoreFeature);
  }

 protected:
  ZCashCoreClient* client() {
    auto* wallet = BraveWalletServiceFactory::GetServiceForContext(
        browser()->GetProfile());
    return wallet->GetZcashWalletService()->zcash_core_client();
  }

  content::WebContents* host_web_contents() {
    return static_cast<ZCashCoreHostController*>(
               client()->launcher_for_testing())
        ->GetWebContentsForTesting();
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Fee through the hidden page, Worker and wasm core.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, CalculateFee) {
  ASSERT_TRUE(client());
  FeeFuture fee;
  client()->CalculateFee(TransparentShape(), fee.GetCallback());
  EXPECT_EQ(fee.Get<1>(), std::nullopt);
  // ZIP 317: two logical actions.
  EXPECT_EQ(fee.Get<0>(), 10000u);
  EXPECT_TRUE(client()->IsBoundForTesting());
}

// The seed crosses into the page in shared memory, is wiped there and the
// derived keys match zcash-test-vectors.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, DeriveOrchardAccounts) {
  ASSERT_TRUE(client());
  auto region = base::UnsafeSharedMemoryRegion::Create(32);
  ASSERT_TRUE(region.IsValid());
  auto mapping = region.Map();
  auto seed = mapping.GetMemoryAsSpan<uint8_t>();
  for (size_t i = 0; i < seed.size(); ++i) {
    seed[i] = static_cast<uint8_t>(i);
  }

  base::test::TestFuture<
      std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>,
      const std::optional<std::string>&>
      keys;
  client()->DeriveOrchardAccounts(std::move(region), 32, /*testnet=*/false,
                                  {0, 1}, keys.GetCallback());
  ASSERT_EQ(keys.Get<1>(), std::nullopt);
  const auto& accounts = keys.Get<0>();
  ASSERT_TRUE(accounts);
  ASSERT_EQ(accounts->size(), 2u);
  EXPECT_EQ(base::HexEncodeLower(base::span(accounts->at(0)->fvk).first(12u)),
            "7648764a4567b7165410bc31");
  EXPECT_EQ(accounts->at(0)->spending_key.size(), 32u);

  for (uint8_t byte : seed) {
    EXPECT_EQ(byte, 0) << "seed not wiped by the page";
  }
}

// A killed renderer fails nothing pending forever: the next call relaunches.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, RelaunchesAfterRendererKill) {
  ASSERT_TRUE(client());
  FeeFuture fee;
  client()->CalculateFee(TransparentShape(), fee.GetCallback());
  ASSERT_EQ(fee.Get<0>(), 10000u);

  auto* process = host_web_contents()->GetPrimaryMainFrame()->GetProcess();
  content::RenderProcessHostWatcher exit_watcher(
      process, content::RenderProcessHostWatcher::WATCH_FOR_PROCESS_EXIT);
  process->Shutdown(content::RESULT_CODE_KILLED);
  exit_watcher.Wait();

  FeeFuture fee2;
  client()->CalculateFee(TransparentShape(), fee2.GetCallback());
  EXPECT_EQ(fee2.Get<1>(), std::nullopt);
  EXPECT_EQ(fee2.Get<0>(), 10000u);
}

// The page binds nothing outside the launcher's hidden WebContents.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, NotBoundInRegularTab) {
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(content::NavigateToURL(web_contents,
                                     GURL("chrome-untrusted://zcash-core/")));
  EXPECT_FALSE(client()->IsBoundForTesting());
}

}  // namespace brave_wallet
