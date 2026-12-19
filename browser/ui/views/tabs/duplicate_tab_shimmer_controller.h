/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_TABS_DUPLICATE_TAB_SHIMMER_CONTROLLER_H_
#define BRAVE_BROWSER_UI_VIEWS_TABS_DUPLICATE_TAB_SHIMMER_CONTROLLER_H_

#include <vector>

#include "base/containers/flat_map.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "url/gurl.h"

class TabStripModel;

// Watches the tabs in a tab strip and, whenever one of them commits a different
// URL (a new tab's first page, or navigating an existing tab), reports the
// other tabs in the same tab strip on the same URL so they can be highlighted,
// along with the tab itself if it's in the background. Tabs are matched on
// their committed URL.
// Reloads, and restored, duplicated or moved-in tabs finishing their load don't
// count.
class DuplicateTabShimmerController : public TabStripModelObserver {
 public:
  // Called with the tab that just moved to a page and the tabs to highlight:
  // the inactive tabs that duplicate it, plus itself if it's inactive.
  using ShimmerCallback = base::RepeatingCallback<void(
      tabs::TabInterface* source,
      const std::vector<tabs::TabInterface*>& duplicates)>;

  DuplicateTabShimmerController(TabStripModel* model, ShimmerCallback callback);
  DuplicateTabShimmerController(const DuplicateTabShimmerController&) = delete;
  DuplicateTabShimmerController& operator=(
      const DuplicateTabShimmerController&) = delete;
  ~DuplicateTabShimmerController() override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;

 private:
  void MaybeReportDuplicates(tabs::TabInterface* tab);

  // Returns the inactive tabs whose committed URL is |url|, the one |tab| just
  // committed, including |tab| itself if it's inactive and has a duplicate.
  std::vector<tabs::TabInterface*> GetDuplicatesOf(tabs::TabInterface* tab,
                                                   const GURL& url) const;

  ShimmerCallback callback_;

  // The URL each tab was last known to be on. Empty for a freshly opened tab
  // that hasn't committed a page yet.
  base::flat_map<tabs::TabHandle, GURL> last_pages_;

  raw_ptr<TabStripModel> tab_strip_model_;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_TABS_DUPLICATE_TAB_SHIMMER_CONTROLLER_H_
