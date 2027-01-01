/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/shared_pinned_tab_service.h"

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/sidebar/sidebar_web_panel_controller.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/test/shared_pinned_tab_service_browsertest.h"
#include "brave/browser/ui/views/frame/split_view/brave_multi_contents_view.h"
#include "brave/browser/ui/views/tabs/shared_pinned_tab_dummy_view_views.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "brave/components/sidebar/common/features.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_web_contents_delegate/browser_web_contents_delegate.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/recently_audible_helper.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/toasts/toast_features.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/test/base/platform_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/sessions/core/session_types.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_alert.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "ui/base/page_transition_types.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/any_widget_observer.h"
#include "ui/views/widget/widget.h"

namespace {

// What |browser|'s window is actually rendering, as opposed to what its
// TabStripModel calls active. The web panel has its own pane and is not
// included.
std::vector<content::WebContents*> VisiblePaneContents(
    BrowserWindowInterface* browser) {
  std::vector<content::WebContents*> contentses;
  for (ContentsContainerView* container :
       BrowserView::GetBrowserViewForBrowser(browser)
           ->GetContentsContainerViews()) {
    if (container->GetVisible()) {
      contentses.push_back(container->contents_view()->web_contents());
    }
  }
  return contentses;
}

// Whether the "this tab is open in another window" placeholder is installed in
// |pane|. SharedPinnedTabDummyView::CreateAndInstall() hands it to
// views::WebView::TakeCrashedOverlayView(), which adds it as a child of the
// pane's web view.
bool HasPlaceholderInPane(const views::View* pane) {
  return std::ranges::any_of(pane->children(), [](const views::View* child) {
    return views::IsViewClass<SharedPinnedTabDummyViewViews>(child);
  });
}

// Same, for the pane that is showing |contents|.
bool HasPlaceholderInPaneFor(BrowserWindowInterface* browser,
                             content::WebContents* contents) {
  auto* container = BrowserView::GetBrowserViewForBrowser(browser)
                        ->GetContentsContainerViewFor(contents);
  return container && HasPlaceholderInPane(container->contents_view());
}

// The shared contents behind each of |model|'s pinned tabs, or nullptr for a
// pinned tab that isn't tracked.
std::vector<content::WebContents*> SharedContentsOfPinnedTabs(
    SharedPinnedTabService* service,
    TabStripModel* model) {
  std::vector<content::WebContents*> shared_contentses;
  for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
    content::WebContents* contents = model->GetWebContentsAt(i);
    if (service->IsDummyContents(contents)) {
      contents =
          SharedPinnedTabService::GetSharedContentsForDummyContents(contents);
    } else if (!service->IsSharedContents(contents)) {
      contents = nullptr;
    }
    shared_contentses.push_back(contents);
  }
  return shared_contentses;
}

}  // namespace

SharedPinnedTabServiceBrowserTest::SharedPinnedTabServiceBrowserTest()
    : feature_list_(tabs::kBraveSharedPinnedTabs) {}

SharedPinnedTabServiceBrowserTest::~SharedPinnedTabServiceBrowserTest() =
    default;

BrowserWindowInterface* SharedPinnedTabServiceBrowserTest::CreateNewBrowser() {
  auto* new_browser =
      chrome::OpenEmptyWindow(browser()->GetProfile(),
                              /*should_trigger_session_restore= */ false);
  TrackBrowser(new_browser);
  return new_browser;
}

void SharedPinnedTabServiceBrowserTest::TrackBrowser(
    BrowserWindowInterface* browser) {
  browsers_.push_back(browser->GetWeakPtr());
}

SharedPinnedTabService* SharedPinnedTabServiceBrowserTest::GetForBrowser(
    BrowserWindowInterface* browser) {
  return SharedPinnedTabServiceFactory::GetForProfile(browser->GetProfile());
}

void SharedPinnedTabServiceBrowserTest::WaitUntil(
    base::RepeatingCallback<bool()> condition) {
  if (condition.Run()) {
    return;
  }

  base::RepeatingTimer scheduler;
  scheduler.Start(FROM_HERE, base::Milliseconds(100),
                  base::BindLambdaForTesting([this, &condition] {
                    if (condition.Run()) {
                      run_loop_->Quit();
                    }
                  }));
  Run();
}

void SharedPinnedTabServiceBrowserTest::Run() {
  run_loop_ = std::make_unique<base::RunLoop>();
  run_loop_->Run();
}

// InProcessBrowserTest:
void SharedPinnedTabServiceBrowserTest::TearDownOnMainThread() {
  for (auto& browser : browsers_) {
    if (browser) {
      BrowserWindow::FromBrowser(browser.get())->Close();
    }
  }

  WaitUntil(base::BindLambdaForTesting([&]() {
    return std::ranges::none_of(browsers_, [](const auto& b) { return !!b; });
  }));

  InProcessBrowserTest::TearDownOnMainThread();
}

void SharedPinnedTabServiceBrowserTest::SetUpOnMainThread() {
  PlatformBrowserTest::SetUpOnMainThread();

  host_resolver()->AddRule("*", "127.0.0.1");
  mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);

  https_server_ = std::make_unique<net::EmbeddedTestServer>(
      net::test_server::EmbeddedTestServer::TYPE_HTTPS);
  https_server_->RegisterRequestHandler(base::BindLambdaForTesting(
      [](const net::test_server::HttpRequest& request)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_code(net::HTTP_OK);
        response->set_content(R"html(
        <html>
          <body>
            Hello World!
          </body>
        </html>
        )html");
        response->set_content_type("text/html; charset=utf-8");
        return response;
      }));
  ASSERT_TRUE(https_server_->Start());

  browser()->GetProfile()->GetPrefs()->SetBoolean(brave_tabs::kSharedPinnedTab,
                                                  true);
}

void SharedPinnedTabServiceBrowserTest::SetUpCommandLine(
    base::CommandLine* command_line) {
  PlatformBrowserTest::SetUpCommandLine(command_line);
  mock_cert_verifier_.SetUpCommandLine(command_line);
}

void SharedPinnedTabServiceBrowserTest::SetUpInProcessBrowserTestFixture() {
  PlatformBrowserTest::SetUpInProcessBrowserTestFixture();
  mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
}

void SharedPinnedTabServiceBrowserTest::TearDownInProcessBrowserTestFixture() {
  mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
  PlatformBrowserTest::TearDownInProcessBrowserTestFixture();
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest, PinAndUnpinTabs) {
  // Precondition
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  ASSERT_EQ(1, tab_strip_model_1->count());
  ASSERT_FALSE(tab_strip_model_1->IsTabPinned(0));

  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  ASSERT_EQ(1, tab_strip_model_2->count());
  ASSERT_FALSE(tab_strip_model_2->IsTabPinned(0));

  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  // Test: set a tab pinned and see if it's synchronized
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  EXPECT_TRUE(tab_strip_model_1->IsTabPinned(0));
  EXPECT_TRUE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_1->GetWebContentsAt(0)));
  EXPECT_FALSE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  EXPECT_EQ(2, tab_strip_model_2->count());
  EXPECT_TRUE(tab_strip_model_2->IsTabPinned(0));
  EXPECT_FALSE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_2->GetWebContentsAt(0)));
  EXPECT_TRUE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_2->GetWebContentsAt(0)));

  // Test: Unpin the tab and see if it's synchronized
  BrowserWindow::FromBrowser(browser_1)->Show();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ false);
  EXPECT_FALSE(tab_strip_model_1->IsTabPinned(0));
  WaitUntil(base::BindLambdaForTesting([&]() {
    return shared_pinned_tab_service->IsSharedContents(
        tab_strip_model_1->GetWebContentsAt(0));
  }));
  EXPECT_FALSE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  WaitUntil(base::BindLambdaForTesting(
      [&]() { return tab_strip_model_2->count() == 1; }));

  EXPECT_FALSE(tab_strip_model_2->IsTabPinned(0));
  EXPECT_FALSE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_2->GetWebContentsAt(0)));
  EXPECT_FALSE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_2->GetWebContentsAt(0)));
}

