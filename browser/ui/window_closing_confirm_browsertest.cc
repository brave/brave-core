/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "base/byte_size.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/run_loop.h"
#include "base/system/sys_info.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/window_closing_confirm/window_closing_confirm_controller.h"
#include "brave/browser/ui/window_closing_confirm/window_closing_confirm_dialog_view.h"
#include "brave/components/constants/pref_names.h"
#include "chrome/browser/download/download_manager_utils.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/lifetime/application_lifetime_desktop.h"
#include "chrome/browser/lifetime/browser_close_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/webui/profile_helper.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/javascript_dialogs/app_modal_dialog_controller.h"
#include "components/javascript_dialogs/app_modal_dialog_view.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/download_manager.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/download_test_observer.h"
#include "content/public/test/test_download_http_response.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/views/widget/widget_observer.h"

namespace {

javascript_dialogs::AppModalDialogView* GetNextDialog() {
  javascript_dialogs::AppModalDialogController* dialog =
      ui_test_utils::WaitForAppModalDialog();
  CHECK(dialog->view());
  return dialog->view();
}

void AcceptClose() {
  GetNextDialog()->AcceptAppModalDialog();
}

void CancelClose() {
  GetNextDialog()->CancelAppModalDialog();
}

}  // namespace

class WindowClosingConfirmBrowserTest : public InProcessBrowserTest,
                                        public views::WidgetObserver {
 public:
  void SetUpOnMainThread() override {
    WindowClosingConfirmController::SuppressDialogForTesting(false);

    InProcessBrowserTest::SetUpOnMainThread();

    PrefService* prefs = browser()->GetProfile()->GetPrefs();
    // Enabled by default.
    EXPECT_TRUE(prefs->GetBoolean(kEnableWindowClosingConfirm));

    SetDialogCreationCallback();
  }

  void TearDownOnMainThread() override {
    WindowClosingConfirmController::SuppressDialogForTesting(true);
    WindowClosingConfirmDialogView::SetCreationCallbackForTesting(
        base::NullCallback());

    InProcessBrowserTest::TearDownOnMainThread();
  }

  bool ShouldAskBeforeClosing(BrowserWindowInterface* browser) {
    return WindowClosingConfirmController::From(browser)
        ->ShouldAskBeforeClosing();
  }

  void SetDialogCreationCallback() {
    WindowClosingConfirmDialogView::SetCreationCallbackForTesting(
        base::BindRepeating(&WindowClosingConfirmBrowserTest::
                                OnWindowClosingConfirmDialogCreated,
                            base::Unretained(this)));
  }

  void OnWindowClosingConfirmDialogCreated(views::DialogDelegateView* view) {
    view->GetWidget()->AddObserver(this);

    // This check detect whether multiple quit requests cause multiple dialog
    // creation.
    EXPECT_FALSE(closing_confirm_dialog_created_);

    closing_confirm_dialog_created_ = true;
    if (leave_dialog_open_) {
      return;
    }
    allow_to_close_ ? view->AcceptDialog() : view->CancelDialog();
  }

  void PrepareForBeforeUnloadDialog(content::WebContents* web_contents) {
    content::PrepContentsForBeforeUnloadTest(web_contents);
  }

  void PrepareForBeforeUnloadDialog(BrowserWindowInterface* browser) {
    for (int i = 0; i < browser->tab_strip_model()->count(); i++)
      PrepareForBeforeUnloadDialog(
          browser->tab_strip_model()->GetWebContentsAt(i));
  }

  void WaitForAllBrowsersToClose() {
    while (!GlobalBrowserCollection::GetInstance()->IsEmpty()) {
      ui_test_utils::WaitForBrowserToClose();
    }
  }

  void SetClosingBrowserCallbackAndWait() {
    run_loop_ = std::make_unique<base::RunLoop>();
    auto subscription =
        chrome::AddClosingAllBrowsersCallback(base::BindRepeating(
            &WindowClosingConfirmBrowserTest::OnClosingAllBrowserCallback,
            base::Unretained(this)));
    run_loop_->Run();
    run_loop_.reset();
  }

  // views::WidgetObserver:
  void OnWidgetDestroyed(views::Widget* widget) override {
    widget->RemoveObserver(this);

    if (run_loop_)
      run_loop_->Quit();
  }

  void WaitTillConfirmDialogClosed() {
    run_loop_ = std::make_unique<base::RunLoop>();
    run_loop_->Run();
  }

  // To detect the timing when BeforeUnloadFired() is called.
  void OnClosingAllBrowserCallback(bool closing) {
    if (run_loop_)
      run_loop_->Quit();
  }

  // Create a DownloadTestObserverInProgress that will wait for the
  // specified number of downloads to start.
  content::DownloadTestObserver* CreateInProgressWaiter(
      BrowserWindowInterface* browser,
      int num_downloads) {
    content::DownloadManager* download_manager =
        DownloadManagerForBrowser(browser);
    return new content::DownloadTestObserverInProgress(download_manager,
                                                       num_downloads);
  }

  content::DownloadManager* DownloadManagerForBrowser(
      BrowserWindowInterface* browser) {
    return browser->GetProfile()->GetDownloadManager();
  }

  DownloadPrefs* GetDownloadPrefs(BrowserWindowInterface* browser) {
    return DownloadPrefs::FromDownloadManager(
        DownloadManagerForBrowser(browser));
  }

  base::FilePath GetDownloadDirectory(BrowserWindowInterface* browser) {
    return GetDownloadPrefs(browser)->DownloadPath();
  }

  content::TestDownloadResponseHandler* test_response_handler() {
    return &test_response_handler_;
  }

  void SetDownloadConfirmReturn(bool allow) {
    BraveBrowserView::SetDownloadConfirmReturnForTesting(allow);
  }

  content::TestDownloadResponseHandler test_response_handler_;
  bool closing_confirm_dialog_created_ = false;
  bool allow_to_close_ = false;
  bool leave_dialog_open_ = false;
  std::unique_ptr<base::RunLoop> run_loop_;
};

