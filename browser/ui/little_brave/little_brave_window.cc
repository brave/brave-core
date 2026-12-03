/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_window.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/ui/little_brave/little_brave_launcher.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "brave/browser/ui/little_brave/little_brave_profile.h"
#include "brave/browser/ui/little_brave/little_brave_utils.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/tab_contents/tab_util.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/rect.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace little_brave {

namespace {

constexpr int kDefaultWidth = 1000;
constexpr int kDefaultHeight = 700;

// Returns centered default bounds on the display new windows open on, or an
// empty rect when the user already has a saved Little Brave window placement.
gfx::Rect GetInitialBounds(Profile* profile) {
  if (!profile->GetPrefs()->GetDict(prefs::kWindowPlacement).empty()) {
    return gfx::Rect();
  }

  const gfx::Rect work_area =
      display::Screen::Get()->GetDisplayForNewWindows().work_area();
  gfx::Rect bounds(std::min(kDefaultWidth, work_area.width()),
                   std::min(kDefaultHeight, work_area.height()));
  bounds.set_origin(work_area.CenterPoint() -
                    bounds.CenterPoint().OffsetFromOrigin());
  return bounds;
}

// Returns the most recently active normal window of `profile`, preferring one
// on the current workspace.
BrowserWindowInterface* FindTargetNormalBrowser(Profile* profile) {
  BrowserWindowInterface* on_current_workspace = nullptr;
  BrowserWindowInterface* any = nullptr;
  ProfileBrowserCollection::GetForProfile(profile)->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
            browser->IsDeleteScheduled()) {
          return true;
        }
        if (!any) {
          any = browser;
        }
        BrowserWindow* window = BrowserWindow::FromBrowser(browser);
        if (window && window->IsOnCurrentWorkspace()) {
          on_current_workspace = browser;
          return false;
        }
        return true;
      },
      BrowserCollection::Order::kActivation);
  return on_current_workspace ? on_current_workspace : any;
}

void ReopenInLoadedProfile(base::WeakPtr<BrowserWindowInterface> little_browser,
                           const GURL& url,
                           Profile* profile) {
  if (!little_browser || !CanOpenLittleBrowserForProfile(profile)) {
    return;
  }
  BrowserWindowInterface* reopened = OpenLittleBrowser(
      profile, url,
      {.focus_omnibox = url.is_empty(),
       .bounds = little_browser->GetWindow()->GetRestoredBounds()});
  if (!reopened) {
    return;
  }
  SetChosenProfilePath(profile->GetPath());
  // Closed only once the new window is open, so that the browser doesn't quit
  // in between for having no windows.
  little_browser->GetWindow()->Close();
}

}  // namespace

