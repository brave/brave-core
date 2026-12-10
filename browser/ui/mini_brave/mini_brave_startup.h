/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_STARTUP_H_
#define BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_STARTUP_H_

#include <vector>

#include "base/functional/callback_forward.h"
#include "build/build_config.h"

namespace base {
class CommandLine;
}  // namespace base

class GURL;
class Profile;

namespace mini_brave {

// Opens the URL of `command_line` in a Mini Brave window when the command
// line is a link handed over by another app: `--single-argument` from the
// Windows shell, or `--source-desktop-entry` from the Linux desktop entry. Not
// used on macOS, where links arrive through the app controller. Returns true
// if a Mini Brave window was opened, or is opening once the profile picked for
// Mini Brave loads, in which case the regular startup for `profile` must be
// skipped.
bool MaybeOpenCommandLineUrlInMiniBrave(Profile* profile,
                                        const base::CommandLine& command_line);

// Returns the URLs to open in Mini Brave if every one of `urls` should open
// there, or an empty list if Mini Brave shouldn't handle them.
std::vector<GURL> GetExternalUrlsForMiniBrave(const std::vector<GURL>& urls);

// Opens `urls` from another app in Mini Brave windows for the profile picked
// for Mini Brave, or else for `profile` (or its original profile if it is off
// the record), falling back to a regular window if that profile can't host
// Mini Brave.
void OpenExternalUrlsInMiniBrave(Profile* profile,
                                 const std::vector<GURL>& urls);

#if BUILDFLAG(IS_MAC)
// On macOS, links from other apps arrive after StartupBrowserCreator::Start()
// has created the regular startup window. To open only Mini Brave on a cold
// start, Start() hands `start` over here, to be run or dropped by
// FinishMacStartup(). Returns true if `start` was deferred.
bool MaybeDeferMacStartup(base::OnceClosure start);

// Called when the app finished launching. Runs the deferred regular startup,
// unless `opening_mini_brave` is true because links from other apps arrived
// during launch, in which case only Mini Brave windows open and the regular
// startup is kept for MaybeRunPendingMacStartup().
void FinishMacStartup(bool opening_mini_brave);

// Runs the regular startup skipped by a cold start that only opened Mini
// Brave, e.g. when the user clicks the Dock icon, so that the previous session
// is restored then. Returns false (and forgets the startup) if there is none or
// a normal window was opened since.
bool MaybeRunPendingMacStartup();
#endif  // BUILDFLAG(IS_MAC)

}  // namespace mini_brave

#endif  // BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_STARTUP_H_
