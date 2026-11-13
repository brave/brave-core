// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/infobars/wayback_machine_infobar_delegate.h"
#include "brave/browser/ui/views/page_action/wayback_machine_bubble_view.h"
#include "brave/browser/ui/views/page_action/wayback_machine_page_action_controller.h"
#include "brave/components/brave_wayback_machine/brave_wayback_machine_tab_helper.h"
#include "brave/components/brave_wayback_machine/features.h"
#include "brave/components/brave_wayback_machine/pref_names.h"
#include "brave/components/brave_wayback_machine/url_constants.h"
#include "brave/components/brave_wayback_machine/wayback_state.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_source.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/page_action/page_action_view.h"
#include "chrome/browser/ui/views/page_action/test_support/page_action_test_accessor.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/infobar.h"
#include "components/infobars/core/infobar_delegate.h"
#include "components/prefs/pref_service.h"
#include "components/proxy_config/proxy_config_dictionary.h"
#include "components/proxy_config/proxy_config_pref_names.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/test_navigation_throttle.h"
#include "content/public/test/test_navigation_throttle_inserter.h"
#include "content/public/test/url_loader_interceptor.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/throbber.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/widget_test.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_client_view.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace page_actions {

namespace {

constexpr char kSnapshotURL[] =
    "https://web.archive.org/web/20240226123456/https://example.com/";

}  // namespace

class WaybackMachinePageActionBrowserTest : public InProcessBrowserTest {
 public:
  WaybackMachinePageActionBrowserTest()
      : WaybackMachinePageActionBrowserTest(/*auto_show_bubble=*/false) {}

 protected:
  explicit WaybackMachinePageActionBrowserTest(bool auto_show_bubble) {
    feature_list_.InitWithFeatureState(
        brave_wayback_machine::features::kWaybackMachineAutoShowBubble,
        auto_show_bubble);
  }

  BraveWaybackMachineTabHelper* GetTabHelper() {
    return BraveWaybackMachineTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(
            browser()->tab_strip_model()->GetActiveWebContents()));
  }

  WaybackMachinePageActionController* GetController() {
    return WaybackMachinePageActionController::From(
        browser()->GetActiveTabInterface());
  }

  WaybackMachineBubbleView* GetBubbleView() {
    auto* controller = GetController();
    return controller ? controller->GetBubbleViewForTesting() : nullptr;
  }

  PageActionTestAccessor GetIcon() {
    return PageActionTestAccessor(browser(), kActionShowWaybackMachine);
  }

  void ClickButton(views::Button* button) {
    views::test::ButtonTestApi(button).NotifyClick(
        ui::MouseEvent(ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
                       ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                       ui::EF_LEFT_MOUSE_BUTTON));
  }

  void SetWaybackState(WaybackState state) {
    GetTabHelper()->SetWaybackStateForTesting(state);
  }

  WaybackMachineBubbleView* ClickIconAndGetBubble() {
    GetIcon().Click();
    return GetBubbleView();
  }

  views::Throbber* FindThrobber(views::View* view) {
    if (auto* throbber = views::AsViewClass<views::Throbber>(view)) {
      return throbber;
    }
    for (views::View* child : view->children()) {
      if (auto* throbber = FindThrobber(child)) {
        return throbber;
      }
    }
    return nullptr;
  }

  void ExpectLoading(WaybackMachineBubbleView* bubble, bool loading) {
    views::Throbber* throbber = FindThrobber(bubble);
    ASSERT_NE(throbber, nullptr);
    EXPECT_EQ(throbber->IsDrawn(), loading);
  }

  void ExpectAskToCheckUI(WaybackMachineBubbleView* bubble) {
    EXPECT_EQ(bubble->GetWindowTitle(),
              l10n_util::GetStringUTF16(
                  IDS_BRAVE_WAYBACK_MACHINE_BUBBLE_SORRY_HEADER_TEXT));
    ASSERT_NE(bubble->GetOkButton(), nullptr);
    EXPECT_TRUE(bubble->GetOkButton()->GetEnabled());
    EXPECT_EQ(bubble->GetOkButton()->GetText(),
              l10n_util::GetStringUTF16(
                  IDS_BRAVE_WAYBACK_MACHINE_BUBBLE_CHECK_BUTTON_TEXT));
    EXPECT_NE(bubble->GetCancelButton(), nullptr);
    ASSERT_NE(bubble->GetExtraView(), nullptr);
    EXPECT_TRUE(bubble->GetExtraView()->GetVisible());
    ExpectLoading(bubble, false);
  }

  void ExpectFoundUI(WaybackMachineBubbleView* bubble) {
    EXPECT_EQ(bubble->GetWindowTitle(),
              l10n_util::GetStringUTF16(
                  IDS_BRAVE_WAYBACK_MACHINE_BUBBLE_SORRY_HEADER_TEXT));
    ASSERT_NE(bubble->GetOkButton(), nullptr);
    EXPECT_TRUE(bubble->GetOkButton()->GetEnabled());
    EXPECT_EQ(bubble->GetOkButton()->GetText(),
              l10n_util::GetStringUTF16(
                  IDS_BRAVE_WAYBACK_MACHINE_BUBBLE_LOAD_BUTTON_TEXT));
    EXPECT_NE(bubble->GetCancelButton(), nullptr);
    ASSERT_NE(bubble->GetExtraView(), nullptr);
    EXPECT_FALSE(bubble->GetExtraView()->GetVisible());
    ExpectLoading(bubble, false);
  }

  void ExpectFetchingUI(WaybackMachineBubbleView* bubble) {
    EXPECT_EQ(bubble->GetWindowTitle(),
              l10n_util::GetStringUTF16(
                  IDS_BRAVE_WAYBACK_MACHINE_BUBBLE_SORRY_HEADER_TEXT));
    EXPECT_EQ(bubble->GetOkButton(), nullptr);
    EXPECT_EQ(bubble->GetCancelButton(), nullptr);
    ASSERT_NE(bubble->GetExtraView(), nullptr);
    EXPECT_FALSE(bubble->GetExtraView()->GetVisible());
    ExpectLoading(bubble, true);
  }

  void ExpectNotAvailableUI(WaybackMachineBubbleView* bubble) {
    EXPECT_EQ(bubble->GetWindowTitle(),
              l10n_util::GetStringUTF16(
                  IDS_BRAVE_WAYBACK_MACHINE_BUBBLE_CANT_FIND_HEADER_TEXT));
    EXPECT_EQ(bubble->GetOkButton(), nullptr);
    EXPECT_EQ(bubble->GetCancelButton(), nullptr);
    ASSERT_NE(bubble->GetExtraView(), nullptr);
    EXPECT_FALSE(bubble->GetExtraView()->GetVisible());
    ExpectLoading(bubble, false);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest, BubbleLaunchTest) {
  auto icon = GetIcon();
  EXPECT_FALSE(icon.GetVisible());

  SetWaybackState(WaybackState::kNeedToCheck);
  EXPECT_TRUE(icon.GetVisible());
  EXPECT_EQ(GetBubbleView(), nullptr);

  // Check bubble is launched.
  icon.Click();
  EXPECT_NE(GetBubbleView(), nullptr);
}

