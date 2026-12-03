/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <vector>

#include "base/command_line.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/ui/little_brave/little_brave_features.h"
#include "brave/browser/ui/little_brave/little_brave_hotkey_controller.h"
#include "brave/browser/ui/little_brave/little_brave_launcher.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "brave/browser/ui/little_brave/little_brave_profile.h"
#include "brave/browser/ui/little_brave/little_brave_startup.h"
#include "brave/browser/ui/little_brave/little_brave_utils.h"
#include "brave/browser/ui/little_brave/little_brave_window.h"
#include "brave/browser/ui/toolbar/brave_app_menu_model.h"
#include "brave/browser/ui/views/little_brave/little_brave_profile_button.h"
#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/toolbar/browser_app_menu_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/browser/ui/window_feature_controller/window_feature_controller.h"
#include "chrome/browser/ui/window_metadata/window_metadata_controller.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/base_window.h"
#include "ui/base/window_open_disposition.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

namespace little_brave {

namespace {

using WindowFeature = WindowFeatureController::WindowFeature;

size_t GetBrowserCount() {
  return GlobalBrowserCollection::GetInstance()->GetSize();
}

BrowserWindowInterface* FindLittleBrowser() {
  BrowserWindowInterface* little = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&little](BrowserWindowInterface* browser) {
        if (IsLittleBrowser(browser)) {
          little = browser;
          return false;
        }
        return true;
      });
  return little;
}

int CountLittleBrowsersForProfile(Profile* profile) {
  int count = 0;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [profile, &count](BrowserWindowInterface* browser) {
        if (IsLittleBrowser(browser) && browser->GetProfile() == profile &&
            !browser->IsDeleteScheduled()) {
          ++count;
        }
        return true;
      });
  return count;
}

Profile* CreateSecondProfile() {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  return &profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
}

// Waits for the Little Brave section of Settings > Content and returns whether
// its external links toggle is disabled, or "missing" if there's no section.
constexpr char kGetExternalLinksToggleDisabledScript[] = R"JS(
  (async () => {
    function deepQuerySelector(root, selector) {
      const direct = root.querySelector(selector);
      if (direct) {
        return direct;
      }
      for (const el of root.querySelectorAll('*')) {
        if (el.shadowRoot) {
          const found = deepQuerySelector(el.shadowRoot, selector);
          if (found) {
            return found;
          }
        }
      }
      return null;
    }
    for (let i = 0; i < 50; ++i) {
      const section =
          deepQuerySelector(document, 'settings-brave-content-little-brave');
      const toggle = section?.shadowRoot.querySelector(
          '#littleBraveOpenExternalLinks');
      if (toggle && toggle.disabled === $1) {
        return toggle.disabled;
      }
      await new Promise(resolve => setTimeout(resolve, 100));
    }
    return 'missing';
  })()
)JS";

}  // namespace

