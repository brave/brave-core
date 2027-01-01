// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "url/gurl.h"

using BraveVersionUIBrowserTest = InProcessBrowserTest;

IN_PROC_BROWSER_TEST_F(BraveVersionUIBrowserTest, CopiesBugReportDetails) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("brave://version/")));
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);

  EXPECT_EQ(true, content::EvalJs(web_contents, R"(
    (async () => {
      const {loadTimeData} =
          await import('chrome://resources/js/load_time_data.js');
      let copied = '';
      navigator.clipboard.writeText = async (text) => { copied = text; };
      document.querySelector('#copy-to-clipboard').click();

      const fields = [
        ['application_label', document.querySelector('#copy-content').innerText],
        ['revision', loadTimeData.getString('cl')],
        ['os_name', document.querySelector('#copy-os-content').innerText],
      ];
      return copied === fields.map(([key, value]) =>
        `${loadTimeData.getString(key)}: ${value.trim()}`).join('\n');
    })();
  )"));
}