// Discarding a tab replaces its contents, which the tab helper follows and
// starts over for, along with the page action.
IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest,
                       FollowsDiscardedContents) {
  SetWaybackState(WaybackState::kNeedToCheck);
  ASSERT_TRUE(GetIcon().GetVisible());
  BraveWaybackMachineTabHelper* const tab_helper = GetTabHelper();
  ASSERT_TRUE(tab_helper);

  TabStripModel* const tab_strip_model = browser()->tab_strip_model();
  content::WebContents* const discarded_contents =
      tab_strip_model->GetActiveWebContents();
  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  auto* const lifecycle_unit =
      resource_coordinator::TabLifecycleUnitSource::GetTabLifecycleUnitExternal(
          discarded_contents);
  ASSERT_TRUE(lifecycle_unit);
  ASSERT_TRUE(
      lifecycle_unit->DiscardTab(::mojom::LifecycleUnitDiscardReason::URGENT));

  tab_strip_model->ActivateTabAt(0);
  EXPECT_EQ(GetTabHelper(), tab_helper);
  EXPECT_EQ(tab_helper->wayback_state(), WaybackState::kInitial);
  EXPECT_FALSE(GetIcon().GetVisible());

  SetWaybackState(WaybackState::kNeedToCheck);
  EXPECT_TRUE(GetIcon().GetVisible());
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest,
                       DontAskAgainButtonTest) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  EXPECT_TRUE(prefs->GetBoolean(kBraveWaybackMachineEnabled));

  auto icon = GetIcon();
  EXPECT_FALSE(icon.GetVisible());

  SetWaybackState(WaybackState::kNeedToCheck);
  EXPECT_TRUE(icon.GetVisible());

  icon.Click();

  WaybackMachineBubbleView* bubble = GetBubbleView();
  ASSERT_NE(bubble, nullptr);

  auto* dont_ask_again =
      views::AsViewClass<views::MdTextButton>(bubble->GetExtraView());
  ASSERT_NE(dont_ask_again, nullptr);

  views::Widget* widget = bubble->GetWidget();
  ASSERT_NE(widget, nullptr);
  views::test::WidgetDestroyedWaiter waiter(widget);

  ClickButton(dont_ask_again);
  waiter.Wait();

  EXPECT_EQ(GetBubbleView(), nullptr);
  EXPECT_FALSE(prefs->GetBoolean(kBraveWaybackMachineEnabled));
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest, UpdatesWhileOpen) {
  SetWaybackState(WaybackState::kNeedToCheck);
  WaybackMachineBubbleView* bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  views::Widget* widget = bubble->GetWidget();
  ASSERT_NE(widget, nullptr);
  {
    SCOPED_TRACE("kNeedToCheck");
    ExpectAskToCheckUI(bubble);
  }

  SetWaybackState(WaybackState::kFetching);
  ASSERT_EQ(GetBubbleView(), bubble);
  {
    SCOPED_TRACE("kFetching");
    ExpectFetchingUI(bubble);
  }

  SetWaybackState(WaybackState::kFound);
  ASSERT_EQ(GetBubbleView(), bubble);
  {
    SCOPED_TRACE("kFound");
    ExpectFoundUI(bubble);
  }

  SetWaybackState(WaybackState::kNotAvailable);
  ASSERT_EQ(GetBubbleView(), bubble);
  {
    SCOPED_TRACE("kNotAvailable");
    ExpectNotAvailableUI(bubble);
  }

  views::test::WidgetDestroyedWaiter waiter(widget);
  SetWaybackState(WaybackState::kInitial);
  waiter.Wait();
  EXPECT_EQ(GetBubbleView(), nullptr);
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest,
                       OpensInNotAvailableState) {
  SetWaybackState(WaybackState::kNotAvailable);
  WaybackMachineBubbleView* bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  ExpectNotAvailableUI(bubble);
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest, ClosesWhenLoaded) {
  SetWaybackState(WaybackState::kFetching);
  WaybackMachineBubbleView* bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  views::Widget* widget = bubble->GetWidget();
  ASSERT_NE(widget, nullptr);

  views::test::WidgetDestroyedWaiter waiter(widget);
  SetWaybackState(WaybackState::kLoaded);
  waiter.Wait();
  EXPECT_EQ(GetBubbleView(), nullptr);
  EXPECT_FALSE(GetIcon().GetVisible());
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest,
                       CommandOnlyShowsBubbleWhenActionable) {
  SetWaybackState(WaybackState::kInitial);
  chrome::ExecuteCommand(browser(), IDC_SHOW_WAYBACK_MACHINE_BUBBLE);
  EXPECT_EQ(GetBubbleView(), nullptr);

  SetWaybackState(WaybackState::kLoaded);
  chrome::ExecuteCommand(browser(), IDC_SHOW_WAYBACK_MACHINE_BUBBLE);
  EXPECT_EQ(GetBubbleView(), nullptr);

  SetWaybackState(WaybackState::kNeedToCheck);
  chrome::ExecuteCommand(browser(), IDC_SHOW_WAYBACK_MACHINE_BUBBLE);
  EXPECT_NE(GetBubbleView(), nullptr);
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest,
                       CheckKeepsBubbleOpen) {
  content::URLLoaderInterceptor interceptor(base::BindRepeating(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != GURL(kWaybackQueryURL).host()) {
          return false;
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: application/json\n\n", "{}",
            params->client.get());
        return true;
      }));

  SetWaybackState(WaybackState::kNeedToCheck);
  WaybackMachineBubbleView* bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  views::Widget* widget = bubble->GetWidget();
  ASSERT_NE(widget, nullptr);

  bubble->GetDialogClientView()->ResetViewShownTimeStampForTesting();
  ASSERT_NE(bubble->GetOkButton(), nullptr);
  ClickButton(bubble->GetOkButton());

  ASSERT_EQ(GetBubbleView(), bubble);
  ASSERT_FALSE(widget->IsClosed());
  {
    SCOPED_TRACE("kFetching");
    ExpectFetchingUI(bubble);
  }

  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetTabHelper()->wayback_state() == WaybackState::kNotAvailable;
  }));
  ASSERT_EQ(GetBubbleView(), bubble);
  ASSERT_FALSE(widget->IsClosed());
  {
    SCOPED_TRACE("kNotAvailable");
    ExpectNotAvailableUI(bubble);
  }
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest,
                       CheckNavigatesToSnapshot) {
  content::URLLoaderInterceptor interceptor(base::BindRepeating(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        const GURL& url = params->url_request.url;
        if (url.host() == GURL(kWaybackQueryURL).host()) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: application/json\n\n",
              base::StrCat({R"({"archived_snapshots":{"closest":{"url":")",
                            kSnapshotURL, R"("}}})"}),
              params->client.get());
          return true;
        }
        if (url == GURL(kSnapshotURL)) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
              "<html>Snapshot</html>", params->client.get());
          return true;
        }
        return false;
      }));

  std::vector<WaybackState> states;
  auto subscription = GetTabHelper()->RegisterWaybackStateChangedCallback(
      base::BindLambdaForTesting(
          [&](WaybackState state) { states.push_back(state); }));

  SetWaybackState(WaybackState::kNeedToCheck);
  WaybackMachineBubbleView* bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  bubble->GetDialogClientView()->ResetViewShownTimeStampForTesting();
  ASSERT_NE(bubble->GetOkButton(), nullptr);

  content::TestNavigationObserver observer{GURL(kSnapshotURL)};
  observer.WatchExistingWebContents();
  ClickButton(bubble->GetOkButton());
  observer.Wait();

  EXPECT_EQ(states, (std::vector<WaybackState>{
                        WaybackState::kNeedToCheck, WaybackState::kFetching,
                        WaybackState::kFound, WaybackState::kLoaded}));
  EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kLoaded);
  ASSERT_TRUE(GetTabHelper()->snapshot_info());
  EXPECT_EQ(GetTabHelper()->snapshot_info()->url, GURL(kSnapshotURL));
  EXPECT_TRUE(base::test::RunUntil([&] { return !GetBubbleView(); }));
}

