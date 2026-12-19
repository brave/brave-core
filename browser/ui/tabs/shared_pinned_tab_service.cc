/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/shared_pinned_tab_service.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/functional/callback_forward.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/notreached.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/web_panel_marker.h"
#include "brave/browser/ui/tabs/shared_pinned_tab_dummy_view.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

#define LOCK_REENTRANCE(tab_strip_model)                                  \
  DCHECK(!change_source_model_) << "Already locked";                      \
  base::AutoReset<raw_ptr<TabStripModel>> resetter(&change_source_model_, \
                                                   raw_ptr(tab_strip_model))

namespace {

////////////////////////////////////////////////////////////////////////////////
// DummyContentsData is a WebContentsUserData attached to a dummy web contents
// we create for inactive pinned tabs.
//
class DummyContentsData
    : public content::WebContentsUserData<DummyContentsData> {
 public:
  DummyContentsData(const DummyContentsData&) = delete;
  DummyContentsData& operator=(const DummyContentsData&) = delete;
  ~DummyContentsData() override;

  static void RemoveFromWebContents(content::WebContents* contents);

  void SynchronizeURL();

  content::WebContents* shared_contents() const { return shared_contents_; }

  void stop_propagation() { stop_propagation_ = true; }
  bool propagation_stopped() const { return stop_propagation_; }

  void ShowDummyView();

 private:
  friend WebContentsUserData;
  WEB_CONTENTS_USER_DATA_KEY_DECL();

  DummyContentsData(content::WebContents* dummy_contents,
                    content::WebContents* shared_contents);

  raw_ptr<content::WebContents> dummy_contents_ = nullptr;
  raw_ptr<content::WebContents> shared_contents_ = nullptr;

  bool stop_propagation_ = false;
};

////////////////////////////////////////////////////////////////////////////////
// SharedContentsData is a WebContentsUserData attached to pinned tab's web
// contents that could be movable between multiple windows.
//
class SharedContentsData
    : public content::WebContentsUserData<SharedContentsData>,
      public content::WebContentsObserver {
 public:
  SharedContentsData(const SharedContentsData&) = delete;
  SharedContentsData& operator=(const SharedContentsData&) = delete;
  ~SharedContentsData() override {
    while (!dummy_contentses_.empty()) {
      content::WebContents* dummy_contents = *dummy_contentses_.begin();
      dummy_contentses_.erase(dummy_contents);
      DummyContentsData::RemoveFromWebContents(dummy_contents);
    }
  }

  static void RemoveFromWebContents(content::WebContents* contents) {
    DCHECK(contents);
    if (FromWebContents(contents)) {
      contents->SetUserData(UserDataKey(), {});
    }
  }

  void AddDummyContents(content::WebContents* contents) {
    dummy_contentses_.insert(contents);
  }

  void RemoveDummyContents(content::WebContents* contents) {
    dummy_contentses_.erase(contents);
  }

 private:
  friend WebContentsUserData;
  WEB_CONTENTS_USER_DATA_KEY_DECL();

  explicit SharedContentsData(content::WebContents* contents)
      : WebContentsUserData(*contents) {
    Observe(contents);
  }

  // In order to detect in-document navigation, which causes url to be changed,
  // use DidFinishNavigation instead of PrimaryPageChanged.
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override {
    if (!navigation_handle->IsInMainFrame() ||
        !navigation_handle->HasCommitted()) {
      return;
    }

    for (content::WebContents* dummy_contents : dummy_contentses_) {
      auto* dummy_contents_data =
          DummyContentsData::FromWebContents(dummy_contents);
      DCHECK(dummy_contents_data);

      dummy_contents_data->SynchronizeURL();

      BrowserWindow* browser_window =
          BrowserWindow::FindBrowserWindowWithWebContents(dummy_contents);
      DCHECK(browser_window);

      // Passing nullptr so that omnibox resets the URL based on the active web
      // contents.
      browser_window->UpdateToolbar(nullptr);
    }
  }

  base::RepeatingCallback<void(content::WebContents*)> on_primary_page_changed_;

  base::flat_set<raw_ptr<content::WebContents>> dummy_contentses_;
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(SharedContentsData);

DummyContentsData::~DummyContentsData() {
  // |shared_contents_data| could be null when the tab is unpinned.
  if (auto* shared_contents_data =
          SharedContentsData::FromWebContents(shared_contents_)) {
    shared_contents_data->RemoveDummyContents(dummy_contents_);
  }
}

// static
void DummyContentsData::RemoveFromWebContents(content::WebContents* contents) {
  DCHECK(contents);
  if (FromWebContents(contents)) {
    contents->SetUserData(UserDataKey(), {});
  }
}

DummyContentsData::DummyContentsData(content::WebContents* dummy_contents,
                                     content::WebContents* shared_contents)
    : WebContentsUserData(*dummy_contents),
      dummy_contents_(dummy_contents),
      shared_contents_(shared_contents) {
  auto* shared_contents_data =
      SharedContentsData::FromWebContents(shared_contents_);
  DCHECK(shared_contents_data);
  shared_contents_data->AddDummyContents(dummy_contents);

  SynchronizeURL();
}

void DummyContentsData::SynchronizeURL() {
  const auto visible_url = shared_contents_->GetVisibleURL();
  dummy_contents_->GetController().GetVisibleEntry()->SetVirtualURL(
      visible_url);
}

void DummyContentsData::ShowDummyView() {
  SharedPinnedTabDummyView::CreateAndInstall(shared_contents_, dummy_contents_);
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(DummyContentsData);

}  // namespace

SharedPinnedTabService::SharedPinnedTabService(Profile* profile)
    : profile_(profile) {
  DCHECK(base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs));
  profile_observation_.Observe(profile_);

  shared_pinned_tab_enabled_.Init(
      brave_tabs::kSharedPinnedTab, profile_->GetPrefs(),
      base::BindRepeating(&SharedPinnedTabService::OnSharedPinnedTabPrefChanged,
                          weak_ptr_factory_.GetWeakPtr()));

  if (*shared_pinned_tab_enabled_) {
    browser_collection_observation_.Observe(
        GlobalBrowserCollection::GetInstance());
  }
}

SharedPinnedTabService::~SharedPinnedTabService() = default;

bool SharedPinnedTabService::IsSharedContents(
    content::WebContents* contents) const {
  return !!SharedContentsData::FromWebContents(contents);
}

bool SharedPinnedTabService::IsDummyContents(
    content::WebContents* contents) const {
  return !!DummyContentsData::FromWebContents(contents);
}

// static
content::WebContents* SharedPinnedTabService::GetSharedContentsForDummyContents(
    const content::WebContents* contents) {
  const auto* data = DummyContentsData::FromWebContents(contents);
  return data ? data->shared_contents() : nullptr;
}

const tabs::TabData* SharedPinnedTabService::GetTabDataForDummyContents(
    int raw_index,
    content::WebContents* maybe_dummy_contents) {
  auto* dummy_contents_data =
      DummyContentsData::FromWebContents(maybe_dummy_contents);
  DCHECK(dummy_contents_data);

  for (auto& pinned_tab_data : pinned_tab_data_) {
    if (pinned_tab_data.shared_contents ==
        dummy_contents_data->shared_contents()) {
      return &pinned_tab_data.renderer_data;
    }
  }

  NOTREACHED();
}

void SharedPinnedTabService::Shutdown() {
  DCHECK(cached_shared_contentses_from_closing_browser_.empty())
      << " There're dangled web contentses";

  profile_ = nullptr;
  browsers_.clear();
  last_active_browser_ = nullptr;
  closing_browsers_.clear();
  pinned_tab_data_.clear();
  pending_unpin_models_.clear();
  change_source_model_ = nullptr;
  tab_attention_subscriptions_.clear();
  profile_observation_.Reset();
  browser_collection_observation_.Reset();
}

void SharedPinnedTabService::OnBrowserCreated(BrowserWindowInterface* browser) {
  DVLOG(1) << "Browser added: " << browser->GetType();
  if (profile_ != browser->GetProfile()) {
    return;
  }

  if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return;
  }