IN_PROC_BROWSER_TEST_F(WindowClosingConfirmBrowserTest, TestWithTwoNTPTabs) {
  BrowserWindowInterface* browser_window = browser();
  // One tab. Doesn't need to ask.
  EXPECT_FALSE(ShouldAskBeforeClosing(browser_window));

  // Two tabs. Need to ask browser closing.
  ui_test_utils::NavigateToURLWithDisposition(
      browser_window, GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  EXPECT_TRUE(ShouldAskBeforeClosing(browser_window));

  closing_confirm_dialog_created_ = false;
  allow_to_close_ = true;

  // Do quit request twice and check second quit request doesn't make
  // another dialog. If it's created, DCHECK() in
  // OnWindowClosingConfirmDialogCreated() can detect.
  chrome::CloseWindow(browser_window);
  chrome::CloseWindow(browser_window);
  ui_test_utils::WaitForBrowserToClose(browser_window);
  EXPECT_TRUE(closing_confirm_dialog_created_);
}

// Closing every tab while the dialog is showing destroys the window, which
// also closes the dialog. That must not try to close the window again.
IN_PROC_BROWSER_TEST_F(WindowClosingConfirmBrowserTest,
                       TestClosingAllTabsWhileDialogIsShowing) {
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);

  leave_dialog_open_ = true;
  chrome::CloseWindow(browser());
  EXPECT_TRUE(closing_confirm_dialog_created_);

  BrowserWindowInterface* browser_window = browser();
  browser_window->GetTabStripModel()->CloseAllTabs();
  ui_test_utils::WaitForBrowserToClose(browser_window);
}

IN_PROC_BROWSER_TEST_F(WindowClosingConfirmBrowserTest, TestWithQuit) {
  BrowserWindowInterface* browser_window = browser();
  ui_test_utils::NavigateToURLWithDisposition(
      browser_window, GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  // Should ask closing.
  EXPECT_TRUE(ShouldAskBeforeClosing(browser_window));

  // Should not ask for quit command.
  closing_confirm_dialog_created_ = false;
  chrome::CloseAllBrowsersAndQuit();
  WaitForAllBrowsersToClose();
  EXPECT_FALSE(closing_confirm_dialog_created_);
}

IN_PROC_BROWSER_TEST_F(WindowClosingConfirmBrowserTest,
                       TestWithProfileDeletion) {
  // Make two tabs.
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  // Should ask closing for this browser window as this has more than one tab.
  EXPECT_TRUE(ShouldAskBeforeClosing(browser()));

  // However, should not ask for profile deletion.
  closing_confirm_dialog_created_ = false;
  webui::DeleteProfileAtPath(browser()->GetProfile()->GetPath(),
                             ProfileMetrics::DELETE_PROFILE_SETTINGS);
  ui_test_utils::WaitForBrowserToClose(browser());
  EXPECT_FALSE(closing_confirm_dialog_created_);
}

IN_PROC_BROWSER_TEST_F(WindowClosingConfirmBrowserTest,
                       TestWithOnBeforeUnload) {
  ASSERT_TRUE(embedded_test_server()->Start());

  BrowserWindowInterface* browser_window = browser();
  ASSERT_NO_FATAL_FAILURE(ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser_window, embedded_test_server()->GetURL("/beforeunload.html"))));
  ui_test_utils::NavigateToURLWithDisposition(
      browser_window, GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);

  PrepareForBeforeUnloadDialog(browser_window);

  // Check beforeunload dialog is launched after allowed to close window.
  allow_to_close_ = true;
  chrome::CloseWindow(browser_window);
  EXPECT_TRUE(closing_confirm_dialog_created_);
  ASSERT_NO_FATAL_FAILURE(CancelClose());
  SetClosingBrowserCallbackAndWait();
  EXPECT_TRUE(ShouldAskBeforeClosing(browser_window));

  // Check window closing dialog is launched again after cancelling
  // beforeunlaod handler.
  closing_confirm_dialog_created_ = false;
  allow_to_close_ = true;
  chrome::CloseWindow(browser_window);
  EXPECT_TRUE(closing_confirm_dialog_created_);

  // Close browser
  ASSERT_NO_FATAL_FAILURE(AcceptClose());
  ui_test_utils::WaitForBrowserToClose(browser_window);
}

