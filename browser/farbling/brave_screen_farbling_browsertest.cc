/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <array>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/to_string.h"
#include "base/test/scoped_feature_list.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/common/content_switches.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/hit_test_region_observer.h"
#include "extensions/test/test_extension_dir.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/blink/public/common/features.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

using brave_shields::ControlType;

namespace {

constexpr auto kTestWindowBounds = std::to_array<const gfx::Rect>(
    {gfx::Rect(200, 100, 300, 200), gfx::Rect(50, 50, 200, 200),
     gfx::Rect(50, 50, 475, 460), gfx::Rect(0, 0, 200, 200)});

constexpr auto kAllowedScreenSizes = std::to_array<const gfx::Size>(
    {gfx::Size(1280, 800), gfx::Size(1366, 768), gfx::Size(1440, 900),
     gfx::Size(1680, 1050), gfx::Size(1920, 1080), gfx::Size(2560, 1440),
     gfx::Size(3840, 2160)});

// Matches ChromeClientImpl::BraveGetScreenInfos: the smallest allowed
// resolution that can fit the (already farbled) window.
gfx::Size SmallestAllowedScreenSizeFor(int width, int height) {
  for (const auto& size : kAllowedScreenSizes) {
    if (size.width() >= width && size.height() >= height) {
      return size;
    }
  }
  return kAllowedScreenSizes.back();
}

// Farbling spoofs screenX/screenY to [0, 8]. EXPECT_GE(8, value) is not
// enough: it also passes for unfarbled negative coordinates (e.g. -189
// on a secondary display).
void ExpectFarbledScreenCoordinate(
    int value,
    base::Location location = base::Location::Current()) {
  SCOPED_TRACE(location.ToString());
  EXPECT_GE(value, 0);
  EXPECT_LE(value, 8);
}

}  // namespace

// A helper class to wait for widget bounds changes beyond given thresholds.
class WidgetBoundsChangeWaiter final : public views::WidgetObserver {
 public:
  WidgetBoundsChangeWaiter(views::Widget* widget, int threshold)
      : widget_(widget),
        threshold_(threshold),
        initial_bounds_(widget->GetWindowBoundsInScreen()) {
    widget_->AddObserver(this);
  }

  WidgetBoundsChangeWaiter(const WidgetBoundsChangeWaiter&) = delete;
  WidgetBoundsChangeWaiter& operator=(const WidgetBoundsChangeWaiter&) = delete;
  ~WidgetBoundsChangeWaiter() final { widget_->RemoveObserver(this); }

  // views::WidgetObserver:
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& rect) final {
    if (BoundsChangeMeetsThreshold(rect)) {
      widget_->RemoveObserver(this);
      run_loop_.Quit();
    }
  }

  // Wait for changes to occur, or return immediately if they already have.
  void Wait() {
    if (!BoundsChangeMeetsThreshold(widget_->GetWindowBoundsInScreen())) {
      run_loop_.Run();
    }
  }

 private:
  bool BoundsChangeMeetsThreshold(const gfx::Rect& rect) const {
    return (std::abs(rect.x() - initial_bounds_.x()) >= threshold_ &&
            std::abs(rect.y() - initial_bounds_.y()) >= threshold_) ||
           (std::abs(rect.width() - initial_bounds_.width()) >= threshold_ &&
            std::abs(rect.height() - initial_bounds_.height()) >= threshold_);
  }

  const raw_ptr<views::Widget> widget_;
  const int threshold_;
  const gfx::Rect initial_bounds_;
  base::RunLoop run_loop_;
};

class BraveScreenFarblingBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(switches::kEnableBlinkFeatures,
                                    "WindowOpenSplitTab");
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();

    host_resolver()->AddRule("*", "127.0.0.1");
    content::SetupCrossSiteRedirector(embedded_test_server());

    base::FilePath test_data_dir;
    base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir);
    embedded_test_server()->ServeFilesFromDirectory(test_data_dir);

    ASSERT_TRUE(embedded_test_server()->Start());

    parent_url_ = embedded_test_server()->GetURL("a.com", "/iframe.html");
    cross_site_parent_url_ =
        embedded_test_server()->GetURL("a.com", "/cross_site_iframe.html");
  }

  std::string LoadExtension(const base::FilePath& path) {
    extensions::ChromeTestExtensionLoader loader(browser()->GetProfile());
    scoped_refptr<const extensions::Extension> extension =
        loader.LoadExtension(path);
    if (!extension) {
      ADD_FAILURE() << "Failed to load extension";
      return std::string();
    }
    return extension->id();
  }

  HostContentSettingsMap* ContentSettings() {
    return HostContentSettingsMapFactory::GetForProfile(
        browser()->GetProfile());
  }

  void SetFingerprintingSetting(bool allow) {
    brave_shields::SetFingerprintingControlType(
        ContentSettings(), allow ? ControlType::ALLOW : ControlType::DEFAULT,
        parent_url());
  }

  content::WebContents* Contents() const {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  content::RenderFrameHost* Parent() const {
    return Contents()->GetPrimaryMainFrame();
  }

  content::RenderFrameHost* IFrame() const { return ChildFrameAt(Parent(), 0); }

  BrowserWindowInterface* OpenPopup(const std::string& script,
                                    bool from_iframe) const {
    content::ExecuteScriptAsync(from_iframe ? Parent() : IFrame(), script);
    BrowserWindowInterface* popup = ui_test_utils::WaitForBrowserToOpen();
    EXPECT_NE(popup, browser());
    auto* popup_contents = popup->tab_strip_model()->GetActiveWebContents();
    EXPECT_TRUE(WaitForRenderFrameReady(popup_contents->GetPrimaryMainFrame()));
    return popup;
  }

  virtual bool IsFlagDisabled() const = 0;

  gfx::Rect SetBounds(const gfx::Rect& bounds) {
    BrowserWindow::FromBrowser(browser())->SetBounds(bounds);
    content::RunAllPendingInMessageLoop();
    return BrowserWindow::FromBrowser(browser())->GetBounds();
  }

  bool IsAllowedScreenSize(const int width, const int height) {
    for (const auto& allowed_size : kAllowedScreenSizes) {
      if (allowed_size.width() == width && allowed_size.height() == height) {
        return true;
      }
    }
    return false;
  }

  void FarbleScreenSize(const GURL& url, bool content_scheme) {
    if (!content_scheme) {
      // Nothing is checked on these pages beyond the navigation, so repeating
      // it per window size and fingerprinting setting only adds time. Loading
      // devtools:// is slow enough to hit the test launcher timeout under x64
      // emulation.
      ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
      return;
    }
    for (const auto& test_bounds : kTestWindowBounds) {
      SetBounds(test_bounds);
      for (bool allow_fingerprinting : {false, true}) {
        SetFingerprintingSetting(allow_fingerprinting);
        ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
        for (bool test_iframe : {false, true}) {
          content::RenderFrameHost* host = test_iframe ? Parent() : IFrame();
          if (!allow_fingerprinting && !IsFlagDisabled()) {
            EXPECT_GE(8, EvalJs(host, "window.outerWidth - parent.innerWidth"));
            EXPECT_GE(8,
                      EvalJs(host, "window.outerHeight - parent.innerHeight"));
            EXPECT_EQ(
                0,
                EvalJs(host, "window.screen.width - window.screen.availWidth"));
            EXPECT_EQ(
                0, EvalJs(host,
                          "window.screen.height - window.screen.availHeight"));
            const auto& screen_width =
                EvalJs(host, "window.screen.width").ExtractInt();
            const auto& screen_height =
                EvalJs(host, "window.screen.height").ExtractInt();
            EXPECT_TRUE(IsAllowedScreenSize(screen_width, screen_height));
            EXPECT_GE(screen_width, test_bounds.width());
            EXPECT_GE(screen_height, test_bounds.height());
            EXPECT_GE(8, EvalJs(host, "window.screenX"));
            EXPECT_GE(8, EvalJs(host, "window.screenY"));
          } else {
            EXPECT_LE(0, EvalJs(host, "window.outerWidth - parent.innerWidth"));
            EXPECT_LT(8,
                      EvalJs(host, "window.outerHeight - parent.innerHeight"));
            EXPECT_LT(
                8,
                EvalJs(host, "window.screen.availWidth - parent.innerWidth"));
            EXPECT_LT(
                8,
                EvalJs(host, "window.screen.availHeight - parent.innerHeight"));
            EXPECT_LT(8,
                      EvalJs(host, "window.screen.width - parent.innerWidth"));
            EXPECT_LT(
                8, EvalJs(host, "window.screen.height - parent.innerHeight"));
          }
        }
      }
    }
  }

#define PREPARE_TEST_EVENT                                   \
  "let fakeScreenX = 100, fakeScreenY = 200; "               \
  "let fakeClientX = 300, fakeClientY = 400; "               \
  "let testEvent = document.createEvent('MouseEvent'); "     \
  "testEvent.initMouseEvent('click', true, true, window, 1," \
  "fakeScreenX + devicePixelRatio * fakeClientX,"            \
  "fakeScreenY + devicePixelRatio * fakeClientY,"            \
  "fakeClientX, fakeClientY, false, false, false, false, 0, null); "

  void FarbleWindowPosition() {
    for (bool allow_fingerprinting : {false, true}) {
      SetFingerprintingSetting(allow_fingerprinting);
      for (const auto& bounds : kTestWindowBounds) {
        SetBounds(bounds);
        ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), parent_url()));
        for (bool test_iframe : {false, true}) {
          content::RenderFrameHost* host = test_iframe ? Parent() : IFrame();
          if (!allow_fingerprinting && !IsFlagDisabled()) {
            EXPECT_GE(8, EvalJs(host, "window.screenX"));
            EXPECT_GE(8, EvalJs(host, "window.screenY"));
            EXPECT_GE(8, EvalJs(host, "window.screen.availLeft"));
            EXPECT_GE(8, EvalJs(host, "window.screen.availTop"));
            EXPECT_GE(8, EvalJs(host, PREPARE_TEST_EVENT
                                "testEvent.screenX - devicePixelRatio * "
                                "testEvent.clientX"));
            EXPECT_GE(8, EvalJs(host, PREPARE_TEST_EVENT
                                "testEvent.screenY - devicePixelRatio * "
                                "testEvent.clientY"));
          } else {
            if (bounds.x() > 8) {
              EXPECT_LT(8, EvalJs(host, "window.screenX"));
            }
            if (bounds.y() > 8) {
              EXPECT_LT(8, EvalJs(host, "window.screenY"));
            }
          }
        }
      }
    }
  }

  void FarbleScreenMediaQuery() {
    for (const auto& bounds : kTestWindowBounds) {
      SetBounds(bounds);
      for (bool allow_fingerprinting : {false, true}) {
        SetFingerprintingSetting(allow_fingerprinting);
        ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), parent_url()));
        for (bool test_iframe : {false, true}) {
          content::RenderFrameHost* host = test_iframe ? Parent() : IFrame();
          // Allow for a 2px variance due to non-integer devicePixelRatio.
          EXPECT_EQ(
              !allow_fingerprinting && !IsFlagDisabled(),
              EvalJs(host,
                     "matchMedia(`(min-device-width: ${outerWidth - 2}px) and "
                     "(max-device-width: ${outerWidth + 2}px)`).matches"));
          EXPECT_EQ(
              !allow_fingerprinting && !IsFlagDisabled(),
              EvalJs(
                  host,
                  "matchMedia(`(min-device-height: ${outerHeight - 2}px) and "
                  "(max-device-height: ${outerHeight + 2}px)`).matches"));
        }
      }
    }
  }

  enum class TestMode { kIframe, kWindowSize, kWindowPosition, kAnchor };

  void FarbleScreenPopupPosition(const gfx::Rect& bounds) {
    const gfx::Rect parent_bounds = SetBounds(bounds);
    for (bool allow_fingerprinting : {false, true}) {
      SetFingerprintingSetting(allow_fingerprinting);
      ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), parent_url()));
      for (TestMode test_mode :
           {TestMode::kIframe, TestMode::kWindowSize, TestMode::kWindowPosition,
            TestMode::kAnchor}) {
        const char* features =
            "`popup,left=30,"
            "top=30,"
            "width=${outerWidth + 20},"
            "height=${outerHeight + 20}`";
        const std::string script =
            test_mode == TestMode::kAnchor
                ? base::StrCat({"const a = document.createElement('a');"
                                "a.href = '/simple.html';"
                                "a.target = '_blank';"
                                "a.setAttribute('windowfeatures', ",
                                features,
                                ");"
                                "document.body.appendChild(a);"
                                "a.click();"})
                : base::StrCat({"open('/simple.html', '', ", features, ");"});
        content::RenderFrameHost* host =
            test_mode == TestMode::kIframe ? Parent() : IFrame();
        BrowserWindowInterface* popup =
            OpenPopup(script, test_mode == TestMode::kIframe);
        auto* popup_contents = popup->tab_strip_model()->GetActiveWebContents();
        content::WaitForLoadStop(popup_contents);
        gfx::Rect child_bounds = BrowserWindow::FromBrowser(popup)->GetBounds();
        if (!allow_fingerprinting && !IsFlagDisabled()) {
          EXPECT_GE(child_bounds.x(), parent_bounds.x());
          EXPECT_GE(child_bounds.y(), parent_bounds.y());
        } else {
          EXPECT_LE(child_bounds.x(), std::max(80, 10 + parent_bounds.x()));
          EXPECT_LE(child_bounds.y(), std::max(80, 10 + parent_bounds.y()));
        }
        EXPECT_GE(EvalJs(host, "screen.width"), child_bounds.width());
        EXPECT_GE(EvalJs(host, "screen.height"), child_bounds.height());
        if (test_mode == TestMode::kWindowSize ||
            test_mode == TestMode::kWindowPosition) {
          auto* widget = views::Widget::GetWidgetForNativeWindow(
              BrowserWindow::FromBrowser(popup)->GetNativeWindow());
          auto bounds_before = BrowserWindow::FromBrowser(popup)->GetBounds();
          auto waiter = WidgetBoundsChangeWaiter(widget, 10);
          if (test_mode == TestMode::kWindowSize) {
            ASSERT_TRUE(ExecJs(popup_contents,
                               "resizeTo(outerWidth - 13, outerHeight - 14)"));
          } else {  // test_mode == TestMode::kWindowPosition
            ASSERT_TRUE(
                ExecJs(popup_contents, "moveTo(screenX + 11, screenY + 12)"));
          }
          waiter.Wait();
          auto bounds_after = BrowserWindow::FromBrowser(popup)->GetBounds();
          // Allow for a 2px variance due to non-integer devicePixelRatio.
          if (test_mode == TestMode::kWindowSize) {
            EXPECT_NEAR(bounds_after.width() - bounds_before.width(), -13, 2);
            EXPECT_NEAR(bounds_after.height() - bounds_before.height(), -14, 2);
          } else {  // test_mode == TestMode::kWindowPosition
            EXPECT_NEAR(bounds_after.x() - bounds_before.x(), 11, 2);
            EXPECT_NEAR(bounds_after.y() - bounds_before.y(), 12, 2);
          }
        }
      }
    }
  }

  // Verifies that a cross-site iframe receives the same farbled screen values
  // as its (cross-origin) top frame, instead of leaking the real display.
  void FarbleScreenSizeCrossSiteIframe() {
    for (const auto& test_bounds : kTestWindowBounds) {
      SetBounds(test_bounds);
      for (bool allow_fingerprinting : {false, true}) {
        SCOPED_TRACE(base::StrCat(
            {test_bounds.ToString(),
             " allow_fingerprinting=", base::ToString(allow_fingerprinting)}));
        SetFingerprintingSetting(allow_fingerprinting);
        ASSERT_TRUE(
            ui_test_utils::NavigateToURL(browser(), cross_site_parent_url()));
        content::RenderFrameHost* main_frame = Parent();
        content::RenderFrameHost* cross_site_iframe = IFrame();
        ASSERT_TRUE(cross_site_iframe);
        ASSERT_TRUE(WaitForRenderFrameReady(cross_site_iframe));
        content::WaitForHitTestData(cross_site_iframe);
        // Sanity check that the iframe is actually a cross-site OOPIF.
        ASSERT_NE(main_frame->GetLastCommittedOrigin(),
                  cross_site_iframe->GetLastCommittedOrigin());
        ASSERT_TRUE(cross_site_iframe->IsCrossProcessSubframe());

        const int main_inner_width =
            EvalJs(main_frame, "window.innerWidth").ExtractInt();
        const int main_inner_height =
            EvalJs(main_frame, "window.innerHeight").ExtractInt();
        const int main_outer_width =
            EvalJs(main_frame, "window.outerWidth").ExtractInt();
        const int main_outer_height =
            EvalJs(main_frame, "window.outerHeight").ExtractInt();
        const int iframe_outer_width =
            EvalJs(cross_site_iframe, "window.outerWidth").ExtractInt();
        const int iframe_outer_height =
            EvalJs(cross_site_iframe, "window.outerHeight").ExtractInt();
        const int main_screen_width =
            EvalJs(main_frame, "window.screen.width").ExtractInt();
        const int main_screen_height =
            EvalJs(main_frame, "window.screen.height").ExtractInt();
        const int iframe_screen_width =
            EvalJs(cross_site_iframe, "window.screen.width").ExtractInt();
        const int iframe_screen_height =
            EvalJs(cross_site_iframe, "window.screen.height").ExtractInt();
        const int iframe_screen_x =
            EvalJs(cross_site_iframe, "window.screenX").ExtractInt();
        const int iframe_screen_y =
            EvalJs(cross_site_iframe, "window.screenY").ExtractInt();

        // Whether or not farbling is active, a cross-site iframe must report
        // the same screen dimensions as its top frame.
        EXPECT_EQ(main_screen_width, iframe_screen_width);
        EXPECT_EQ(main_screen_height, iframe_screen_height);

        if (!allow_fingerprinting && !IsFlagDisabled()) {
          // Shields up: spoof outer* to the top viewport, not the real window.
          EXPECT_NEAR(iframe_outer_width, main_inner_width, 16);
          EXPECT_NEAR(iframe_outer_height, main_inner_height, 16);
          EXPECT_NEAR(iframe_outer_width, main_outer_width, 16);
          EXPECT_NEAR(iframe_outer_height, main_outer_height, 16);
          const gfx::Size expected_screen = SmallestAllowedScreenSizeFor(
              iframe_outer_width, iframe_outer_height);
          EXPECT_EQ(expected_screen.width(), iframe_screen_width);
          EXPECT_EQ(expected_screen.height(), iframe_screen_height);
          EXPECT_EQ(0,
                    EvalJs(cross_site_iframe,
                           "window.screen.width - window.screen.availWidth"));
          EXPECT_EQ(0,
                    EvalJs(cross_site_iframe,
                           "window.screen.height - window.screen.availHeight"));
          ExpectFarbledScreenCoordinate(iframe_screen_x);
          ExpectFarbledScreenCoordinate(iframe_screen_y);
          // device-{width,height} must follow the spoofed outer size, not the
          // real display (e.g. 1920x1080).
          EXPECT_EQ(
              true,
              EvalJs(cross_site_iframe,
                     "matchMedia(`(min-device-width: ${outerWidth - 2}px) "
                     "and (max-device-width: ${outerWidth + 2}px)`)"
                     ".matches"));
          EXPECT_EQ(
              true,
              EvalJs(
                  cross_site_iframe,
                  "matchMedia(`(min-device-height: ${outerHeight - 2}px) and "
                  "(max-device-height: ${outerHeight + 2}px)`).matches"));
        } else {
          // Shields down / flag off: real window chrome and screen, not the
          // viewport-sized spoof. This is what distinguishes farbling from
          // "iframe simply matches parent".
          EXPECT_LT(8, iframe_outer_height - main_inner_height);
          EXPECT_LT(8, iframe_screen_width - main_inner_width);
          EXPECT_LT(8, iframe_screen_height - main_inner_height);
          EXPECT_LT(8, main_outer_height - main_inner_height);
        }
      }
    }
  }

  GURL& parent_url() { return parent_url_; }
  GURL& cross_site_parent_url() { return cross_site_parent_url_; }

 protected:
  base::test::ScopedFeatureList feature_list_;

 private:
  GURL parent_url_;
  GURL cross_site_parent_url_;
};