  DVLOG(2) << __FUNCTION__ << " " << browser->GetTabStripModel()->count();

  auto* tab_strip_model = browser->GetTabStripModel();
  tab_strip_model->AddObserver(this);
  for (int i = 0; i < tab_strip_model->count(); ++i) {
    ObserveTabAttention(tab_strip_model->GetTabAtIndex(i));
  }
  browsers_.insert(browser);
}

void SharedPinnedTabService::OnBrowserActivated(
    BrowserWindowInterface* browser) {
  if (change_source_model_) {
    // This could happen when a shared web contents is attached to the closing
    // browser. We attach the shared web contents to the closing browser so that
    // it can be restore on the next startup.
    return;
  }

  if (!browsers_.contains(browser)) {
    // Browser could be different profile or not a type we're
    // looking for. Let |OnBrowserCreated| decide which to look for.
    DCHECK(browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
           profile_ != browser->GetProfile() ||
           closing_browsers_.contains(browser))
        << "We expect a Browser to be created before set active";
    return;
  }

  auto* model = browser->GetTabStripModel();
  DVLOG(2) << __FUNCTION__ << " " << model->count();
  if (model->empty()) {
    // A window can be activated before its first tab is added. It's
    // synchronized the next time it's activated with tabs.
    return;
  }

  if (SessionRestore::IsRestoring(profile_)) {
    // Session restore shows a window, which can activate it right away, before
    // it has added the rest of the window's tabs. It inserts those at indices
    // that only count its own tabs, so adding dummy tabs now would misplace
    // them, e.g. away from their split. Synchronize once restore is done.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            &SharedPinnedTabService::SynchronizeBrowserActivatedDuringRestore,
            weak_ptr_factory_.GetWeakPtr(), browser->GetWeakPtr()));
    return;
  }

  SynchronizeActivatedBrowser(browser);
}

void SharedPinnedTabService::SynchronizeBrowserActivatedDuringRestore(
    base::WeakPtr<BrowserWindowInterface> browser) {
  if (change_source_model_ || !browser || !browsers_.contains(browser.get()) ||
      closing_browsers_.contains(browser.get()) ||
      browser->IsDeleteScheduled() || browser->GetTabStripModel()->empty()) {
    return;
  }

  SynchronizeActivatedBrowser(browser.get());
}

void SharedPinnedTabService::SynchronizeActivatedBrowser(
    BrowserWindowInterface* browser) {
  SynchronizeNewBrowser(browser);

  if (last_active_browser_ != browser) {
    last_active_browser_ = browser;
    SynchronizeDisplayedPinnedTabs(last_active_browser_->GetTabStripModel());
  }
}

bool SharedPinnedTabService::BrowserClosing(TabStripModel* tab_strip_model) {
  DVLOG(2) << __FUNCTION__;
  BrowserWindowInterface* browser =
      tab_strip_model->delegate()->GetBrowserWindowInterface();
  if (!browsers_.contains(browser)) {
    // In case this is called multiple times for the same browser
    return false;
  }

  browsers_.erase(browser);
  closing_browsers_.insert(browser);
  if (last_active_browser_ == browser) {
    last_active_browser_ = nullptr;
  }

  if (browsers_.empty()) {
    if (cached_shared_contentses_from_closing_browser_.size()) {
      // This was the last browser and there's a dangling contentses. We should
      // attach them to this |browser| so that they could be cleaned up.
      for (auto i = 0u; i < pinned_tab_data_.size(); i++) {
        if (!pinned_tab_data_.at(i).contents_owner_model ||
            pinned_tab_data_.at(i).contents_owner_model !=
                browser->GetTabStripModel()) {
          MoveSharedWebContentsToBrowser(browser, i,
                                         /* is_last_closing_browser */ true);
        }
      }
    }
    return false;
  } else {
    CHECK(!profile_will_be_destroyed_);

    // OnWindowClosing() is only called again if detaching the shared contents
    // below empties the tab strip, not if it was already empty, e.g. because
    // all of its tabs were moved to another window.
    const bool was_empty = tab_strip_model->empty();

    // Try caching shared contents from the closing browser.
    for (int i = tab_strip_model->IndexOfFirstNonPinnedTab() - 1; i >= 0; --i) {
      auto* web_contents = tab_strip_model->GetWebContentsAt(i);
      if (!web_contents || !SharedContentsData::FromWebContents(web_contents)) {
        continue;
      }

      cached_shared_contentses_from_closing_browser_.insert(
          tab_strip_model->DetachWebContentsAtForInsertion(i));
    }

    for (auto& pinned_tab_data : pinned_tab_data_) {
      if (pinned_tab_data.contents_owner_model == tab_strip_model) {
        pinned_tab_data.contents_owner_model = nullptr;
      }
    }
    return !was_empty && tab_strip_model->empty();
  }
}