class SharedPinnedTreeTabServiceBrowserTest
    : public SharedPinnedTabServiceBrowserTest {
 public:
  SharedPinnedTreeTabServiceBrowserTest() {
    tree_feature_list_.InitAndEnableFeature(tabs::kBraveTreeTab);
  }

 private:
  base::test::ScopedFeatureList tree_feature_list_;
};

IN_PROC_BROWSER_TEST_F(SharedPinnedTreeTabServiceBrowserTest,
                       UnpinSharedTabViaContextMenu_KeepsTabAndRemovesDummy) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);
  prefs->SetBoolean(brave_tabs::kTreeTabsEnabled, true);

  auto* model = browser()->tab_strip_model();
  auto* other_model = CreateNewBrowser()->GetTabStripModel();
  auto* contents = model->GetWebContentsAt(0);
  auto* service = GetForBrowser(browser());

  // Don't Show() browser() here. On Linux its activation completes late, after
  // a deactivation caused by the other window, so OnBrowserActivated() can run
  // between the unpin below and the service's posted OnTabUnpinned().
  // SynchronizeNewBrowser() then treats the unpinned browser as out of sync and
  // inserts a new dummy tab at index 0.
  model->SetTabPinned(0, true);
  ASSERT_TRUE(service->IsSharedContents(contents));
  ASSERT_EQ(2, other_model->count());

  // The context-menu command moves the tab through a detached tree node.
  model->ExecuteContextMenuCommand(model->GetTabAtIndex(0)->GetHandle(),
                                   TabStripModel::CommandTogglePinned);
  EXPECT_EQ(contents, model->GetWebContentsAt(0));
  EXPECT_FALSE(model->IsTabPinned(0));

  ASSERT_TRUE(
      base::test::RunUntil([&]() { return other_model->count() == 1; }));
  EXPECT_EQ(contents, model->GetWebContentsAt(0));
  EXPECT_FALSE(service->IsSharedContents(contents));
  EXPECT_FALSE(service->IsDummyContents(contents));
}

