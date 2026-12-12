/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/public/pinned_tab_reset_controller.h"

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "base/types/to_address.h"
#include "brave/browser/sessions/brave_session_keys.h"
#include "brave/browser/ui/tabs/public/pinned_tab_reset_utils.h"
#include "brave/browser/ui/tabs/public/web_panel_marker.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"

namespace {

// Returns the index of the most recently used unpinned tab that isn't
// selected, or nullopt.
std::optional<int> FindMostRecentUnpinnedTab(TabStripModel* model) {
  std::optional<int> result;
  base::TimeTicks result_time;
  for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
    if (model->IsTabSelected(i)) {
      continue;
    }
    const base::TimeTicks time =
        model->GetWebContentsAt(i)->GetLastActiveTimeTicks();
    if (!result || time > result_time) {
      result = i;
      result_time = time;
    }
  }
  return result;
}

void ResetToPinnedUrl(content::WebContents* contents) {
  const std::optional<GURL> pinned_url =
      pinned_tab_reset::GetPinnedUrl(contents);
  if (!pinned_url) {
    return;
  }

  content::NavigationController& controller = contents->GetController();
  const content::NavigationEntry* entry = controller.GetLastCommittedEntry();
  if (entry && entry->GetURL() == *pinned_url &&
      !controller.GetPendingEntry()) {
    controller.PruneAllButLastCommitted();
    return;
  }

  content::NavigationController::LoadURLParams params(*pinned_url);
  params.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
  params.should_clear_history_list = true;
  controller.LoadURLWithParams(params);
}

}  // namespace

DEFINE_USER_DATA(PinnedTabResetController);

PinnedTabResetController::PinnedTabResetController(
    BrowserWindowInterface& browser)
    : browser_(browser),
      scoped_unowned_user_data_(browser.GetUnownedUserDataHost(), *this) {
  browser.GetTabStripModel()->AddObserver(this);
}

PinnedTabResetController::~PinnedTabResetController() = default;

// static
PinnedTabResetController* PinnedTabResetController::From(
    BrowserWindowInterface* browser) {
  return browser ? Get(browser->GetUnownedUserDataHost()) : nullptr;
}

bool PinnedTabResetController::ResetToRecordedUrl() {
  TabStripModel* model = browser_->GetTabStripModel();

  // Like chrome::CloseTab(), a selection of just one split only acts on the
  // active half.
  std::vector<tabs::TabInterface*> selected_tabs;
  tabs::TabInterface* active_tab = model->GetActiveTab();
  if (active_tab && active_tab->IsSplit() &&
      model->selection_model().size() == 2) {
    selected_tabs.push_back(active_tab);
  } else {
    for (const int index :
         model->selection_model().GetListSelectionModel().selected_indices()) {
      selected_tabs.push_back(model->GetTabAtIndex(index));
    }
  }

  // Pinned tabs without a pinned URL, e.g. not loaded yet, close as usual. A
  // shared pinned tab's dummy contents reset the shared contents instead.
  std::vector<content::WebContents*> contents_to_reset;
  std::vector<tabs::TabHandle> tabs_to_close;
  bool keeps_dummy_contents = false;
  for (tabs::TabInterface* tab : selected_tabs) {
    content::WebContents* contents = tab->GetContents();
    // The sidebar web panel's tab can be neither reset nor closed here.
    if (WebPanelMarker::FromWebContents(contents)) {
      return false;
    }
    if (tab->IsPinned()) {
      if (content::WebContents* to_reset =
              pinned_tab_reset::GetContentsWithPinnedUrl(contents)) {
        contents_to_reset.push_back(to_reset);
        continue;
      }
      // Closing dummy contents would close the shared tab in every window, so
      // they're kept even when there's nothing to reset.
      if (pinned_tab_reset::IsDummyContentsOfSharedContents(contents)) {
        keeps_dummy_contents = true;
        continue;
      }
    }
    tabs_to_close.push_back(tab->GetHandle());
  }
  if (contents_to_reset.empty() && !keeps_dummy_contents) {
    return false;
  }

  // Leave the pinned tabs first, as closing the others would otherwise pick
  // the neighbouring tab, which may be pinned.
  if (const std::optional<int> target = FindMostRecentUnpinnedTab(model)) {
    model->ActivateTabAt(*target,
                         TabStripUserGestureDetails(
                             TabStripUserGestureDetails::GestureType::kOther));
  } else {
    chrome::AddTabAt(base::to_address(browser_),
                     chrome::GetNewTabURL(base::to_address(browser_)),
                     /*index=*/-1, /*foreground=*/true,
                     /*group=*/std::nullopt,
                     /*pinned=*/false);
  }

  for (content::WebContents* contents : contents_to_reset) {
    ResetToPinnedUrl(contents);
  }
  // Closes the rest the way TabStripModel::CloseSelectedTabs() does, which
  // also confirms deleting the tab groups this empties.
  if (!tabs_to_close.empty()) {
    model->ExecuteCloseTabsCommand(
        base::BindRepeating(
            [](const std::vector<tabs::TabHandle>& tabs) { return tabs; },
            std::move(tabs_to_close)),
        /*delete_groups=*/true);
  }
  return true;
}

