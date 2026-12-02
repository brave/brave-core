/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_WINDOW_H_
#define BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_WINDOW_H_

#include "ui/gfx/geometry/rect.h"

class BrowserWindowInterface;
class GURL;
class Profile;
struct NavigateParams;

namespace base {
class FilePath;
}  // namespace base

namespace little_brave {

struct OpenParams {
  // True when the URL comes from outside the browser (another app), in which
  // case the navigation gets an opaque initiator origin, like other
  // externally-triggered startup navigations.
  bool is_external_launch = false;

  // Focuses the omnibox after the window is shown.
  bool focus_omnibox = false;

  // Opens the window collapsed to just its omnibox, like a launcher, until
  // the user navigates (see LittleBraveLauncher). Used by the global hotkey.
  bool launcher = false;

  // The window's bounds. Empty uses the saved Little Brave window placement.
  gfx::Rect bounds;
};

// Opens `url` in a new Little Brave window for `profile` and shows it. An empty
// `url` opens a blank page. Returns nullptr if no window could be created.
// `profile` must be a regular profile.
BrowserWindowInterface* OpenLittleBrowser(Profile* profile,
                                          const GURL& url,
                                          const OpenParams& params);

// Moves the tab of the Little Brave window `little_browser` into the last
// active normal window of the same profile (creating one if needed), without
// reloading it. The Little Brave window closes once its tab has moved.
// Returns the window the tab was moved to, or nullptr if nothing was moved.
BrowserWindowInterface* PromoteToNormalWindow(
    BrowserWindowInterface* little_browser);

// Reopens the page of the Little Brave window `little_browser` in a new Little
// Brave window for the profile at `profile_path`, in the same place, and closes
// `little_browser`. The page is loaded again, since pages can't move between
// profiles. That profile is also used for Little Brave windows from now on.
void ReopenInProfile(BrowserWindowInterface* little_browser,
                     const base::FilePath& profile_path);

// Navigates the Little Brave window `params->browser` to `params->url` in a new
// tab that replaces its current one, so that the page can load in another
// storage partition: `params->storage_partition_config` (e.g. a container), or
// the profile's default one if unset. A navigation in the current tab can't
// change its storage partition, and Little Brave windows only hold one tab.
void NavigateInReplacedTab(NavigateParams* params);

}  // namespace little_brave

#endif  // BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_WINDOW_H_