// An activation of the browser between an unpin and the service's deferred
// handling of it must not make the service think the browser is out of sync.
IN_PROC_BROWSER_TEST_F(
    SharedPinnedTreeTabServiceBrowserTest,
    ActivateBrowserBeforeUnpinIsHandled_DoesNotAddStrayDummy) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);
  prefs->SetBoolean(brave_tabs::kTreeTabsEnabled, true);

  auto* model = browser()->tab_strip_model();
  auto* other_model = CreateNewBrowser()->GetTabStripModel();
  auto* contents = model->GetWebContentsAt(0);
  auto* service = GetForBrowser(browser());

  model->SetTabPinned(0, true);
  ASSERT_TRUE(service->IsSharedContents(contents));
  ASSERT_EQ(2, other_model->count());

  // Unpinning defers the service's handling to a posted task. Activate the
  // browser before that task runs, as a late window activation can.
  model->ExecuteContextMenuCommand(model->GetTabAtIndex(0)->GetHandle(),
                                   TabStripModel::CommandTogglePinned);
  ASSERT_FALSE(model->IsTabPinned(0));
  service->OnBrowserActivated(browser());
  EXPECT_EQ(1, model->count());

  ASSERT_TRUE(
      base::test::RunUntil([&]() { return other_model->count() == 1; }));
  EXPECT_EQ(1, model->count());
  EXPECT_EQ(contents, model->GetWebContentsAt(0));
  EXPECT_FALSE(model->IsTabPinned(0));
  EXPECT_FALSE(service->IsSharedContents(contents));
  EXPECT_FALSE(service->IsDummyContents(contents));
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest, ActivatePinnedTab) {
  // Precondition
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();

  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();

  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  ASSERT_TRUE(tab_strip_model_1->IsTabPinned(0));
  ASSERT_TRUE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_1->GetWebContentsAt(0)));
  ASSERT_FALSE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  ASSERT_TRUE(tab_strip_model_2->IsTabPinned(0));
  ASSERT_FALSE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_2->GetWebContentsAt(0)));
  ASSERT_TRUE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_2->GetWebContentsAt(0)));

  // Test: Activating a pinned tab in other browser(2) should bring the contents
  // from the browser(1).
  BrowserWindow::FromBrowser(browser_2)->Show();
  ui::ListSelectionModel selection;
  selection.set_active(0);
  selection.SetSelectedIndex(0);
  tab_strip_model_2->SetSelectionFromModel(selection);

  WaitUntil(base::BindLambdaForTesting([&]() {
    return shared_pinned_tab_service->IsSharedContents(
        tab_strip_model_2->GetWebContentsAt(0));
  }));
  EXPECT_FALSE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_2->GetWebContentsAt(0)));

  EXPECT_FALSE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_1->GetWebContentsAt(0)));
  EXPECT_TRUE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_1->GetWebContentsAt(0)));
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest, NewBrowser) {
  // Precondition
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);
  ASSERT_TRUE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  // Test: Creates a new browser while there are tabs already pinned. The new
  // browser should have pinned tabs.
  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return tab_strip_model_2->count() > 1; }));
  EXPECT_TRUE(tab_strip_model_2->IsTabPinned(0));

  EXPECT_TRUE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_2->GetWebContentsAt(0)));
  EXPECT_FALSE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_2->GetWebContentsAt(0)));
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest, SynchronizeURL) {
  // Given that there're multiple windows with shared pinned tabs
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);
  ASSERT_TRUE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  // When new window is open,
  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return tab_strip_model_2->count() > 1; }));
  ASSERT_TRUE(tab_strip_model_2->IsTabPinned(0));

  // Then a dummy pinned tab in the window should have the same URL as the
  // shared pinned tab.
  EXPECT_EQ(tab_strip_model_1->GetWebContentsAt(0)->GetVisibleURL(),
            tab_strip_model_2->GetWebContentsAt(0)
                ->GetController()
                .GetVisibleEntry()
                ->GetVirtualURL());

  // When navigate to other sites,
  GURL url = https_server()->GetURL("www.example.com", "/index.html");

  ASSERT_TRUE(
      content::NavigateToURL(tab_strip_model_1->GetWebContentsAt(0), url));
  ASSERT_EQ(url, tab_strip_model_1->GetWebContentsAt(0)->GetVisibleURL());

  // Then dummy contents' URL should be synchronized.
  EXPECT_EQ(tab_strip_model_1->GetWebContentsAt(0)->GetVisibleURL(),
            tab_strip_model_2->GetWebContentsAt(0)
                ->GetController()
                .GetVisibleEntry()
                ->GetVirtualURL());
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       SynchronizeBlockedState) {
  // Given that there're multiple windows with shared pinned tabs
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return tab_strip_model_2->count() > 1; }));
  ASSERT_TRUE(tab_strip_model_2->IsTabPinned(0));
  auto* dummy_contents = tab_strip_model_2->GetWebContentsAt(0);
  ASSERT_TRUE(shared_pinned_tab_service->IsDummyContents(dummy_contents));
  EXPECT_FALSE(
      shared_pinned_tab_service->GetTabDataForDummyContents(0, dummy_contents)
          ->blocked);

  // When the shared pinned tab gets blocked, e.g. by a modal dialog,
  tab_strip_model_1->SetTabBlocked(0, /* blocked= */ true);

  // Then the dummy pinned tab should reflect it, so it shows the attention
  // icon.
  EXPECT_TRUE(
      shared_pinned_tab_service->GetTabDataForDummyContents(0, dummy_contents)
          ->blocked);

  // When the shared pinned tab gets unblocked,
  tab_strip_model_1->SetTabBlocked(0, /* blocked= */ false);

  // Then the dummy pinned tab should reflect it too.
  EXPECT_FALSE(
      shared_pinned_tab_service->GetTabDataForDummyContents(0, dummy_contents)
          ->blocked);
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       SynchronizeNeedsAttention) {
  // Given that there're multiple windows with a shared pinned tab
  auto* tab_strip_model_1 = browser()->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_tab = tab_strip_model_1->GetTabAtIndex(0);
  auto* shared_pinned_tab_service = GetForBrowser(browser());
  ASSERT_TRUE(shared_pinned_tab_service);

  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return tab_strip_model_2->count() > 1; }));
  auto* dummy_contents = tab_strip_model_2->GetWebContentsAt(0);
  ASSERT_TRUE(shared_pinned_tab_service->IsDummyContents(dummy_contents));
  auto dummy_needs_attention = [&]() {
    return shared_pinned_tab_service
        ->GetTabDataForDummyContents(0, dummy_contents)
        ->needs_attention;
  };
  EXPECT_FALSE(dummy_needs_attention());

  // When the shared pinned tab needs attention, e.g. for a JS dialog,
  TabUIHelper::From(shared_tab)->SetNeedsAttention(true);

  // Then the dummy pinned tab should show it too.
  WaitUntil(
      base::BindLambdaForTesting([&]() { return dummy_needs_attention(); }));

  TabUIHelper::From(shared_tab)->SetNeedsAttention(false);
  WaitUntil(
      base::BindLambdaForTesting([&]() { return !dummy_needs_attention(); }));
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       SynchronizeAudioState) {
  // Given that there're multiple windows with an audible shared pinned tab
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_contents = tab_strip_model_1->GetWebContentsAt(0);
  RecentlyAudibleHelper::FromWebContents(shared_contents)
      ->SetCurrentlyAudibleForTesting();
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return tab_strip_model_2->count() > 1; }));
  ASSERT_TRUE(tab_strip_model_2->IsTabPinned(0));
  auto* dummy_contents = tab_strip_model_2->GetWebContentsAt(0);
  ASSERT_TRUE(shared_pinned_tab_service->IsDummyContents(dummy_contents));
  auto dummy_alert_state = [&]() {
    return shared_pinned_tab_service
        ->GetTabDataForDummyContents(0, dummy_contents)
        ->alert_state;
  };
  EXPECT_NE(dummy_alert_state(), tabs::TabAlert::kAudioMuting);

  // When the shared pinned tab gets muted,
  ASSERT_TRUE(SetTabAudioMuted(shared_contents, /* mute= */ true,
                               TabMutedReason::kAudioIndicator,
                               /* extension_id= */ std::string()));

  // Then the dummy pinned tab should show it muted.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return dummy_alert_state() == tabs::TabAlert::kAudioMuting; }));

  // When the shared pinned tab gets unmuted,
  ASSERT_TRUE(SetTabAudioMuted(shared_contents, /* mute= */ false,
                               TabMutedReason::kAudioIndicator,
                               /* extension_id= */ std::string()));

  // Then the dummy pinned tab should show it playing again.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return dummy_alert_state() == tabs::TabAlert::kAudioPlaying; }));
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       CloseWindowWhenAllTabsAreSharedPinnedTabs) {
  // Given that there're multiple windows with shared pinned tabs
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* browser_2 = CreateNewBrowser();

  // When all unpinned tabs are closed in a window,
  while (browser_2->tab_strip_model()->count() >
         browser_2->tab_strip_model()->IndexOfFirstNonPinnedTab()) {
    browser_2->tab_strip_model()->CloseWebContentsAt(
        browser_2->tab_strip_model()->count() - 1, /*close_types*/ 0);
  }

  // Then the window should be closed
  WaitUntil(base::BindRepeating(
      []() { return GlobalBrowserCollection::GetInstance()->GetSize() == 1; }));
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest, PreferenceChanged) {
  // Given that there're multiple windows with shared pinned tabs
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  chrome::AddTabAt(browser_1, GURL(), /*index*/ -1, /*foreground*/ true);

  auto* browser_2 = CreateNewBrowser();
  browser_2->tab_strip_model()->SetTabPinned(1, true);
  chrome::AddTabAt(browser_2, GURL(), /*index*/ -1, /*foreground*/ true);

  ASSERT_EQ(3, browser_1->tab_strip_model()->count());
  ASSERT_TRUE(browser_1->tab_strip_model()->IsTabPinned(0));
  ASSERT_TRUE(browser_1->tab_strip_model()->IsTabPinned(1));

  ASSERT_EQ(3, browser_2->tab_strip_model()->count());
  ASSERT_TRUE(browser_2->tab_strip_model()->IsTabPinned(0));
  ASSERT_TRUE(browser_2->tab_strip_model()->IsTabPinned(1));

  // When disabling the shared pinned tab preference
  browser_1->GetProfile()->GetPrefs()->SetBoolean(brave_tabs::kSharedPinnedTab,
                                                  false);

  // Then all dummy contents should be gone.
  EXPECT_EQ(2, browser_1->tab_strip_model()->count());
  EXPECT_TRUE(browser_1->tab_strip_model()->IsTabPinned(0));
  EXPECT_FALSE(browser_1->tab_strip_model()->IsTabPinned(1));

  EXPECT_EQ(2, browser_2->tab_strip_model()->count());
  EXPECT_TRUE(browser_2->tab_strip_model()->IsTabPinned(0));
  EXPECT_FALSE(browser_2->tab_strip_model()->IsTabPinned(1));

  // When enabling the shared pinned tab preference
  browser_1->GetProfile()->GetPrefs()->SetBoolean(brave_tabs::kSharedPinnedTab,
                                                  true);

  // All pinned tabs should be synchronized
  EXPECT_EQ(3, browser_1->tab_strip_model()->count());
  EXPECT_TRUE(browser_1->tab_strip_model()->IsTabPinned(0));
  EXPECT_TRUE(browser_1->tab_strip_model()->IsTabPinned(1));

  EXPECT_EQ(3, browser_2->tab_strip_model()->count());
  EXPECT_TRUE(browser_2->tab_strip_model()->IsTabPinned(0));
  EXPECT_TRUE(browser_2->tab_strip_model()->IsTabPinned(1));
}

