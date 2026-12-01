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

// The page |contents| is on, or will be on once a restored or duplicated tab
// finishes loading. Empty for a freshly opened tab, so its first page is
// checked.
GURL GetKnownPage(content::WebContents* contents) {
  if (IsFreshlyOpened(contents)) {
    return GURL();
  }
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  return entry ? entry->GetURL().GetWithoutRef() : GURL();
}

}  // namespace

DuplicateTabShimmerController::DuplicateTabShimmerController(
    TabStripModel* model,
    DuplicatesLookup duplicates_lookup,
    ShimmerCallback callback)
    : duplicates_lookup_(std::move(duplicates_lookup)),
      callback_(std::move(callback)) {
  for (tabs::TabInterface* tab : *model) {
    if (content::WebContents* contents = tab->GetContents()) {
      last_pages_.emplace(tab->GetHandle(), GetKnownPage(contents));
    }
  }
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
        if (!inserted.contents) {
          continue;
        }
        last_pages_.insert_or_assign(inserted.tab->GetHandle(),
                                     GetKnownPage(inserted.contents));
        MaybeReportDuplicates(inserted.tab);
      }
      break;
    case TabStripModelChange::kRemoved:
      for (const auto& removed : change.GetRemove()->contents) {
        last_pages_.erase(removed.tab->GetHandle());
      }
      break;
    case TabStripModelChange::kReplaced: {
      // e.g. a discarded tab being reloaded; it stays on the same page.
      const auto* replace = change.GetReplace();
      if (replace->tab && replace->new_contents) {
        last_pages_.insert_or_assign(replace->tab->GetHandle(),
                                     GetKnownPage(replace->new_contents));
      }
      break;
    }
    case TabStripModelChange::kMoved:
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
  auto it = last_pages_.find(tab->GetHandle());
  if (it == last_pages_.end()) {
    return;
  }

  content::WebContents* contents = tab->GetContents();
  if (!contents || contents->GetController().IsInitialBlankNavigation()) {
    return;
  }

  // Only a move to a different page counts; reloads, fragment changes and
  // restored tabs finishing loading stay on the same page.
  const GURL url = contents->GetLastCommittedURL().GetWithoutRef();
  if (IsBlankURL(url) || url == it->second) {
    return;
  }
  it->second = url;

  auto duplicates = duplicates_lookup_.Run(tab);
  if (!duplicates.empty()) {
    callback_.Run(duplicates);
  }
}
