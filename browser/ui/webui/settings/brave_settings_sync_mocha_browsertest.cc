// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/web_ui_mocha_browser_test.h"
#include "content/public/test/browser_test.h"

// The suites live in
// chromium_src/chrome/test/data/webui/settings/people_page_test.ts.
class BraveSettingsSyncWebUITest : public WebUIMochaBrowserTest {
 protected:
  BraveSettingsSyncWebUITest() {
    set_test_loader_host(chrome::kChromeUISettingsHost);
  }
};

IN_PROC_BROWSER_TEST_F(BraveSettingsSyncWebUITest, CodeDialog) {
  RunTest("settings/people_page_test.js",
          "runMochaSuite('BraveSyncCodeDialog')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSyncWebUITest, Setup) {
  RunTest("settings/people_page_test.js", "runMochaSuite('BraveSyncSetup')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSyncWebUITest, DeleteAccountDialog) {
  RunTest("settings/people_page_test.js",
          "runMochaSuite('BraveSyncDeleteAccountDialog')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSyncWebUITest, Configure) {
  RunTest("settings/people_page_test.js",
          "runMochaSuite('BraveSyncConfigure')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSyncWebUITest, Subpage) {
  RunTest("settings/people_page_test.js", "runMochaSuite('BraveSyncSubpage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSyncWebUITest, ManageDevicesPage) {
  RunTest("settings/people_page_test.js",
          "runMochaSuite('BraveSyncManageDevicesPage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSyncWebUITest, PageIndex) {
  RunTest("settings/people_page_test.js",
          "runMochaSuite('BraveSyncPageIndex')");
}