BrowserWindowInterface* OpenLittleBrowser(Profile* profile,
                                          const GURL& url,
                                          const OpenParams& params) {
  CHECK(CanOpenLittleBrowserForProfile(profile));

  if (GetBrowserWindowCreationStatusForProfile(*profile) !=
      BrowserWindowInterface::CreationStatus::kOk) {
    return nullptr;
  }

  BrowserWindowCreateParams create_params(
      BrowserWindowInterface::Type::TYPE_LITTLE, profile,
      /*from_user_gesture=*/true);
  // Little Brave windows are never restored, and opening one must not restore
  // the previous session either.
  create_params.omit_from_session_restore = true;
  create_params.should_trigger_session_restore = false;
  create_params.initial_bounds =
      params.bounds.IsEmpty() ? GetInitialBounds(profile) : params.bounds;

  BrowserWindowInterface* browser =
      CreateBrowserWindow(std::move(create_params));
  if (!browser) {
    return nullptr;
  }

  NavigateParams nav_params(browser,
                            url.is_empty() ? GURL(url::kAboutBlankURL) : url,
                            ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  nav_params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  // The launcher shows the window itself, once it is collapsed.
  nav_params.window_action = params.launcher
                                 ? NavigateParams::WindowAction::kNoAction
                                 : NavigateParams::WindowAction::kShowWindow;
  if (params.is_external_launch) {
    // Treat links from other apps like other externally-triggered launches:
    // don't let them pass as a privileged, user-typed navigation.
    nav_params.initiator_origin = url::Origin();
  }
  Navigate(&nav_params);

  if (params.launcher) {
    if (LittleBraveLauncher* launcher = LittleBraveLauncher::From(browser)) {
      launcher->ShowCollapsed();
    } else {
      // No views UI (e.g. WebUI browser windows): show it like any other.
      browser->GetWindow()->Show();
      chrome::FocusLocationBar(browser);
    }
  } else if (params.focus_omnibox) {
    chrome::FocusLocationBar(browser);
  }

  return browser;
}

BrowserWindowInterface* PromoteToNormalWindow(
    BrowserWindowInterface* little_browser) {
  CHECK(IsLittleBrowser(little_browser));

  TabStripModel* source = little_browser->GetTabStripModel();
  if (source->empty()) {
    return nullptr;
  }

  Profile* profile = little_browser->GetProfile();
  BrowserWindowInterface* target = FindTargetNormalBrowser(profile);
  if (!target) {
    // Create the target before detaching the tab: closing the last window
    // could otherwise start shutting the browser down. This may be the first
    // normal window since a cold start that only opened Little Brave, in which
    // case the previous session is restored here.
    if (GetBrowserWindowCreationStatusForProfile(*profile) !=
        BrowserWindowInterface::CreationStatus::kOk) {
      return nullptr;
    }
    BrowserWindowCreateParams create_params(profile,
                                            /*from_user_gesture=*/true);
    create_params.should_trigger_session_restore = true;
    target = CreateBrowserWindow(std::move(create_params));
    if (!target) {
      return nullptr;
    }
  }

  // The WebContents moves as-is, so the page isn't reloaded. The tab itself is
  // recreated, since a tab can't move between window types
  // (https://crbug.com/334281979).
  std::unique_ptr<content::WebContents> contents =
      source->DetachWebContentsAtForInsertion(source->active_index());
  TabStripModel* target_tab_strip = target->GetTabStripModel();
  target_tab_strip->InsertWebContentsAt(
      target_tab_strip->count(), std::move(contents),
      AddTabTypes::ADD_ACTIVE | AddTabTypes::ADD_INHERIT_OPENER);

  target->GetWindow()->Show();
  target->GetWindow()->Activate();
  return target;
}

void ReopenInProfile(BrowserWindowInterface* little_browser,
                     const base::FilePath& profile_path) {
  CHECK(IsLittleBrowser(little_browser));

  if (little_browser->GetProfile()->GetPath() == profile_path) {
    SetChosenProfilePath(profile_path);
    return;
  }

  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager) {
    return;
  }

  GURL url;
  if (content::WebContents* contents =
          little_browser->GetTabStripModel()->GetActiveWebContents()) {
    url = contents->GetVisibleURL();
  }
  if (url.IsAboutBlank()) {
    url = GURL();
  }

  profile_manager->LoadProfileByPath(
      profile_path, /*incognito=*/false,
      base::BindOnce(&ReopenInLoadedProfile, little_browser->GetWeakPtr(),
                     url));
}

void NavigateInReplacedTab(NavigateParams* params) {
  BrowserWindowInterface* browser = params->browser;
  CHECK(IsLittleBrowser(browser));

  TabStripModel* tab_strip = browser->GetTabStripModel();
  tabs::TabInterface* replaced_tab = tab_strip->GetActiveTab();
  Profile* profile = browser->GetProfile();

  content::WebContents::CreateParams create_params(
      profile,
#if BUILDFLAG(ENABLE_CONTAINERS)
      tab_util::GetSiteInstanceForNewTab(profile, params->url,
                                         params->storage_partition_config)
#else
      tab_util::GetSiteInstanceForNewTab(profile, params->url)
#endif
  );
#if defined(USE_AURA)
  if (browser->GetWindow() && browser->GetWindow()->GetNativeWindow()) {
    create_params.context = browser->GetWindow()->GetNativeWindow();
  }
#endif

  // Adding the new tab before closing the current one keeps the window open.
  tab_strip->InsertWebContentsAt(tab_strip->count(),
                                 content::WebContents::Create(create_params),
                                 AddTabTypes::ADD_ACTIVE);
  params->disposition = ui::mojom::WindowOpenDisposition::kCurrentTab;
  params->source_contents = tab_strip->GetActiveWebContents();
  Navigate(params);

  if (replaced_tab) {
    const int index = tab_strip->GetIndexOfTab(replaced_tab);
    if (index != TabStripModel::kNoTab) {
      tab_strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
    }
  }
}

}  // namespace little_brave