// On session restore, each shared contents comes back in the window that last
// owned it. Activating such a window must only add the shared pinned tabs it's
// missing, not duplicate the ones it already holds.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       RestoredWindowOwningSharedTab_DoesNotDuplicate) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  ASSERT_TRUE(
      content::NavigateToURL(model_1->GetActiveWebContents(),
                             https_server()->GetURL("a.com", "/index.html")));
  model_1->SetTabPinned(0, /* pinned= */ true);
  ASSERT_TRUE(service->IsSharedContents(model_1->GetWebContentsAt(0)));

  // Restore a window like session restore does: tabs are added before the
  // window is shown and activated.
  auto* browser_2 = CreateBrowserWindow(BrowserWindowCreateParams(
      browser()->GetProfile(), /*from_user_gesture=*/true));
  TrackBrowser(browser_2);
  sessions::SerializedNavigationEntry navigation;
  navigation.set_index(0);
  navigation.set_virtual_url(https_server()->GetURL("b.com", "/index.html"));
  navigation.set_transition_type(ui::PAGE_TRANSITION_TYPED);
  chrome::AddRestoredTab(browser_2, base::span_from_ref(navigation),
                         /*tab_index=*/0,
                         /*selected_navigation=*/0, /*extension_app_id=*/"",
                         /*group=*/std::nullopt, /*select=*/false, /*pin=*/true,
                         base::TimeTicks(), base::Time(), nullptr,
                         sessions::SerializedUserAgentOverride(), {},
                         /*from_session_restore=*/true,
                         /*is_active_browser=*/true);
  auto* model_2 = browser_2->tab_strip_model();
  auto* restored_contents = model_2->GetWebContentsAt(0);
  ASSERT_TRUE(service->IsSharedContents(restored_contents));
  ASSERT_EQ(2, model_1->IndexOfFirstNonPinnedTab());

  service->OnBrowserActivated(browser_2);

  // Both windows have exactly the two shared pinned tabs, in the same order.
  EXPECT_EQ(2, model_1->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(2, model_2->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(restored_contents, model_2->GetWebContentsAt(0));
  EXPECT_TRUE(service->IsDummyContents(model_2->GetWebContentsAt(1)));
  EXPECT_TRUE(service->IsDummyContents(model_1->GetWebContentsAt(0)));
  EXPECT_TRUE(service->IsSharedContents(model_1->GetWebContentsAt(1)));
}

// A duplicated pinned tab has the same URL as the pinned tab next to it, but
// it's a new shared pinned tab, not a stand-in for the one next to it.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       DuplicatePinnedTab_AddsSharedPinnedTab) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  auto* model_2 = CreateNewBrowser()->GetTabStripModel();
  ASSERT_TRUE(
      content::NavigateToURL(model_1->GetActiveWebContents(),
                             https_server()->GetURL("a.com", "/index.html")));
  model_1->SetTabPinned(0, /* pinned= */ true);

  ASSERT_TRUE(chrome::DuplicateTabAt(browser(), 0));
  ASSERT_TRUE(chrome::DuplicateTabAt(browser(), 0));
  ASSERT_EQ(3, model_1->IndexOfFirstNonPinnedTab());

  const auto shared_contentses = SharedContentsOfPinnedTabs(service, model_1);
  EXPECT_FALSE(std::ranges::contains(shared_contentses, nullptr));
  EXPECT_EQ(
      3u, std::set(shared_contentses.begin(), shared_contentses.end()).size());
  EXPECT_EQ(shared_contentses, SharedContentsOfPinnedTabs(service, model_2));
}

// Moving a pinned tab to a new window must not touch the new window before it
// has any tabs.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       MovePinnedTabToNewWindow) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_contents = model_1->GetWebContentsAt(0);
  chrome::AddTabAt(browser(), GURL(), /*index*/ -1, /*foreground*/ true);

  ui_test_utils::BrowserCreatedObserver browser_created_observer;
  chrome::MoveTabsToNewWindow(browser(), {0});
  BrowserWindowInterface* browser_2 = browser_created_observer.Wait();
  ASSERT_TRUE(browser_2);
  TrackBrowser(browser_2);

  auto* model_2 = browser_2->GetTabStripModel();
  ASSERT_EQ(1, model_2->count());
  EXPECT_TRUE(model_2->IsTabPinned(0));
  EXPECT_EQ(shared_contents, model_2->GetWebContentsAt(0));
  EXPECT_TRUE(service->IsSharedContents(shared_contents));
  EXPECT_EQ(std::vector<content::WebContents*>{shared_contents},
            SharedContentsOfPinnedTabs(service, model_1));
}

// A pinned tab moved to another window as an unpinned tab is no longer shared.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       MovePinnedTabToOtherWindowAsUnpinned) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  model_1->SetTabPinned(0, /* pinned= */ true);
  auto* moved_contents = model_1->GetWebContentsAt(0);
  chrome::AddTabAt(browser(), GURL(), /*index*/ -1, /*foreground*/ true);
  auto* model_2 = CreateNewBrowser()->GetTabStripModel();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return model_2->IndexOfFirstNonPinnedTab() == 1; }));

  model_2->InsertDetachedTabAt(model_2->count(),
                               model_1->DetachTabAtForInsertion(0),
                               AddTabTypes::ADD_NONE);

  EXPECT_EQ(0, model_1->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(0, model_2->IndexOfFirstNonPinnedTab());
  const int moved_index = model_2->GetIndexOfWebContents(moved_contents);
  ASSERT_NE(TabStripModel::kNoTab, moved_index);
  EXPECT_FALSE(service->IsSharedContents(moved_contents));

  // Closing it must not look for it among the shared pinned tabs.
  model_2->CloseWebContentsAt(moved_index, /* close_type */ 0);
}

// A window that hasn't been synchronized yet may lack shared pinned tabs that
// other windows have. Changes to those tabs must not be mirrored into it.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       ChangePinnedTabMissingFromUnsynchronizedWindow) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_contents = model_1->GetWebContentsAt(0);

  // Like session restore, add tabs to a window before it's activated.
  auto* browser_2 = CreateBrowserWindow(BrowserWindowCreateParams(
      browser()->GetProfile(), /*from_user_gesture=*/true));
  TrackBrowser(browser_2);
  chrome::AddTabAt(browser_2, GURL(), /*index*/ -1, /*foreground*/ true);
  auto* model_2 = browser_2->GetTabStripModel();
  model_2->SetTabPinned(0, /* pinned= */ true);
  ASSERT_EQ(1, model_2->count());
  ASSERT_EQ(2, model_1->IndexOfFirstNonPinnedTab());
  ASSERT_EQ(shared_contents, model_1->GetWebContentsAt(1));

  model_1->SetTabBlocked(1, /* blocked= */ true);

  service->OnBrowserActivated(browser_2);
  ASSERT_EQ(2, model_2->IndexOfFirstNonPinnedTab());
  auto* dummy_contents = model_2->GetWebContentsAt(1);
  ASSERT_EQ(shared_contents,
            SharedPinnedTabService::GetSharedContentsForDummyContents(
                dummy_contents));
  EXPECT_TRUE(service->GetTabDataForDummyContents(1, dummy_contents)->blocked);
}

#if !BUILDFLAG(IS_MAC)
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest, BringAllTabs) {
  // Given that there're multiple windows with shared pinned tabs
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);
  ASSERT_TRUE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  auto* browser_2 = CreateNewBrowser();
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return tab_strip_model_2->count() > 1; }));
  ASSERT_TRUE(tab_strip_model_2->IsTabPinned(0));
  BrowserWebContentsDelegate::From(browser_2)->ActivateContents(
      tab_strip_model_2->GetWebContentsAt(0));
  BrowserWindow::FromBrowser(browser_2)->Show();
  WaitUntil(base::BindLambdaForTesting([&]() {
    return shared_pinned_tab_service->IsSharedContents(
        tab_strip_model_2->GetWebContentsAt(0));
  }));
  ASSERT_TRUE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  // When running "Bring all tabs to this window".
  brave::BringAllTabs(browser_1);

  // Then only the target browser should be left with shared contents.
  WaitUntil(base::BindLambdaForTesting([&]() {
    return GlobalBrowserCollection::GetInstance()->GetSize() == 1u;
  }));
  BrowserWindow::FromBrowser(browser_1)->Show();
  WaitUntil(base::BindLambdaForTesting([&]() {
    return shared_pinned_tab_service->IsSharedContents(
        tab_strip_model_1->GetWebContentsAt(0));
  }));
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceBrowserTest,
                       CloseTabShortCutShouldBeDisabled) {
  auto* browser = CreateNewBrowser();
  chrome::NewTab(browser, NewTabTypes::kNewTabCommand);

  EXPECT_EQ(browser->tab_strip_model()->count(), 2);
  EXPECT_EQ(browser->tab_strip_model()->active_index(), 1);

  EXPECT_EQ(browser->tab_strip_model()->SetTabPinned(1, true), 0);
  EXPECT_EQ(browser->tab_strip_model()->active_index(), 0);

  auto* browser_view =
      static_cast<BrowserView*>(BrowserWindow::FromBrowser(browser));

  // When Command + w is pressed
  browser_view->AcceleratorPressed(
      ui::Accelerator(ui::VKEY_W, ui::EF_CONTROL_DOWN));

  // Then the tab should not be closed.
  EXPECT_EQ(browser->tab_strip_model()->count(), 2);

  // When other ways to close the tab are tried
  chrome::ExecuteCommand(browser, IDC_CLOSE_TAB);

  // Then tab should be closed
  EXPECT_EQ(browser->tab_strip_model()->count(), 1);
}
#endif  // !BUILDFLAG(IS_MAC)