void SharedPinnedTabService::OnBrowserClosed(BrowserWindowInterface* browser) {
  DVLOG(2) << __FUNCTION__;
  closing_browsers_.erase(browser);

  // On Mac, even after the last browser is closed, the app could be still alive
  // on background. We should clean up the data in this case.
  if (last_active_browser_ == browser) {
    last_active_browser_ = nullptr;
  }

  if (browsers_.empty()) {
    pinned_tab_data_.clear();
  }
}

void SharedPinnedTabService::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // This must run for our own synchronization too, as it moves shared tabs.
  if (change.type() == TabStripModelChange::Type::kInserted) {
    for (const auto& inserted : change.GetInsert()->contents) {
      ObserveTabAttention(inserted.tab);
    }
  } else if (change.type() == TabStripModelChange::Type::kRemoved) {
    for (const auto& removed : change.GetRemove()->contents) {
      tab_attention_subscriptions_.erase(removed.tab);
    }
  }

  if (change_source_model_) {
    return;
  }

  if (change.type() == TabStripModelChange::Type::kInserted) {
    OnTabAdded(tab_strip_model, change.GetInsert());
  } else if (change.type() == TabStripModelChange::Type::kRemoved) {
    OnTabRemoved(tab_strip_model, change.GetRemove());
  } else if (change.type() == TabStripModelChange::Type::kMoved) {
    OnTabMoved(tab_strip_model, change.GetMove());
  }
  // TODO(sko) Replace should be handled.

  if (selection.active_tab_changed()) {
    SynchronizeDisplayedPinnedTabs(tab_strip_model);
  }
}

void SharedPinnedTabService::OnTabPinnedStateChanged(tabs::TabHandle handle) {
  if (change_source_model_) {
    return;
  }

  tabs::TabInterface* tab = handle.Get();
  CHECK(tab);
  if (WebPanelMarker::FromWebContents(tab->GetContents())) {
    return;
  }

  auto* tab_strip_model = tab->GetBrowserWindowInterface()->GetTabStripModel();
  const int raw_index = tab_strip_model->GetIndexOfTab(tab);
  DVLOG(2) << __FUNCTION__ << " raw_index: " << raw_index << " pinned? "
           << tab_strip_model->IsTabPinned(raw_index);
  auto* contents = tab->GetContents();
  if (tab_strip_model->IsTabPinned(raw_index)) {
    LOCK_REENTRANCE(tab_strip_model);
    SharedContentsData::CreateForWebContents(contents);
    auto tab_renderer_data = tabs::TabData::FromTabInterface(
        tab_strip_model->GetTabAtIndex(raw_index));
    const int canonical_index = ToCanonicalIndex(tab_strip_model, raw_index);
    DCHECK_LE(canonical_index, static_cast<int>(pinned_tab_data_.size()));
    pinned_tab_data_.insert(pinned_tab_data_.begin() + canonical_index,
                            {.renderer_data = tab_renderer_data,
                             .shared_contents = contents,
                             .contents_owner_model = tab_strip_model});
    SynchronizeNewPinnedTab(canonical_index);
  } else {
    pending_unpin_models_.push_back(tab_strip_model);
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&SharedPinnedTabService::OnTabUnpinned,
                       weak_ptr_factory_.GetWeakPtr(), tab_strip_model,
                       contents->GetWeakPtr(), raw_index));
  }
}

void SharedPinnedTabService::OnTabChangedAt(tabs::TabInterface* tab,
                                            TabChangeType change_type) {
  if (change_source_model_) {
    return;
  }

  if (DummyContentsData::FromWebContents(tab->GetContents())) {
    // We don't need to propagate changes from dummy contentses.
    return;
  }

  auto iter = std::ranges::find(pinned_tab_data_, tab->GetContents(),
                                &PinnedTabData::shared_contents);
  if (iter == pinned_tab_data_.end()) {
    return;
  }

  const int raw_index = iter->contents_owner_model->GetIndexOfTab(tab);
  // Tree-tab moves can notify while the tab is temporarily detached.
  if (!iter->contents_owner_model->ContainsIndex(raw_index)) {
    return;
  }

  LOCK_REENTRANCE(iter->contents_owner_model);

  iter->renderer_data = tabs::TabData::FromTabInterface(
      iter->contents_owner_model->GetTabAtIndex(raw_index));
  content::WebContents* shared_contents = iter->shared_contents;
  for (BrowserWindowInterface* browser : browsers_) {
    auto* tab_strip_model = browser->GetTabStripModel();
    if (tab_strip_model == change_source_model_) {
      continue;
    }

    // A window may not have this tab yet, e.g. while tabs are moved into it.
    const std::optional<int> dummy_index =
        FindPinnedTabIndexFor(tab_strip_model, shared_contents);
    if (!dummy_index) {
      continue;
    }

    tab_strip_model->UpdateWebContentsState(
        tab_strip_model->GetWebContentsAt(*dummy_index), change_type);
  }
}

void SharedPinnedTabService::ObserveTabAttention(tabs::TabInterface* tab) {
  // |tab| owns the TabUIHelper, so it outlives the callback.
  tab_attention_subscriptions_[tab] =
      TabUIHelper::From(tab)->AddTabUIChangeCallback(base::BindRepeating(
          &SharedPinnedTabService::OnTabChangedAt, base::Unretained(this),
          base::Unretained(tab), TabChangeType::kAll));
}

void SharedPinnedTabService::OnTabBlockedStateChanged(tabs::TabHandle handle) {
  tabs::TabInterface* tab = handle.Get();
  CHECK(tab);
  // Blocked state used to be reported as a kind of tab change, so dummy tabs
  // would pick it up. Propagate it the same way.
  OnTabChangedAt(tab, TabChangeType::kAll);
}

void SharedPinnedTabService::OnTabAudioChanged(tabs::TabInterface* tab) {
  // Like blocked state, audio used to be reported as a kind of tab change.
  OnTabChangedAt(tab, TabChangeType::kAll);
}

void SharedPinnedTabService::OnSplitTabChanged(const SplitTabChange& change) {
  if (change.type != SplitTabChange::Type::kAdded &&
      change.type != SplitTabChange::Type::kContentsChanged) {
    return;
  }

  // Forming a split keeps the pivot active, so no selection change is reported
  // for the sibling that just came on screen beside it.
  SynchronizeDisplayedPinnedTabs(change.model);
}

