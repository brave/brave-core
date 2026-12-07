/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/duplicate_tab_shimmer_controller.h"

#include <memory>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "brave/browser/ui/views/tabs/brave_tab_container.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/controllable_http_response.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"
#include "url/url_constants.h"

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::UnorderedElementsAre;

class DuplicateTabShimmerControllerBrowserTest : public InProcessBrowserTest {
 public:
  DuplicateTabShimmerControllerBrowserTest() = default;
  ~DuplicateTabShimmerControllerBrowserTest() override = default;

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    pending_response_ =
        std::make_unique<net::test_server::ControllableHttpResponse>(
            embedded_test_server(), "/pending");
    new_tab_response_ =
        std::make_unique<net::test_server::ControllableHttpResponse>(
            embedded_test_server(), "/pending");
    ASSERT_TRUE(embedded_test_server()->Start());
    controller_ = std::make_unique<DuplicateTabShimmerController>(
        tab_strip_model(),
        base::BindRepeating(
            &DuplicateTabShimmerControllerBrowserTest::OnShimmer,
            base::Unretained(this)));
  }

  void TearDownOnMainThread() override {
    controller_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  TabStripModel* tab_strip_model() { return browser()->tab_strip_model(); }

  tabs::TabInterface* tab_at(int index) {
    return tab_strip_model()->GetTabAtIndex(index);
  }

  GURL GetURL(const std::string& path) {
    return embedded_test_server()->GetURL(path);
  }

  void NavigateActiveTab(const GURL& url,
                         base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  }

  void OpenInNewTab(const GURL& url, bool foreground = true) {
    ui_test_utils::NavigateToURLWithDisposition(
        browser(), url,
        foreground ? WindowOpenDisposition::kNewForegroundTab
                   : WindowOpenDisposition::kNewBackgroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  }

  // Each entry holds the duplicates reported for one newly opened tab.
  const std::vector<std::vector<tabs::TabInterface*>>& reported() const {
    return reported_;
  }

 private:
  void OnShimmer(tabs::TabInterface* source,
                 const std::vector<tabs::TabInterface*>& duplicates) {
    reported_.push_back(duplicates);
  }

  std::unique_ptr<DuplicateTabShimmerController> controller_;
  std::vector<std::vector<tabs::TabInterface*>> reported_;

 protected:
  // The first and the second request for "/pending" never complete, unless the
  // test sends a response.
  std::unique_ptr<net::test_server::ControllableHttpResponse> pending_response_;
  std::unique_ptr<net::test_server::ControllableHttpResponse> new_tab_response_;
};

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       NewTabWithOpenURLReportsExistingTabs) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  OpenInNewTab(GetURL("/title2.html"));
  EXPECT_THAT(reported(), IsEmpty());

  // The new tab opened in the background, like a middle-clicked link, so it's
  // reported along with the existing one.
  OpenInNewTab(a, /*foreground=*/false);
  ASSERT_EQ(3, tab_strip_model()->count());
  EXPECT_THAT(reported(), ElementsAre(ElementsAre(tab_at(0), tab_at(2))));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       BackgroundTabDuplicatingActiveTabReportsItself) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);

  // The active tab isn't reported, but the new background one is.
  OpenInNewTab(a, /*foreground=*/false);
  ASSERT_EQ(2, tab_strip_model()->count());
  EXPECT_THAT(reported(), ElementsAre(ElementsAre(tab_at(1))));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       BackgroundTabWithoutDuplicatesIsNotReported) {
  NavigateActiveTab(GetURL("/title1.html"));
  OpenInNewTab(GetURL("/title2.html"), /*foreground=*/false);
  EXPECT_THAT(reported(), IsEmpty());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       WindowOpenReportsExistingTabs) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  OpenInNewTab(GetURL("/title2.html"));

  // The new tab's contents are created by the renderer.
  ui_test_utils::TabAddedWaiter tab_added(browser());
  ASSERT_TRUE(content::ExecJs(tab_strip_model()->GetActiveWebContents(),
                              content::JsReplace("window.open($1)", a)));
  content::WebContents* opened = tab_added.Wait();
  ASSERT_TRUE(content::WaitForLoadStop(opened));
  ASSERT_EQ(a, opened->GetLastCommittedURL());

  ASSERT_EQ(3, tab_strip_model()->count());
  EXPECT_THAT(reported(), ElementsAre(ElementsAre(tab_at(0))));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       FragmentIsNotIgnored) {
  NavigateActiveTab(GetURL("/title1.html#intro"));
  OpenInNewTab(GetURL("/title1.html#faq"));
  EXPECT_THAT(reported(), IsEmpty());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       QueryIsNotIgnored) {
  NavigateActiveTab(GetURL("/title1.html?a=1"));
  OpenInNewTab(GetURL("/title1.html?a=2"));
  EXPECT_THAT(reported(), IsEmpty());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       ReportsEveryDuplicate) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  tabs::TabInterface* first_a = tab_strip_model()->GetActiveTab();
  OpenInNewTab(GetURL("/title2.html"));

  // The second 'a' tab reports the first one.
  OpenInNewTab(a);
  tabs::TabInterface* second_a = tab_strip_model()->GetActiveTab();
  ASSERT_EQ(1u, reported().size());

  OpenInNewTab(a);
  ASSERT_EQ(2u, reported().size());
  EXPECT_THAT(reported()[1], UnorderedElementsAre(first_a, second_a));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       NewTabPagesAreDuplicates) {
  const GURL ntp(chrome::kChromeUINewTabURL);
  OpenInNewTab(ntp);
  tabs::TabInterface* first_ntp = tab_strip_model()->GetActiveTab();
  EXPECT_THAT(reported(), IsEmpty());

  OpenInNewTab(ntp);
  EXPECT_THAT(reported(), ElementsAre(ElementsAre(first_ntp)));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       ReloadingNewTabPageDoesNotReportAgain) {
  const GURL ntp(chrome::kChromeUINewTabURL);
  OpenInNewTab(ntp);
  OpenInNewTab(ntp);
  ASSERT_EQ(1u, reported().size());

  chrome::Reload(browser(), WindowOpenDisposition::kCurrentTab);
  ASSERT_TRUE(
      content::WaitForLoadStop(tab_strip_model()->GetActiveWebContents()));
  EXPECT_EQ(1u, reported().size());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       DuplicatingNewTabPageIsIgnored) {
  OpenInNewTab(GURL(chrome::kChromeUINewTabURL));
  content::WebContents* duplicate = chrome::DuplicateTabAt(browser(), 1);
  ASSERT_TRUE(duplicate);
  ASSERT_TRUE(content::WaitForLoadStop(duplicate));
  EXPECT_EQ(3, tab_strip_model()->count());
  EXPECT_THAT(reported(), IsEmpty());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       NavigatingFromNewTabPageCountsAsOpening) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  OpenInNewTab(GURL(chrome::kChromeUINewTabURL));
  EXPECT_THAT(reported(), IsEmpty());

  // Like typing a URL into the omnibox of the new tab.
  NavigateActiveTab(a);
  EXPECT_THAT(reported(), ElementsAre(ElementsAre(tab_at(0))));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       NavigatingExistingTabToOpenPageReports) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  OpenInNewTab(GetURL("/title2.html"));
  EXPECT_THAT(reported(), IsEmpty());

  NavigateActiveTab(GetURL("/title3.html"));
  EXPECT_THAT(reported(), IsEmpty());

  NavigateActiveTab(a);
  EXPECT_THAT(reported(), ElementsAre(ElementsAre(tab_at(0))));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       ReloadingDoesNotReportAgain) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  OpenInNewTab(a);
  ASSERT_EQ(1u, reported().size());

  chrome::Reload(browser(), WindowOpenDisposition::kCurrentTab);
  ASSERT_TRUE(
      content::WaitForLoadStop(tab_strip_model()->GetActiveWebContents()));
  EXPECT_EQ(1u, reported().size());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       GoingBackToOpenPageReports) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  OpenInNewTab(a);
  NavigateActiveTab(GetURL("/title2.html"));
  ASSERT_EQ(1u, reported().size());

  // Back to a page that's open in the first tab.
  chrome::GoBack(browser(), WindowOpenDisposition::kCurrentTab);
  ASSERT_TRUE(
      content::WaitForLoadStop(tab_strip_model()->GetActiveWebContents()));
  ASSERT_EQ(2u, reported().size());
  EXPECT_THAT(reported()[1], ElementsAre(tab_at(0)));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       DuplicateTabCommandIsIgnored) {
  NavigateActiveTab(GetURL("/title1.html"));
  content::WebContents* duplicate = chrome::DuplicateTabAt(browser(), 0);
  ASSERT_TRUE(duplicate);
  ASSERT_TRUE(content::WaitForLoadStop(duplicate));
  EXPECT_EQ(2, tab_strip_model()->count());
  EXPECT_THAT(reported(), IsEmpty());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       TabWithPendingNavigationIsNotADuplicate) {
  const GURL pending = GetURL("/pending");
  NavigateActiveTab(GetURL("/title1.html"));

  // The first tab is still on its first page, but is about to move to
  // |pending|.
  content::WebContents* first = tab_strip_model()->GetActiveWebContents();
  first->GetController().LoadURL(pending, content::Referrer(),
                                 ui::PAGE_TRANSITION_TYPED, std::string());
  pending_response_->WaitForRequest();

  ui_test_utils::NavigateToURLWithDisposition(
      browser(), pending, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_NO_WAIT);
  new_tab_response_->WaitForRequest();
  new_tab_response_->Send(
      "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<title>x</title>");
  new_tab_response_->Done();
  ASSERT_TRUE(
      content::WaitForLoadStop(tab_strip_model()->GetActiveWebContents()));

  EXPECT_THAT(reported(), IsEmpty());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       ComingBackFromAboutBlankReports) {
  const GURL a = GetURL("/title1.html");
  NavigateActiveTab(a);
  OpenInNewTab(a);
  ASSERT_EQ(1u, reported().size());

  NavigateActiveTab(GURL(url::kAboutBlankURL));
  EXPECT_EQ(1u, reported().size());

  NavigateActiveTab(a);
  ASSERT_EQ(2u, reported().size());
  EXPECT_THAT(reported()[1], ElementsAre(tab_at(0)));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerControllerBrowserTest,
                       MovingNewTabPageFromAnotherWindowIsIgnored) {
  const GURL ntp(chrome::kChromeUINewTabURL);
  OpenInNewTab(ntp);
  ASSERT_THAT(reported(), IsEmpty());

  // Another window, watched by its own controller like every tab strip is.
  BrowserWindowInterface* other = CreateBrowserWindow(BrowserWindowCreateParams(
      BrowserWindowInterface::TYPE_NORMAL, browser()->GetProfile(), true));
  BrowserWindow::FromBrowser(other)->Show();
  DuplicateTabShimmerController other_controller(other->GetTabStripModel(),
                                                 base::DoNothing());
  ui_test_utils::NavigateToURLWithDisposition(
      other, ntp, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  TabStripModel* other_model = other->GetTabStripModel();
  ASSERT_EQ(ntp, other_model->GetActiveWebContents()->GetLastCommittedURL());

  // Moving that New Tab Page into this window doesn't count as opening one.
  tab_strip_model()->InsertDetachedTabAt(
      tab_strip_model()->count(),
      other_model->DetachTabAtForInsertion(other_model->active_index()),
      AddTabTypes::ADD_NONE);
  ASSERT_EQ(3, tab_strip_model()->count());
  EXPECT_THAT(reported(), IsEmpty());
}

class DuplicateTabShimmerBrowserTest : public InProcessBrowserTest {
 public:
  DuplicateTabShimmerBrowserTest() {
    feature_list_.InitAndEnableFeature(tabs::kBraveDuplicateTabShimmer);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  BraveTab* tab_view_at(int index) {
    return views::AsViewClass<BraveTab>(
        BraveBrowserView::GetBrowserViewForBrowser(browser())
            ->horizontal_tab_strip_for_testing()
            ->tab_at(index));
  }

 private:
  base::test::ScopedFeatureList feature_list_;
  // Keeps the shimmer running long enough to be observed.
  gfx::ScopedAnimationDurationScaleMode slow_animations_{
      gfx::ScopedAnimationDurationScaleMode::SLOW_DURATION};
};

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerBrowserTest,
                       ShimmersExistingDuplicateOnly) {
  const GURL a = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), a));
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("/title2.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), a, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ASSERT_EQ(3, browser()->tab_strip_model()->count());

  EXPECT_TRUE(tab_view_at(0)->IsDuplicateShimmerPlaying());
  EXPECT_FALSE(tab_view_at(1)->IsDuplicateShimmerPlaying());
  EXPECT_FALSE(tab_view_at(2)->IsDuplicateShimmerPlaying());

  // It stops on its own.
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !tab_view_at(0)->IsDuplicateShimmerPlaying(); }));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerBrowserTest,
                       ShimmersExistingNewTabPage) {
  const GURL ntp(chrome::kChromeUINewTabURL);
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), ntp, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), ntp, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ASSERT_EQ(3, browser()->tab_strip_model()->count());

  // The initial about:blank tab isn't a New Tab Page.
  EXPECT_FALSE(tab_view_at(0)->IsDuplicateShimmerPlaying());
  EXPECT_TRUE(tab_view_at(1)->IsDuplicateShimmerPlaying());
  EXPECT_FALSE(tab_view_at(2)->IsDuplicateShimmerPlaying());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerBrowserTest,
                       DoesNotShimmerScrolledOutDuplicate) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kScrollableHorizontalTabStrip, true);
  const GURL a = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), a));

  auto* tab_strip = views::AsViewClass<BraveTabStrip>(
      BraveBrowserView::GetBrowserViewForBrowser(browser())
          ->horizontal_tab_strip_for_testing());
  auto* container = views::AsViewClass<BraveTabContainer>(
      tab_strip->GetTabContainerForTesting());
  ASSERT_TRUE(container);

  // New foreground tabs scroll the strip to the end, so keep adding them until
  // the first tab is out of view. about:blank is never reported as a duplicate.
  for (int i = 0; i < 100 && !tab_view_at(0)->GetVisibleBounds().IsEmpty();
       ++i) {
    chrome::AddTabAt(browser(), GURL(url::kAboutBlankURL), -1, true);
    tab_strip->StopAnimating();
    container->InvalidateLayout();
    RunScheduledLayouts();
  }
  ASSERT_TRUE(tab_view_at(0)->GetVisibleBounds().IsEmpty());

  ui_test_utils::NavigateToURLWithDisposition(
      browser(), a, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  EXPECT_FALSE(tab_view_at(0)->IsDuplicateShimmerPlaying());
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerBrowserTest,
                       ShimmersNearestDuplicateFirst) {
  const GURL a = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), a));
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("/title2.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  // Duplicating a tab doesn't count as opening a duplicate, so this sets up
  // two copies of |a| without highlighting either: [a, a, title2].
  content::WebContents* copy = chrome::DuplicateTabAt(browser(), 0);
  ASSERT_TRUE(copy);
  ASSERT_TRUE(content::WaitForLoadStop(copy));
  ASSERT_EQ(1, browser()->tab_strip_model()->GetIndexOfWebContents(copy));

  // A new copy at the end: the second tab is nearest and plays right away; the
  // first one follows shortly after.
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), a, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ASSERT_EQ(4, browser()->tab_strip_model()->count());
  ASSERT_EQ(3, browser()->tab_strip_model()->active_index());
  EXPECT_TRUE(tab_view_at(1)->IsDuplicateShimmerPlaying());
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return tab_view_at(0)->IsDuplicateShimmerPlaying(); }));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerBrowserTest,
                       DoesNotShimmerWhenSettingIsOff) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kDuplicateTabShimmerEnabled, false);

  const GURL a = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), a));
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), a, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  ASSERT_EQ(2, browser()->tab_strip_model()->count());

  EXPECT_FALSE(tab_view_at(0)->IsDuplicateShimmerPlaying());
}

class DuplicateTabShimmerDisabledBrowserTest : public InProcessBrowserTest {
 public:
  DuplicateTabShimmerDisabledBrowserTest() {
    feature_list_.InitAndDisableFeature(tabs::kBraveDuplicateTabShimmer);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(DuplicateTabShimmerDisabledBrowserTest, DoesNotShimmer) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL a = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), a));
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), a, WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);

  auto* tab = views::AsViewClass<BraveTab>(
      BraveBrowserView::GetBrowserViewForBrowser(browser())
          ->horizontal_tab_strip_for_testing()
          ->tab_at(0));
  EXPECT_FALSE(tab->IsDuplicateShimmerPlaying());
}
