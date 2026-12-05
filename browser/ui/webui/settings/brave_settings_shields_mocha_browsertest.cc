// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/web_ui_mocha_browser_test.h"
#include "content/public/test/browser_test.h"

// The suites live in
// chromium_src/chrome/test/data/webui/settings/category_setting_exceptions_test.ts.
class BraveSettingsShieldsWebUITest : public WebUIMochaBrowserTest {
 protected:
  BraveSettingsShieldsWebUITest() {
    set_test_loader_host(chrome::kChromeUISettingsHost);
  }
};

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest, AdblockSubpage) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveAdblockSubpage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest, AdblockEditor) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveAdblockEditor')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest,
                       AdblockSubscribeDropdown) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveAdblockSubscribeDropdown')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest, AdblockScriptletList) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveAdblockScriptletList')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest, AdblockScriptletEditor) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveAdblockScriptletEditor')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest, DefaultShieldsPage) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveDefaultShieldsPage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest, ShieldsPageIndex) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveShieldsPageIndex')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsShieldsWebUITest, SiteSettingsPages) {
  RunTest("settings/category_setting_exceptions_test.js",
          "runMochaSuite('BraveSiteSettingsPages')");
}
