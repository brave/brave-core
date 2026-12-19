/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/ui/mini_brave/mini_brave_features.h"
#include "brave/browser/ui/mini_brave/mini_brave_hotkey_controller.h"
#include "brave/browser/ui/mini_brave/mini_brave_launcher.h"
#include "brave/browser/ui/mini_brave/mini_brave_prefs.h"
#include "brave/browser/ui/mini_brave/mini_brave_profile.h"
#include "brave/browser/ui/mini_brave/mini_brave_startup.h"
#include "brave/browser/ui/mini_brave/mini_brave_utils.h"
#include "brave/browser/ui/mini_brave/mini_brave_window.h"
#include "brave/browser/ui/toolbar/brave_app_menu_model.h"
#include "brave/browser/ui/views/mini_brave/mini_brave_profile_button.h"
#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"
#include "brave/components/constants/brave_switches.h"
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

namespace mini_brave {

namespace {

using WindowFeature = WindowFeatureController::WindowFeature;

size_t GetBrowserCount() {
  return GlobalBrowserCollection::GetInstance()->GetSize();
}

BrowserWindowInterface* FindMiniBrowser() {
  BrowserWindowInterface* mini = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&mini](BrowserWindowInterface* browser) {
        if (IsMiniBrowser(browser)) {
          mini = browser;
          return false;
        }
        return true;
      });
  return mini;
}

int CountMiniBrowsersForProfile(Profile* profile) {
  int count = 0;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [profile, &count](BrowserWindowInterface* browser) {
        if (IsMiniBrowser(browser) && browser->GetProfile() == profile &&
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

// Waits for the Mini Brave section of Settings > Content and returns whether
// its external links and hotkey toggles are disabled, or "missing" if there's
// no section.
constexpr char kGetDetailTogglesDisabledScript[] = R"JS(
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
          deepQuerySelector(document, 'settings-brave-content-mini-brave');
      const links = section?.shadowRoot.querySelector(
          '#miniBraveOpenExternalLinks');
      const hotkey = section?.shadowRoot.querySelector('#miniBraveHotkey');
      if (links && hotkey && links.disabled === $1 &&
          hotkey.disabled === $1) {
        return $1;
      }
      await new Promise(resolve => setTimeout(resolve, 100));
    }
    return 'missing';
  })()
)JS";

}  // namespace

