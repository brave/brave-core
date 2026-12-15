// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"
#include "brave/components/brave_wallet/browser/internal/hd_key_zip32.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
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
#include "url/gurl.h"

namespace brave_wallet {

namespace {

using KeysFuture = base::test::TestFuture<
    std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>,
    const std::optional<std::string>&>;

// zcash-test-vectors seed: 0x00..0x1f.
std::array<uint8_t, 32> TestSeed() {
  std::array<uint8_t, 32> seed;
  for (size_t i = 0; i < seed.size(); ++i) {
    seed[i] = static_cast<uint8_t>(i);
  }
  return seed;
}

}  // namespace

class ZCashCoreBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    auto launcher =
        std::make_unique<ZCashCoreHostController>(browser()->profile());
    launcher_ = launcher.get();
    client_ = std::make_unique<ZCashCoreClient>(std::move(launcher));
  }

  void TearDownOnMainThread() override {
    launcher_ = nullptr;
    client_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  ZCashCoreClient* client() { return client_.get(); }

  content::WebContents* host_web_contents() {
    return launcher_->GetWebContentsForTesting();
  }

  // Whether `bytes` occur in the wasm core's linear memory.
  bool CoreMemoryContains(base::span<const uint8_t> bytes) {
    base::ListValue pattern;
    for (uint8_t byte : bytes) {
      pattern.Append(byte);
    }
    return content::EvalJs(
               host_web_contents(),
               content::JsReplace("zcashCoreMemoryContainsForTesting($1)",
                                  std::move(pattern)))
        .ExtractBool();
  }

 private:
  raw_ptr<ZCashCoreHostController> launcher_ = nullptr;
  std::unique_ptr<ZCashCoreClient> client_;
};

// The seed does not linger in the core's memory; the derived keys match
// zcash-test-vectors and the browser's own derivation.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, DeriveOrchardAccounts) {
  const auto seed = TestSeed();
  KeysFuture keys;
  client()->DeriveOrchardAccounts(seed, /*testnet=*/false, {0, 1},
                                  keys.GetCallback());
  ASSERT_EQ(keys.Get<1>(), std::nullopt);
  const auto& accounts = keys.Get<0>();
  ASSERT_TRUE(accounts);
  ASSERT_EQ(accounts->size(), 2u);
  EXPECT_EQ(base::HexEncodeLower(base::span(accounts->at(0)->fvk).first(12u)),
            "7648764a4567b7165410bc31");

  auto root = HDKeyZip32::GenerateFromSeed(seed);
  ASSERT_TRUE(root);
  root = root->DeriveHardenedChild(kZip32Purpose);
  ASSERT_TRUE(root);
  root = root->DeriveHardenedChild(static_cast<uint32_t>(mojom::CoinType::ZEC));
  ASSERT_TRUE(root);
  for (uint32_t account : {0u, 1u}) {
    SCOPED_TRACE(account);
    auto native = root->DeriveHardenedChild(account);
    ASSERT_TRUE(native);
    const auto& derived = *accounts->at(account);
    EXPECT_EQ(derived.account, account);
    EXPECT_EQ(derived.fvk, base::ToVector(native->GetFullViewKey()));
    EXPECT_EQ(derived.spending_key, base::ToVector(native->GetSpendingKey()));
    EXPECT_EQ(derived.external_address,
              base::ToVector(*native->GetDiversifiedAddress(
                  0, OrchardAddressKind::External)));
    EXPECT_EQ(derived.internal_address,
              base::ToVector(*native->GetDiversifiedAddress(
                  0, OrchardAddressKind::Internal)));
  }

  // The probe itself works: it finds a message from the core's data segment
  // (secret.rs).
  EXPECT_TRUE(
      CoreMemoryContains(base::byte_span_from_cstring("secret too large")));
  EXPECT_FALSE(CoreMemoryContains(seed)) << "seed left in the core's memory";
}

// A killed renderer fails nothing pending forever: the next call relaunches.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, RelaunchesAfterRendererKill) {
  const auto seed = TestSeed();
  KeysFuture keys;
  client()->DeriveOrchardAccounts(seed, /*testnet=*/false, {0},
                                  keys.GetCallback());
  ASSERT_TRUE(keys.Get<0>());

  auto* process = host_web_contents()->GetPrimaryMainFrame()->GetProcess();
  content::RenderProcessHostWatcher exit_watcher(
      process, content::RenderProcessHostWatcher::WATCH_FOR_PROCESS_EXIT);
  process->Shutdown(content::RESULT_CODE_KILLED);
  exit_watcher.Wait();

  KeysFuture keys2;
  client()->DeriveOrchardAccounts(seed, /*testnet=*/true, {0},
                                  keys2.GetCallback());
  EXPECT_EQ(keys2.Get<1>(), std::nullopt);
  ASSERT_TRUE(keys2.Get<0>());
  // Testnet keys differ from mainnet ones.
  EXPECT_NE(keys2.Get<0>()->at(0)->fvk, keys.Get<0>()->at(0)->fvk);
}

// The page binds nothing outside the launcher's hidden WebContents.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, NotBoundInRegularTab) {
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(
      content::NavigateToURL(web_contents, GURL(kUntrustedZCashCoreURL)));
  EXPECT_FALSE(client()->IsBoundForTesting());
}

}  // namespace brave_wallet