class BraveScreenFarblingBrowserTest_EnableFlag
    : public BraveScreenFarblingBrowserTest {
 public:
  BraveScreenFarblingBrowserTest_EnableFlag() {
    feature_list_.InitAndEnableFeature(
        blink::features::kBraveBlockScreenFingerprinting);
  }

  bool IsFlagDisabled() const override { return false; }
};

class BraveScreenFarblingBrowserTest_DisableFlag
    : public BraveScreenFarblingBrowserTest {
 public:
  BraveScreenFarblingBrowserTest_DisableFlag() {
    feature_list_.InitAndDisableFeature(
        blink::features::kBraveBlockScreenFingerprinting);
  }

  bool IsFlagDisabled() const override { return true; }
};

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenSize_EnableFlag) {
  FarbleScreenSize(parent_url(), true);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleScreenSize_DisableFlag) {
  FarbleScreenSize(parent_url(), true);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenSizeCrossSiteIframe_EnableFlag) {
  FarbleScreenSizeCrossSiteIframe();
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleScreenSizeCrossSiteIframe_DisableFlag) {
  FarbleScreenSizeCrossSiteIframe();
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleWindowPosition_EnableFlag) {
  FarbleWindowPosition();
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleWindowPosition_DisableFlag) {
  FarbleWindowPosition();
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenMediaQuery_EnableFlag) {
  FarbleScreenMediaQuery();
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleScreenMediaQuery_DisableFlag) {
  FarbleScreenMediaQuery();
}