void SharedPinnedTabService::OnTabStripModelDestroyed(
    TabStripModel* tab_strip_model) {
  // The posted OnTabUnpinned() may never see this model, so don't keep a
  // dangling pointer to it.
  std::erase(pending_unpin_models_, tab_strip_model);
  // The model is destroyed with its tabs, without reporting their removal.
  for (int i = 0; i < tab_strip_model->count(); ++i) {
    tab_attention_subscriptions_.erase(tab_strip_model->GetTabAtIndex(i));
  }
}

void SharedPinnedTabService::OnProfileWillBeDestroyed(Profile* profile) {
  profile_will_be_destroyed_ = true;
}

void SharedPinnedTabService::OnTabAdded(
    TabStripModel* tab_strip_model,
    const TabStripModelChange::Insert* insert) {
  DVLOG(2) << __FUNCTION__;
  LOCK_REENTRANCE(tab_strip_model);
  DCHECK(insert);

  for (const auto& contents_with_index : insert->contents) {
    auto current_index =
        tab_strip_model->GetIndexOfWebContents(contents_with_index.contents);
    if (!tab_strip_model->IsTabPinned(current_index)) {
      continue;
    }

    if (WebPanelMarker::FromWebContents(contents_with_index.contents)) {
      continue;
    }

    const int canonical_index =
        ToCanonicalIndex(tab_strip_model, current_index);

    auto tab_renderer_data = tabs::TabData::FromTabInterface(
        tab_strip_model->GetTabAtIndex(current_index));
    if (static_cast<int>(pinned_tab_data_.size()) > canonical_index &&
        pinned_tab_data_.at(canonical_index).renderer_data.last_committed_url ==
            tab_renderer_data.last_committed_url) {
      // A tab with the shared pinned tab's URL at its position stands in for
      // it, e.g. on session restore. Not if the window already has one, e.g.
      // when the new tab is a duplicate of the tab next to it.
      content::WebContents* shared_contents =
          pinned_tab_data_.at(canonical_index).shared_contents;
      const std::optional<int> tracked_index =
          FindPinnedTabIndexFor(tab_strip_model, shared_contents);
      if (!tracked_index || *tracked_index == current_index) {
        DummyContentsData::CreateForWebContents(
            /* dummy_contents= */ contents_with_index.contents,
            /* shared_contents= */ shared_contents);
        continue;
      }
    }

    SharedContentsData::CreateForWebContents(contents_with_index.contents);
    DCHECK_LE(canonical_index, static_cast<int>(pinned_tab_data_.size()));
    pinned_tab_data_.insert(
        pinned_tab_data_.begin() + canonical_index,
        {.renderer_data = tab_renderer_data,
         .shared_contents = contents_with_index.contents.get(),
         .contents_owner_model = tab_strip_model});

    SynchronizeNewPinnedTab(canonical_index);
  }
}

void SharedPinnedTabService::OnTabMoved(TabStripModel* tab_strip_model,
                                        const TabStripModelChange::Move* move) {
  auto* moved_tab = tab_strip_model->GetTabAtIndex(move->to_index);
  if (!tab_strip_model->IsTabPinned(move->to_index) ||
      WebPanelMarker::FromWebContents(moved_tab->GetContents())) {
    return;
  }

  // |move->from_index| is a raw, pre-move index, which can't be reliably
  // translated into |pinned_tab_data_|'s index space once an excluded tab
  // may be interleaved - look the tab up by content identity instead.
  content::WebContents* shared_contents = moved_tab->GetContents();
  if (auto* dummy_contents_data =
          DummyContentsData::FromWebContents(moved_tab->GetContents())) {
    // The moved tab is a dummy in a window that doesn't own the shared
    // contents - pinned_tab_data_ only ever stores the real contents.
    shared_contents = dummy_contents_data->shared_contents();
  }
  auto iter = std::ranges::find(pinned_tab_data_, shared_contents,
                                &PinnedTabData::shared_contents);
  if (iter == pinned_tab_data_.end()) {
    // This case is where a tab is newly pinned. This case will be dealt in
    // TabPinnedStateChanged().
    return;
  }

  const int canonical_from = std::distance(pinned_tab_data_.begin(), iter);
  const int canonical_to = ToCanonicalIndex(tab_strip_model, move->to_index);
  if (canonical_from == canonical_to) {
    // The tab only moved across the excluded tab's slot.
    return;
  }

  DVLOG(2) << __FUNCTION__;

  LOCK_REENTRANCE(tab_strip_model);

  // Now we're handling a pinned tab's was moved while remaining pinned.
  if (canonical_from < canonical_to) {
    std::rotate(pinned_tab_data_.begin() + canonical_from,
                pinned_tab_data_.begin() + canonical_from + 1,
                pinned_tab_data_.begin() + canonical_to + 1);
  } else {
    std::rotate(pinned_tab_data_.begin() + canonical_to,
                pinned_tab_data_.begin() + canonical_from,
                pinned_tab_data_.begin() + canonical_from + 1);
  }

  SynchronizeMovedPinnedTab(canonical_from, canonical_to);
}

void SharedPinnedTabService::OnTabRemoved(
    TabStripModel* tab_strip_model,
    const TabStripModelChange::Remove* remove) {
  DVLOG(2) << __FUNCTION__;
  DCHECK(remove);

  if (std::ranges::contains(closing_browsers_, tab_strip_model,
                            [](BrowserWindowInterface* bwi) {
                              return bwi->GetTabStripModel();
                            })) {
    // We don't close pinned tabs if this browser is being closed.
    return;
  }

  LOCK_REENTRANCE(tab_strip_model);

  for (const auto& removed_tab : remove->contents) {
    if (!IsDummyContents(removed_tab.contents) &&
        !IsSharedContents(removed_tab.contents)) {
      // This tab is not under our interest: it's a non-pinned tab, the
      // excluded tab, or in the middle of destruction as a result of
      // synchronization.
      continue;
    }

    auto* dummy_contents_data =
        DummyContentsData::FromWebContents(removed_tab.contents);
    if (dummy_contents_data && dummy_contents_data->propagation_stopped()) {
      // We're restoring from cached contents removes dummy pinned tabs, or
      // closing tabs as a result of synchronization.
      // In this case, we shouldn't touch data.
      continue;
    }

    content::WebContents* shared_contents = removed_tab.contents;
    if (dummy_contents_data) {
      shared_contents = dummy_contents_data->shared_contents();
    }

    // |removed_tab.index| is a raw, pre-removal index, which can't be
    // reliably used against |pinned_tab_data_| once an excluded tab may be
    // interleaved - look the tab up by content identity instead.
    auto iter = std::ranges::find(pinned_tab_data_, shared_contents,
                                  &PinnedTabData::shared_contents);
    DCHECK(iter != pinned_tab_data_.end());
    pinned_tab_data_.erase(iter);
    SynchronizeDeletedPinnedTab(shared_contents);

    if (!dummy_contents_data &&
        removed_tab.remove_reason ==
            TabRemovedReason::kInsertedIntoOtherTabStrip) {
      // The tab is moving to another window, where it may not be pinned. It's
      // tracked again in OnTabAdded() if it is.
      SharedContentsData::RemoveFromWebContents(removed_tab.contents);
    }
  }
}

