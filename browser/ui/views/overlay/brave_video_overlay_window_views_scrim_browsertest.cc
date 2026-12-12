// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "base/test/run_until.h"
#include "chrome/browser/picture_in_picture/auto_picture_in_picture_tab_helper.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/overlay/video_overlay_window_views.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/picture_in_picture_window_controller.h"
#include "content/public/browser/video_picture_in_picture_window_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/view.h"

namespace {

constexpr char kPipPage[] = "/media/picture-in-picture/window-size.html";

}  // namespace

class BraveVideoOverlayWindowViewsScrimBrowserTest
    : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    embedded_test_server()->ServeFilesFromSourceDirectory(
        GetChromeTestDataDir());
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  content::WebContents* OpenTab(BrowserWindowInterface* browser) {
    if (!ui_test_utils::NavigateToURLWithDisposition(
            browser, embedded_test_server()->GetURL(kPipPage),
            ui::mojom::WindowOpenDisposition::kNewForegroundTab,
            ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP)) {
      return nullptr;
    }
    return browser->GetTabStripModel()->GetActiveWebContents();
  }

  void EnterPictureInPicture(content::WebContents* web_contents) {
    ASSERT_EQ(true, content::EvalJs(web_contents, "enterPictureInPicture();"));
    ASSERT_TRUE(GetOverlayWindow(web_contents)->IsVisible());
  }

  void ExitPictureInPicture(content::WebContents* web_contents) {
    content::TitleWatcher title_watcher(web_contents, u"leavepictureinpicture");
    ASSERT_TRUE(content::ExecJs(web_contents, "exitPictureInPicture();"));
    ASSERT_EQ(u"leavepictureinpicture", title_watcher.WaitAndGetTitle());
    ASSERT_FALSE(GetOverlayWindow(web_contents)->IsVisible());
  }

  VideoOverlayWindowViews* GetOverlayWindow(
      content::WebContents* web_contents) {
    return static_cast<VideoOverlayWindowViews*>(
        content::PictureInPictureWindowController::
            GetOrCreateVideoPictureInPictureController(web_contents)
                ->GetWindowForTesting());
  }

  static void WaitForTopScrimToFadeOut(VideoOverlayWindowViews* window) {
    ASSERT_TRUE(base::test::RunUntil([window]() {
      if (window->AreTitleAndScrimVisibleForTesting()) {
        return false;
      }
      views::View* scrim = window->controls_top_scrim_view_for_testing();
      return scrim && scrim->layer() && scrim->layer()->opacity() == 0.0f &&
             !scrim->GetVisible();
    }));
  }
};

// User-initiated Picture-in-Picture fades out the title and top gradient scrim
// after the initial timer even when the site has not accumulated high media
// engagement yet.
IN_PROC_BROWSER_TEST_F(BraveVideoOverlayWindowViewsScrimBrowserTest,
                       TopScrimFadesAfterInitialTimerOnFirstOpen) {
  content::WebContents* tab = OpenTab(browser());
  ASSERT_TRUE(tab);
  ASSERT_NO_FATAL_FAILURE(EnterPictureInPicture(tab));

  VideoOverlayWindowViews* window = GetOverlayWindow(tab);
  ASSERT_TRUE(window);
  window->FireEnableControlsAfterMoveTimerForTesting();
  EXPECT_TRUE(window->AreTitleAndScrimVisibleForTesting());

  window->initial_title_hide_timer_for_testing().FireNow();
  WaitForTopScrimToFadeOut(window);
}

// Private windows never accumulate high media engagement, so verify the top
// scrim still fades after the initial timer on first open.
IN_PROC_BROWSER_TEST_F(BraveVideoOverlayWindowViewsScrimBrowserTest,
                       TopScrimFadesAfterInitialTimerInPrivateWindow) {
  content::WebContents* private_tab = OpenTab(CreateIncognitoBrowser());
  ASSERT_TRUE(private_tab);
  ASSERT_NO_FATAL_FAILURE(EnterPictureInPicture(private_tab));

  VideoOverlayWindowViews* window = GetOverlayWindow(private_tab);
  ASSERT_TRUE(window);
  window->FireEnableControlsAfterMoveTimerForTesting();
  EXPECT_TRUE(window->AreTitleAndScrimVisibleForTesting());

  window->initial_title_hide_timer_for_testing().FireNow();
  WaitForTopScrimToFadeOut(window);
}

// Closing and reopening user-initiated Picture-in-Picture behaves consistently:
// the top scrim appears initially and fades out after the timer on both opens.
IN_PROC_BROWSER_TEST_F(BraveVideoOverlayWindowViewsScrimBrowserTest,
                       TopScrimFadesConsistentlyAcrossReopen) {
  content::WebContents* tab = OpenTab(browser());
  ASSERT_TRUE(tab);
  ASSERT_NO_FATAL_FAILURE(EnterPictureInPicture(tab));

  VideoOverlayWindowViews* window = GetOverlayWindow(tab);
  ASSERT_TRUE(window);
  window->FireEnableControlsAfterMoveTimerForTesting();
  window->initial_title_hide_timer_for_testing().FireNow();
  ASSERT_NO_FATAL_FAILURE(WaitForTopScrimToFadeOut(window));

  ASSERT_NO_FATAL_FAILURE(ExitPictureInPicture(tab));
  ASSERT_NO_FATAL_FAILURE(EnterPictureInPicture(tab));

  window->FireEnableControlsAfterMoveTimerForTesting();
  EXPECT_TRUE(window->AreTitleAndScrimVisibleForTesting());

  window->initial_title_hide_timer_for_testing().FireNow();
  WaitForTopScrimToFadeOut(window);
}

// Automatically triggered Picture-in-Picture on an untrusted origin keeps the
// title and top scrim visible after the initial timer until user interaction.
IN_PROC_BROWSER_TEST_F(BraveVideoOverlayWindowViewsScrimBrowserTest,
                       TopScrimRemainsVisibleForAutoPipUntilInteraction) {
  content::WebContents* tab = OpenTab(browser());
  ASSERT_TRUE(tab);

  auto* auto_pip_tab_helper =
      AutoPictureInPictureTabHelper::FromWebContents(tab);
  ASSERT_TRUE(auto_pip_tab_helper);
  auto_pip_tab_helper->set_is_in_auto_picture_in_picture_for_testing(true);

  ASSERT_NO_FATAL_FAILURE(EnterPictureInPicture(tab));

  VideoOverlayWindowViews* window = GetOverlayWindow(tab);
  ASSERT_TRUE(window);
  window->FireEnableControlsAfterMoveTimerForTesting();
  window->initial_title_hide_timer_for_testing().FireNow();
  EXPECT_TRUE(window->AreTitleAndScrimVisibleForTesting());
  views::View* scrim = window->controls_top_scrim_view_for_testing();
  ASSERT_TRUE(scrim);
  ASSERT_TRUE(scrim->layer());
  EXPECT_GT(scrim->layer()->opacity(), 0.0f);

  ui::MouseEvent press(ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
                       ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                       ui::EF_LEFT_MOUSE_BUTTON);
  window->OnMouseEvent(&press);
  ui::MouseEvent release(ui::EventType::kMouseReleased, gfx::Point(),
                         gfx::Point(), ui::EventTimeForNow(),
                         ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON);
  window->OnMouseEvent(&release);
  ui::MouseEvent exit(ui::EventType::kMouseExited, gfx::Point(-1, -1),
                      gfx::Point(-1, -1), ui::EventTimeForNow(), 0, 0);
  window->OnMouseEvent(&exit);
  WaitForTopScrimToFadeOut(window);
}
