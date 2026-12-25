/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/sidebar/sidebar_web_panel_controller.h"

#include <memory>
#include <string>
#include <utility>

#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/tabs/brave_tab_strip_model.h"
#include "brave/browser/ui/tabs/public/web_panel_marker.h"
#include "brave/browser/ui/views/frame/split_view/brave_multi_contents_view.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "components/embedder_support/user_agent_utils.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"

namespace sidebar {

namespace {

// Mirrors Chromium's own desktop "request mobile/tablet site" user-agent
// construction (chrome/browser/ui/browser_commands.cc,
// SetAndroidOsForTabletSite()) as OpenWebPanel() sets the UA override on a
// new WebContents before its first navigation. If we use
// SetAndroidOsForTabletSite(), we add extra cost - navigation first and then
// reapply.
constexpr char kOsOverrideForMobileSite[] = "Linux; Android 9; Chrome tablet";
constexpr char kChPlatformOverrideForTabletSite[] = "Android";

blink::UserAgentOverride BuildMobileUserAgentOverride() {
  blink::UserAgentOverride ua_override;
  const std::string product =
      embedder_support::GetProductAndVersion() + " Mobile";
  ua_override.ua_string_override =
      embedder_support::BuildUserAgentFromOSAndProduct(kOsOverrideForMobileSite,
                                                       product);
  ua_override.ua_metadata_override = embedder_support::GetUserAgentMetadata();
  ua_override.ua_metadata_override->mobile = true;
  ua_override.ua_metadata_override->form_factors = {blink::kTabletFormFactor};
  ua_override.ua_metadata_override->platform = kChPlatformOverrideForTabletSite;
  ua_override.ua_metadata_override->platform_version = std::string();
  return ua_override;
}

}  // namespace

SidebarWebPanelController::SidebarWebPanelController(
    BrowserView& browser_view,
    base::RepeatingClosure web_panel_state_changed)
    : browser_view_(browser_view),
      web_panel_state_changed_(std::move(web_panel_state_changed)) {
  CHECK(IsWebPanelFeatureEnabled());
  browser_view_->browser()->GetTabStripModel()->AddObserver(this);
}

SidebarWebPanelController::~SidebarWebPanelController() {
  // When browser closes while panel is open, tab strip model will be cleared
  // and panel_contents_ is also will be cleared out from
  // SidebarWebPanelController::OnTabRemoved()
  CHECK(!panel_contents_);
}

void SidebarWebPanelController::ToggleWebPanel(const SidebarItem& item,
                                               bool suppress_animations) {
  const bool same_url = panel_contents_ && panel_item_.url == item.url;

  // Pressing the item again mid-close reverses the animation in place: the tab
  // is still there, so there is nothing to recreate.
  if (state_ == State::kClosing && same_url) {
    state_ = State::kOpen;
    GetMultiContentsView()->CancelWebPanelCloseAnimation();
    web_panel_state_changed_.Run();
    return;
  }

  if (state_ == State::kOpen && same_url) {
    CloseWebPanel(suppress_animations);
    return;
  }

  // Either a cold open, or one panel replacing another - including when the
  // item is the same but its url changed. Only a cold open that isn't taking
  // over the side panel's space animates; in every other case the strip is
  // already the width it will end up at.
  const bool had_panel = HasPanelTab();
  CloseWebPanelImmediately();
  OpenWebPanel(item, /*animate=*/!had_panel && !suppress_animations);
}

bool SidebarWebPanelController::HasOpenPanel() const {
  return HasPanelTab() && panel_item_.IsValidItem() && state_ == State::kOpen;
}

bool SidebarWebPanelController::HasPanelTab() const {
  return !!panel_contents_;
}

void SidebarWebPanelController::OpenWebPanel(const SidebarItem& item,
                                             bool animate) {
  NavigateParams nav_params(browser_view_->browser(), item.url,
                            ui::PAGE_TRANSITION_TYPED);
  nav_params.disposition = ui::mojom::WindowOpenDisposition::kNewBackgroundTab;
  nav_params.tabstrip_index = 0;
  nav_params.tabstrip_add_types = AddTabTypes::ADD_PINNED;

  // Always pre-create the WebContents, so the exclusion marker is attached
  // before Navigate() inserts it into the tab strip. That insertion notifies
  // TabStripModelObservers (e.g. SharedPinnedTabService and
  // PinnedTabResetController) synchronously, so attaching the marker only
  // afterwards would already be too late.
  content::WebContents::CreateParams create_params(
      browser_view_->browser()->GetProfile());
  std::unique_ptr<content::WebContents> web_contents =
      content::WebContents::Create(create_params);
  WebPanelMarker::CreateForWebContents(web_contents.get());

  content::NavigationController::LoadURLParams load_url_params(item.url);
  load_url_params.transition_type = ui::PAGE_TRANSITION_TYPED;
  if (item.use_mobile_user_agent) {
    web_contents->SetUserAgentOverride(BuildMobileUserAgentOverride(),
                                       /*override_in_new_tabs=*/false);
    load_url_params.override_user_agent =
        content::NavigationController::UA_OVERRIDE_TRUE;
  }
  nav_params.contents_to_insert = std::move(web_contents);

  Navigate(&nav_params);

  // Navigate(&nav_params) has several early-return paths that leave
  // nav_params.navigated_or_inserted_contents as nullptr.
  if (!nav_params.navigated_or_inserted_contents.get()) {
    return;
  }

  panel_contents_ = nav_params.navigated_or_inserted_contents.get();
  panel_item_ = item;
  state_ = State::kOpen;
  GetMultiContentsView()->SetWebPanelContents(panel_contents_, animate);

  // Navigate() skips loading `url` when `contents_to_insert` is set, so start
  // the load here. It has to happen after Navigate() inserted the contents: a
  // chrome:// url creates its WebUI controller synchronously from this call,
  // and that controller expects a fully set up tab (TabFeatures, autofill
  // client, WebUI embedding context) which only the insertion provides.
  panel_contents_->GetController().LoadURLWithParams(load_url_params);
  web_panel_state_changed_.Run();
}

void SidebarWebPanelController::ReapplyUserAgent(const SidebarItem& item) {
  CHECK(panel_contents_);
  panel_item_ = item;

  content::NavigationController& controller = panel_contents_->GetController();
  content::NavigationEntry* entry = controller.GetLastCommittedEntry();
  if (!entry) {
    return;
  }

  entry->SetIsOverridingUserAgent(item.use_mobile_user_agent);
  panel_contents_->SetUserAgentOverride(item.use_mobile_user_agent
                                            ? BuildMobileUserAgentOverride()
                                            : blink::UserAgentOverride(),
                                        /*override_in_new_tabs=*/false);
  controller.LoadOriginalRequestURL();
}

void SidebarWebPanelController::ToggleWebPanelAudioMute() {
  if (!panel_contents_) {
    return;
  }

  SetTabAudioMuted(panel_contents_, !panel_contents_->IsAudioMuted(),
                   TabMutedReason::kAudioIndicator, std::string());
}

bool SidebarWebPanelController::IsWebPanelMuted() const {
  return panel_contents_ && panel_contents_->IsAudioMuted();
}

void SidebarWebPanelController::CloseWebPanel(bool suppress_animations) {
  if (suppress_animations) {
    state_ = State::kClosing;

    // The side panel takes this space in the same frame, so the panel has to be
    // off screen before this returns. Only the tab close can wait.
    GetMultiContentsView()->SetWebPanelContents(nullptr);

    // When CloseWebPanel() is invoked in a TabStripModel's notification,
    // Calling FinishClose() would re-enter the TabStripModel's mutation API -
    // which is forbidden by re-entrance guard. This typically happens when a
    // contextual side panel shows up due to tab activation and closes web
    // panel. So we should not call FinishClose() in this callstack and post
    // task.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SidebarWebPanelController::FinishClose,
                                  weak_factory_.GetWeakPtr()));
    return;
  }

  if (!HasOpenPanel()) {
    return;
  }

  state_ = State::kClosing;
  if (GetMultiContentsView()->StartWebPanelCloseAnimation(
          base::BindOnce(&SidebarWebPanelController::FinishClose,
                         weak_factory_.GetWeakPtr()))) {
    // The panel is on its way out, so stop presenting it as active while it
    // animates.
    web_panel_state_changed_.Run();
    return;
  }

  FinishClose();
}

