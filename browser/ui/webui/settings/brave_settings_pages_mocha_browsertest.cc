// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/web_ui_mocha_browser_test.h"
#include "content/public/test/browser_test.h"

// The suites live in
// chromium_src/chrome/test/data/webui/settings/settings_main_test.ts.
class BraveSettingsPagesWebUITest : public WebUIMochaBrowserTest {
 protected:
  BraveSettingsPagesWebUITest() {
    set_test_loader_host(chrome::kChromeUISettingsHost);
  }
};

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, WalletNetworksList) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveWalletNetworksList')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, AddWalletNetworkDialog) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveAddWalletNetworkDialog')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, WalletNetworksSubpage) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveWalletNetworksSubpage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, WalletPage) {
  RunTest("settings/settings_main_test.js", "runMochaSuite('BraveWalletPage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, WalletPageIndex) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveWalletPageIndex')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, SearchableDropDownCros) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveSearchableDropDownCros')");
}
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

#if BUILDFLAG(ENABLE_TOR)
IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, TorBridgesDialog) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveTorBridgesDialog')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest,
                       TorSnowflakeInstallFailedDialog) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveTorSnowflakeInstallFailedDialog')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, TorSubpage) {
  RunTest("settings/settings_main_test.js", "runMochaSuite('BraveTorSubpage')");
}
#endif  // BUILDFLAG(ENABLE_TOR)

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, DefaultExtensionsPage) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveDefaultExtensionsPage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest,
                       ExtensionsManifestV2Subpage) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveExtensionsManifestV2Subpage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, OriginToggleButton) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveOriginToggleButton')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsPagesWebUITest, OriginOnboarding) {
  RunTest("settings/settings_main_test.js",
          "runMochaSuite('BraveOriginOnboarding')");
}