void SharedPinnedTabService::SynchronizeDisplayedPinnedTabs(
    TabStripModel* tab_strip_model) {
  if (change_source_model_) {
    return;
  }

  DVLOG(2) << __FUNCTION__;

  // Only the active window pulls shared contents toward itself. Another
  // window's turn comes when it's activated.
  if (!last_active_browser_ ||
      last_active_browser_->GetTabStripModel() != tab_strip_model) {
    return;
  }

  if (std::ranges::contains(closing_browsers_, tab_strip_model,
                            [](BrowserWindowInterface* bwi) {
                              return bwi->GetTabStripModel();
                            })) {
    return;
  }

  std::vector<base::WeakPtr<content::WebContents>> to_move;
  for (int canonical_index : GetDisplayedCanonicalIndices(tab_strip_model)) {
    auto& pinned_tab_data = pinned_tab_data_.at(canonical_index);
    if (!pinned_tab_data.shared_contents ||
        pinned_tab_data.contents_owner_model == tab_strip_model) {
      // This pinned tab already has the shared contents.
      continue;
    }
    to_move.push_back(pinned_tab_data.shared_contents->GetWeakPtr());
  }

  if (to_move.empty()) {
    return;
  }

  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          &SharedPinnedTabService::MoveSharedWebContentsToActiveBrowser,
          weak_ptr_factory_.GetWeakPtr(), std::move(to_move)));
}

void SharedPinnedTabService::OnTabUnpinned(
    TabStripModel* tab_strip_model,
    base::WeakPtr<content::WebContents> contents,
    int raw_index) {
  if (auto pending = std::ranges::find(pending_unpin_models_, tab_strip_model);
      pending != pending_unpin_models_.end()) {
    pending_unpin_models_.erase(pending);
  }

  if (!contents) {
    // The tab was closed before this ran, and OnTabRemoved() already dropped
    // it from |pinned_tab_data_|.
    return;
  }

  LOCK_REENTRANCE(tab_strip_model);

  auto* shared_contents = contents.get();
  if (auto* dummy_contents_data =
          DummyContentsData::FromWebContents(contents.get())) {
    shared_contents = dummy_contents_data->shared_contents();
  }

  // We shouldn't count on |raw_index| in this case. The previous index could
  // be different from |raw_index|.
  auto iter = std::ranges::find(pinned_tab_data_, shared_contents,
                                &PinnedTabData::shared_contents);
  DCHECK(iter != pinned_tab_data_.end());

  if (auto* dummy_contents_data =
          DummyContentsData::FromWebContents(contents.get())) {
    // We should make this |tab_strip_model| have the shared contents, as
    // other tabs will be deleted soon.
    dummy_contents_data->stop_propagation();

    DCHECK_NE(iter->contents_owner_model, tab_strip_model);

    auto unique_shared_contents =
        iter->contents_owner_model->DiscardWebContents(
            shared_contents, CreateDummyWebContents(shared_contents));

    tab_strip_model->DiscardWebContents(contents.get(),
                                        std::move(unique_shared_contents));
  }

  pinned_tab_data_.erase(iter);

  // Removing SharedContentsData detaches the dummies from |shared_contents|,
  // so close them first.
  SynchronizeDeletedPinnedTab(shared_contents);
  SharedContentsData::RemoveFromWebContents(shared_contents);
}

void SharedPinnedTabService::SynchronizeNewPinnedTab(int canonical_index) {
  DVLOG(2) << __FUNCTION__;
  DCHECK_LT(canonical_index, static_cast<int>(pinned_tab_data_.size()));
  DCHECK(change_source_model_);

  for (BrowserWindowInterface* browser : browsers_) {
    auto* model = browser->GetTabStripModel();
    if (model == change_source_model_) {
      continue;
    }

    model->InsertWebContentsAt(
        ToRawIndex(model, canonical_index),
        CreateDummyWebContents(
            pinned_tab_data_.at(canonical_index).shared_contents),
        ADD_PINNED | ADD_FORCE_INDEX);
  }
}

void SharedPinnedTabService::SynchronizeDeletedPinnedTab(
    content::WebContents* shared_contents) {
  DVLOG(2) << __FUNCTION__;
  DCHECK(change_source_model_);

  // Closing a browser's last tab closes the browser, which erases it from
  // |browsers_| via BrowserClosing(), so iterate over a copy.
  const std::vector<raw_ptr<BrowserWindowInterface>> browsers(browsers_.begin(),
                                                              browsers_.end());
  for (BrowserWindowInterface* browser : browsers) {
    if (!browsers_.contains(browser)) {
      continue;
    }

    auto* model = browser->GetTabStripModel();
    if (model == change_source_model_) {
      continue;
    }

    // A window may not have this tab yet, e.g. a new window that tabs are
    // being moved into.
    const std::optional<int> raw_index =
        FindPinnedTabIndexFor(model, shared_contents);
    if (!raw_index) {
      continue;
    }

    // We may not want to keep history for dummy pinned tabs, so pass 0 for
    // |close_type|.
    model->CloseWebContentsAt(*raw_index, /* close_type */ 0);
  }
}