class MiniBraveBrowserTest : public InProcessBrowserTest {
 public:
  MiniBraveBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kMiniBrave);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  GURL GetTestUrl() const {
    return embedded_test_server()->GetURL("/title1.html");
  }

  BrowserWindowInterface* OpenMiniBrowserAndWait(const GURL& url) {
    BrowserWindowInterface* mini =
        OpenMiniBrowser(browser()->GetProfile(), url, {});
    EXPECT_TRUE(mini);
    if (mini) {
      EXPECT_TRUE(content::WaitForLoadStop(
          mini->GetTabStripModel()->GetActiveWebContents()));
    }
    return mini;
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, OpensSingleTabWindow) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);

  EXPECT_TRUE(IsMiniBrowser(mini));
  EXPECT_FALSE(IsMiniBrowser(browser()));
  EXPECT_EQ(1, mini->GetTabStripModel()->count());
  EXPECT_EQ(
      GetTestUrl(),
      mini->GetTabStripModel()->GetActiveWebContents()->GetLastCommittedURL());

  auto* features = WindowFeatureController::From(mini);
  EXPECT_FALSE(
      features->CanSupportWindowFeature(WindowFeature::kFeatureTabStrip));
  EXPECT_FALSE(
      features->CanSupportWindowFeature(WindowFeature::kFeatureBookmarkBar));
  EXPECT_TRUE(features->SupportsWindowFeature(WindowFeature::kFeatureToolbar));
  EXPECT_TRUE(
      features->SupportsWindowFeature(WindowFeature::kFeatureLocationBar));
  EXPECT_TRUE(features->SupportsWindowFeature(WindowFeature::kFeatureTitleBar));
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, UsesTrimmedNormalToolbar) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);

  auto* toolbar = views::AsViewClass<BraveToolbarView>(
      BrowserView::GetBrowserViewForBrowser(mini)->toolbar());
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

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest,
                       ProfileNavigationsSkipMiniWindows) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);
  const int normal_tab_count = browser()->GetTabStripModel()->count();

  // Navigations that only name a profile look for a tabbed window, which a
  // Mini Brave window never is, even when it was the last one opened.
  NavigateParams params(browser()->GetProfile(), GetTestUrl(),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);

  EXPECT_EQ(browser(), params.browser);
  EXPECT_EQ(1, mini->GetTabStripModel()->count());
  EXPECT_EQ(normal_tab_count + 1, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, NewTabsOpenInNormalWindow) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);
  const int normal_tab_count = browser()->GetTabStripModel()->count();

  chrome::ExecuteCommand(mini, IDC_NEW_TAB);
  EXPECT_EQ(1, mini->GetTabStripModel()->count());
  EXPECT_EQ(normal_tab_count + 1, browser()->GetTabStripModel()->count());

  NavigateParams params(mini, GetTestUrl(), ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
  EXPECT_EQ(1, mini->GetTabStripModel()->count());
  EXPECT_EQ(normal_tab_count + 2, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, PromoteMovesWebContents) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);
  content::WebContents* contents =
      mini->GetTabStripModel()->GetActiveWebContents();
  const int entry_count = contents->GetController().GetEntryCount();
  const int normal_tab_count = browser()->GetTabStripModel()->count();
  const size_t browser_count = GetBrowserCount();

  EXPECT_TRUE(chrome::IsCommandEnabled(mini, IDC_OPEN_MINI_BRAVE_IN_BRAVE));
  EXPECT_FALSE(
      chrome::IsCommandEnabled(browser(), IDC_OPEN_MINI_BRAVE_IN_BRAVE));

  chrome::ExecuteCommand(mini, IDC_OPEN_MINI_BRAVE_IN_BRAVE);
  ui_test_utils::WaitForBrowserToClose(mini);

  EXPECT_EQ(browser_count - 1, GetBrowserCount());
  EXPECT_EQ(normal_tab_count + 1, browser()->GetTabStripModel()->count());
  // The very same WebContents moved over, so the page wasn't reloaded.
  EXPECT_EQ(contents, browser()->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(entry_count, contents->GetController().GetEntryCount());
  EXPECT_FALSE(contents->IsLoading());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, ShowAsTabPromotes) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);
  content::WebContents* contents =
      mini->GetTabStripModel()->GetActiveWebContents();
  const size_t browser_count = GetBrowserCount();

  chrome::ExecuteCommand(mini, IDC_SHOW_AS_TAB);
  ui_test_utils::WaitForBrowserToClose(mini);

  // The page moved into the existing window instead of a new one.
  EXPECT_EQ(browser_count - 1, GetBrowserCount());
  EXPECT_EQ(contents, browser()->GetTabStripModel()->GetActiveWebContents());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest,
                       PromoteCreatesNormalWindowIfNeeded) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);
  content::WebContents* contents =
      mini->GetTabStripModel()->GetActiveWebContents();

  CloseBrowserSynchronously(browser());
  ASSERT_EQ(1u, GetBrowserCount());

  BrowserWindowInterface* target = PromoteToNormalWindow(mini);
  ASSERT_TRUE(target);
  ui_test_utils::WaitForBrowserToClose(mini);

  EXPECT_EQ(BrowserWindowInterface::Type::TYPE_NORMAL, target->GetType());
  EXPECT_EQ(contents, target->GetTabStripModel()->GetActiveWebContents());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, ReducedAppMenu) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);

  BraveAppMenuModel model(
      BrowserView::GetBrowserViewForBrowser(mini)->toolbar(), mini);
  model.Init();
  EXPECT_EQ(0u, model.GetIndexOfCommandId(IDC_OPEN_MINI_BRAVE_IN_BRAVE));
  EXPECT_TRUE(model.GetIndexOfCommandId(IDC_NEW_WINDOW));
  EXPECT_TRUE(model.GetIndexOfCommandId(IDC_OPTIONS));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_NEW_TAB));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_SHOW_DOWNLOADS));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_BOOKMARKS_MENU));
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_RECENT_TABS_MENU));

  BraveAppMenuModel normal_model(
      BrowserView::GetBrowserViewForBrowser(browser())->toolbar(), browser());
  normal_model.Init();
  EXPECT_FALSE(normal_model.GetIndexOfCommandId(IDC_OPEN_MINI_BRAVE_IN_BRAVE));
  EXPECT_TRUE(normal_model.GetIndexOfCommandId(IDC_NEW_TAB));
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest,
                       ExternalUrlsNeverOpenInPrivateWindows) {
  Profile* incognito =
      browser()->GetProfile()->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  const size_t browser_count = GetBrowserCount();

  OpenExternalUrlsInMiniBrave(incognito, {GetTestUrl()});

  ASSERT_EQ(browser_count + 1, GetBrowserCount());
  BrowserWindowInterface* mini = FindMiniBrowser();
  ASSERT_TRUE(mini);
  EXPECT_EQ(browser()->GetProfile(), mini->GetProfile());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, ExternalUrlFilter) {
  EXPECT_EQ(std::vector<GURL>({GetTestUrl()}),
            GetExternalUrlsForMiniBrave({GetTestUrl()}));
  // Anything other than http(s) keeps opening the regular way.
  EXPECT_TRUE(
      GetExternalUrlsForMiniBrave({GetTestUrl(), GURL("file:///tmp/a.html")})
          .empty());

  g_browser_process->local_state()->SetBoolean(prefs::kOpenExternalLinks,
                                               false);
  EXPECT_TRUE(GetExternalUrlsForMiniBrave({GetTestUrl()}).empty());

  // Turning Mini Brave off in settings also keeps links out of it.
  g_browser_process->local_state()->SetBoolean(prefs::kOpenExternalLinks, true);
  EXPECT_FALSE(GetExternalUrlsForMiniBrave({GetTestUrl()}).empty());
  g_browser_process->local_state()->SetBoolean(prefs::kEnabled, false);
  EXPECT_TRUE(GetExternalUrlsForMiniBrave({GetTestUrl()}).empty());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, HotkeyOpensCollapsedLauncher) {
  const size_t browser_count = GetBrowserCount();
  OpenMiniBraveFromHotkey();
  ASSERT_EQ(browser_count + 1, GetBrowserCount());

  BrowserWindowInterface* mini = FindMiniBrowser();
  ASSERT_TRUE(mini);
  EXPECT_EQ(browser()->GetProfile(), mini->GetProfile());

  MiniBraveLauncher* launcher = MiniBraveLauncher::From(mini);
  ASSERT_TRUE(launcher);
  EXPECT_TRUE(launcher->IsCollapsed());
  EXPECT_FALSE(MiniBraveLauncher::From(browser()));
  // The blank page's URL doesn't become the window title.
  EXPECT_EQ(u"Mini Brave",
            WindowMetadataController::From(mini)->GetWindowTitleForCurrentTab(
                /*include_app_name=*/true));

  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(mini);
  auto* toolbar = views::AsViewClass<BraveToolbarView>(browser_view->toolbar());
  EXPECT_FALSE(toolbar->open_in_brave_button()->GetVisible());
  EXPECT_FALSE(toolbar->app_menu_button()->GetVisible());
  EXPECT_TRUE(browser_view->GetLocationBarView()->GetVisible());
  const int collapsed_height =
      browser_view->GetWidget()->GetWindowBoundsInScreen().height();
  EXPECT_LT(collapsed_height, 200);

  // Pressing the hotkey again goes back to the same launcher.
  OpenMiniBraveFromHotkey();
  EXPECT_EQ(browser_count + 1, GetBrowserCount());

  // Navigating expands the window and ends the launcher.
  content::WebContents* contents =
      mini->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(contents, GetTestUrl()));
  EXPECT_FALSE(launcher->IsCollapsed());
  EXPECT_TRUE(toolbar->open_in_brave_button()->GetVisible());
  EXPECT_TRUE(toolbar->app_menu_button()->GetVisible());
  EXPECT_GT(browser_view->GetWidget()->GetWindowBoundsInScreen().height(),
            collapsed_height);

  // Once expanded, the hotkey opens a new launcher.
  OpenMiniBraveFromHotkey();
  EXPECT_EQ(browser_count + 2, GetBrowserCount());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest,
                       ClosingCollapsedLauncherKeepsWindowPlacement) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  base::DictValue placement;
  placement.Set("left", 10);
  placement.Set("top", 20);
  placement.Set("right", 1010);
  placement.Set("bottom", 720);
  prefs->SetDict(prefs::kWindowPlacement, placement.Clone());

  OpenMiniBraveFromHotkey();
  BrowserWindowInterface* mini = FindMiniBrowser();
  ASSERT_TRUE(mini);
  ASSERT_TRUE(MiniBraveLauncher::From(mini)->IsCollapsed());

  // Closing the tab closes the collapsed window.
  mini->GetTabStripModel()->CloseAllTabs();
  ui_test_utils::WaitForBrowserToClose(mini);

  EXPECT_EQ(placement, prefs->GetDict(prefs::kWindowPlacement));
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, HotkeyNeverOpensInPrivateWindows) {
  BrowserWindowInterface* incognito_browser = CreateIncognitoBrowser();
  incognito_browser->GetWindow()->Activate();
  const size_t browser_count = GetBrowserCount();

  OpenMiniBraveFromHotkey();
  ASSERT_EQ(browser_count + 1, GetBrowserCount());

  BrowserWindowInterface* mini = FindMiniBrowser();
  ASSERT_TRUE(mini);
  EXPECT_EQ(browser()->GetProfile(), mini->GetProfile());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest,
                       ProfileButtonShowsWithMultipleProfiles) {
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);

  auto* toolbar = views::AsViewClass<BraveToolbarView>(
      BrowserView::GetBrowserViewForBrowser(mini)->toolbar());
  MiniBraveProfileButton* button = toolbar->mini_brave_profile_button();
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
  EXPECT_FALSE(normal_toolbar->mini_brave_profile_button());
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest,
                       SwitchingProfileReopensPageAndIsRemembered) {
  Profile* second_profile = CreateSecondProfile();
  BrowserWindowInterface* mini = OpenMiniBrowserAndWait(GetTestUrl());
  ASSERT_TRUE(mini);
  EXPECT_TRUE(GetChosenProfilePath().empty());

  ReopenInProfile(mini, second_profile->GetPath());
  ui_test_utils::WaitForBrowserToClose(mini);

  BrowserWindowInterface* reopened = FindMiniBrowser();
  ASSERT_TRUE(reopened);
  EXPECT_EQ(second_profile, reopened->GetProfile());
  EXPECT_EQ(
      GetTestUrl(),
      reopened->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL());
  EXPECT_EQ(second_profile->GetPath(), GetChosenProfilePath());

  // Links from other apps and the hotkey now open in the picked profile.
  OpenExternalUrlsInMiniBrave(browser()->GetProfile(), {GetTestUrl()});
  EXPECT_EQ(2, CountMiniBrowsersForProfile(second_profile));
  OpenMiniBraveFromHotkey();
  EXPECT_EQ(3, CountMiniBrowsersForProfile(second_profile));
  EXPECT_EQ(0, CountMiniBrowsersForProfile(browser()->GetProfile()));
}

IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, SettingsContentSection) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), chrome::GetSettingsUrl("braveContent")));
  content::WebContents* contents =
      browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(false, content::EvalJs(
                       contents, content::JsReplace(
                                     kGetDetailTogglesDisabledScript, false)));

  // The external links and hotkey toggles only apply while Mini Brave is on.
  g_browser_process->local_state()->SetBoolean(prefs::kEnabled, false);
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(
                                      kGetDetailTogglesDisabledScript, true)));
}

class MiniBraveDisabledBrowserTest : public InProcessBrowserTest {
 public:
  MiniBraveDisabledBrowserTest() {
    feature_list_.InitAndDisableFeature(features::kMiniBrave);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(MiniBraveDisabledBrowserTest,
                       NoSettingsSectionWithoutFlag) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), chrome::GetSettingsUrl("braveContent")));
  EXPECT_EQ("missing",
            content::EvalJs(
                browser()->GetTabStripModel()->GetActiveWebContents(),
                content::JsReplace(kGetDetailTogglesDisabledScript, false)));
}

#if BUILDFLAG(IS_WIN)
IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, WindowsShellLinkOpensMini) {
  base::CommandLine command_line = base::CommandLine::FromString(
      L"brave.exe --single-argument " + base::UTF8ToWide(GetTestUrl().spec()));
  const size_t browser_count = GetBrowserCount();

  EXPECT_TRUE(MaybeOpenCommandLineUrlInMiniBrave(browser()->GetProfile(),
                                                 command_line));
  EXPECT_EQ(browser_count + 1, GetBrowserCount());

  // A URL typed in a terminal opens the regular way.
  base::CommandLine typed_url = base::CommandLine::FromString(
      L"brave.exe " + base::UTF8ToWide(GetTestUrl().spec()));
  EXPECT_FALSE(
      MaybeOpenCommandLineUrlInMiniBrave(browser()->GetProfile(), typed_url));
}
#endif  // BUILDFLAG(IS_WIN)

