/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "base/path_service.h"
#include "brave/components/constants/brave_paths.h"
#include "build/build_config.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_switches.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"

class DigitalGoodsAPIBrowserTest : public PlatformBrowserTest,
                                   public ::testing::WithParamInterface<bool> {
 public:
  DigitalGoodsAPIBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  ~DigitalGoodsAPIBrowserTest() override = default;

  bool IsDigitalGoodsAPIEnabled() { return GetParam(); }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    PlatformBrowserTest::SetUpCommandLine(command_line);
    if (IsDigitalGoodsAPIEnabled()) {
#if BUILDFLAG(IS_ANDROID)
      command_line->AppendSwitch(
          switches::kEnableExperimentalWebPlatformFeatures);
#else
      command_line->AppendSwitch(switches::kEnableBlinkTestFeatures);
#endif
    }
  }

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();

    base::FilePath test_data_dir =
        base::PathService::CheckedGet(brave::DIR_TEST_DATA);
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_OK);
    https_server_.ServeFilesFromDirectory(test_data_dir);
    EXPECT_TRUE(https_server_.Start());
    // Map all hosts to localhost.
    host_resolver()->AddRule("*", "127.0.0.1");
  }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  content::RenderFrameHost* primary_main_frame() {
    return web_contents()->GetPrimaryMainFrame();
  }

 protected:
  net::EmbeddedTestServer https_server_;
};

IN_PROC_BROWSER_TEST_P(DigitalGoodsAPIBrowserTest, DigitalGoods) {
  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(content::NavigateToURL(web_contents(), url));

  auto result =
      content::EvalJs(primary_main_frame(), "window.getDigitalGoodsService()");
  if (IsDigitalGoodsAPIEnabled()) {
    EXPECT_THAT(result,
                content::EvalJsResult::ErrorIs(testing::HasSubstr(
                    "Failed to execute 'getDigitalGoodsService' on "
                    "'Window': 1 argument required, but only 0 present.")));
  } else {
    EXPECT_THAT(result,
                content::EvalJsResult::ErrorIs(testing::HasSubstr(
                    "window.getDigitalGoodsService is not a function")));
  }
}

INSTANTIATE_TEST_SUITE_P(DigitalGoodsAPIBrowserTest,
                         DigitalGoodsAPIBrowserTest,
                         ::testing::Values(false));

// TODO(https://github.com/brave/brave-browser/issues/37883): The API remains
// unavailable with the Blink switch enabled.
INSTANTIATE_TEST_SUITE_P(DISABLED_WithBlinkSwitch,
                         DigitalGoodsAPIBrowserTest,
                         ::testing::Values(true));
