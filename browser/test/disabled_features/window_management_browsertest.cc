/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/path_service.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_devtools_protocol_client.h"
#include "third_party/blink/public/common/features.h"
#include "url/gurl.h"

namespace {

constexpr char kTestPage[] = "/simple.html";

// Reports what a page can see of the Window Management API. `SecureContext`
// hides these members on its own, so `isSecureContext` is reported to keep the
// disabled case from passing for the wrong reason.
constexpr char kProbeScript[] = R"(
  (async () => {
    let permissionError = null;
    try {
      await navigator.permissions.query({name: 'window-management'});
    } catch (e) {
      permissionError = e.name;
    }
    return JSON.stringify({
      isSecureContext: window.isSecureContext,
      getScreenDetails: typeof window.getScreenDetails,
      ScreenDetails: typeof window.ScreenDetails,
      ScreenDetailed: typeof window.ScreenDetailed,
      isExtended: 'isExtended' in window.screen,
      onchange: 'onchange' in window.screen,
      permissionError,
    });
  })()
)";

constexpr char kExpectedDisabled[] =
    R"({"isSecureContext":true,"getScreenDetails":"undefined",)"
    R"("ScreenDetails":"undefined","ScreenDetailed":"undefined",)"
    R"("isExtended":false,"onchange":false,"permissionError":"TypeError"})";

constexpr char kExpectedEnabled[] =
    R"({"isSecureContext":true,"getScreenDetails":"function",)"
    R"("ScreenDetails":"function","ScreenDetailed":"function",)"
    R"("isExtended":true,"onchange":true,"permissionError":null})";

constexpr int kEmulatedViewportWidth = 777;

constexpr char kListenForScreenChangeScript[] = R"(
  window.screenChanges = 0;
  window.screen.addEventListener('change', () => ++window.screenChanges);
)";

// Waits for the viewport override that `CountScreenChangeEvents()` applies
// together with the screen override, then reports the `change` count. The
// screen info is updated, and `change` dispatched, before the viewport is
// resized, so by then any event has fired. Gives up with -1 if the override
// never lands. `screen.width` isn't used as the signal, since Brave may farble
// it.
constexpr char kAwaitScreenChangeCountScript[] = R"(
  new Promise(resolve => {
    let tries = 0;
    const check = () => {
      if (window.innerWidth === $1) {
        resolve(window.screenChanges);
      } else if (++tries > 500) {
        resolve(-1);
      } else {
        setTimeout(check, 10);
      }
    };
    check();
  })
)";

}  // namespace

class WindowManagementBrowserTest : public InProcessBrowserTest,
                                    public content::TestDevToolsProtocolClient {
 public:
  WindowManagementBrowserTest() : WindowManagementBrowserTest(false) {}

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();

    embedded_test_server()->ServeFilesFromDirectory(
        base::PathService::CheckedGet(brave::DIR_TEST_DATA));
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  void TearDownOnMainThread() override {
    DetachProtocolClient();
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  // The `brave://flags` entry toggles this base::Feature, which is copied into
  // the runtime flag when the renderer starts.
  explicit WindowManagementBrowserTest(bool window_management_enabled) {
    feature_list_.InitWithFeatureState(blink::features::kBraveWindowManagement,
                                       window_management_enabled);
  }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  content::EvalJsResult Probe() {
    EXPECT_TRUE(content::NavigateToURL(
        web_contents(), embedded_test_server()->GetURL(kTestPage)));
    return content::EvalJs(web_contents(), kProbeScript);
  }

  // Changes the screen the page sees through DevTools device emulation, which
  // goes through the same `WebFrameWidgetImpl::DidUpdateSurfaceAndScreen()`
  // path as a real display change, and returns how many `change` events
  // `window.screen` got.
  int CountScreenChangeEvents() {
    EXPECT_TRUE(content::NavigateToURL(
        web_contents(), embedded_test_server()->GetURL(kTestPage)));
    EXPECT_TRUE(content::ExecJs(web_contents(), kListenForScreenChangeScript));

    AttachToWebContents(web_contents());
    SendCommandSync("Emulation.setDeviceMetricsOverride",
                    base::DictValue()
                        .Set("width", kEmulatedViewportWidth)
                        .Set("height", 555)
                        .Set("deviceScaleFactor", 1)
                        .Set("mobile", false)
                        .Set("screenWidth", 1111)
                        .Set("screenHeight", 888));

    return content::EvalJs(web_contents(),
                           content::JsReplace(kAwaitScreenChangeCountScript,
                                              kEmulatedViewportWidth))
        .ExtractInt();
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(WindowManagementBrowserTest, IsDisabled) {
  EXPECT_EQ(kExpectedDisabled, Probe());
}

// Hiding `Screen.onchange` alone would leave
// `screen.addEventListener('change')` working.
IN_PROC_BROWSER_TEST_F(WindowManagementBrowserTest,
                       ScreenChangeEventIsNotFired) {
  EXPECT_EQ(0, CountScreenChangeEvents());
}

// Guards the disabled tests against passing only because the API, or the
// emulated screen change, never reaches the page.
class WindowManagementEnabledBrowserTest : public WindowManagementBrowserTest {
 public:
  WindowManagementEnabledBrowserTest() : WindowManagementBrowserTest(true) {}
};

IN_PROC_BROWSER_TEST_F(WindowManagementEnabledBrowserTest, IsExposed) {
  EXPECT_EQ(kExpectedEnabled, Probe());
}

IN_PROC_BROWSER_TEST_F(WindowManagementEnabledBrowserTest,
                       ScreenChangeEventIsFired) {
  EXPECT_GT(CountScreenChangeEvents(), 0);
}