void SharedPinnedTabService::SynchronizeMovedPinnedTab(int canonical_from,
                                                       int canonical_to) {
  DVLOG(2) << __FUNCTION__;
  DCHECK(change_source_model_);

  for (BrowserWindowInterface* browser : browsers_) {
    auto* model = browser->GetTabStripModel();
    if (model == change_source_model_) {
      continue;
    }

    model->MoveWebContentsAt(ToRawIndex(model, canonical_from),
                             ToRawIndex(model, canonical_to),
                             /* select_after_move= */ false);
  }
}

void SharedPinnedTabService::TabDraggingEnded(BrowserWindowInterface* browser) {
  if (!in_tab_dragging_browsers_.erase(browser)) {
    return;
  }

  if (!browser->IsDeleteScheduled()) {
    SynchronizeNewBrowser(browser);
  }
}

void SharedPinnedTabService::SynchronizeNewBrowser(
    BrowserWindowInterface* browser) {
  if (IsBrowserInTabDragging(browser)) {
    in_tab_dragging_browsers_.insert(browser);
    return;
  }

  auto* model = browser->GetTabStripModel();
  if (std::ranges::contains(pending_unpin_models_, model)) {
    // |model| has just unpinned a tab, but OnTabUnpinned() hasn't updated
    // |pinned_tab_data_| yet. Comparing them now would treat the browser as out
    // of sync and add a stray dummy pinned tab.
    DVLOG(2) << __FUNCTION__ << " Deferred: unpin is pending";
    // Synchronize once the pending OnTabUnpinned() has run. Tasks run in the
    // order they were posted, so this one runs after it.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&SharedPinnedTabService::SynchronizeDeferredBrowser,
                       weak_ptr_factory_.GetWeakPtr(), browser->GetWeakPtr()));
    return;
  }

  std::vector<PinnedTabData> new_pinned_tabs;
  for (auto i = 0; i < model->IndexOfFirstNonPinnedTab(); i++) {
    if (WebPanelMarker::FromWebContents(model->GetWebContentsAt(i))) {
      continue;
    }
    new_pinned_tabs.push_back({.renderer_data = tabs::TabData::FromTabInterface(
                                   model->GetTabAtIndex(i)),
                               .shared_contents = model->GetWebContentsAt(i),
                               .contents_owner_model = model});
  }

  if (std::ranges::equal(
          new_pinned_tabs, pinned_tab_data_,
          [&](const auto& new_pin_tab, const auto& old_pin_tab) {
            return new_pin_tab.renderer_data.last_committed_url ==
                   old_pin_tab.renderer_data.last_committed_url;
          })) {
    DVLOG(2) << __FUNCTION__ << " Shared pinned tabs in sync";
    // Tabs are already in sync. Check web contents data is attached properly
    // in case they were restored from a session.
    for (auto i = 0u; i < pinned_tab_data_.size(); i++) {
      content::WebContents* contents = new_pinned_tabs.at(i).shared_contents;
      if (IsSharedContents(contents)) {
        continue;
      }

      if (!IsDummyContents(contents)) {
        DummyContentsData::CreateForWebContents(
            /* dummy_contents= */ new_pinned_tabs.at(i).shared_contents,
            /* shared_contents= */ pinned_tab_data_.at(i).shared_contents);
      }
    }
    return;
  }

  // Add shared pinned tabs that |browser| is missing. |browser| may already
  // hold some of them: e.g. on session restore each shared contents comes back
  // in the window that last owned it, and OnTabAdded() starts tracking it
  // there before this browser is activated. Those must be kept in place, not
  // treated as new pinned tabs, or every restore duplicates them.
  LOCK_REENTRANCE(model);

  for (auto i = 0u; i < pinned_tab_data_.size(); i++) {
    const int raw_i = ToRawIndex(model, static_cast<int>(i));
    if (raw_i < model->IndexOfFirstNonPinnedTab() &&
        IsTrackedContentsFor(model->GetWebContentsAt(raw_i),
                             pinned_tab_data_[i].shared_contents)) {
      continue;
    }
    model->InsertWebContentsAt(
        raw_i, CreateDummyWebContents(pinned_tab_data_[i].shared_contents),
        ADD_PINNED | ADD_FORCE_INDEX);
  }

  // Any remaining pinned tabs are new to us. Append them to other browsers.
  const auto offset = pinned_tab_data_.size();
  for (int i = ToRawIndex(model, static_cast<int>(offset));
       i < model->IndexOfFirstNonPinnedTab(); i++) {
    if (WebPanelMarker::FromWebContents(model->GetWebContentsAt(i))) {
      continue;
    }

    auto* contents = model->GetWebContentsAt(i);
    if (IsSharedContents(contents) || IsDummyContents(contents)) {
      // Already tracked but out of order; adding it again would duplicate it.
      DVLOG(1) << __FUNCTION__ << " Unexpected tracked pinned tab at " << i;
      break;
    }

    DVLOG(2) << __FUNCTION__ << " Append new shared pinned tab";
    SharedContentsData::CreateForWebContents(contents);
    pinned_tab_data_.push_back(
        {.renderer_data =
             tabs::TabData::FromTabInterface(model->GetTabAtIndex(i)),
         .shared_contents = contents,
         .contents_owner_model = model});
    SynchronizeNewPinnedTab(static_cast<int>(pinned_tab_data_.size()) - 1);
  }
}

bool SharedPinnedTabService::IsTrackedContentsFor(
    content::WebContents* contents,
    content::WebContents* shared_contents) const {
  if (contents == shared_contents) {
    return true;
  }
  auto* dummy_contents_data = DummyContentsData::FromWebContents(contents);
  return dummy_contents_data &&
         dummy_contents_data->shared_contents() == shared_contents;
}

std::optional<int> SharedPinnedTabService::FindPinnedTabIndexFor(
    TabStripModel* model,
    content::WebContents* shared_contents) const {
  for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
    if (IsTrackedContentsFor(model->GetWebContentsAt(i), shared_contents)) {
      return i;
    }
  }
  return std::nullopt;
}

std::optional<int> SharedPinnedTabService::FindExcludedPinnedIndex(
    TabStripModel* model) const {
  for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
    if (WebPanelMarker::FromWebContents(model->GetWebContentsAt(i))) {
      return i;
    }
  }
  return std::nullopt;
}

int SharedPinnedTabService::ToCanonicalIndex(TabStripModel* model,
                                             int raw_index) const {
  const std::optional<int> excluded_index = FindExcludedPinnedIndex(model);
  return (excluded_index && *excluded_index < raw_index) ? raw_index - 1
                                                         : raw_index;
}