// The sidebar web panel is backed by an ordinary pinned tab, but it's
// window-local UI, not one of the user's pinned tabs - it must never be
// tracked or mirrored by SharedPinnedTabService.
class SharedPinnedTabServiceWithWebPanelBrowserTest
    : public SharedPinnedTabServiceBrowserTest {
 public:
  SharedPinnedTabServiceWithWebPanelBrowserTest() {
    web_panel_feature_list_.InitAndEnableFeature(
        sidebar::features::kSidebarWebPanel);
  }

 protected:
  // Opens `url` as a web panel in `browser` and returns its pinned tab's
  // contents.
  content::WebContents* OpenWebPanel(BrowserWindowInterface* browser,
                                     const GURL& url) {
    auto* service =
        sidebar::SidebarServiceFactory::GetForProfile(browser->GetProfile());
    service->AddItem(sidebar::SidebarItem::CreateWebPanelItem(url, u"title"));
    auto* controller = sidebar::SidebarController::From(browser);
    controller->OnItemPressed(controller->model()->GetAllSidebarItems().size() -
                              1);
    return const_cast<content::WebContents*>(
        controller->GetWebPanelController()->panel_contents());
  }

 private:
  base::test::ScopedFeatureList web_panel_feature_list_;
};

IN_PROC_BROWSER_TEST_F(
    SharedPinnedTabServiceWithWebPanelBrowserTest,
    OpenWebPanel_AlongsideRealSharedPinnedTab_OnlyRealTabIsMirrored) {
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  ASSERT_TRUE(shared_pinned_tab_service->IsSharedContents(
      tab_strip_model_1->GetWebContentsAt(0)));

  // The panel is inserted at index 0, pushing the real pinned tab to index 1.
  auto* panel_contents = OpenWebPanel(browser_1, GURL("https://brave.com/"));
  ASSERT_TRUE(panel_contents);
  ASSERT_EQ(2, tab_strip_model_1->IndexOfFirstNonPinnedTab())
      << "the real pinned tab and the panel's own pinned tab";

  auto* browser_2 = CreateNewBrowser();
  shared_pinned_tab_service->OnBrowserActivated(browser_2);
  auto* tab_strip_model_2 = browser_2->tab_strip_model();

  // Exactly one dummy - for the real shared tab - never the panel.
  EXPECT_EQ(2, tab_strip_model_2->count());
  EXPECT_EQ(1, tab_strip_model_2->IndexOfFirstNonPinnedTab());
  EXPECT_TRUE(shared_pinned_tab_service->IsDummyContents(
      tab_strip_model_2->GetWebContentsAt(0)));
}

IN_PROC_BROWSER_TEST_F(
    SharedPinnedTabServiceWithWebPanelBrowserTest,
    SynchronizeNewBrowser_ActivatingExistingWindowWithPanelOpen) {
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  OpenWebPanel(browser_1, GURL("https://brave.com/"));
  ASSERT_EQ(2, tab_strip_model_1->IndexOfFirstNonPinnedTab());

  auto* browser_2 = CreateNewBrowser();
  shared_pinned_tab_service->OnBrowserActivated(browser_2);
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  ASSERT_EQ(2, tab_strip_model_2->count());

  // Reactivating browser_1 - the window that itself has the panel
  // interleaved with a real pinned tab - must not be mistaken for "out of
  // sync": without filtering the panel out, the comparison against
  // pinned_tab_data_ would see a phantom size mismatch and spuriously
  // re-run the repair path, corrupting browser_1's own strip.
  shared_pinned_tab_service->OnBrowserActivated(browser_1);
  shared_pinned_tab_service->OnBrowserActivated(browser_1);

  EXPECT_EQ(2, tab_strip_model_1->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(2, tab_strip_model_2->count())
      << "reactivating browser_1 must not have inserted a duplicate dummy "
         "into browser_2";
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithWebPanelBrowserTest,
                       CloseWebPanel_DoesNotAffectPinnedTabData) {
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  // Keep an ordinary tab around - without one, browser_1 ends up with every
  // remaining tab pinned once CloseWebPanel() closes the panel, which triggers
  // the unrelated, already-deferred MaybeCloseWindowWithOnlySharedPinnedTabs()
  // policy and silently closes the window out from under this test.
  chrome::AddTabAt(browser_1, GURL(), /*index=*/-1, /*foreground=*/false);
  OpenWebPanel(browser_1, GURL("https://brave.com/"));
  ASSERT_EQ(2, tab_strip_model_1->IndexOfFirstNonPinnedTab());

  auto* browser_2 = CreateNewBrowser();
  shared_pinned_tab_service->OnBrowserActivated(browser_2);
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  ASSERT_EQ(2, tab_strip_model_2->count());

  auto* controller = sidebar::SidebarController::From(browser_1);
  controller->GetWebPanelController()->CloseWebPanel(
      /* suppress_animations= */ true);
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !controller->GetWebPanelController()->HasPanelTab(); }));

  EXPECT_EQ(1, tab_strip_model_1->IndexOfFirstNonPinnedTab())
      << "only the real pinned tab should remain";
  EXPECT_EQ(2, tab_strip_model_2->count())
      << "closing the panel must not have touched pinned_tab_data_";
}

IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithWebPanelBrowserTest,
                       ActivatingWebPanelTab_DoesNotMoveUnrelatedSharedTab) {
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  auto* real_pinned_contents = tab_strip_model_1->GetWebContentsAt(0);
  ASSERT_TRUE(
      shared_pinned_tab_service->IsSharedContents(real_pinned_contents));

  auto* panel_contents = OpenWebPanel(browser_1, GURL("https://brave.com/"));
  ASSERT_TRUE(panel_contents);
  ASSERT_EQ(0, tab_strip_model_1->GetIndexOfWebContents(panel_contents));
  ASSERT_EQ(1, tab_strip_model_1->GetIndexOfWebContents(real_pinned_contents));

  auto* browser_2 = CreateNewBrowser();
  shared_pinned_tab_service->OnBrowserActivated(browser_2);
  ASSERT_TRUE(shared_pinned_tab_service->IsDummyContents(
      browser_2->tab_strip_model()->GetWebContentsAt(0)));

  // Make browser_1 the service's "active browser" again, so activating a tab
  // in it exercises OnActiveTabChanged() instead of short-circuiting on a
  // mismatched last-active-browser check.
  shared_pinned_tab_service->OnBrowserActivated(browser_1);

  // Activating the panel's tab must be a no-op for the sharing machinery.
  tab_strip_model_1->ActivateTabAt(0);

  EXPECT_TRUE(
      shared_pinned_tab_service->IsSharedContents(real_pinned_contents));
  EXPECT_EQ(real_pinned_contents, tab_strip_model_1->GetWebContentsAt(1))
      << "the real pinned tab's ownership should not have moved";
  EXPECT_TRUE(shared_pinned_tab_service->IsDummyContents(
      browser_2->tab_strip_model()->GetWebContentsAt(0)));
}

