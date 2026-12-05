// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/web_ui_mocha_browser_test.h"
#include "content/public/test/browser_test.h"

// The suites live in
// chromium_src/chrome/test/data/webui/settings/ai_page_test.ts.
class BraveSettingsLeoWebUITest : public WebUIMochaBrowserTest {
 protected:
  BraveSettingsLeoWebUITest() {
    set_test_loader_host(chrome::kChromeUISettingsHost);
  }
};

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, Personalization) {
  RunTest("settings/ai_page_test.js",
          "runMochaSuite('BraveLeoPersonalization')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, AssistantPage) {
  RunTest("settings/ai_page_test.js", "runMochaSuite('BraveLeoAssistantPage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, AssistantPageIndex) {
  RunTest("settings/ai_page_test.js",
          "runMochaSuite('BraveLeoAssistantPageIndex')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, CustomizationSubpage) {
  RunTest("settings/ai_page_test.js",
          "runMochaSuite('BraveLeoCustomizationSubpage')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, MemorySection) {
  RunTest("settings/ai_page_test.js", "runMochaSuite('BraveLeoMemorySection')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, ModelList) {
  RunTest("settings/ai_page_test.js", "runMochaSuite('BraveLeoModelList')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, ModelConfigUi) {
  RunTest("settings/ai_page_test.js", "runMochaSuite('BraveLeoModelConfigUi')");
}

IN_PROC_BROWSER_TEST_F(BraveSettingsLeoWebUITest, ModelConfigSubpage) {
  RunTest("settings/ai_page_test.js",
          "runMochaSuite('BraveLeoModelConfigSubpage')");
}