// A quit cancelled from a beforeunload dialog must not keep suppressing the
// window closing confirmation for the rest of the session.
IN_PROC_BROWSER_TEST_F(WindowClosingConfirmBrowserTest,
                       TestWithQuitCancelledByOnBeforeUnload) {
  ASSERT_TRUE(embedded_test_server()->Start());

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/beforeunload.html")));
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  PrepareForBeforeUnloadDialog(browser());
  EXPECT_FALSE(BrowserCloseManager::BrowserClosingStarted());

  // Quitting doesn't ask, but the beforeunload dialog cancels the quit.
  chrome::CloseAllBrowsersAndQuit();
  EXPECT_TRUE(BrowserCloseManager::BrowserClosingStarted());
  ASSERT_NO_FATAL_FAILURE(CancelClose());
  SetClosingBrowserCallbackAndWait();
  EXPECT_FALSE(closing_confirm_dialog_created_);
  EXPECT_FALSE(BrowserCloseManager::BrowserClosingStarted());
  EXPECT_TRUE(ShouldAskBeforeClosing(browser()));

  // Closing the window asks again.
  allow_to_close_ = true;
  PrepareForBeforeUnloadDialog(browser());
  chrome::CloseWindow(browser());
  EXPECT_TRUE(closing_confirm_dialog_created_);
  ASSERT_NO_FATAL_FAILURE(AcceptClose());
  ui_test_utils::WaitForBrowserToClose(browser());
}

// Disabling on Mac due to excessive flakiness
// https://github.com/brave/brave-browser/issues/57731
#if BUILDFLAG(IS_MAC)
#define MAYBE_TestWithDownload DISABLED_TestWithDownload
#else
#define MAYBE_TestWithDownload TestWithDownload
#endif
IN_PROC_BROWSER_TEST_F(WindowClosingConfirmBrowserTest,
                       MAYBE_TestWithDownload) {
// On macOS, download in-progress warning is not shown for normal profile window
// closing as it can still continue after window is closed.
// However, private profile window works like normal window of other platforms.
// So, test with private profile window on macOS.
#if BUILDFLAG(IS_MAC)
  BrowserWindowInterface* browser_window = CreateIncognitoBrowser();
#else
  BrowserWindowInterface* browser_window = browser();
#endif
  browser_window->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kPromptForDownload, false);

  test_response_handler()->RegisterToTestServer(embedded_test_server());
  ASSERT_TRUE(embedded_test_server()->Start());
  GURL url = embedded_test_server()->GetURL("/large_file");

  content::TestDownloadHttpResponse::Parameters parameters;
  parameters.size = base::MiB(32).InBytes(); /* 32MB file. */
  content::TestDownloadHttpResponse::StartServing(parameters, url);

  // Ensure that we have enough disk space to download the large file.
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    std::optional<int64_t> free_space = base::SysInfo::AmountOfFreeDiskSpace(
        GetDownloadDirectory(browser_window));
    ASSERT_TRUE(free_space.has_value());
    ASSERT_LE(parameters.size, *free_space)
        << "Not enough disk space to download. Got " << *free_space;
  }

  // Make browser has two tabs.
  ui_test_utils::NavigateToURLWithDisposition(
      browser_window, GURL(url::kAboutBlankURL),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);

  std::unique_ptr<content::DownloadTestObserver> progress_waiter(
      CreateInProgressWaiter(browser_window, 1));

  // Start downloading a file, wait for it to be created.
  ui_test_utils::NavigateToURLWithDisposition(
      browser_window, url, ui::mojom::WindowOpenDisposition::kCurrentTab,
      ui_test_utils::BROWSER_TEST_NO_WAIT);
  progress_waiter->WaitForFinished();

  EXPECT_EQ(1u, progress_waiter->NumDownloadsSeenInState(
                    download::DownloadItem::IN_PROGRESS));

  // Don't allow window closing while downloading.
  allow_to_close_ = false;
  closing_confirm_dialog_created_ = false;
  SetDownloadConfirmReturn(false);
  chrome::CloseWindow(browser_window);
  EXPECT_TRUE(closing_confirm_dialog_created_);
  EXPECT_TRUE(ShouldAskBeforeClosing(browser_window));
  WaitTillConfirmDialogClosed();

  // Allow window closing while downloading and don't cancel downloading.
  // Then, we could ask window closing again.
  allow_to_close_ = true;
  closing_confirm_dialog_created_ = false;
  SetDownloadConfirmReturn(false);
  chrome::CloseWindow(browser_window);
  EXPECT_TRUE(closing_confirm_dialog_created_);
  WaitTillConfirmDialogClosed();
  SetClosingBrowserCallbackAndWait();
  EXPECT_TRUE(ShouldAskBeforeClosing(browser_window));

  // Close window again by cancelling download to terminate test.
  allow_to_close_ = true;
  closing_confirm_dialog_created_ = false;
  SetDownloadConfirmReturn(true);
  chrome::CloseWindow(browser_window);
  EXPECT_TRUE(closing_confirm_dialog_created_);
  WaitTillConfirmDialogClosed();
}