IN_PROC_BROWSER_TEST_F(WaybackMachinePageActionBrowserTest,
                       OpensInFoundStateAndNavigatesOnAccept) {
  content::URLLoaderInterceptor interceptor(base::BindRepeating(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        const GURL& url = params->url_request.url;
        if (url.host() == GURL(kWaybackQueryURL).host()) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: application/json\n\n",
              base::StrCat({R"({"archived_snapshots":{"closest":{"url":")",
                            kSnapshotURL, R"("}}})"}),
              params->client.get());
          return true;
        }
        if (url == GURL(kSnapshotURL)) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
              "<html>Snapshot</html>", params->client.get());
          return true;
        }
        return false;
      }));

  GetTabHelper()->FetchSnapshotInfo();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return GetTabHelper()->wayback_state() == WaybackState::kFound; }));
  EXPECT_TRUE(GetIcon().GetVisible());
  EXPECT_EQ(GetBubbleView(), nullptr);

  WaybackMachineBubbleView* bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  ExpectFoundUI(bubble);

  bubble->GetDialogClientView()->ResetViewShownTimeStampForTesting();
  content::TestNavigationObserver observer{GURL(kSnapshotURL)};
  observer.WatchExistingWebContents();
  ClickButton(bubble->GetOkButton());
  observer.Wait();

  EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kLoaded);
  EXPECT_TRUE(base::test::RunUntil([&] { return !GetBubbleView(); }));
}

