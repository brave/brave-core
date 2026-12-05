// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/web_ui_mocha_browser_test.h"
#include "content/public/test/browser_test.h"

// The suites live in chromium_src/chrome/test/data/webui/settings/. They cover
// the behaviour of Brave's Lit settings elements for appearance, content,
// system, privacy and data collection.
class BraveSettingsGeneralWebUITest : public WebUIMochaBrowserTest {
 protected:
  BraveSettingsGeneralWebUITest() {
    set_test_loader_host(chrome::kChromeUISettingsHost);
  }
};

IN_PROC_BROWSER_TEST_F(BraveSettingsGeneralWebUITest, AppearanceSidebar) {
  RunTest("settings/appearance_page_test.js",
          "runMochaSuite('BraveAppearanceSidebar')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsGeneralWebUITest, AppearanceToolbar) {
  RunTest("settings/appearance_page_test.js",
          "runMochaSuite('BraveAppearanceToolbar')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsGeneralWebUITest, AppearanceTabs) {
  RunTest("settings/appearance_page_test.js",
          "runMochaSuite('BraveAppearanceTabs')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsGeneralWebUITest, ContentContent) {
  RunTest("settings/appearance_page_test.js",
          "runMochaSuite('BraveContentContent')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsGeneralWebUITest, DataCollectionPage) {
  RunTest("settings/privacy_page_test.js",
          "runMochaSuite('BraveDataCollectionPage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsGeneralWebUITest, SocialBlockingPage) {
  RunTest("settings/privacy_page_test.js",
          "runMochaSuite('BraveSocialBlockingPage')");
}