// Reordering real pinned tabs around the panel's own pinned tab has to
// translate correctly between the source window's raw strip indices (which
// include the panel) and pinned_tab_data_'s canonical indices (which never
// do), then propagate to a window with no panel of its own.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithWebPanelBrowserTest,
                       MovingPinnedTabWithPanelOpenUpdatesOtherWindowsDummies) {
  auto* browser_1 = browser();
  auto* tab_strip_model_1 = browser_1->tab_strip_model();
  auto* shared_pinned_tab_service = GetForBrowser(browser_1);
  ASSERT_TRUE(shared_pinned_tab_service);

  // Two real pinned tabs in browser_1, distinguishable by URL.
  ASSERT_TRUE(
      content::NavigateToURL(tab_strip_model_1->GetActiveWebContents(),
                             https_server()->GetURL("a.com", "/index.html")));
  tab_strip_model_1->SetTabPinned(0, /* pinned= */ true);
  chrome::AddTabAt(browser_1, https_server()->GetURL("b.com", "/index.html"),
                   /*index=*/1, /*foreground=*/false);
  tab_strip_model_1->SetTabPinned(1, /* pinned= */ true);
  ASSERT_EQ(2, tab_strip_model_1->IndexOfFirstNonPinnedTab());

  auto* tab_a = tab_strip_model_1->GetWebContentsAt(0);
  auto* tab_b = tab_strip_model_1->GetWebContentsAt(1);

  // The panel is inserted at index 0, pushing both real pinned tabs over.
  auto* panel_contents = OpenWebPanel(browser_1, GURL("https://brave.com/"));
  ASSERT_TRUE(panel_contents);
  EXPECT_EQ(0, tab_strip_model_1->GetIndexOfWebContents(panel_contents));
  EXPECT_EQ(1, tab_strip_model_1->GetIndexOfWebContents(tab_a));
  EXPECT_EQ(2, tab_strip_model_1->GetIndexOfWebContents(tab_b));

  auto* browser_2 = CreateNewBrowser();
  shared_pinned_tab_service->OnBrowserActivated(browser_2);
  auto* tab_strip_model_2 = browser_2->tab_strip_model();
  ASSERT_EQ(2, tab_strip_model_2->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(tab_a->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(0)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());
  EXPECT_EQ(tab_b->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(1)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());

  // Move tab_b in front of tab_a within browser_1, past the panel's own slot
  // at index 0.
  tab_strip_model_1->MoveWebContentsAt(2, 1, /* select_after_move= */ false);
  EXPECT_EQ(0, tab_strip_model_1->GetIndexOfWebContents(panel_contents));
  EXPECT_EQ(1, tab_strip_model_1->GetIndexOfWebContents(tab_b));
  EXPECT_EQ(2, tab_strip_model_1->GetIndexOfWebContents(tab_a));

  // browser_2's dummies must reorder to match, with no dummy inserted for
  // the panel.
  EXPECT_EQ(2, tab_strip_model_2->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(tab_b->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(0)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());
  EXPECT_EQ(tab_a->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(1)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());

  // Move tab_a in front of panel's tab within browser_1.
  tab_strip_model_1->MoveWebContentsAt(2, 0, /* select_after_move= */ false);
  EXPECT_EQ(0, tab_strip_model_1->GetIndexOfWebContents(tab_a));
  EXPECT_EQ(1, tab_strip_model_1->GetIndexOfWebContents(panel_contents));
  EXPECT_EQ(2, tab_strip_model_1->GetIndexOfWebContents(tab_b));

  EXPECT_EQ(2, tab_strip_model_2->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(tab_a->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(0)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());
  EXPECT_EQ(tab_b->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(1)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());

  // Move dummy tab_b in front of tab_1 within browser_2.
  tab_strip_model_2->MoveWebContentsAt(1, 0, /* select_after_move= */ false);
  EXPECT_EQ(tab_b->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(0)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());
  EXPECT_EQ(tab_a->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(1)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());

  EXPECT_EQ(0, tab_strip_model_1->GetIndexOfWebContents(tab_b));
  EXPECT_EQ(1, tab_strip_model_1->GetIndexOfWebContents(tab_a));
  EXPECT_EQ(2, tab_strip_model_1->GetIndexOfWebContents(panel_contents));

  // Move tab_a across the panel's tab within browser_1 and check dummy tabs
  // are not changed.
  tab_strip_model_1->MoveWebContentsAt(1, 2, /* select_after_move= */ false);
  EXPECT_EQ(0, tab_strip_model_1->GetIndexOfWebContents(tab_b));
  EXPECT_EQ(1, tab_strip_model_1->GetIndexOfWebContents(panel_contents));
  EXPECT_EQ(2, tab_strip_model_1->GetIndexOfWebContents(tab_a));

  EXPECT_EQ(tab_b->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(0)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());
  EXPECT_EQ(tab_a->GetVisibleURL(), tab_strip_model_2->GetWebContentsAt(1)
                                        ->GetController()
                                        .GetVisibleEntry()
                                        ->GetVirtualURL());
}

class SharedPinnedTabServiceWithSplitBrowserTest
    : public SharedPinnedTabServiceBrowserTest {
 protected:
  // Creates a split out of the tabs at |index_a| and |index_b|.
  // AddToNewSplit() pivots on the active tab, so only the other index is
  // passed, and the split inherits the pivot's pinned state.
  void CreateSplitWithTabs(
      TabStripModel* model,
      int index_a,
      int index_b,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());

    ASSERT_NE(index_a, index_b);
    model->ActivateTabAt(index_a);
    model->AddToNewSplit({index_b}, split_tabs::SplitTabVisualData(),
                         split_tabs::SplitTabCreatedSource::kTabContextMenu);
    ASSERT_TRUE(model->GetTabAtIndex(index_a)->IsSplit());
    ASSERT_EQ(model->GetTabAtIndex(index_a)->GetSplit(),
              model->GetTabAtIndex(index_b)->GetSplit());
  }

  // Two shared pinned tabs in browser(), plus an ordinary tab
  // in each window so that neither ends up all-pinned - that trips
  // MaybeCloseWindowWithOnlySharedPinnedTabs() and closes a window mid-test.
  // browser()'s ordinary tab is left active, so nothing migrates until a test
  // asks for it.
  BrowserWindowInterface* SetUpTwoSharedPinnedTabsAndCreateSecondBrowser() {
    auto* model = browser()->tab_strip_model();
    chrome::AddTabAt(browser(), GURL(),
                     /*index=*/1, /*foreground=*/false);
    chrome::AddTabAt(browser(), GURL(), /*index=*/-1, /*foreground=*/false);
    model->SetTabPinned(0, /* pinned= */ true);
    model->SetTabPinned(1, /* pinned= */ true);
    EXPECT_EQ(2, model->IndexOfFirstNonPinnedTab());
    model->ActivateTabAt(2);

    auto* browser_2 = CreateNewBrowser();
    GetForBrowser(browser())->OnBrowserActivated(browser_2);
    EXPECT_EQ(2, browser_2->tab_strip_model()->IndexOfFirstNonPinnedTab());
    return browser_2;
  }

  // Shows |browser| and hands it to the service as the active window.
  void Activate(BrowserWindowInterface* browser) {
    BrowserWindow::FromBrowser(browser)->Show();
    GetForBrowser(browser)->OnBrowserActivated(browser);
  }

  void WaitUntilOwns(
      BrowserWindowInterface* browser,
      std::vector<int> pinned_indices,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    auto* service = GetForBrowser(browser);
    auto* model = browser->tab_strip_model();
    EXPECT_TRUE(base::test::RunUntil([&]() {
      return std::ranges::all_of(pinned_indices, [&](int index) {
        return service->IsSharedContents(model->GetWebContentsAt(index));
      });
    }));
  }

  // Service ownership (what WaitUntilOwns() checks) and the placeholder
  // actually being installed in |browser|'s pane are two separate steps that
  // can be driven by two different reconciliation passes - e.g. the
  // focus-reentrancy that ShowSplitView() can trigger while handing over a
  // window's active pinned tab. Poll instead of assuming they land together.
  void WaitUntilPlaceholder(
      BrowserWindowInterface* browser,
      content::WebContents* contents,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_TRUE(base::test::RunUntil(
        [&]() { return HasPlaceholderInPaneFor(browser, contents); }));
  }
};

// Two shared pinned tabs combined into a split in one window, then the active
// window switched back and forth. A window displays both halves of a foreground
// split, so it has to own both shared contentses - and the window that loses
// one has to stop rendering it.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithSplitBrowserTest,
                       SplitOfTwoSharedPinnedTabs_FollowsActiveWindow) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  auto* browser_2 = SetUpTwoSharedPinnedTabsAndCreateSecondBrowser();
  auto* model_2 = browser_2->tab_strip_model();

  auto* shared_a = model_1->GetWebContentsAt(0);
  auto* shared_b = model_1->GetWebContentsAt(1);
  ASSERT_TRUE(service->IsSharedContents(shared_a));
  ASSERT_TRUE(service->IsSharedContents(shared_b));

  // Hand over only the pivot the way a user would; leave the sibling owned by
  // browser(). CreateSplitWithTabs() pivots on the already-active tab, so no
  // selection change is reported for the sibling - OnSplitTabChanged() is the
  // only thing that can pull it over.
  Activate(browser_2);
  model_2->ActivateTabAt(0);
  WaitUntilOwns(browser_2, {0});
  ASSERT_EQ(shared_a, model_2->GetWebContentsAt(0));
  ASSERT_TRUE(service->IsDummyContents(model_2->GetWebContentsAt(1)));

  // Combine them into a split. The sibling has to migrate on its own, without
  // the active tab ever changing.
  ASSERT_NO_FATAL_FAILURE(CreateSplitWithTabs(model_2, 0, 1));
  WaitUntilOwns(browser_2, {0, 1});
  EXPECT_TRUE(service->IsSharedContents(model_2->GetWebContentsAt(0)));
  EXPECT_TRUE(service->IsSharedContents(model_2->GetWebContentsAt(1)));
  ASSERT_EQ(2u, VisiblePaneContents(browser_2).size());
  EXPECT_EQ(shared_a, VisiblePaneContents(browser_2)[0]);
  EXPECT_EQ(shared_b, VisiblePaneContents(browser_2)[1]);

  // Switch to browser(), which displays one pinned tab at a time, and pull
  // both over.
  Activate(browser());
  model_1->ActivateTabAt(0);
  model_1->ActivateTabAt(1);
  WaitUntilOwns(browser(), {0, 1});

  // browser_2's split is now two placeholders. Each pane must have followed
  // its own tab: a pane still attached to a contents browser() owns means two
  // windows hosting one native view.
  EXPECT_TRUE(service->IsDummyContents(model_2->GetWebContentsAt(0)));
  EXPECT_TRUE(service->IsDummyContents(model_2->GetWebContentsAt(1)));
  ASSERT_EQ(2u, VisiblePaneContents(browser_2).size());
  EXPECT_EQ(model_2->GetWebContentsAt(0), VisiblePaneContents(browser_2)[0]);
  EXPECT_EQ(model_2->GetWebContentsAt(1), VisiblePaneContents(browser_2)[1]);

  // Switching back has to bring both halves home, not just the active one.
  Activate(browser_2);
  WaitUntilOwns(browser_2, {0, 1});
  EXPECT_EQ(shared_a, model_2->GetWebContentsAt(0));
  EXPECT_EQ(shared_b, model_2->GetWebContentsAt(1));
  EXPECT_TRUE(service->IsDummyContents(model_1->GetWebContentsAt(0)));
  EXPECT_TRUE(service->IsDummyContents(model_1->GetWebContentsAt(1)));

  // Moving the active tab between the split's halves changes nothing: both are
  // displayed either way.
  for (int index : {1, 0, 1}) {
    model_2->ActivateTabAt(index);
    EXPECT_TRUE(service->IsSharedContents(model_2->GetWebContentsAt(0)));
    EXPECT_TRUE(service->IsSharedContents(model_2->GetWebContentsAt(1)));
  }

  // Both strips still hold exactly the two shared pinned tabs.
  EXPECT_EQ(2, model_1->IndexOfFirstNonPinnedTab());
  EXPECT_EQ(2, model_2->IndexOfFirstNonPinnedTab());
}