class WaybackMachineAutoShowBubbleBrowserTest
    : public WaybackMachinePageActionBrowserTest {
 public:
  WaybackMachineAutoShowBubbleBrowserTest()
      : WaybackMachinePageActionBrowserTest(/*auto_show_bubble=*/true) {}

 protected:
  void CloseBubble() {
    WaybackMachineBubbleView* bubble = GetBubbleView();
    ASSERT_NE(bubble, nullptr);
    views::Widget* widget = bubble->GetWidget();
    ASSERT_NE(widget, nullptr);
    views::test::WidgetDestroyedWaiter waiter(widget);
    widget->CloseWithReason(views::Widget::ClosedReason::kCancelButtonClicked);
    waiter.Wait();
    EXPECT_EQ(GetBubbleView(), nullptr);
  }
};

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoShowBubbleBrowserTest,
                       AutoShowsOnNeedToCheck) {
  EXPECT_EQ(GetBubbleView(), nullptr);

  SetWaybackState(WaybackState::kNeedToCheck);

  WaybackMachineBubbleView* bubble = GetBubbleView();
  ASSERT_NE(bubble, nullptr);
  ASSERT_NE(bubble->GetWidget(), nullptr);
  EXPECT_TRUE(bubble->GetWidget()->IsVisible());
}

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoShowBubbleBrowserTest,
                       DoesNotReshowAfterDismiss) {
  SetWaybackState(WaybackState::kNeedToCheck);
  ASSERT_NE(GetBubbleView(), nullptr);

  CloseBubble();

  SetWaybackState(WaybackState::kNeedToCheck);
  EXPECT_EQ(GetBubbleView(), nullptr);

  SetWaybackState(WaybackState::kInitial);
  SetWaybackState(WaybackState::kNeedToCheck);
  EXPECT_NE(GetBubbleView(), nullptr);
}

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoShowBubbleBrowserTest,
                       DoesNotAutoShowForInactiveTab) {
  content::WebContents* first_tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  ASSERT_EQ(1, browser()->tab_strip_model()->active_index());

  BraveWaybackMachineTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(first_tab))
      ->SetWaybackStateForTesting(WaybackState::kNeedToCheck);
  EXPECT_EQ(GetBubbleView(), nullptr);

  browser()->tab_strip_model()->ActivateTabAt(0);
  EXPECT_EQ(GetBubbleView(), nullptr);
}