int SharedPinnedTabService::ToRawIndex(TabStripModel* model,
                                       int canonical_index) const {
  const std::optional<int> excluded_index = FindExcludedPinnedIndex(model);
  return (excluded_index && *excluded_index <= canonical_index)
             ? canonical_index + 1
             : canonical_index;
}

std::vector<int> SharedPinnedTabService::GetDisplayedCanonicalIndices(
    TabStripModel* model) {
  std::vector<int> canonical_indices;

  auto add_contents = [&](content::WebContents* contents) {
    if (!contents) {
      return;
    }

    // Ask |model| for the index first: a content pane can still hold a
    // contents that has already moved to another window, and such a pane isn't
    // displaying anything of ours any more.
    const int raw_index = model->GetIndexOfWebContents(contents);
    if (raw_index == TabStripModel::kNoTab || !model->IsTabPinned(raw_index) ||
        WebPanelMarker::FromWebContents(model->GetWebContentsAt(raw_index))) {
      return;
    }

    const int canonical_index = ToCanonicalIndex(model, raw_index);
    if (canonical_index >= static_cast<int>(pinned_tab_data_.size())) {
      // A pinned tab this window has but we aren't tracking yet.
      return;
    }

    if (!std::ranges::contains(canonical_indices, canonical_index)) {
      canonical_indices.push_back(canonical_index);
    }
  };

  if (model->empty() || !model->GetActiveTab()) {
    // The browser could be in the middle of shutdown.
    return canonical_indices;
  }
  tabs::TabInterface* active_tab = model->GetActiveTab();

  // Two passes, because no single source knows everything this window is
  // displaying:
  //
  // 1. The tab model, for the active tab and its split siblings. This is the
  //    normal case, and the model is the right source for it: it's correct
  //    the instant OnSplitTabChanged()/OnTabStripModelChanged() fire, with no
  //    dependency on TabStripModelObserver notification order relative to
  //    BrowserView (which could still be attaching the second split pane when
  //    our handler for the same notification runs), and it works even before
  //    the window has a realized view (BrowserView can be null; tests that
  //    drive OnBrowserActivated() without Show()ing the window first).
  // 2. The content panes themselves, for whatever they're left showing while
  //    the web panel's tab is active - see the comment below. The model has
  //    no representation of that at all, so this is the only source for it.
  //
  // GetForegroundTabs() resolves the split through GetSplitData(), which
  // CHECKs, so don't hand it a split the model has already torn down.
  if (active_tab->IsSplit() && model->ContainsSplit(*active_tab->GetSplit())) {
    for (tabs::TabInterface* tab : model->GetForegroundTabs()) {
      add_contents(tab->GetContents());
    }
  } else {
    add_contents(active_tab->GetContents());
  }

  // The panes are the only record of what a window renders while the web
  // panel's tab is active: BrowserView::OnActiveTabChanged() deliberately
  // leaves them alone in that case, so they keep showing tabs the model no
  // longer calls active. Both panes can be in that state, because a web panel
  // and a split view can be open at once.
  auto* browser = model->delegate()->GetBrowserWindowInterface();
  auto* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (browser_view) {
    for (ContentsContainerView* container :
         browser_view->GetContentsContainerViews()) {
      if (container->GetVisible()) {
        add_contents(container->contents_view()->web_contents());
      }
    }
  }

  return canonical_indices;
}

void SharedPinnedTabService::SynchronizeDeferredBrowser(
    base::WeakPtr<BrowserWindowInterface> browser) {
  if (!browser || !browsers_.contains(browser.get()) ||
      closing_browsers_.contains(browser.get()) ||
      browser->IsDeleteScheduled()) {
    return;
  }

  SynchronizeNewBrowser(browser.get());
}

void SharedPinnedTabService::MoveSharedWebContentsToActiveBrowser(
    std::vector<base::WeakPtr<content::WebContents>> shared_contentses) {
  if (!last_active_browser_) {
    DVLOG(2)
        << "Failed to attach contents to active browser: No active browser";
    return;
  }

  auto* tab_strip_model = last_active_browser_->GetTabStripModel();
  std::vector<base::WeakPtr<BrowserWindowInterface>> previous_owners;
  for (const auto& shared_contents : shared_contentses) {
    if (!shared_contents) {
      continue;
    }

    // Each move mutates the windows involved, so re-resolve against the
    // current |pinned_tab_data_| rather than trusting what we saw when this
    // task was posted.
    auto iter = std::ranges::find(pinned_tab_data_, shared_contents.get(),
                                  &PinnedTabData::shared_contents);
    if (iter == pinned_tab_data_.end() ||
        iter->contents_owner_model == tab_strip_model) {
      continue;
    }

    if (iter->contents_owner_model) {
      auto* previous_owner =
          iter->contents_owner_model->delegate()->GetBrowserWindowInterface();
      if (previous_owner &&
          !std::ranges::any_of(previous_owners,
                               [previous_owner](const auto& browser) {
                                 return browser.get() == previous_owner;
                               })) {
        previous_owners.push_back(previous_owner->GetWeakPtr());
      }
    }

    MoveSharedWebContentsToBrowser(
        last_active_browser_,
        static_cast<int>(std::distance(pinned_tab_data_.begin(), iter)));
  }

  // Only once every move is done. Handing over a window's *active* pinned tab
  // runs BrowserView::OnActiveTabChanged(), which clears and re-attaches both
  // panes of that window's split - destroying any placeholder a previous move
  // had already installed in the sibling pane.
  for (const auto& previous_owner : previous_owners) {
    if (previous_owner) {
      SynchronizeDummyViews(previous_owner->GetTabStripModel());
    }
  }
}

void SharedPinnedTabService::SynchronizeDummyViews(TabStripModel* model) {
  for (int canonical_index : GetDisplayedCanonicalIndices(model)) {
    const int raw_index = ToRawIndex(model, canonical_index);
    if (!model->ContainsIndex(raw_index)) {
      continue;
    }

    if (auto* dummy_contents_data = DummyContentsData::FromWebContents(
            model->GetWebContentsAt(raw_index))) {
      dummy_contents_data->ShowDummyView();
    }
  }
}