// The placeholder has to go into the pane that lost its contents, which for a
// split's other half is not the active pane.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithSplitBrowserTest,
                       VacatedSplitHalf_GetsPlaceholderInItsOwnPane) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  auto* browser_2 = SetUpTwoSharedPinnedTabsAndCreateSecondBrowser();
  auto* model_2 = browser_2->tab_strip_model();

  Activate(browser_2);
  model_2->ActivateTabAt(0);
  model_2->ActivateTabAt(1);
  WaitUntilOwns(browser_2, {0, 1});

  // Split with the first half active, so the second half is displayed but not
  // active.
  ASSERT_NO_FATAL_FAILURE(CreateSplitWithTabs(model_2, 0, 1));
  ASSERT_EQ(0, model_2->active_index());

  // Take only the second half away.
  Activate(browser());
  model_1->ActivateTabAt(1);
  WaitUntilOwns(browser(), {1});

  EXPECT_TRUE(service->IsDummyContents(model_2->GetWebContentsAt(1)));
  WaitUntilPlaceholder(browser_2, model_2->GetWebContentsAt(1));
  EXPECT_TRUE(HasPlaceholderInPaneFor(browser_2, model_2->GetWebContentsAt(1)))
      << "the vacated pane renders blank without the placeholder";
  EXPECT_TRUE(service->IsSharedContents(model_2->GetWebContentsAt(0)));
  EXPECT_FALSE(HasPlaceholderInPaneFor(browser_2, model_2->GetWebContentsAt(0)))
      << "the active pane still has real contents";
}

// Both windows split the same two shared pinned tabs, with a different half
// active in each. Handing over the active half re-attaches both of that
// window's panes, so the placeholder installed for the other half has to
// survive that - otherwise one pane renders blank.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithSplitBrowserTest,
                       SplitInBothWindows_DifferentActiveHalves) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  auto* browser_2 = SetUpTwoSharedPinnedTabsAndCreateSecondBrowser();
  auto* model_2 = browser_2->tab_strip_model();

  // Split both windows the same way, then make a different half active in
  // each. Activating the other half of an existing split doesn't reorder it,
  // so both strips keep the same pinned tab order.
  Activate(browser());
  model_1->ActivateTabAt(0);
  model_1->ActivateTabAt(1);
  WaitUntilOwns(browser(), {0, 1});
  ASSERT_NO_FATAL_FAILURE(CreateSplitWithTabs(model_1, 0, 1));
  model_1->ActivateTabAt(1);
  ASSERT_EQ(1, model_1->active_index());

  Activate(browser_2);
  model_2->ActivateTabAt(0);
  model_2->ActivateTabAt(1);
  WaitUntilOwns(browser_2, {0, 1});
  ASSERT_NO_FATAL_FAILURE(CreateSplitWithTabs(model_2, 0, 1));
  ASSERT_EQ(0, model_2->active_index());

  // Hand both halves back to browser(), whose active half is processed last.
  Activate(browser());
  WaitUntilOwns(browser(), {0, 1});

  ASSERT_EQ(2u, VisiblePaneContents(browser_2).size());
  for (int index : {0, 1}) {
    EXPECT_TRUE(service->IsDummyContents(model_2->GetWebContentsAt(index)));
    EXPECT_EQ(model_2->GetWebContentsAt(index),
              VisiblePaneContents(browser_2)[index]);
    WaitUntilPlaceholder(browser_2, model_2->GetWebContentsAt(index));
    EXPECT_TRUE(
        HasPlaceholderInPaneFor(browser_2, model_2->GetWebContentsAt(index)))
        << "pane " << index << " renders blank without the placeholder";
  }

  // And the other way around.
  Activate(browser_2);
  WaitUntilOwns(browser_2, {0, 1});

  ASSERT_EQ(2u, VisiblePaneContents(browser()).size());
  for (int index : {0, 1}) {
    EXPECT_TRUE(service->IsDummyContents(model_1->GetWebContentsAt(index)));
    EXPECT_EQ(model_1->GetWebContentsAt(index),
              VisiblePaneContents(browser())[index]);
    WaitUntilPlaceholder(browser(), model_1->GetWebContentsAt(index));
    EXPECT_TRUE(
        HasPlaceholderInPaneFor(browser(), model_1->GetWebContentsAt(index)))
        << "pane " << index << " renders blank without the placeholder";
  }

  // The window that owns them must not be showing placeholders.
  for (int index : {0, 1}) {
    EXPECT_FALSE(
        HasPlaceholderInPaneFor(browser_2, model_2->GetWebContentsAt(index)));
  }
}