class WaybackMachineAutoCheckBrowserTest
    : public WaybackMachinePageActionBrowserTest {
 public:
  WaybackMachineAutoCheckBrowserTest() {
    feature_list_.InitWithFeatures(
        {brave_wayback_machine::features::kWaybackMachineAutoCheck,
         brave_wayback_machine::features::kWaybackMachineAutoShowBubble},
        {});
  }

 protected:
  void SetUpOnMainThread() override {
    WaybackMachinePageActionBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("private-resolved.example.com", "127.0.0.1");
    browser()->GetProfile()->GetPrefs()->SetDict(
        proxy_config::prefs::kProxy, ProxyConfigDictionary::CreateDirect());
  }

  void EnableAutoCheckPref() {
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        kBraveWaybackMachineAutoCheckEnabled, true);
  }

  void SetAutoCheckEligibleForTesting(
      BraveWaybackMachineTabHelper* tab_helper) {
    tab_helper->SetHasPublicRemoteEndpointForTesting(true);
    tab_helper->SetHasAutoCheckStatusCodeForTesting(true);
  }

  void NavigateToTestURL(BrowserWindowInterface* target_browser,
                         const GURL& url) {
    content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
        [&](content::URLLoaderInterceptor::RequestParams* params) {
          const GURL& request_url = params->url_request.url;
          if (request_url.SchemeIsHTTPOrHTTPS() &&
              request_url.host() == url.host() &&
              request_url.path() == url.path()) {
            content::URLLoaderInterceptor::WriteResponse(
                "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", "<html></html>",
                params->client.get());
            return true;
          }
          return false;
        }));
    ASSERT_TRUE(ui_test_utils::NavigateToURL(target_browser, url));
  }

  void ExpectAutoCheckSkipped(BrowserWindowInterface* target_browser,
                              const GURL& url) {
    bool wayback_requested = false;
    content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
        [&](content::URLLoaderInterceptor::RequestParams* params) {
          const GURL& request_url = params->url_request.url;
          if (request_url.host() == GURL(kWaybackQueryURL).host()) {
            wayback_requested = true;
            return true;
          }
          if (request_url.SchemeIsHTTPOrHTTPS() &&
              request_url.host() == url.host() &&
              request_url.path() == url.path()) {
            content::URLLoaderInterceptor::WriteResponse(
                "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", "<html></html>",
                params->client.get());
            return true;
          }
          return false;
        }));

    ASSERT_TRUE(ui_test_utils::NavigateToURL(target_browser, url));
    auto* tab = target_browser->GetActiveTabInterface();
    ASSERT_NE(tab, nullptr);
    auto* tab_helper = BraveWaybackMachineTabHelper::From(tab);
    ASSERT_NE(tab_helper, nullptr);

    SetAutoCheckEligibleForTesting(tab_helper);
    tab_helper->SetWaybackStateForTesting(WaybackState::kNeedToCheck);
    EXPECT_EQ(tab_helper->wayback_state(), WaybackState::kNeedToCheck);
    EXPECT_FALSE(wayback_requested);
    EXPECT_EQ(GetWaybackInfoBar(tab->GetContents()), nullptr);
  }

  infobars::InfoBar* GetWaybackInfoBar(content::WebContents* contents) {
    auto* manager = infobars::ContentInfoBarManager::FromWebContents(contents);
    if (!manager) {
      return nullptr;
    }
    for (infobars::InfoBar* infobar : manager->infobars()) {
      if (infobar->delegate()->GetIdentifier() ==
          infobars::InfoBarDelegate::BRAVE_WAYBACK_MACHINE_INFOBAR_DELEGATE) {
        return infobar;
      }
    }
    return nullptr;
  }

  infobars::InfoBar* GetActiveWaybackInfoBar() {
    return GetWaybackInfoBar(
        browser()->tab_strip_model()->GetActiveWebContents());
  }

 private:
  gfx::AnimationTestApi::RenderModeResetter disable_rich_animations_ =
      gfx::AnimationTestApi::SetRichAnimationRenderMode(
          gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoCheckBrowserTest, DoesNotAutoCheck) {
  {
    SCOPED_TRACE("pref disabled");
    NavigateToTestURL(browser(), GURL("https://example.com/page"));
    SetAutoCheckEligibleForTesting(GetTabHelper());
    SetWaybackState(WaybackState::kNeedToCheck);

    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kNeedToCheck);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
    EXPECT_NE(GetBubbleView(), nullptr);

    SetWaybackState(WaybackState::kInitial);
    ASSERT_TRUE(base::test::RunUntil([&] { return !GetBubbleView(); }));
  }

  EnableAutoCheckPref();

  {
    SCOPED_TRACE("inactive tab");
    content::WebContents* first_tab =
        browser()->tab_strip_model()->GetActiveWebContents();
    ASSERT_TRUE(
        AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
    ASSERT_EQ(1, browser()->tab_strip_model()->active_index());

    auto* first_tab_helper = BraveWaybackMachineTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(first_tab));
    SetAutoCheckEligibleForTesting(first_tab_helper);
    first_tab_helper->SetWaybackStateForTesting(WaybackState::kNeedToCheck);

    EXPECT_EQ(first_tab_helper->wayback_state(), WaybackState::kNeedToCheck);
    EXPECT_EQ(GetWaybackInfoBar(first_tab), nullptr);

    browser()->tab_strip_model()->ActivateTabAt(0);
    SetWaybackState(WaybackState::kInitial);
  }

  {
    SCOPED_TRACE("incognito window");
    BrowserWindowInterface* incognito_browser = CreateIncognitoBrowser();
    ASSERT_TRUE(incognito_browser->GetProfile()->GetPrefs()->GetBoolean(
        kBraveWaybackMachineAutoCheckEnabled));
    ExpectAutoCheckSkipped(incognito_browser, GURL("https://example.com/page"));
  }

  {
    SCOPED_TRACE("query URL");
    ExpectAutoCheckSkipped(browser(),
                           GURL("https://example.com/page?token=secret"));
  }

  {
    SCOPED_TRACE("credentials URL");
    ExpectAutoCheckSkipped(browser(),
                           GURL("https://user:pass@example.com/page"));
  }

  {
    SCOPED_TRACE("private IP URL");
    ExpectAutoCheckSkipped(browser(), GURL("http://192.168.1.1/page"));
  }

  {
    SCOPED_TRACE("single-label URL");
    ExpectAutoCheckSkipped(browser(), GURL("http://intranet/page"));
  }

  {
    SCOPED_TRACE("private IP resolved from dotted hostname");
    net::EmbeddedTestServer test_server;
    test_server.RegisterRequestHandler(base::BindRepeating(
        [](const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          auto response =
              std::make_unique<net::test_server::BasicHttpResponse>();
          response->set_code(net::HTTP_NOT_FOUND);
          response->set_content_type("text/html");
          response->set_content("<html>Not Found</html>");
          return response;
        }));
    ASSERT_TRUE(test_server.Start());

    bool wayback_requested = false;
    content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
        [&](content::URLLoaderInterceptor::RequestParams* params) {
          if (params->url_request.url.host() == GURL(kWaybackQueryURL).host()) {
            wayback_requested = true;
            return true;
          }
          return false;
        }));

    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), test_server.GetURL("private-resolved.example.com",
                                      "/private/document")));

    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kNeedToCheck);
    EXPECT_FALSE(GetTabHelper()->CanAutoCheck());
    EXPECT_FALSE(wayback_requested);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
    EXPECT_TRUE(GetIcon().GetVisible());
  }

  {
    SCOPED_TRACE("view-source 404 page");
    const GURL missing_url("https://example.com/view-source-missing");
    bool wayback_requested = false;
    content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
        [&](content::URLLoaderInterceptor::RequestParams* params) {
          const GURL& request_url = params->url_request.url;
          if (request_url.host() == GURL(kWaybackQueryURL).host()) {
            wayback_requested = true;
            return true;
          }
          if (request_url == missing_url) {
            content::URLLoaderInterceptor::WriteResponse(
                "HTTP/1.1 404 Not Found\nContent-Type: text/html\n\n",
                "<html>Not Found</html>", params->client.get());
            return true;
          }
          return false;
        }));

    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), GURL("view-source:" + missing_url.spec())));

    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kInitial);
    EXPECT_FALSE(wayback_requested);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
    EXPECT_FALSE(GetIcon().GetVisible());
  }

  {
    SCOPED_TRACE("uncommitted 404 navigation");
    const GURL committed_url("https://example.com/committed");
    const GURL aborted_404_url("https://example.com/aborted-404");
    bool wayback_requested = false;
    content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
        [&](content::URLLoaderInterceptor::RequestParams* params) {
          const GURL& request_url = params->url_request.url;
          if (request_url.host() == GURL(kWaybackQueryURL).host()) {
            wayback_requested = true;
            return true;
          }
          if (request_url == committed_url) {
            content::URLLoaderInterceptor::WriteResponse(
                "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", "<html></html>",
                params->client.get());
            return true;
          }
          if (request_url == aborted_404_url) {
            content::URLLoaderInterceptor::WriteResponse(
                "HTTP/1.1 404 Not Found\nContent-Type: text/html\n\n",
                "<html>Not Found</html>", params->client.get());
            return true;
          }
          return false;
        }));

    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), committed_url));

    content::WebContents* contents =
        browser()->tab_strip_model()->GetActiveWebContents();
    content::TestNavigationThrottleInserter throttle_inserter(
        contents,
        base::BindLambdaForTesting(
            [&](content::NavigationThrottleRegistry& registry) {
              auto throttle =
                  std::make_unique<content::TestNavigationThrottle>(registry);
              throttle->SetResponse(
                  content::TestNavigationThrottle::WILL_PROCESS_RESPONSE,
                  content::TestNavigationThrottle::SYNCHRONOUS,
                  content::NavigationThrottle::CANCEL_AND_IGNORE);
              registry.AddThrottle(std::move(throttle));
            }));

    content::TestNavigationObserver nav_observer(contents);
    contents->GetController().LoadURL(aborted_404_url, content::Referrer(),
                                      ui::PAGE_TRANSITION_TYPED, std::string());
    nav_observer.Wait();

    EXPECT_FALSE(nav_observer.last_navigation_succeeded());
    EXPECT_EQ(contents->GetLastCommittedURL(), committed_url);
    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kInitial);
    EXPECT_FALSE(wayback_requested);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
    EXPECT_FALSE(GetIcon().GetVisible());
  }
}

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoCheckBrowserTest,
                       AutoCheckAndInfoBarLifecycle) {
  bool return_snapshot = false;
  bool hold_wayback_response = false;
  const GURL page_url("https://example.com/page");
  const GURL slow_page_url("https://example.com/slow");
  content::URLLoaderInterceptor::RequestParams pending_wayback_request;
  content::URLLoaderInterceptor::RequestParams pending_slow_nav;
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const GURL& request_url = params->url_request.url;
        if (request_url.host() == GURL(kWaybackQueryURL).host()) {
          if (hold_wayback_response) {
            pending_wayback_request = std::move(*params);
            return true;
          }
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: application/json\n\n",
              return_snapshot
                  ? base::StrCat(
                        {R"({"archived_snapshots":{"closest":{"url":")",
                         kSnapshotURL, R"("}}})"})
                  : "{}",
              params->client.get());
          return true;
        }
        if (request_url == page_url) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", "<html></html>",
              params->client.get());
          return true;
        }
        if (request_url == slow_page_url) {
          pending_slow_nav = std::move(*params);
          return true;
        }
        return false;
      }));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page_url));
  EnableAutoCheckPref();

  {
    SCOPED_TRACE("not available");
    SetAutoCheckEligibleForTesting(GetTabHelper());
    SetWaybackState(WaybackState::kNeedToCheck);

    ASSERT_TRUE(base::test::RunUntil([&] {
      return GetTabHelper()->wayback_state() == WaybackState::kNotAvailable;
    }));
    EXPECT_TRUE(GetIcon().GetVisible());
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
    EXPECT_EQ(GetBubbleView(), nullptr);
  }

  return_snapshot = true;
  SetWaybackState(WaybackState::kInitial);

  {
    SCOPED_TRACE("found shows infobar and reset removes it");
    SetAutoCheckEligibleForTesting(GetTabHelper());
    SetWaybackState(WaybackState::kNeedToCheck);

    EXPECT_EQ(GetBubbleView(), nullptr);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return GetTabHelper()->wayback_state() == WaybackState::kFound;
    }));
    EXPECT_NE(GetActiveWaybackInfoBar(), nullptr);
    EXPECT_EQ(GetBubbleView(), nullptr);

    SetWaybackState(WaybackState::kInitial);
    EXPECT_TRUE(
        base::test::RunUntil([&] { return !GetActiveWaybackInfoBar(); }));
  }

  {
    SCOPED_TRACE("deactivating tab removes infobar");
    content::WebContents* first_tab =
        browser()->tab_strip_model()->GetActiveWebContents();
    SetAutoCheckEligibleForTesting(GetTabHelper());
    SetWaybackState(WaybackState::kNeedToCheck);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return GetWaybackInfoBar(first_tab); }));

    ASSERT_TRUE(
        AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
    EXPECT_TRUE(
        base::test::RunUntil([&] { return !GetWaybackInfoBar(first_tab); }));

    browser()->tab_strip_model()->ActivateTabAt(0);
    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kFound);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
  }

  {
    SCOPED_TRACE("slow navigation removes active countdown infobar");
    SetWaybackState(WaybackState::kInitial);
    SetAutoCheckEligibleForTesting(GetTabHelper());
    SetWaybackState(WaybackState::kNeedToCheck);
    ASSERT_TRUE(
        base::test::RunUntil([&] { return GetActiveWaybackInfoBar(); }));
    auto* delegate = static_cast<WaybackMachineInfoBarDelegate*>(
        GetActiveWaybackInfoBar()->delegate());
    ASSERT_TRUE(delegate->countdown_timer_for_testing().IsRunning());

    content::WebContents* contents =
        browser()->tab_strip_model()->GetActiveWebContents();
    content::TestNavigationObserver slow_nav_observer(contents);
    contents->GetController().LoadURL(slow_page_url, content::Referrer(),
                                      ui::PAGE_TRANSITION_TYPED, std::string());

    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kInitial);
    EXPECT_FALSE(GetTabHelper()->snapshot_info().has_value());
    if (auto* infobar = GetActiveWaybackInfoBar()) {
      EXPECT_FALSE(
          static_cast<WaybackMachineInfoBarDelegate*>(infobar->delegate())
              ->countdown_timer_for_testing()
              .IsRunning());
    }

    ASSERT_TRUE(base::test::RunUntil(
        [&] { return pending_slow_nav.client.is_bound(); }));
    EXPECT_TRUE(
        base::test::RunUntil([&] { return !GetActiveWaybackInfoBar(); }));
    EXPECT_EQ(contents->GetLastCommittedURL(), page_url);

    content::URLLoaderInterceptor::WriteResponse(
        "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
        "<html>Slow Page</html>", pending_slow_nav.client.get());
    pending_slow_nav = {};
    slow_nav_observer.Wait();

    EXPECT_EQ(contents->GetLastCommittedURL(), slow_page_url);
    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kInitial);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
  }

  {
    SCOPED_TRACE("slow navigation cancels pending lookup");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page_url));
    hold_wayback_response = true;
    SetAutoCheckEligibleForTesting(GetTabHelper());
    SetWaybackState(WaybackState::kNeedToCheck);
    ASSERT_EQ(GetTabHelper()->wayback_state(), WaybackState::kFetching);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return pending_wayback_request.client.is_bound(); }));

    content::WebContents* contents =
        browser()->tab_strip_model()->GetActiveWebContents();
    content::TestNavigationObserver slow_nav_observer(contents);
    contents->GetController().LoadURL(slow_page_url, content::Referrer(),
                                      ui::PAGE_TRANSITION_TYPED, std::string());

    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kInitial);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !pending_wayback_request.client.is_connected(); }));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return pending_slow_nav.client.is_bound(); }));
    pending_wayback_request = {};

    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kInitial);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
    EXPECT_EQ(contents->GetLastCommittedURL(), page_url);

    content::URLLoaderInterceptor::WriteResponse(
        "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
        "<html>Slow Page</html>", pending_slow_nav.client.get());
    pending_slow_nav = {};
    slow_nav_observer.Wait();

    EXPECT_EQ(contents->GetLastCommittedURL(), slow_page_url);
    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kInitial);
    EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
  }
}

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoCheckBrowserTest,
                       OpeningBubbleRemovesInfoBarAndCancelsPendingInfoBar) {
  NavigateToTestURL(browser(), GURL("https://example.com/page"));
  bool hold_response = false;
  content::URLLoaderInterceptor::RequestParams pending_request;
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != GURL(kWaybackQueryURL).host()) {
          return false;
        }
        if (hold_response) {
          pending_request = std::move(*params);
          return true;
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: application/json\n\n",
            base::StrCat({R"({"archived_snapshots":{"closest":{"url":")",
                          kSnapshotURL, R"("}}})"}),
            params->client.get());
        return true;
      }));

  EnableAutoCheckPref();
  SetAutoCheckEligibleForTesting(GetTabHelper());
  SetWaybackState(WaybackState::kNeedToCheck);
  ASSERT_TRUE(base::test::RunUntil([&] { return GetActiveWaybackInfoBar(); }));

  WaybackMachineBubbleView* bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  ExpectFoundUI(bubble);
  EXPECT_TRUE(base::test::RunUntil([&] { return !GetActiveWaybackInfoBar(); }));

  SetWaybackState(WaybackState::kInitial);
  ASSERT_TRUE(base::test::RunUntil([&] { return !GetBubbleView(); }));

  hold_response = true;
  SetAutoCheckEligibleForTesting(GetTabHelper());
  SetWaybackState(WaybackState::kNeedToCheck);
  ASSERT_EQ(GetTabHelper()->wayback_state(), WaybackState::kFetching);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return pending_request.client.is_bound(); }));

  bubble = ClickIconAndGetBubble();
  ASSERT_NE(bubble, nullptr);
  ExpectFetchingUI(bubble);

  content::URLLoaderInterceptor::WriteResponse(
      "HTTP/1.1 200 OK\nContent-Type: application/json\n\n",
      base::StrCat({R"({"archived_snapshots":{"closest":{"url":")",
                    kSnapshotURL, R"("}}})"}),
      pending_request.client.get());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return GetTabHelper()->wayback_state() == WaybackState::kFound; }));

  ExpectFoundUI(bubble);
  EXPECT_EQ(GetActiveWaybackInfoBar(), nullptr);
}

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoCheckBrowserTest,
                       AutoCheckStatusCodes) {
  EnableAutoCheckPref();

  struct TestCase {
    const char* path;
    const char* status_line;
    bool expected_auto_check;
  };
  const TestCase kCases[] = {
      {"/status-451", "HTTP/1.1 451 Unavailable For Legal Reasons", false},
      {"/status-500", "HTTP/1.1 500 Internal Server Error", false},
      {"/status-404", "HTTP/1.1 404 Not Found", true},
      {"/status-410", "HTTP/1.1 410 Gone", true},
  };

  for (const auto& test_case : kCases) {
    SCOPED_TRACE(test_case.status_line);
    const GURL url(base::StrCat({"https://example.com", test_case.path}));
    content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
        [&](content::URLLoaderInterceptor::RequestParams* params) {
          if (params->url_request.url == url) {
            content::URLLoaderInterceptor::WriteResponse(
                base::StrCat(
                    {test_case.status_line, "\nContent-Type: text/html\n\n"}),
                "<html>Error</html>", params->client.get());
            return true;
          }
          return false;
        }));

    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kNeedToCheck);
    EXPECT_TRUE(GetIcon().GetVisible());

    GetTabHelper()->SetHasPublicRemoteEndpointForTesting(true);
    EXPECT_EQ(GetTabHelper()->CanAutoCheck(), test_case.expected_auto_check);
  }
}

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoCheckBrowserTest,
                       ProxyConfigGatesAutoCheck) {
  const GURL page_url("https://example.com/page");
  bool wayback_requested = false;
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const GURL& request_url = params->url_request.url;
        if (request_url.host() == GURL(kWaybackQueryURL).host()) {
          wayback_requested = true;
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: application/json\n\n", "{}",
              params->client.get());
          return true;
        }
        if (request_url == page_url) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", "<html></html>",
              params->client.get());
          return true;
        }
        return false;
      }));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page_url));
  EnableAutoCheckPref();
  PrefService* prefs = browser()->GetProfile()->GetPrefs();

  struct ProxyCase {
    const char* name;
    base::DictValue config;
    bool expects_request;
  };
  ProxyCase cases[] = {
      {"fixed_public_proxy",
       ProxyConfigDictionary::CreateFixedServers("198.51.100.1:8080", ""),
       false},
      {"pac_script",
       ProxyConfigDictionary::CreatePacScript("https://proxy.test/p.pac",
                                              /*pac_mandatory=*/false),
       false},
      {"direct", ProxyConfigDictionary::CreateDirect(), true},
  };

  for (auto& test_case : cases) {
    SCOPED_TRACE(test_case.name);
    prefs->SetDict(proxy_config::prefs::kProxy, std::move(test_case.config));
    wayback_requested = false;
    SetAutoCheckEligibleForTesting(GetTabHelper());
    SetWaybackState(WaybackState::kNeedToCheck);
    if (test_case.expects_request) {
      ASSERT_TRUE(base::test::RunUntil([&] {
        return GetTabHelper()->wayback_state() == WaybackState::kNotAvailable;
      }));
      EXPECT_TRUE(wayback_requested);
      SetWaybackState(WaybackState::kInitial);
    } else {
      EXPECT_EQ(GetTabHelper()->wayback_state(), WaybackState::kNeedToCheck);
      EXPECT_FALSE(wayback_requested);
      SetWaybackState(WaybackState::kInitial);
      ASSERT_TRUE(base::test::RunUntil([&] { return !GetBubbleView(); }));
    }
  }
}

