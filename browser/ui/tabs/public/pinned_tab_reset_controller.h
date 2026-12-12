/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_TABS_PUBLIC_PINNED_TAB_RESET_CONTROLLER_H_
#define BRAVE_BROWSER_UI_TABS_PUBLIC_PINNED_TAB_RESET_CONTROLLER_H_

#include <map>
#include <string>

#include "base/memory/raw_ref.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

// Remembers the URL each pinned tab was pinned with and resets the tab to it,
// instead of closing the tab, when the user presses the close tab shortcut or
// double-clicks the tab. Right-click -> "Close tab" still closes it.
class PinnedTabResetController : public TabStripModelObserver {
 public:
  DECLARE_USER_DATA(PinnedTabResetController);

  explicit PinnedTabResetController(BrowserWindowInterface& browser);
  PinnedTabResetController(const PinnedTabResetController&) = delete;
  PinnedTabResetController& operator=(const PinnedTabResetController&) = delete;
  ~PinnedTabResetController() override;

  // Returns the instance owned by `browser`, or nullptr when the feature is
  // off or `browser` isn't a normal window.
  static PinnedTabResetController* From(BrowserWindowInterface* browser);

  // Resets the selected pinned tabs to their recorded pinned URLs, closes the
  // other selected tabs, and activates the most recently used unpinned tab (or
  // a new tab). A shared pinned tab's selected dummy contents are never closed,
  // even when the shared contents have no pinned URL to reset to. Returns
  // false, doing nothing, when there's nothing to reset, so that the caller
  // closes the tabs as usual. Used for the close tab shortcut.
  bool ResetToRecordedUrl();

  // Navigates `tab` to the URL it was pinned with, clearing its history. For a
  // shared pinned tab's dummy contents, resets the shared contents. Returns
  // false, doing nothing, when `tab` isn't pinned or has no pinned URL.
  bool ResetPinnedTab(tabs::TabInterface* tab);

  // Sets `url` as the pinned URL of `contents`, replacing any existing one, and
  // saves it to the session. Does nothing when `contents` isn't a pinned tab in
  // this window, is a web panel tab or a shared pinned tab's dummy contents, or
  // when `url` is invalid, empty, about:blank or javascript:. Used when a tab
  // is restored from a session or from the recently closed list.
  void RestorePinnedUrl(content::WebContents* contents, const GURL& url);

  // Adds kBravePinnedTabUrlKey to `extra_data` when the tab at `index`, a
  // valid index in this window's tab strip, has a pinned URL, and leaves
  // `extra_data` untouched otherwise. Used for recently closed tab entries,
  // read back by pinned_tab_reset::MaybeRestoreFromExtraData().
  void PopulateExtraData(int index,
                         std::map<std::string, std::string>& extra_data) const;

 private:
  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabPinnedStateChanged(tabs::TabHandle handle) override;

  const raw_ref<BrowserWindowInterface> browser_;

  ui::ScopedUnownedUserData<PinnedTabResetController> scoped_unowned_user_data_;
};

#endif  // BRAVE_BROWSER_UI_TABS_PUBLIC_PINNED_TAB_RESET_CONTROLLER_H_