#if BUILDFLAG(IS_LINUX)
IN_PROC_BROWSER_TEST_F(MiniBraveBrowserTest, DesktopEntryLinkOpensMini) {
  base::CommandLine command_line(base::FilePath("brave"));
  command_line.AppendSwitch(switches::kSourceDesktopEntry);
  command_line.AppendArg(GetTestUrl().spec());
  const size_t browser_count = GetBrowserCount();

  EXPECT_TRUE(MaybeOpenCommandLineUrlInMiniBrave(browser()->GetProfile(),
                                                 command_line));
  EXPECT_EQ(browser_count + 1, GetBrowserCount());

  // A URL typed in a terminal opens the regular way.
  base::CommandLine typed_url(base::FilePath("brave"));
  typed_url.AppendArg(GetTestUrl().spec());
  EXPECT_FALSE(
      MaybeOpenCommandLineUrlInMiniBrave(browser()->GetProfile(), typed_url));

  // Opening Brave from the app menu goes through the desktop entry too, but
  // without a URL.
  base::CommandLine app_menu(base::FilePath("brave"));
  app_menu.AppendSwitch(switches::kSourceDesktopEntry);
  EXPECT_FALSE(
      MaybeOpenCommandLineUrlInMiniBrave(browser()->GetProfile(), app_menu));
}
#endif  // BUILDFLAG(IS_LINUX)

}  // namespace mini_brave
