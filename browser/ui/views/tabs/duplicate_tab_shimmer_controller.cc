/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/duplicate_tab_shimmer_controller.h"

#include <utility>

#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "url/gurl.h"

namespace {

bool IsBlankURL(const GURL& url) {
  return !url.is_valid() || url.IsAboutBlank();
}

bool IsNewTabPageURL(const GURL& url) {
  return url.SchemeIs(content::kChromeUIScheme) &&
         url.host() == chrome::kChromeUINewTabHost;
}

// Whether |contents| belongs to a tab that was just opened, as opposed to one
// restored from a session, duplicated, or moved in from another window.
bool IsFreshlyOpened(content::WebContents* contents) {
  content::NavigationController& controller = contents->GetController();
  if (controller.IsInitialBlankNavigation()) {
    return true;
  }

  // The New Tab Page may already have committed by the time it's inserted.
  content::NavigationEntry* entry = controller.GetLastCommittedEntry();
  return controller.GetEntryCount() == 1 && entry && !entry->IsRestored() &&
         (IsBlankURL(entry->GetURL()) || IsNewTabPageURL(entry->GetURL()));
}

}  // namespace

DuplicateTabShimmerController::DuplicateTabShimmerController(
    TabStripModel* model,
    DuplicatesLookup duplicates_lookup,
    ShimmerCallback callback)
    : duplicates_lookup_(std::move(duplicates_lookup)),
      callback_(std::move(callback)) {
  model->AddObserver(this);
}

DuplicateTabShimmerController::~DuplicateTabShimmerController() = default;

void DuplicateTabShimmerController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  switch (change.type()) {
    case TabStripModelChange::kInserted:
      for (const auto& inserted : change.GetInsert()->contents) {
        if (inserted.contents && IsFreshlyOpened(inserted.contents)) {
          pending_tabs_.emplace(inserted.tab->GetHandle(), GURL());
          MaybeReportDuplicates(inserted.tab);
        }
      }
      break;
    case TabStripModelChange::kRemoved:
      for (const auto& removed : change.GetRemove()->contents) {
        pending_tabs_.erase(removed.tab->GetHandle());
      }
      break;
    case TabStripModelChange::kMoved:
    case TabStripModelChange::kReplaced:
    case TabStripModelChange::kSelectionOnly:
      break;
  }
}

void DuplicateTabShimmerController::OnTabChangedAt(tabs::TabInterface* tab,
                                                   TabChangeType change_type) {
  MaybeReportDuplicates(tab);
}

void DuplicateTabShimmerController::MaybeReportDuplicates(
    tabs::TabInterface* tab) {
  auto it = pending_tabs_.find(tab->GetHandle());
  if (it == pending_tabs_.end()) {
    return;
  }

  content::WebContents* contents = tab->GetContents();
  if (!contents || contents->GetController().IsInitialBlankNavigation()) {
    return;
  }

  const GURL url = contents->GetLastCommittedURL().GetWithoutRef();
  if (IsBlankURL(url) || url == it->second) {
    return;
  }

  // A New Tab Page is checked, but the tab stays watched so that the page the
  // user goes to from it is checked as well. Any other page is the last one
  // checked.
  if (IsNewTabPageURL(url)) {
    it->second = url;
  } else {
    pending_tabs_.erase(it);
  }

  auto duplicates = duplicates_lookup_.Run(tab);
  if (!duplicates.empty()) {
    callback_.Run(duplicates);
  }
}