class LittleBraveBrowserTest : public InProcessBrowserTest {
 public:
  LittleBraveBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kLittleBrave);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  GURL GetTestUrl() const {
    return embedded_test_server()->GetURL("/title1.html");
  }

  BrowserWindowInterface* OpenLittleBrowserAndWait(const GURL& url) {
    BrowserWindowInterface* little =
        OpenLittleBrowser(browser()->GetProfile(), url, {});
    EXPECT_TRUE(little);
    if (little) {
      EXPECT_TRUE(content::WaitForLoadStop(
          little->GetTabStripModel()->GetActiveWebContents()));
    }
    return little;
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, OpensSingleTabWindow) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);

  EXPECT_TRUE(IsLittleBrowser(little));
  EXPECT_FALSE(IsLittleBrowser(browser()));
  EXPECT_EQ(1, little->GetTabStripModel()->count());
  EXPECT_EQ(GetTestUrl(), little->GetTabStripModel()
                              ->GetActiveWebContents()
                              ->GetLastCommittedURL());

  auto* features = WindowFeatureController::From(little);
  EXPECT_FALSE(
      features->CanSupportWindowFeature(WindowFeature::kFeatureTabStrip));
  EXPECT_FALSE(
      features->CanSupportWindowFeature(WindowFeature::kFeatureBookmarkBar));
  EXPECT_TRUE(features->SupportsWindowFeature(WindowFeature::kFeatureToolbar));
  EXPECT_TRUE(
      features->SupportsWindowFeature(WindowFeature::kFeatureLocationBar));
  EXPECT_TRUE(features->SupportsWindowFeature(WindowFeature::kFeatureTitleBar));
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, UsesTrimmedNormalToolbar) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);

  auto* toolbar = views::AsViewClass<BraveToolbarView>(
      BrowserView::GetBrowserViewForBrowser(little)->toolbar());
  EXPECT_EQ(ToolbarView::DisplayMode::kNormal, toolbar->display_mode());
  EXPECT_TRUE(toolbar->forward_button());
  EXPECT_TRUE(toolbar->reload_button());
  EXPECT_TRUE(toolbar->app_menu_button());
  EXPECT_TRUE(toolbar->open_in_brave_button());
  EXPECT_FALSE(toolbar->home_button());
  EXPECT_FALSE(toolbar->avatar_toolbar_button());
  EXPECT_FALSE(toolbar->bookmark_button());
  EXPECT_FALSE(toolbar->wallet_button());
  EXPECT_FALSE(toolbar->side_panel_button());

  // Normal windows keep their buttons and have no "Open in Brave" button.
  auto* normal_toolbar = views::AsViewClass<BraveToolbarView>(
      BrowserView::GetBrowserViewForBrowser(browser())->toolbar());
  EXPECT_FALSE(normal_toolbar->open_in_brave_button());
  EXPECT_TRUE(normal_toolbar->home_button());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest,
                       ProfileNavigationsSkipLittleWindows) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);
  const int normal_tab_count = browser()->GetTabStripModel()->count();

  // Navigations that only name a profile look for a tabbed window, which a
  // Little Brave window never is, even when it was the last one opened.
  NavigateParams params(browser()->GetProfile(), GetTestUrl(),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);

  EXPECT_EQ(browser(), params.browser);
  EXPECT_EQ(1, little->GetTabStripModel()->count());
  EXPECT_EQ(normal_tab_count + 1, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, NewTabsOpenInNormalWindow) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);
  const int normal_tab_count = browser()->GetTabStripModel()->count();

  chrome::ExecuteCommand(little, IDC_NEW_TAB);
  EXPECT_EQ(1, little->GetTabStripModel()->count());
  EXPECT_EQ(normal_tab_count + 1, browser()->GetTabStripModel()->count());

  NavigateParams params(little, GetTestUrl(), ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
  EXPECT_EQ(1, little->GetTabStripModel()->count());
  EXPECT_EQ(normal_tab_count + 2, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, PromoteMovesWebContents) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);
  content::WebContents* contents =
      little->GetTabStripModel()->GetActiveWebContents();
  const int entry_count = contents->GetController().GetEntryCount();
  const int normal_tab_count = browser()->GetTabStripModel()->count();
  const size_t browser_count = GetBrowserCount();

  EXPECT_TRUE(chrome::IsCommandEnabled(little, IDC_OPEN_LITTLE_BRAVE_IN_BRAVE));
  EXPECT_FALSE(
      chrome::IsCommandEnabled(browser(), IDC_OPEN_LITTLE_BRAVE_IN_BRAVE));

  chrome::ExecuteCommand(little, IDC_OPEN_LITTLE_BRAVE_IN_BRAVE);
  ui_test_utils::WaitForBrowserToClose(little);

  EXPECT_EQ(browser_count - 1, GetBrowserCount());
  EXPECT_EQ(normal_tab_count + 1, browser()->GetTabStripModel()->count());
  // The very same WebContents moved over, so the page wasn't reloaded.
  EXPECT_EQ(contents, browser()->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(entry_count, contents->GetController().GetEntryCount());
  EXPECT_FALSE(contents->IsLoading());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, ShowAsTabPromotes) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);
  content::WebContents* contents =
      little->GetTabStripModel()->GetActiveWebContents();
  const size_t browser_count = GetBrowserCount();

  chrome::ExecuteCommand(little, IDC_SHOW_AS_TAB);
  ui_test_utils::WaitForBrowserToClose(little);

  // The page moved into the existing window instead of a new one.
  EXPECT_EQ(browser_count - 1, GetBrowserCount());
  EXPECT_EQ(contents, browser()->GetTabStripModel()->GetActiveWebContents());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest,
                       PromoteCreatesNormalWindowIfNeeded) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);
  content::WebContents* contents =
      little->GetTabStripModel()->GetActiveWebContents();

  CloseBrowserSynchronously(browser());
  ASSERT_EQ(1u, GetBrowserCount());

  BrowserWindowInterface* target = PromoteToNormalWindow(little);
  ASSERT_TRUE(target);
  ui_test_utils::WaitForBrowserToClose(little);

  EXPECT_EQ(BrowserWindowInterface::Type::TYPE_NORMAL, target->GetType());
  EXPECT_EQ(contents, target->GetTabStripModel()->GetActiveWebContents());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, ReducedAppMenu) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);

  BraveAppMenuModel model(
      BrowserView::GetBrowserViewForBrowser(little)->toolbar(), little);
  model.Init();
  EXPECT_EQ(0u, model.GetIndexOfCommandId(IDC_OPEN_LITTLE_BRAVE_IN_BRAVE));
  EXPECT_TRUE(model.GetIndexOfCommandId(IDC_NEW_WINDOW));
  EXPECT_TRUE(model.GetIndexOfCommandId(IDC_OPTIONS));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_NEW_TAB));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_SHOW_DOWNLOADS));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_BOOKMARKS_MENU));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_RECENT_TABS_MENU));

  BraveAppMenuModel normal_model(
      BrowserView::GetBrowserViewForBrowser(browser())->toolbar(), browser());
  normal_model.Init();
  EXPECT_FALSE(
      normal_model.GetIndexOfCommandId(IDC_OPEN_LITTLE_BRAVE_IN_BRAVE));
  EXPECT_TRUE(normal_model.GetIndexOfCommandId(IDC_NEW_TAB));
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest,
                       ExternalUrlsNeverOpenInPrivateWindows) {
  Profile* incognito =
      browser()->GetProfile()->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  const size_t browser_count = GetBrowserCount();

  OpenExternalUrlsInLittleBrave(incognito, {GetTestUrl()});

  ASSERT_EQ(browser_count + 1, GetBrowserCount());
  BrowserWindowInterface* little = FindLittleBrowser();
  ASSERT_TRUE(little);
  EXPECT_EQ(browser()->GetProfile(), little->GetProfile());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, ExternalUrlFilter) {
  EXPECT_EQ(std::vector<GURL>({GetTestUrl()}),
            GetExternalUrlsForLittleBrave({GetTestUrl()}));
  // Anything other than http(s) keeps opening the regular way.
  EXPECT_TRUE(
      GetExternalUrlsForLittleBrave({GetTestUrl(), GURL("file:///tmp/a.html")})
          .empty());

  g_browser_process->local_state()->SetBoolean(prefs::kOpenExternalLinks,
                                               false);
  EXPECT_TRUE(GetExternalUrlsForLittleBrave({GetTestUrl()}).empty());

  // Turning Little Brave off in settings also keeps links out of it.
  g_browser_process->local_state()->SetBoolean(prefs::kOpenExternalLinks, true);
  EXPECT_FALSE(GetExternalUrlsForLittleBrave({GetTestUrl()}).empty());
  g_browser_process->local_state()->SetBoolean(prefs::kEnabled, false);
  EXPECT_TRUE(GetExternalUrlsForLittleBrave({GetTestUrl()}).empty());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, HotkeyOpensCollapsedLauncher) {
  const size_t browser_count = GetBrowserCount();
  OpenLittleBraveFromHotkey();
  ASSERT_EQ(browser_count + 1, GetBrowserCount());

  BrowserWindowInterface* little = FindLittleBrowser();
  ASSERT_TRUE(little);
  EXPECT_EQ(browser()->GetProfile(), little->GetProfile());

  LittleBraveLauncher* launcher = LittleBraveLauncher::From(little);
  ASSERT_TRUE(launcher);
  EXPECT_TRUE(launcher->IsCollapsed());
  EXPECT_FALSE(LittleBraveLauncher::From(browser()));
  // The blank page's URL doesn't become the window title.
  EXPECT_EQ(u"Little Brave",
            WindowMetadataController::From(little)->GetWindowTitleForCurrentTab(
                /*include_app_name=*/true));

  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(little);
  auto* toolbar = views::AsViewClass<BraveToolbarView>(browser_view->toolbar());
  EXPECT_FALSE(toolbar->open_in_brave_button()->GetVisible());
  EXPECT_FALSE(toolbar->app_menu_button()->GetVisible());
  EXPECT_TRUE(browser_view->GetLocationBarView()->GetVisible());
  const int collapsed_height =
      browser_view->GetWidget()->GetWindowBoundsInScreen().height();
  EXPECT_LT(collapsed_height, 200);

  // Pressing the hotkey again goes back to the same launcher.
  OpenLittleBraveFromHotkey();
  EXPECT_EQ(browser_count + 1, GetBrowserCount());

  // Navigating expands the window and ends the launcher.
  content::WebContents* contents =
      little->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(contents, GetTestUrl()));
  EXPECT_FALSE(launcher->IsCollapsed());
  EXPECT_TRUE(toolbar->open_in_brave_button()->GetVisible());
  EXPECT_TRUE(toolbar->app_menu_button()->GetVisible());
  EXPECT_GT(browser_view->GetWidget()->GetWindowBoundsInScreen().height(),
            collapsed_height);

  // Once expanded, the hotkey opens a new launcher.
  OpenLittleBraveFromHotkey();
  EXPECT_EQ(browser_count + 2, GetBrowserCount());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest,
                       ClosingCollapsedLauncherKeepsWindowPlacement) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  base::DictValue placement;
  placement.Set("left", 10);
  placement.Set("top", 20);
  placement.Set("right", 1010);
  placement.Set("bottom", 720);
  prefs->SetDict(prefs::kWindowPlacement, placement.Clone());

  OpenLittleBraveFromHotkey();
  BrowserWindowInterface* little = FindLittleBrowser();
  ASSERT_TRUE(little);
  ASSERT_TRUE(LittleBraveLauncher::From(little)->IsCollapsed());

  // Closing the tab closes the collapsed window.
  little->GetTabStripModel()->CloseAllTabs();
  ui_test_utils::WaitForBrowserToClose(little);

  EXPECT_EQ(placement, prefs->GetDict(prefs::kWindowPlacement));
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest,
                       HotkeyNeverOpensInPrivateWindows) {
  BrowserWindowInterface* incognito_browser = CreateIncognitoBrowser();
  incognito_browser->GetWindow()->Activate();
  const size_t browser_count = GetBrowserCount();

  OpenLittleBraveFromHotkey();
  ASSERT_EQ(browser_count + 1, GetBrowserCount());

  BrowserWindowInterface* little = FindLittleBrowser();
  ASSERT_TRUE(little);
  EXPECT_EQ(browser()->GetProfile(), little->GetProfile());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest,
                       ProfileButtonShowsWithMultipleProfiles) {
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);

  auto* toolbar = views::AsViewClass<BraveToolbarView>(
      BrowserView::GetBrowserViewForBrowser(little)->toolbar());
  LittleBraveProfileButton* button = toolbar->little_brave_profile_button();
  ASSERT_TRUE(button);
  // Right before the app menu.
  EXPECT_EQ(*toolbar->GetIndexOf(button) + 1,
            *toolbar->GetIndexOf(toolbar->app_menu_button()));
  // There is nothing to switch to with a single profile.
  EXPECT_FALSE(button->GetVisible());

  CreateSecondProfile();
  EXPECT_TRUE(button->GetVisible());

  auto* normal_toolbar = views::AsViewClass<BraveToolbarView>(
      BrowserView::GetBrowserViewForBrowser(browser())->toolbar());
  EXPECT_FALSE(normal_toolbar->little_brave_profile_button());
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest,
                       SwitchingProfileReopensPageAndIsRemembered) {
  Profile* second_profile = CreateSecondProfile();
  BrowserWindowInterface* little = OpenLittleBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(little);
  EXPECT_TRUE(GetChosenProfilePath().empty());

  ReopenInProfile(little, second_profile->GetPath());
  ui_test_utils::WaitForBrowserToClose(little);

  BrowserWindowInterface* reopened = FindLittleBrowser();
  ASSERT_TRUE(reopened);
  EXPECT_EQ(second_profile, reopened->GetProfile());
  EXPECT_EQ(
      GetTestUrl(),
      reopened->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL());
  EXPECT_EQ(second_profile->GetPath(), GetChosenProfilePath());

  // Links from other apps and the hotkey now open in the picked profile.
  OpenExternalUrlsInLittleBrave(browser()->GetProfile(), {GetTestUrl()});
  EXPECT_EQ(2, CountLittleBrowsersForProfile(second_profile));
  OpenLittleBraveFromHotkey();
  EXPECT_EQ(3, CountLittleBrowsersForProfile(second_profile));
  EXPECT_EQ(0, CountLittleBrowsersForProfile(browser()->GetProfile()));
}

IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, SettingsContentSection) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), chrome::GetSettingsUrl("braveContent")));
  content::WebContents* contents =
      browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(false,
            content::EvalJs(contents,
                            content::JsReplace(
                                kGetExternalLinksToggleDisabledScript, false)));

  // The external links toggle only applies while Little Brave is on.
  g_browser_process->local_state()->SetBoolean(prefs::kEnabled, false);
  EXPECT_EQ(true,
            content::EvalJs(contents,
                            content::JsReplace(
                                kGetExternalLinksToggleDisabledScript, true)));
}

class LittleBraveDisabledBrowserTest : public InProcessBrowserTest {
 public:
  LittleBraveDisabledBrowserTest() {
    feature_list_.InitAndDisableFeature(features::kLittleBrave);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(LittleBraveDisabledBrowserTest,
                       NoSettingsSectionWithoutFlag) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), chrome::GetSettingsUrl("braveContent")));
  EXPECT_EQ(
      "missing",
      content::EvalJs(
          browser()->GetTabStripModel()->GetActiveWebContents(),
          content::JsReplace(kGetExternalLinksToggleDisabledScript, false)));
}

#if BUILDFLAG(IS_WIN)
IN_PROC_BROWSER_TEST_F(LittleBraveBrowserTest, WindowsShellLinkOpensLittle) {
  base::CommandLine command_line = base::CommandLine::FromString(
      L"brave.exe --single-argument " + base::UTF8ToWide(GetTestUrl().spec()));
  const size_t browser_count = GetBrowserCount();

  EXPECT_TRUE(MaybeOpenCommandLineUrlInLittleBrave(browser()->GetProfile(),
                                                   command_line));
  EXPECT_EQ(browser_count + 1, GetBrowserCount());

  // A URL typed in a terminal opens the regular way.
  base::CommandLine typed_url = base::CommandLine::FromString(
      L"brave.exe " + base::UTF8ToWide(GetTestUrl().spec()));
  EXPECT_FALSE(
      MaybeOpenCommandLineUrlInLittleBrave(browser()->GetProfile(), typed_url));
}
#endif  // BUILDFLAG(IS_WIN)

}  // namespace little_brave