// Run each window size as a separate test because on linux
// the browser window does not properly resized within
// a single test.

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenPopupPosition_EnableFlag_0) {
  FarbleScreenPopupPosition(kTestWindowBounds[0]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleScreenPopupPosition_DisableFlag_0) {
  FarbleScreenPopupPosition(kTestWindowBounds[0]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenPopupPosition_EnableFlag_1) {
  FarbleScreenPopupPosition(kTestWindowBounds[1]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleScreenPopupPosition_DisableFlag_1) {
  FarbleScreenPopupPosition(kTestWindowBounds[1]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenPopupPosition_EnableFlag_2) {
  FarbleScreenPopupPosition(kTestWindowBounds[2]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleScreenPopupPosition_DisableFlag_2) {
  FarbleScreenPopupPosition(kTestWindowBounds[2]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenPopupPosition_EnableFlag_3) {
  FarbleScreenPopupPosition(kTestWindowBounds[3]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_DisableFlag,
                       FarbleScreenPopupPosition_DisableFlag_3) {
  FarbleScreenPopupPosition(kTestWindowBounds[3]);
}

IN_PROC_BROWSER_TEST_F(BraveScreenFarblingBrowserTest_EnableFlag,
                       FarbleScreenSize_Schemes) {
  // chrome: URI (don't farble)
  FarbleScreenSize(GURL("chrome:version"), false);

  // chrome-extension: URI (don't farble)
  extensions::TestExtensionDir test_extension_dir;
  test_extension_dir.WriteManifest(R"({
    "name": "Browser Action Popup",
    "manifest_version": 3,
    "version": "0.1",
    "action": { "default_popup": "popup.html" }
  })");
  test_extension_dir.WriteFile(FILE_PATH_LITERAL("popup.html"),
                               "<!doctype html><html>This is a popup</html>");
  std::string extension_id = LoadExtension(test_extension_dir.UnpackedPath());
  ASSERT_FALSE(extension_id.empty());
  const GURL extension_url("chrome-extension://" + extension_id +
                           "/popup.html");
  FarbleScreenSize(extension_url, false);

  // devtools: URI (don't farble)
  const GURL devtools_url("devtools://devtools/bundled/devtools_app.html");
  FarbleScreenSize(devtools_url, false);
}
