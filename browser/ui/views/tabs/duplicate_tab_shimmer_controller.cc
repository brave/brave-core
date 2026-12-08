/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/duplicate_tab_shimmer_controller.h"

#include <memory>
#include <utility>
#include <vector>

#include "base/containers/map_util.h"
#include "base/supports_user_data.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "url/gurl.h"

namespace {

// Marks the contents of every freshly opened tab a controller has seen. It
// moves along with the tab, so a tab moved in from another window isn't
// mistaken for a newly opened one, even if it's still on its first page. Other
// tabs never look freshly opened, so they don't need it.
constexpr char kSeenByDuplicateTabShimmerControllerKey[] =
    "SeenByDuplicateTabShimmerController";

bool WasSeenBefore(content::WebContents* contents) {
  return contents->GetUserData(kSeenByDuplicateTabShimmerControllerKey);
}

void MarkAsSeen(content::WebContents* contents) {
  contents->SetUserData(kSeenByDuplicateTabShimmerControllerKey,
                        std::make_unique<base::SupportsUserData::Data>());
}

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
  if (WasSeenBefore(contents)) {
    return false;
  }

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
// checked; such a tab is marked as seen.
GURL GetKnownPage(content::WebContents* contents) {
  if (IsFreshlyOpened(contents)) {
    MarkAsSeen(contents);
    return GURL();
  }
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  return entry ? entry->GetURL() : GURL();
}

}  // namespace

DuplicateTabShimmerController::DuplicateTabShimmerController(
    TabStripModel* model,
    ShimmerCallback callback)
    : callback_(std::move(callback)), tab_strip_model_(model) {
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
  // Not a tab this controller tracks, e.g. one without contents.
  GURL* last_committed_url = base::FindOrNull(last_pages_, tab->GetHandle());
  if (!last_committed_url) {
    return;
  }

  // Nothing has committed yet.
  content::WebContents* contents = tab->GetContents();
  if (!contents || contents->GetController().IsInitialBlankNavigation()) {
    return;
  }

  // Only a move to a different URL counts; reloads and restored tabs finishing
  // loading stay on the same URL. Nothing has committed while the URL is empty.
  const GURL& newly_committed_url = contents->GetLastCommittedURL();
  if (!newly_committed_url.is_valid() ||
      newly_committed_url == *last_committed_url) {
    return;
  }
  *last_committed_url = newly_committed_url;

  // about:blank is tracked, so that coming back from it to a page counts as a
  // move, but it never has duplicates worth highlighting.
  if (newly_committed_url.IsAboutBlank()) {
    return;
  }

  auto duplicates = GetDuplicatesOf(tab, newly_committed_url);
  if (!duplicates.empty()) {
    callback_.Run(tab, duplicates);
  }
}

std::vector<tabs::TabInterface*> DuplicateTabShimmerController::GetDuplicatesOf(
    tabs::TabInterface* tab,
    const GURL& url) const {
  // Compare the committed URLs, so a tab with a pending navigation isn't
  // matched for a page it hasn't loaded yet. The active tab is the one the user
  // is looking at, so it's never highlighted.
  bool has_duplicates = false;
  std::vector<tabs::TabInterface*> duplicates;
  for (tabs::TabInterface* other : *tab_strip_model_) {
    if (other == tab || !other->GetContents() ||
        other->GetContents()->GetLastCommittedURL() != url) {
      continue;
    }
    has_duplicates = true;
    if (!other->IsActivated()) {
      duplicates.push_back(other);
    }
  }

  // A tab opened in the background, e.g. from a middle-clicked link, is
  // highlighted too, so the user can see where it opened.
  if (has_duplicates && !tab->IsActivated()) {
    duplicates.push_back(tab);
  }
  return duplicates;
}
