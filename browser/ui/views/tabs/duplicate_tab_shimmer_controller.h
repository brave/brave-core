/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_TABS_DUPLICATE_TAB_SHIMMER_CONTROLLER_H_
#define BRAVE_BROWSER_UI_VIEWS_TABS_DUPLICATE_TAB_SHIMMER_CONTROLLER_H_

#include <vector>

#include "base/containers/flat_map.h"
#include "base/functional/callback.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "url/gurl.h"

class TabStripModel;

// Watches newly opened tabs and, once one of them commits its first page,
// reports the already open tabs in the same window that duplicate it so they
// can be highlighted. A tab that opens on the New Tab Page is checked again
// when it navigates to another page.
class DuplicateTabShimmerController : public TabStripModelObserver {
 public:
  // Returns the other tabs that duplicate |tab|.
  using DuplicatesLookup =
      base::RepeatingCallback<std::vector<tabs::TabInterface*>(
          tabs::TabInterface* tab)>;
  using ShimmerCallback = base::RepeatingCallback<void(
      const std::vector<tabs::TabInterface*>& duplicates)>;

  DuplicateTabShimmerController(TabStripModel* model,
                                DuplicatesLookup duplicates_lookup,
                                ShimmerCallback callback);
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

  DuplicatesLookup duplicates_lookup_;
  ShimmerCallback callback_;

  // Newly opened tabs that are still watched, mapped to the last page checked
  // for duplicates (empty until one is checked).
  base::flat_map<tabs::TabHandle, GURL> pending_tabs_;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_TABS_DUPLICATE_TAB_SHIMMER_CONTROLLER_H_