IN_PROC_BROWSER_TEST_F(WaybackMachineAutoCheckBrowserTest,
                       SnapshotNavigationSetsInitiatorOrigin) {
  const GURL page_url("https://example.com/page");
  const GURL snapshot_url(kSnapshotURL);
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const GURL& request_url = params->url_request.url;
        if (request_url.host() == GURL(kWaybackQueryURL).host()) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: application/json\n\n",
              base::StrCat({R"({"archived_snapshots":{"closest":{"url":")",
                            kSnapshotURL, R"("}}})"}),
              params->client.get());
          return true;
        }
        if (request_url == page_url || request_url == snapshot_url) {
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", "<html></html>",
              params->client.get());
          return true;
        }
        return false;
      }));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page_url));
  EnableAutoCheckPref();
  SetAutoCheckEligibleForTesting(GetTabHelper());
  SetWaybackState(WaybackState::kNeedToCheck);
  ASSERT_TRUE(base::test::RunUntil([&] { return GetActiveWaybackInfoBar(); }));

  class InitiatorOriginObserver : public content::WebContentsObserver {
   public:
    InitiatorOriginObserver(content::WebContents* contents, GURL target_url)
        : WebContentsObserver(contents), target_url_(std::move(target_url)) {}

    void DidStartNavigation(
        content::NavigationHandle* navigation_handle) override {
      if (navigation_handle->GetURL() == target_url_) {
        initiator_origin_ = navigation_handle->GetInitiatorOrigin();
      }
    }

    const std::optional<url::Origin>& initiator_origin() const {
      return initiator_origin_;
    }

   private:
    GURL target_url_;
    std::optional<url::Origin> initiator_origin_;
  };

  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  InitiatorOriginObserver origin_observer(contents, snapshot_url);
  content::TestNavigationObserver nav_observer(contents);

  static_cast<WaybackMachineInfoBarDelegate*>(
      GetActiveWaybackInfoBar()->delegate())
      ->Accept();
  nav_observer.Wait();

  EXPECT_EQ(origin_observer.initiator_origin(), url::Origin::Create(page_url));
  EXPECT_EQ(contents->GetLastCommittedURL(), snapshot_url);
}

}  // namespace page_actions