// Session restore shows a window before it has added the rest of the window's
// tabs, which activates it right away on Mac. Synchronizing shared pinned tabs
// then must not misplace the tabs restored after it, or their split can't be
// restored.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithSplitBrowserTest,
                       ActivatedDuringSessionRestore_RestoresSplit) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();
  ASSERT_TRUE(
      content::NavigateToURL(model_1->GetActiveWebContents(),
                             https_server()->GetURL("a.com", "/index.html")));
  chrome::AddTabAt(browser(), GURL(), /*index=*/-1, /*foreground=*/false);
  model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_contents = model_1->GetWebContentsAt(0);

  // A window without browser()'s shared pinned tab, whose active tab is the
  // first half of a split.
  const std::vector<GURL> urls = {
      https_server()->GetURL("b.com", "/index.html"),
      https_server()->GetURL("c.com", "/index.html"),
      https_server()->GetURL("d.com", "/index.html")};
  const split_tabs::SplitTabId split_id = split_tabs::SplitTabId::GenerateNew();
  sessions::SessionWindow window;
  window.selected_tab_index = 1;
  for (int i = 0; i < static_cast<int>(urls.size()); ++i) {
    auto tab = std::make_unique<sessions::SessionTab>();
    tab->window_id = window.window_id;
    tab->tab_visual_index = i;
    tab->current_navigation_index = 0;
    sessions::SerializedNavigationEntry navigation;
    navigation.set_index(0);
    navigation.set_virtual_url(urls[i]);
    navigation.set_transition_type(ui::PAGE_TRANSITION_TYPED);
    tab->navigations.push_back(navigation);
    if (i > 0) {
      tab->split_id = split_id;
    }
    window.tabs.push_back(std::move(tab));
  }

  // Activate the restored window as soon as it's shown, like on Mac.
  views::AnyWidgetObserver widget_observer(views::test::AnyWidgetTestPasskey{});
  widget_observer.set_shown_callback(
      base::BindLambdaForTesting([&](views::Widget* widget) {
        auto* browser_view = BrowserView::GetBrowserViewForNativeWindow(
            widget->GetNativeWindow());
        if (browser_view && browser_view->browser() != browser()) {
          service->OnBrowserActivated(browser_view->browser());
        }
      }));

  const std::vector<const sessions::SessionWindow*> session = {&window};
  base::test::TestFuture<std::vector<BrowserWindowInterface*>> future;
  SessionRestore::RestoreForeignSessionWindows(browser()->GetProfile(),
                                               session.begin(), session.end(),
                                               future.GetCallback());
  const std::vector<BrowserWindowInterface*> browsers = future.Get();
  ASSERT_EQ(1u, browsers.size());
  BrowserWindowInterface* browser_2 = browsers[0];
  TrackBrowser(browser_2);
  auto* model_2 = browser_2->GetTabStripModel();

  // The window gets the shared pinned tab once restore is done, and the
  // restored tabs keep their order and their split.
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return model_2->IndexOfFirstNonPinnedTab() == 1; }));
  ASSERT_EQ(4, model_2->count());
  EXPECT_EQ(shared_contents,
            SharedPinnedTabService::GetSharedContentsForDummyContents(
                model_2->GetWebContentsAt(0)));
  for (int i = 0; i < static_cast<int>(urls.size()); ++i) {
    EXPECT_EQ(urls[i], model_2->GetWebContentsAt(i + 1)->GetVisibleURL());
  }
  ASSERT_TRUE(model_2->GetTabAtIndex(2)->IsSplit());
  EXPECT_EQ(model_2->GetTabAtIndex(2)->GetSplit(),
            model_2->GetTabAtIndex(3)->GetSplit());
}

// A window with the web panel's tab active keeps displaying whichever tab its
// content pane already had - BrowserView::OnActiveTabChanged() leaves the
// panes alone in that case - so that tab is displayed without being active.
IN_PROC_BROWSER_TEST_F(SharedPinnedTabServiceWithWebPanelBrowserTest,
                       WebPanelTabActive_MainPaneFollowsActiveWindow) {
  auto* service = GetForBrowser(browser());
  auto* model_1 = browser()->tab_strip_model();

  // An ordinary tab keeps MaybeCloseWindowWithOnlySharedPinnedTabs() from
  // closing the window once every other tab is pinned.
  chrome::AddTabAt(browser(), GURL(), /*index=*/-1, /*foreground=*/false);
  model_1->SetTabPinned(0, /* pinned= */ true);
  auto* shared_a = model_1->GetWebContentsAt(0);
  ASSERT_TRUE(service->IsSharedContents(shared_a));

  auto* browser_2 = CreateNewBrowser();
  auto* model_2 = browser_2->tab_strip_model();
  BrowserWindow::FromBrowser(browser_2)->Show();
  service->OnBrowserActivated(browser_2);
  model_2->ActivateTabAt(0);
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return service->IsSharedContents(model_2->GetWebContentsAt(0));
  }));

  // The panel's own pinned tab goes in at index 0, pushing the shared pinned
  // tab to index 1. Activating it leaves the main pane on the shared tab.
  auto* panel_contents = OpenWebPanel(browser_2, GURL("https://brave.com/"));
  ASSERT_TRUE(panel_contents);
  model_2->ActivateTabAt(model_2->GetIndexOfWebContents(panel_contents));
  ASSERT_TRUE(sidebar::IsWebPanelTabActive(browser_2));
  ASSERT_EQ(1, model_2->GetIndexOfWebContents(shared_a));
  auto* multi_contents_view = BraveMultiContentsView::From(
      BrowserView::GetBrowserViewForBrowser(browser_2)->multi_contents_view());

  // Hand the shared pinned tab to the other window.
  BrowserWindow::FromBrowser(browser())->Show();
  service->OnBrowserActivated(browser());
  model_1->ActivateTabAt(0);
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return service->IsSharedContents(model_1->GetWebContentsAt(0));
  }));

  EXPECT_TRUE(service->IsDummyContents(model_2->GetWebContentsAt(1)));
  EXPECT_TRUE(HasPlaceholderInPane(multi_contents_view->GetMainContentsView()));
  EXPECT_FALSE(HasPlaceholderInPane(
      multi_contents_view->GetWebPanelContentsViewForTesting()))
      << "the placeholder belongs in the tab's pane, not over the panel";

  // Coming back has to reclaim it even though the active tab is still the
  // panel's, which is excluded from sharing entirely.
  BrowserWindow::FromBrowser(browser_2)->Show();
  service->OnBrowserActivated(browser_2);
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return service->IsSharedContents(model_2->GetWebContentsAt(1));
  }));

  EXPECT_FALSE(
      HasPlaceholderInPane(multi_contents_view->GetMainContentsView()));
  EXPECT_TRUE(service->IsDummyContents(model_1->GetWebContentsAt(0)));
  EXPECT_TRUE(sidebar::IsWebPanelTabActive(browser_2));
}