void SharedPinnedTabService::MoveSharedWebContentsToBrowser(
    BrowserWindowInterface* browser,
    int canonical_index,
    bool is_last_closing_browser) {
  if (IsBrowserInTabDragging(browser)) {
    return;
  }

  if (canonical_index >= static_cast<int>(pinned_tab_data_.size())) {
    return;
  }

  auto* tab_strip_model = browser->GetTabStripModel();
  const int raw_index = ToRawIndex(tab_strip_model, canonical_index);
  if (!tab_strip_model->ContainsIndex(raw_index)) {
    return;
  }

  LOCK_REENTRANCE(tab_strip_model);

  auto& pinned_tab_data = pinned_tab_data_.at(canonical_index);
  if (pinned_tab_data.contents_owner_model) {
    // Detach shared pinned tab from the current owner model. The slot it
    // vacates there gets its placeholder from SynchronizeDummyViews(), once
    // every move in this batch has run.
    std::unique_ptr<content::WebContents> unique_shared_contents =
        pinned_tab_data.contents_owner_model->DiscardWebContents(
            pinned_tab_data.shared_contents,
            CreateDummyWebContents(pinned_tab_data.shared_contents));
    DCHECK_EQ(pinned_tab_data.shared_contents, unique_shared_contents.get());

    // Replace owner model
    pinned_tab_data.contents_owner_model = tab_strip_model;

    // Suppress events from dummy contents that is about to be replaced with
    // the shared pinned tab.
    auto* dummy_contents = tab_strip_model->GetWebContentsAt(raw_index);
    auto* dummy_contents_data =
        DummyContentsData::FromWebContents(dummy_contents);
    DCHECK(dummy_contents_data);
    dummy_contents_data->stop_propagation();

    auto discarded_content = tab_strip_model->DiscardWebContents(
        dummy_contents, std::move(unique_shared_contents));
    // Need to clear tab interface before it's gone. Otherwise,
    // EmbeddingTabTracker will have dangling pointer to TabInterface.
    webui::SetTabInterface(discarded_content.get(), nullptr);
  } else {
    // Restore a shared pinned tab from a closed browser.
    auto iter =
        std::ranges::find(cached_shared_contentses_from_closing_browser_,
                          pinned_tab_data.shared_contents,
                          &std::unique_ptr<content::WebContents>::get);
    DCHECK(iter != cached_shared_contentses_from_closing_browser_.end());
    auto unique_shared_contents = std::move(*iter);
    DCHECK(unique_shared_contents);

    cached_shared_contentses_from_closing_browser_.erase(iter);

    pinned_tab_data.contents_owner_model = tab_strip_model;

    auto* dummy_contents_data = DummyContentsData::FromWebContents(
        tab_strip_model->GetWebContentsAt(raw_index));
    DCHECK(dummy_contents_data);
    dummy_contents_data->stop_propagation();

    const int add_type =
        ADD_PINNED | (is_last_closing_browser ? ADD_ACTIVE : 0);
    tab_strip_model->InsertWebContentsAt(
        raw_index, std::move(unique_shared_contents), add_type);

    // In order to prevent browser from being closed, we should close the dummy
    // contents after we restore the tab.
    tab_strip_model->CloseWebContentsAt(raw_index + 1, /* close_type */ 0);
  }
}

void SharedPinnedTabService::OnSharedPinnedTabPrefChanged() {
  // Storing the value the pref already has, e.g. its default, still notifies.
  if (*shared_pinned_tab_enabled_ ==
      browser_collection_observation_.IsObserving()) {
    return;
  }

  if (*shared_pinned_tab_enabled_) {
    OnSharedPinnedTabEnabled();
  } else {
    OnSharedPinnedTabDisabled();
  }
}

void SharedPinnedTabService::OnSharedPinnedTabEnabled() {
  // Init observers
  browser_collection_observation_.Observe(
      GlobalBrowserCollection::GetInstance());

  ProfileBrowserCollection::GetForProfile(profile_)->ForEach(
      [this](BrowserWindowInterface* browser) {
        OnBrowserCreated(browser);
        return true;
      });

  // Synchronize all pre-existing pinned tabs.
  for (BrowserWindowInterface* browser : browsers_) {
    auto* tab_strip_model = browser->GetTabStripModel();
    for (int i = 0; i < tab_strip_model->IndexOfFirstNonPinnedTab(); ++i) {
      auto* contents = tab_strip_model->GetWebContentsAt(i);
      auto* tab = tab_strip_model->GetTabForWebContents(contents);
      if (IsDummyContents(contents)) {
        // This tab is dummy tab created inside this loop from another
        // browser.
        continue;
      }
      OnTabPinnedStateChanged(tab->GetHandle());
    }
  }
}

void SharedPinnedTabService::OnSharedPinnedTabDisabled() {
  // Reset observers. Note that we should remove observers first so that
  // closing dummy contents won't close shared contents too.
  for (BrowserWindowInterface* browser : browsers_) {
    browser->GetTabStripModel()->RemoveObserver(this);
  }
  tab_attention_subscriptions_.clear();
  browser_collection_observation_.Reset();

  // Remove all dummy contents
  for (BrowserWindowInterface* browser : browsers_) {
    auto* tab_strip_model = browser->GetTabStripModel();
    for (auto i = tab_strip_model->IndexOfFirstNonPinnedTab() - 1; i >= 0;
         --i) {
      if (IsDummyContents(tab_strip_model->GetWebContentsAt(i))) {
        tab_strip_model->CloseWebContentsAt(i, /* close_type */ 0);
      }
    }
  }

  // Reset data
  browsers_.clear();
  last_active_browser_ = nullptr;
  closing_browsers_.clear();
  pinned_tab_data_.clear();
}

std::unique_ptr<content::WebContents>
SharedPinnedTabService::CreateDummyWebContents(
    content::WebContents* shared_contents) {
  content::WebContents::CreateParams create_params(profile_);
  create_params.initially_hidden = true;
  create_params.desired_renderer_state =
      content::WebContents::CreateParams::kNoRendererProcess;
  auto dummy_contents = content::WebContents::Create(create_params);
  DummyContentsData::CreateForWebContents(dummy_contents.get(),
                                          shared_contents);
  return dummy_contents;
}

bool SharedPinnedTabService::IsBrowserInTabDragging(
    BrowserWindowInterface* browser) const {
  CHECK(browser);
  // WebUI browser windows have no tab dragging.
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  return browser_view && browser_view->browser_widget()->tab_drag_kind() ==
                             TabDragKind::kAllTabs;
}