void SidebarWebPanelController::CloseWebPanelImmediately() {
  if (!HasPanelTab()) {
    return;
  }

  state_ = State::kClosing;
  GetMultiContentsView()->ResetWebPanelAnimation();
  FinishClose();
}

void SidebarWebPanelController::FinishClose() {
  // The tab may already be gone - closed from the tab strip, or taken by
  // shutdown, while the animation was still running.
  if (state_ != State::kClosing || !panel_contents_) {
    return;
  }

  chrome::CloseWebContents(browser_view_->browser(), panel_contents_, false);
}

void SidebarWebPanelController::CloseWebPanelForShutdown() {
  // Deliberately HasPanelTab(), not HasOpenPanel(): a panel animating closed
  // still has its tab in the strip, and leaving it there would both restore it
  // next launch and trip the destructor's CHECK.
  if (!HasPanelTab()) {
    return;
  }

  // chrome::CloseWebContents() hands the tab to the renderer whenever any frame
  // of the panel page has a beforeunload, unload, pagehide or visibilitychange
  // handler - most of the web - because TabStripModel::CloseWebContentses()
  // then skips the detach and waits for the reply. The tab would still be in
  // the strip while the caller snapshots the session on its next statement.
  // Detaching skips those handlers and removes the tab synchronously, which is
  // safe here because the shutdown paths have already run beforeunload for
  // every tab and the close can no longer be cancelled.
  auto* tab_strip_model = browser_view_->browser()->GetTabStripModel();
  const int index = tab_strip_model->GetIndexOfWebContents(panel_contents_);
  CHECK_NE(index, TabStripModel::kNoTab);
  tab_strip_model->DetachAndDeleteWebContentsAt(index);
}

