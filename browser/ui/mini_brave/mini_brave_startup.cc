/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/mini_brave/mini_brave_startup.h"

#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "brave/browser/ui/mini_brave/mini_brave_profile.h"
#include "brave/browser/ui/mini_brave/mini_brave_utils.h"
#include "brave/browser/ui/mini_brave/mini_brave_window.h"
#include "brave/components/constants/brave_switches.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/common/chrome_switches.h"
#include "content/public/common/content_switches.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/origin.h"

#if BUILDFLAG(IS_WIN)
#include "base/strings/utf_string_conversions.h"
#endif

namespace mini_brave {

namespace {

// Opens `url` from another app the regular way, in a tab of a normal window.
void OpenExternalUrlInNormalWindow(Profile* profile, const GURL& url) {
  NavigateParams params(profile, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.window_action = NavigateParams::WindowAction::kShowWindow;
  params.initiator_origin = url::Origin();
  Navigate(&params);
}

// Opens `urls` from another app in Mini Brave windows for `profile`, or in a
// normal window if `profile` can't host Mini Brave.
void OpenExternalUrlsInLoadedProfile(const std::vector<GURL>& urls,
                                     Profile* profile) {
  if (!profile) {
    return;
  }
  if (!CanOpenMiniBrowserForProfile(profile)) {
    for (const GURL& url : urls) {
      OpenExternalUrlInNormalWindow(profile, url);
    }
    return;
  }
  for (const GURL& url : urls) {
    if (!OpenMiniBrowser(profile, url, {.is_external_launch = true})) {
      OpenExternalUrlInNormalWindow(profile, url);
    }
  }
}

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
// Returns whether `command_line` launches Brave for a link handed over by
// another app. Other ways of passing URLs (e.g. typing them in a terminal) keep
// opening in a normal window.
bool IsLaunchForLinkFromAnotherApp(const base::CommandLine& command_line) {
#if BUILDFLAG(IS_WIN)
  // The Windows shell launches the default browser for a link with
  // `--single-argument <url>`.
  return command_line.HasSingleArgumentSwitch() ||
         command_line.HasSwitch(switches::kSourceSingleArgument);
#else
  // xdg-open launches the default browser through its desktop entry, which
  // adds `--source-desktop-entry`.
  return command_line.HasSwitch(switches::kSourceDesktopEntry);
#endif  // BUILDFLAG(IS_WIN)
}
#endif  // BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)

#if BUILDFLAG(IS_MAC)
base::OnceClosure& GetDeferredMacStartup() {
  static base::NoDestructor<base::OnceClosure> start;
  return *start;
}
#endif  // BUILDFLAG(IS_MAC)

}  // namespace

bool MaybeOpenCommandLineUrlInMiniBrave(Profile* profile,
                                        const base::CommandLine& command_line) {
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  if (!IsLaunchForLinkFromAnotherApp(command_line)) {
    return false;
  }
  if (!ShouldOpenExternalLinksInMiniBrave(g_browser_process->local_state()) ||
      !CanOpenMiniBrowserForProfile(profile)) {
    return false;
  }

  const base::CommandLine::StringVector args = command_line.GetArgs();
  if (args.size() != 1) {
    return false;
  }
#if BUILDFLAG(IS_WIN)
  const GURL url(base::WideToUTF8(args[0]));
#else
  const GURL url(args[0]);
#endif  // BUILDFLAG(IS_WIN)
  if (!IsUrlSupportedForExternalLink(url)) {
    return false;
  }

  // A profile picked from a Mini Brave window may still have to load. If it
  // can't, the link opens for `profile` instead.
  const base::FilePath chosen_profile_path = GetChosenProfilePath();
  if (!chosen_profile_path.empty() &&
      chosen_profile_path != profile->GetPath()) {
    OpenExternalUrlsInMiniBrave(profile, {url});
    return true;
  }
  return OpenMiniBrowser(profile, url, {.is_external_launch = true}) != nullptr;
#else
  // macOS links arrive through the app controller instead.
  return false;
#endif  // BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
}

std::vector<GURL> GetExternalUrlsForMiniBrave(const std::vector<GURL>& urls) {
  if (urls.empty() ||
      !ShouldOpenExternalLinksInMiniBrave(g_browser_process->local_state())) {
    return {};
  }
  for (const GURL& url : urls) {
    if (!IsUrlSupportedForExternalLink(url)) {
      return {};
    }
  }
  return urls;
}

void OpenExternalUrlsInMiniBrave(Profile* profile,
                                 const std::vector<GURL>& urls) {
  if (!profile) {
    return;
  }
  // Mini Brave never opens in Private or Tor windows.
  if (profile->IsOffTheRecord()) {
    profile = profile->GetOriginalProfile();
  }
  LoadProfileForMiniBrave(
      profile->GetPath(),
      base::BindOnce(&OpenExternalUrlsInLoadedProfile, urls));
}

#if BUILDFLAG(IS_MAC)
bool MaybeDeferMacStartup(base::OnceClosure start) {
  if (!ShouldOpenExternalLinksInMiniBrave(g_browser_process->local_state()) ||
      base::CommandLine::ForCurrentProcess()->HasSwitch(switches::kTestType)) {
    return false;
  }
  base::OnceClosure& deferred_start = GetDeferredMacStartup();
  if (deferred_start) {
    return false;
  }
  deferred_start = std::move(start);
  return true;
}

void FinishMacStartup(bool opening_mini_brave) {
  if (opening_mini_brave) {
    return;
  }
  if (base::OnceClosure start = std::move(GetDeferredMacStartup())) {
    std::move(start).Run();
  }
}

bool MaybeRunPendingMacStartup() {
  base::OnceClosure start = std::move(GetDeferredMacStartup());
  if (!start) {
    return false;
  }
  bool has_normal_window = false;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&has_normal_window](BrowserWindowInterface* browser) {
        has_normal_window =
            browser->GetType() == BrowserWindowInterface::Type::TYPE_NORMAL;
        return !has_normal_window;
      });
  if (has_normal_window) {
    return false;
  }
  std::move(start).Run();
  return true;
}
#endif  // BUILDFLAG(IS_MAC)

}  // namespace mini_brave
