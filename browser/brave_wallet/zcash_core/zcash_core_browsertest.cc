// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/memory/raw_ptr.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_page_binding.h"
#include "brave/browser/ui/webui/brave_wallet/zcash_core/zcash_core_ui.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/common/result_codes.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_wallet {

namespace {

// Must match kMockCallPrefix in zcash_core_page.ts.
constexpr char kMockCallPrefix[] = "zcash-core mock: ";

using MockCallFuture =
    base::test::TestFuture<const std::optional<std::string>&,
                           const std::optional<std::string>&>;

}  // namespace

class ZCashCoreBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    auto launcher = std::make_unique<ZCashCoreHostController>();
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

 private:
  raw_ptr<ZCashCoreHostController> launcher_ = nullptr;
  std::unique_ptr<ZCashCoreClient> client_;
};

// The client launches the hidden page, which answers the call.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, MockCall) {
  MockCallFuture result;
  client()->MockCall("hello", result.GetCallback());

  EXPECT_EQ(result.Get<1>(), std::nullopt);
  EXPECT_EQ(result.Get<0>(), std::string(kMockCallPrefix) + "hello");
  EXPECT_FALSE(client()->IsBoundForTesting());
  EXPECT_FALSE(host_web_contents());
}

IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, RelaunchesAfterRendererKill) {
  MockCallFuture held;
  client()->HoldMockCallForTesting(held.GetCallback());

  // A reply on the same pipe proves the page received the held call.
  MockCallFuture ready;
  client()->MockCall("ready", ready.GetCallback());
  ASSERT_TRUE(ready.Wait());
  ASSERT_EQ(ready.Get<0>(), std::string(kMockCallPrefix) + "ready");
  ASSERT_FALSE(held.IsReady());

  ASSERT_TRUE(host_web_contents());
  EXPECT_EQ(host_web_contents()->GetLastCommittedURL(),
            GURL(kUntrustedZCashCoreURL));
  auto* profile =
      Profile::FromBrowserContext(host_web_contents()->GetBrowserContext());
  ASSERT_TRUE(profile);
  EXPECT_TRUE(profile->IsGuestSession());
  EXPECT_TRUE(profile->IsPrimaryOTRProfile());

  auto* process = host_web_contents()->GetPrimaryMainFrame()->GetProcess();
  content::RenderProcessHostWatcher exit_watcher(
      process, content::RenderProcessHostWatcher::WATCH_FOR_PROCESS_EXIT);
  ASSERT_TRUE(process->Shutdown(content::RESULT_CODE_KILLED));
  ASSERT_TRUE(exit_watcher.Wait());
  ASSERT_TRUE(held.Wait());
  EXPECT_EQ(held.Get<0>(), std::nullopt);
  EXPECT_EQ(held.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_FALSE(client()->IsBoundForTesting());
  EXPECT_FALSE(host_web_contents());

  MockCallFuture retry;
  client()->MockCall("retry", retry.GetCallback());
  EXPECT_EQ(retry.Get<1>(), std::nullopt);
  EXPECT_EQ(retry.Get<0>(), std::string(kMockCallPrefix) + "retry");
}

// The page binds nothing outside the launcher's hidden WebContents.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, NotBoundInRegularTab) {
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(
      content::NavigateToURL(web_contents, GURL(kUntrustedZCashCoreURL)));
  EXPECT_FALSE(ZCashCorePageBinding::FromWebContents(web_contents));
  auto* web_ui = web_contents->GetWebUI();
  ASSERT_TRUE(web_ui);
  auto* ui = web_ui->GetController()->GetAs<UntrustedZCashCoreUI>();
  ASSERT_TRUE(ui);
  mojo::Remote<mojom::ZCashCoreHost> host;
  ui->BindInterface(host.BindNewPipeAndPassReceiver());
  host.FlushForTesting();
  EXPECT_FALSE(host.is_connected());
}

}  // namespace brave_wallet