void SidebarWebPanelController::ClearPanelState() {
  state_ = State::kClosed;
  pending_main_pane_tab_ = tabs::TabHandle::Null();
  GetMultiContentsView()->SetWebPanelContents(nullptr);
  panel_contents_ = nullptr;
  panel_item_ = sidebar::SidebarItem();
  web_panel_state_changed_.Run();
}

BraveMultiContentsView* SidebarWebPanelController::GetMultiContentsView() {
  return const_cast<BraveMultiContentsView*>(
      std::as_const(*this).GetMultiContentsView());
}

const BraveMultiContentsView* SidebarWebPanelController::GetMultiContentsView()
    const {
  return static_cast<BraveMultiContentsView*>(
      browser_view_->multi_contents_view());
}

void SidebarWebPanelController::OnTabWillBeRemoved(tabs::TabHandle tab_handle) {
  if (!HasPanelTab()) {
    return;
  }

  tabs::TabInterface* tab = tab_handle.Get();
  CHECK(tab);
  if (panel_contents_ == tab->GetContents()) {
    ClearPanelState();
    return;
  }

  auto* multi_contents_view = GetMultiContentsView();
  auto* main_view = multi_contents_view->GetMainContentsView();
  if (main_view->web_contents() != tab->GetContents()) {
    // Whatever the main pane shows is staying, so nothing here needs fixing
    // up. This deliberately leaves |pending_main_pane_tab_| alone: a split is
    // reported one half at a time, and only the half the main pane shows gets
    // to decide what replaces it.
    return;
  }

  auto* tab_strip_model = static_cast<BraveTabStripModel*>(
      browser_view_->browser()->GetTabStripModel());
  const bool panel_active =
      tab_strip_model->GetActiveWebContents() == panel_contents_;

  if (panel_active && tab->IsSplit() && multi_contents_view->IsInSplitView()) {
    // |tab| is the split half currently in the main slot, about to be
    // destroyed. BraveBrowserView::OnSplitTabChanged() will collapse the
    // split next via MultiContentsView::CloseSplitView(), which just keeps
    // whatever slot is "main" and discards the other one - it has no way
    // to tell which half is closing. Left alone, that would keep |tab| and
    // throw away the surviving half. Normally a closing active tab also
    // changes TabStripModel's active tab, which triggers a real
    // OnActiveTabChanged() that fixes this up afterward; here the active
    // tab stays the panel's throughout, so that correction never runs.
    // Flip the main slot to the surviving half now, before the collapse.
    multi_contents_view->SwapMainContentsSlot();
    return;
  }

  tabs::TabInterface* replacement =
      tab_strip_model->DetermineReplacementTabExcluding(tab, panel_contents_);

  if (panel_active) {
    // OnActveTabChanged() won't be called while the panel tab is active.
    // And it results in main pane blank so we need to set web contents
    // in OnTabRemoved() manually.
    main_view->SetWebContents(replacement ? replacement->GetContents()
                                          : nullptr);
    return;
  }

  // |tab| is the active tab, so its removal changes the active tab - and that
  // can land on the panel: TabDragController::Detach() re-adds the pre-drag
  // active tab to the selection, so when the panel was active before the drag
  // it is what survives the removal and becomes active again. Then
  // BrowserView::OnTabDetached() blanks this pane while the panel still isn't
  // active, and the panel-active path in BrowserView::OnActiveTabChanged()
  // leaves it that way. Setting it here would be undone by that blanking, so
  // just remember the replacement for RefillMainPaneIfBlank().
  pending_main_pane_tab_ =
      replacement ? replacement->GetHandle() : tabs::TabHandle::Null();
}

void SidebarWebPanelController::RefillMainPaneIfBlank() {
  tabs::TabInterface* replacement =
      std::exchange(pending_main_pane_tab_, tabs::TabHandle::Null()).Get();

  auto* main_view = GetMultiContentsView()->GetMainContentsView();
  if (main_view->web_contents()) {
    return;
  }

  // Nothing left to show - this window is on its way out, see
  // DetachingLastTabWithWebPanelClosesWindow.
  auto* tab_strip_model = browser_view_->browser()->GetTabStripModel();
  if (!replacement ||
      tab_strip_model->GetIndexOfTab(replacement) == TabStripModel::kNoTab) {
    return;
  }

  main_view->SetWebContents(replacement->GetContents());
}

}  // namespace sidebar
