// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/web_ui_mocha_browser_test.h"
#include "content/public/test/browser_test.h"

// The suites live in chromium_src/chrome/test/data/webui/settings/ and cover
// the Lit search engine and new tab elements that Brave adds to the settings.
class BraveSettingsSearchWebUITest : public WebUIMochaBrowserTest {
 protected:
  BraveSettingsSearchWebUITest() {
    set_test_loader_host(chrome::kChromeUISettingsHost);
  }
};

IN_PROC_BROWSER_TEST_F(BraveSettingsSearchWebUITest, SearchEnginesPage) {
  RunTest("settings/search_engines_page_test.js",
          "runMochaSuite('BraveSearchEnginesPage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSearchWebUITest,
                       PrivateSearchEngineListDialog) {
  RunTest("settings/search_engines_page_test.js",
          "runMochaSuite('BravePrivateSearchEngineListDialog')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSearchWebUITest,
                       NormalSearchEngineListDialog) {
  RunTest("settings/search_engines_page_test.js",
          "runMochaSuite('BraveNormalSearchEngineListDialog')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsSearchWebUITest, NewTabPage) {
  RunTest("settings/search_page_test.js", "runMochaSuite('BraveNewTabPage')");
}