bool PinnedTabResetController::ResetPinnedTab(tabs::TabInterface* tab) {
  if (!tab->IsPinned() || !tab->GetContents()) {
    return false;
  }
  content::WebContents* contents =
      pinned_tab_reset::GetContentsWithPinnedUrl(tab->GetContents());
  if (!contents) {
    return false;
  }
  ResetToPinnedUrl(contents);
  return true;
}

void PinnedTabResetController::RestorePinnedUrl(content::WebContents* contents,
                                                const GURL& url) {
  TabStripModel* model = browser_->GetTabStripModel();
  const int index = model->GetIndexOfWebContents(contents);
  if (index == TabStripModel::kNoTab || !model->IsTabPinned(index) ||
      !pinned_tab_reset::IsRecordableUrl(url) ||
      pinned_tab_reset::IsExcluded(contents)) {
    return;
  }
  pinned_tab_reset::SetPinnedUrl(contents, url);
}

void PinnedTabResetController::PopulateExtraData(
    int index,
    std::map<std::string, std::string>& extra_data) const {
  if (const auto url = pinned_tab_reset::GetPinnedUrl(
          browser_->GetTabStripModel()->GetWebContentsAt(index))) {
    extra_data[kBravePinnedTabUrlKey] = url->spec();
  }
}

void PinnedTabResetController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (change.type() == TabStripModelChange::kInserted) {
    for (const auto& inserted : change.GetInsert()->contents) {
      // Tabs moved from another window already carry their URL.
      if (inserted.tab->IsPinned() &&
          !pinned_tab_reset::HasRecordedPinnedUrl(inserted.contents)) {
        pinned_tab_reset::RecordPinnedUrl(inserted.contents);
      }
    }
  } else if (change.type() == TabStripModelChange::kReplaced) {
    // E.g. a discarded tab gets new contents.
    const auto* replace = change.GetReplace();
    // Unpinning a shared pinned tab's dummy contents replaces them with the
    // shared contents, which must forget their pinned URL.
    if (!replace->tab->IsPinned()) {
      pinned_tab_reset::ClearPinnedUrl(replace->new_contents);
      return;
    }
    // Never overwrites the URL the new contents already has: shared pinned
    // tabs swap the shared contents with dummy contents this way.
    if (pinned_tab_reset::HasRecordedPinnedUrl(replace->new_contents)) {
      return;
    }
    if (const auto url =
            pinned_tab_reset::GetPinnedUrl(replace->old_contents)) {
      pinned_tab_reset::SetPinnedUrl(replace->new_contents, *url);
    } else if (pinned_tab_reset::HasRecordedPinnedUrl(replace->old_contents)) {
      // The old contents was still waiting for its first commit, so the new
      // contents waits instead: reloading it commits the URL the tab was
      // pinned with.
      pinned_tab_reset::RecordPinnedUrl(replace->new_contents);
    }
  }
}

void PinnedTabResetController::OnTabPinnedStateChanged(tabs::TabHandle handle) {
  tabs::TabInterface* tab = handle.Get();
  if (!tab) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return;
  }
  if (tab->IsPinned()) {
    pinned_tab_reset::RecordPinnedUrl(contents);
  } else {
    pinned_tab_reset::ClearPinnedUrl(contents);
  }
}
