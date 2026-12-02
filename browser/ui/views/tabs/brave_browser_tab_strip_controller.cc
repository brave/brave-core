/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/brave_browser_tab_strip_controller.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <unordered_set>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/tabs/brave_tab_menu_model.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/brave_tab_strip_model.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/tabs/tree_tab_model.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip.h"
#include "brave/browser/ui/views/tabs/duplicate_tab_shimmer_controller.h"
#include "brave/components/tabs/public/tree_tab_node.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/defaults.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/split_tab_util.h"
#include "chrome/browser/ui/tabs/tab_menu_model_delegate.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/user_education/browser_user_education_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/browser_tab_strip_controller.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "components/feature_engagement/public/feature_constants.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/tab_interface.h"
#include "components/user_education/common/feature_promo/feature_promo_controller.h"
#include "components/user_education/common/feature_promo/feature_promo_result.h"
#include "components/user_education/common/help_bubble/help_bubble_params.h"
#include "content/public/browser/web_contents.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_set.h"
#include "ui/base/interaction/element_tracker.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/events/event.h"
#include "ui/views/interaction/element_tracker_views.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

namespace {

// How long a tab isn't highlighted again as a duplicate of the same page.
constexpr base::TimeDelta kDuplicateHighlightCooldown = base::Seconds(10);

// Delay between the highlights of several duplicates, so they spread out from
// the new page, capped so a long list doesn't trail on.
constexpr base::TimeDelta kDuplicateHighlightStagger = base::Milliseconds(50);
constexpr size_t kDuplicateHighlightMaxStaggerSteps = 4;

// Plays the highlight on |tab_views| in order, the first one right away.
void PlayDuplicateShimmers(
    const std::vector<base::WeakPtr<BraveTab>>& tab_views) {
  for (size_t i = 0; i < tab_views.size(); ++i) {
    const base::TimeDelta delay =
        kDuplicateHighlightStagger *
        static_cast<int>(std::min(i, kDuplicateHighlightMaxStaggerSteps));
    if (delay.is_zero()) {
      if (tab_views[i]) {
        tab_views[i]->PlayDuplicateShimmer();
      }
      continue;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&BraveTab::PlayDuplicateShimmer, tab_views[i]), delay);
  }
}

}  // namespace

BraveBrowserTabStripController::BraveBrowserTabStripController(
    TabStripModel* model,
    BrowserView* browser_view)
    : BrowserTabStripController(model, browser_view) {
  if (base::FeatureList::IsEnabled(tabs::kBraveDuplicateTabShimmer)) {
    duplicate_tab_shimmer_controller_ =
        std::make_unique<DuplicateTabShimmerController>(
            model, base::BindRepeating([](tabs::TabInterface* tab) {
              return brave::GetDuplicatesOfTab(tab->GetBrowserWindowInterface(),
                                               tab);
            }),
            base::BindRepeating(
                &BraveBrowserTabStripController::ShimmerDuplicateTabs,
                base::Unretained(this)));
  }
}

BraveBrowserTabStripController::~BraveBrowserTabStripController() = default;

void BraveBrowserTabStripController::ShimmerDuplicateTabs(
    tabs::TabInterface* source,
    const std::vector<tabs::TabInterface*>& tabs) {
  if (!tabstrip_) {
    return;
  }

  const base::TimeTicks now = base::TimeTicks::Now();
  // Forget highlights old enough to be shown again, which also drops closed
  // tabs.
  base::EraseIf(recent_duplicate_highlights_, [now](const auto& entry) {
    return now - entry.second.time >= kDuplicateHighlightCooldown;
  });

  const int source_index = model_->GetIndexOfTab(source);
  std::vector<std::pair<int, BraveTab*>> nearby_views;
  for (tabs::TabInterface* tab : tabs) {
    const int index = model_->GetIndexOfTab(tab);
    if (index == TabStripModel::kNoTab || index >= tabstrip_->GetTabCount()) {
      continue;
    }

    // Skip tabs the user can't see, e.g. in a collapsed group or tree, or
    // scrolled out of view.
    auto* tab_view = views::AsViewClass<BraveTab>(tabstrip_->tab_at(index));
    if (!tab_view || tab_view->closing() ||
        tab_view->GetVisibleBounds().IsEmpty()) {
      continue;
    }

    // Skip tabs just highlighted for the same page.
    content::WebContents* contents = tab->GetContents();
    if (!contents) {
      continue;
    }
    const GURL url = contents->GetLastCommittedURL().GetWithoutRef();
    if (auto it = recent_duplicate_highlights_.find(tab->GetHandle());
        it != recent_duplicate_highlights_.end() && it->second.url == url) {
      continue;
    }
    recent_duplicate_highlights_.insert_or_assign(tab->GetHandle(),
                                                  DuplicateHighlight{url, now});

    const int distance = source_index == TabStripModel::kNoTab
                             ? 0
                             : std::abs(index - source_index);
    nearby_views.emplace_back(distance, tab_view);
  }
  if (nearby_views.empty()) {
    return;
  }

  // Nearest to the new page first, so the highlight spreads out from it.
  std::stable_sort(
      nearby_views.begin(), nearby_views.end(),
      [](const auto& a, const auto& b) { return a.first < b.first; });
  std::vector<BraveTab*> tab_views;
  for (const auto& nearby : nearby_views) {
    tab_views.push_back(nearby.second);
  }

  if (brave_tabs::IsDuplicateTabShimmerEnabled(
          GetBrowserWindowInterface()->GetProfile()->GetPrefs())) {
    std::vector<base::WeakPtr<BraveTab>> weak_tab_views;
    for (BraveTab* tab_view : tab_views) {
      weak_tab_views.push_back(tab_view->GetWeakPtr());
    }
    PlayDuplicateShimmers(weak_tab_views);
    return;
  }

  MaybeShowDuplicateTabHighlightPromo(tab_views);
}

void BraveBrowserTabStripController::MaybeShowDuplicateTabHighlightPromo(
    const std::vector<BraveTab*>& tab_views) {
  const base::Feature& feature =
      feature_engagement::kIPHBraveDuplicateTabHighlightFeature;
  auto* user_education =
      BrowserUserEducationInterface::From(GetBrowserWindowInterface());
  if (!user_education ||
      user_education->HasFeaturePromoBeenDismissed(feature) ||
      user_education->IsFeaturePromoQueued(feature) ||
      user_education->IsFeaturePromoActive(feature)) {
    return;
  }

  // The promo bubble anchors to the tab marked here, until it closes or fails
  // to show.
  BraveTab* anchor = tab_views.front();
  anchor->set_is_duplicate_highlight_promo_anchor(true);

  std::vector<base::WeakPtr<BraveTab>> weak_tab_views;
  for (BraveTab* tab_view : tab_views) {
    weak_tab_views.push_back(tab_view->GetWeakPtr());
  }

  user_education::FeaturePromoParams params(feature);
  params.body_params =
      l10n_util::GetStringUTF16(IDS_TAB_CXMENU_CLOSE_DUPLICATE_TABS);
  // The promo may be queued, so only preview the highlight it offers to turn
  // on once it actually shows.
  params.show_promo_result_callback = base::BindOnce(
      [](base::WeakPtr<BraveTab> anchor,
         std::vector<base::WeakPtr<BraveTab>> tab_views,
         user_education::FeaturePromoResult result) {
        if (!result) {
          if (anchor) {
            anchor->set_is_duplicate_highlight_promo_anchor(false);
          }
          return;
        }
        PlayDuplicateShimmers(tab_views);
      },
      anchor->GetWeakPtr(), std::move(weak_tab_views));
  params.close_callback = base::BindOnce(
      [](base::WeakPtr<BraveTab> tab) {
        if (tab) {
          tab->set_is_duplicate_highlight_promo_anchor(false);
        }
      },
      anchor->GetWeakPtr());

  if (!user_education->MaybeShowFeaturePromo(std::move(params))) {
    anchor->set_is_duplicate_highlight_promo_anchor(false);
  }
}

int BraveBrowserTabStripController::GetTreeHeight(
    const tree_tab::TreeTabNodeId& id) const {
  return static_cast<BraveTabStripModel*>(model_.get())
      ->tree_model()
      ->GetTreeHeight(id);
}

const tabs::TreeTabNode* BraveBrowserTabStripController::GetTreeTabNode(
    const tree_tab::TreeTabNodeId& id) const {
  const auto* node =
      static_cast<BraveTabStripModel*>(model_.get())->tree_model()->GetNode(id);
  return node;
}

void BraveBrowserTabStripController::SetTreeTabNodeCollapsed(
    const tree_tab::TreeTabNodeId& id,
    bool collapsed) {
  static_cast<BraveTabStripModel*>(model_.get())
      ->SetTreeTabNodeCollapsed(id, collapsed);
}

bool BraveBrowserTabStripController::IsInCollapsedTreeTabNode(
    const tree_tab::TreeTabNodeId& id) const {
  return static_cast<BraveTabStripModel*>(model_.get())
      ->tree_model()
      ->DoesBelongToCollapsedNode(id);
}

const tree_tab::TreeTabNodeId*
BraveBrowserTabStripController::GetClosestCollapsedAncestor(
    const tree_tab::TreeTabNodeId& id) const {
  return static_cast<BraveTabStripModel*>(model_.get())
      ->tree_model()
      ->GetClosestCollapsedAncestor(id);
}

const tree_tab::TreeTabNodeId*
BraveBrowserTabStripController::GetTreeTabNodeIdForGroup(
    tab_groups::TabGroupId group_id) const {
  return static_cast<BraveTabStripModel*>(model_.get())
      ->GetTreeTabNodeIdForGroup(group_id);
}

bool BraveBrowserTabStripController::IsCommandEnabledForTab(
    TabStripModel::ContextMenuCommand command_id,
    const Tab* tab) {
  return IsContextMenuCommandEnabled(tab->tab_handle().Get(), command_id);
}

void BraveBrowserTabStripController::ExecuteContextMenuCommand(
    tabs::TabInterface* tab,
    TabStripModel::ContextMenuCommand command_id,
    int event_flags) {
  const int index = model_->GetIndexOfTab(tab);
  if (!model_->ContainsIndex(index)) {
    return;
  }

  // This tab close customization targets only for split |tab|.
  // When select close tab from context menu, we want to close
  // only that split tab instead of both tabs in split.
  // Upstream closes both but we don't want that behavior.
  // As this customization could cause unexpected tab closing
  // behavior, apply strictly in some specific situations.
  // Follow upstream behavior in all other cases.
  // We can add other specific situations when user want to.
  const auto split_id = model_->GetSplitForTab(index);
  if (command_id == TabStripModel::CommandCloseTab && split_id.has_value()) {
    // If |tab| is split and selection size is 1, it means split tab that
    // contains |tab| is inactive and the active tab is normal. Close |tab|.
    if (model_->selection_model().size() == 1) {
      tab->Close();
      return;
    }

    // If only single split tab is activated,
    // selection size is 2 as because upstream puts both tabs
    // in single split view as selected. In this situation, |tab|
    // could be in that active split view or not. Close |tab|.
    const tabs::TabInterface* active_tab = model_->GetActiveTab();
    if (active_tab && active_tab->IsSplit() &&
        model_->selection_model().size() == 2) {
      tab->Close();
      return;
    }
  }

  // Use if clause to prevent enumeration values not handled in switch errors.
  if (command_id == TabStripModel::CommandRestoreTab) {
    chrome::RestoreTab(GetBrowserWindowInterface());
    return;
  }

  if (command_id == TabStripModel::CommandBookmarkAllTabs) {
    chrome::BookmarkAllTabs(GetBrowserWindowInterface());
    return;
  }

  if (command_id == TabStripModel::CommandShowVerticalTabs) {
    // Go through the command so that a toggle in fullscreen is handled the
    // same way as the keyboard shortcut (see BraveBrowserCommandController).
    chrome::ExecuteCommand(GetBrowserWindowInterface(),
                           IDC_TOGGLE_VERTICAL_TABS);
    return;
  }

  if (command_id == TabStripModel::CommandToggleTabMuted) {
    auto* model = static_cast<BraveTabStripModel*>(model_.get());
    auto indices = model->GetTabIndicesForCommandAt(index);
    std::vector<content::WebContents*> contentses;
    std::transform(
        indices.begin(), indices.end(), std::back_inserter(contentses),
        [&model](int index) { return model->GetWebContentsAt(index); });

    const auto all_muted = model->GetAllTabsMuted(indices);
    for (auto* contents : contentses) {
      SetTabAudioMuted(contents, !all_muted, TabMutedReason::kAudioIndicator,
                       /*extension_id=*/std::string());
    }
    return;
  }

  if (command_id == TabStripModel::CommandBringAllTabsToThisWindow) {
    brave::BringAllTabs(GetBrowserWindowInterface());
    return;
  }

  if (command_id == TabStripModel::CommandCloseDuplicateTabs) {
    brave::CloseDuplicatesOfActiveTab(GetBrowserWindowInterface());
    return;
  }

  BrowserTabStripController::ExecuteContextMenuCommand(tab, command_id,
                                                       event_flags);
}

bool BraveBrowserTabStripController::IsContextMenuCommandChecked(
    TabStripModel::ContextMenuCommand command_id) {
  if (command_id == TabStripModel::CommandShowVerticalTabs) {
    return VerticalTabController::From(GetBrowserWindowInterface())
        ->ShouldShowBraveVerticalTabs();
  }

  return BrowserTabStripController::IsContextMenuCommandChecked(command_id);
}

bool BraveBrowserTabStripController::IsContextMenuCommandEnabled(
    tabs::TabInterface* tab,
    TabStripModel::ContextMenuCommand command_id) {
  const int index = model_->GetIndexOfTab(tab);
  if (!model_->ContainsIndex(index)) {
    return false;
  }

  // Use if clause to prevent enumeration values not handled in switch errors.
  if (command_id == TabStripModel::CommandRestoreTab) {
    auto* restore_service = TabRestoreServiceFactory::GetForProfile(
        GetBrowserWindowInterface()->GetProfile());
    return restore_service && (!restore_service->IsLoaded() ||
                               !restore_service->entries().empty());
  }

  if (command_id == TabStripModel::CommandBookmarkAllTabs) {
    return browser_defaults::bookmarks_enabled &&
           chrome::CanBookmarkAllTabs(GetBrowserWindowInterface());
  }

  if (command_id == TabStripModel::CommandToggleTabMuted) {
    auto* model = static_cast<BraveTabStripModel*>(model_.get());
    for (const auto& i : model->GetTabIndicesForCommandAt(index)) {
      if (!model_->GetWebContentsAt(i)->GetLastCommittedURL().is_empty()) {
        return true;
      }
    }
    return false;
  }

  if (command_id == TabStripModel::CommandCloseDuplicateTabs) {
    return brave::HasDuplicatesOfActiveTab(GetBrowserWindowInterface());
  }

  if (command_id == TabStripModel::CommandShowVerticalTabs) {
    return chrome::IsCommandEnabled(GetBrowserWindowInterface(),
                                    IDC_TOGGLE_VERTICAL_TABS);
  }

  if (command_id == TabStripModel::CommandBringAllTabsToThisWindow ||
      command_id == TabStripModel::CommandOpenInContainer) {
    return true;
  }

  return BrowserTabStripController::IsContextMenuCommandEnabled(tab,
                                                                command_id);
}

std::unique_ptr<TabMenuModel>
BraveBrowserTabStripController::CreateTabMenuModel(
    ui::SimpleMenuModel::Delegate* delegate,
    TabMenuModelDelegate* tab_menu_model_delegate,
    TabStripModel* tab_strip_model,
    tabs::TabHandle context_tab) {
  return std::make_unique<BraveTabMenuModel>(delegate, tab_menu_model_delegate,
                                             tab_strip_model, context_tab);
}

void BraveBrowserTabStripController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  BrowserTabStripController::OnTabStripModelChanged(tab_strip_model, change,
                                                    selection);

  if (!ShouldShowTreeTabs()) {
    return;
  }

  if (selection.selection_changed()) {
    for (const auto& index : selection.new_model.selected_indices()) {
      auto node = tabstrip_->tab_at(index)->tree_tab_node();
      if (!node) {
        // If newly selected tabs are newly created, they don't have a tree tab
        // node yet, so we skip it here. In this case, OnTreeTabChanged will be
        // called later with kNodeCreated type.
        continue;
      }

      if (IsInCollapsedTreeTabNode(*node)) {
        ExpandAllCollapsedAncestors(*node);
      }
    }
  }
}

void BraveBrowserTabStripController::OnTreeTabChanged(
    const TreeTabChange& change) {
  switch (change.type) {
    case TreeTabChange::Type::kNodeCreated: {
      const auto& created_change = change.GetCreatedChange();
      std::vector<const tabs::TabInterface*> tabs =
          created_change.node->GetTabs();
      for (const tabs::TabInterface* tab : tabs) {
        auto index = model_->GetIndexOfTab(tab);
        // The deferred kNodeCreated notification (via PostTask) can fire
        // while model and tab strip views are out of sync — the tab may
        // have no model index, or the view at that index may not exist yet.
        if (index == TabStripModel::kNoTab ||
            index >= tabstrip_->GetTabCount()) {
          continue;
        }
        auto* tab_view = tabstrip_->tab_at(index);
        tab_view->set_tree_tab_node(change.id);

        if (IsActiveTab(index) && IsInCollapsedTreeTabNode(change.id)) {
          ExpandAllCollapsedAncestors(change.id);
        }
      }
      static_cast<BraveTabStrip*>(tabstrip_.get())
          ->InvalidateTabContainerLayout();
      break;
    }
    case TreeTabChange::Type::kNodeWillBeDestroyed: {
      std::vector<const tabs::TabInterface*> tabs =
          change.GetWillBeDestroyedChange().node->GetTabs();
      for (const tabs::TabInterface* tab : tabs) {
        auto index = model_->GetIndexOfTab(tab);
        // The tab might have already been removed from the model when the
        // TreeTabNode is being destroyed (e.g., during group removal).
        // Or tab could be in detached state during group creation. In this
        // case, the BraeTabStrip::AddTabToGroup() will clear the node id by
        // itself, as this controller have multiple places to clear the node id.
        if (index == TabStripModel::kNoTab) {
          continue;
        }

        auto* tab_view = tabstrip_->tab_at(index);
        tab_view->set_tree_tab_node(std::nullopt);
      }
      static_cast<BraveTabStrip*>(tabstrip_.get())
          ->InvalidateTabContainerLayout();
      break;
    }
    case TreeTabChange::Type::kNodeCollapsedStateChanged: {
      const auto& collapsed_state_changed_change =
          change.GetCollapsedStateChangedChange();
      for (const tabs::TabInterface* tab :
           collapsed_state_changed_change.node->GetTabs()) {
        auto index = model_->GetIndexOfTab(tab);
        CHECK_NE(index, TabStripModel::kNoTab);
        static_cast<BraveTab*>(tabstrip_->tab_at(index))
            ->UpdateTreeToggleButtonIcon();
      }
      static_cast<BraveTabStrip*>(tabstrip_.get())
          ->InvalidateTabContainerLayout();
      break;
    }
    case TreeTabChange::Type::kNodeReparented:
      break;
    case TreeTabChange::Type::kNodeChildrenChanged: {
      const tabs::TreeTabNode* node = GetTreeTabNode(change.id);
      if (!node) {
        break;
      }
      for (const tabs::TabInterface* tab : node->GetTabs()) {
        const int index = model_->GetIndexOfTab(tab);
        if (index != TabStripModel::kNoTab &&
            index < tabstrip_->GetTabCount()) {
          auto* tab_view = tabstrip_->tab_at(index);
          tab_view->InvalidateLayout();
        }
      }
      views::AsViewClass<BraveTabStrip>(tabstrip_.get())
          ->InvalidateTabContainerLayout();
      break;
    }
    case TreeTabChange::Type::kTreeInitialized:
    case TreeTabChange::Type::kTreeDestroyed:
      // Handled by RootTabCollectionNode.
      break;
  }
}

void BraveBrowserTabStripController::SelectTab(int model_index,
                                               const ui::Event& event) {
  auto* brave_model = static_cast<BraveTabStripModel*>(model_.get());
  if (!brave_model->tree_model() ||
      model_index < model_->IndexOfFirstNonPinnedTab()) {
    BrowserTabStripController::SelectTab(model_index, event);
    return;
  }

  // Tab::OnMousePressed() and Tab::OnMouseReleased() both funnel a plain
  // (unmodified) click through SelectTab(): press calls it for a
  // not-yet-selected tab, and release always calls it when no drag occurred,
  // to reset a stale multi-selection down to just the clicked tab. Expanding
  // a tree-tab parent's selection to its whole subtree needs to happen for
  // both, so a subsequent drag (which reads the live selection at press time)
  // carries the subtree along, and the expansion isn't immediately undone by
  // the no-drag reset on release. Other callers of SelectTab() (keyboard,
  // touch, context menu, tests) keep the default single-tab behavior.
  // The possible scenarios are:
  // 1. Click on a not-yet-selected tab: SelectTab() is called TWICE for the
  //    same physical click - once on press (expanding the subtree), and
  //    again on release right afterward (since release always fires when no
  //    drag occurred). Without tree_tab_subtree_expanded_on_press_index_,
  //    that second call can't tell "I'm the tail end of the click
  //    that just expanded this subtree" apart from "I'm a separate, later
  //    click on an already-selected subtree" - both look identical from
  //    here - so it would misread its own press-time expansion as a
  //    deliberate second click and collapse it right back.
  //    - If the user instead starts dragging after the press, only the press
  //      call happens (release's SelectTab() call is skipped when a real
  //      drag completes), so the whole subtree is already selected by the
  //      time the drag reads the live selection.
  // 2. Click on an already-selected tab: press is skipped entirely (Tab::
  //    OnMousePressed() only calls SelectTab() for a not-yet-selected tab),
  //    so only the release call happens, and it toggles the subtree
  //    selection on/off.
  //    - Press on an already-selected tab and then dragging away doesn't
  //      call SelectTab() at all, so the selection is left untouched.
  const bool is_plain_mouse_click =
      event.type() == ui::EventType::kMousePressed ||
      event.type() == ui::EventType::kMouseReleased;

  // Consumed at most once: read whatever the previous call left behind, then
  // clear it so it can't leak into some unrelated later call (e.g. if a real
  // drag intervenes and the paired release never arrives).
  const std::optional<int> expanded_on_previous_press =
      tree_tab_subtree_expanded_on_press_index_;
  tree_tab_subtree_expanded_on_press_index_.reset();

  std::vector<int> descendant_indices;
  bool subtree_already_selected = false;
  int resolved_index = model_index;
  if (is_plain_mouse_click) {
    // Resolve to the tab this call will actually activate (a split's last-
    // active member), matching BrowserTabStripController::SelectTab()'s own
    // redirect, so we consider the right tab's tree-tab descendants.
    if (std::optional<split_tabs::SplitTabId> split_id =
            tabstrip_->tab_at(model_index)->split();
        split_id.has_value()) {
      resolved_index =
          split_tabs::GetIndexOfLastActiveTab(model_, split_id.value());
    }

    descendant_indices =
        brave_model->GetTreeTabDescendantIndices(resolved_index);
    if (!descendant_indices.empty()) {
      if (event.type() == ui::EventType::kMouseReleased &&
          expanded_on_previous_press == resolved_index) {
        // This release is the second half of the same click that already
        // expanded the subtree on press moments ago - not a deliberate,
        // separate second click. Don't treat it as a toggle-off.
        subtree_already_selected = false;
      } else {
        // If the whole subtree is already selected (e.g. a second, unmodified
        // click on a tree node that was already selected together with its
        // descendants), collapse the selection back down to just the clicked
        // tab instead of re-expanding it.
        subtree_already_selected =
            model_->IsTabSelected(resolved_index) &&
            std::ranges::all_of(descendant_indices, [this](int i) {
              return model_->IsTabSelected(i);
            });
      }
    }
  }

  BrowserTabStripController::SelectTab(model_index, event);

  if (descendant_indices.empty() || subtree_already_selected) {
    return;
  }

  absl::flat_hash_set<tabs::TabInterface*> descendant_tabs;
  for (int descendant_index : descendant_indices) {
    descendant_tabs.insert(model_->GetTabAtIndex(descendant_index));
  }

  tabs::TabStripModelSelectionState new_selection = model_->selection_model();
  new_selection.AppendTabsToSelection(std::unordered_set<tabs::TabInterface*>(
      descendant_tabs.begin(), descendant_tabs.end()));
  model_->SetSelectionFromModel(std::move(new_selection));

  if (event.type() == ui::EventType::kMousePressed) {
    tree_tab_subtree_expanded_on_press_index_ = resolved_index;
  }
}

bool BraveBrowserTabStripController::ShouldShowTreeTabs() {
  if (!base::FeatureList::IsEnabled(tabs::kBraveTreeTab)) {
    return false;
  }

  if (!VerticalTabController::From(GetBrowserWindowInterface())
           ->ShouldShowBraveVerticalTabs()) {
    return false;
  }

  return GetBrowserWindowInterface()->GetProfile()->GetPrefs()->GetBoolean(
      brave_tabs::kTreeTabsEnabled);
}

void BraveBrowserTabStripController::ExpandAllCollapsedAncestors(
    const tree_tab::TreeTabNodeId& id) {
  while (IsInCollapsedTreeTabNode(id)) {
    const auto* collapsed_ancestor = GetClosestCollapsedAncestor(id);
    CHECK(collapsed_ancestor);

    // Note that we need to copy the ancestor ID as |collapsed_ancestor| is
    // going to be invalidated after SetTreeTabNodeCollapsed(false).
    auto target_ancestor = *collapsed_ancestor;
    SetTreeTabNodeCollapsed(target_ancestor, false);
  }
}

// Duplicate tab highlight promo hooks, forward-declared by
// chromium_src/chrome/browser/ui/views/user_education/
// browser_user_education_service.cc.
namespace brave_tabs {

namespace {

const BraveTab* GetBraveTab(const ui::TrackedElement* element) {
  const auto* view_element = element->AsA<views::TrackedElementViews>();
  return view_element ? views::AsViewClass<BraveTab>(view_element->view())
                      : nullptr;
}

}  // namespace

ui::TrackedElement* GetDuplicateTabHighlightPromoAnchor(
    const ui::ElementTracker::ElementList& elements) {
  for (ui::TrackedElement* element : elements) {
    if (const BraveTab* tab = GetBraveTab(element);
        tab && tab->is_duplicate_highlight_promo_anchor()) {
      return element;
    }
  }
  return nullptr;
}

user_education::HelpBubbleArrow GetDuplicateTabHighlightPromoArrow(
    const ui::TrackedElement* anchor_element) {
  const BraveTab* tab = GetBraveTab(anchor_element);
  auto* vtc = tab ? VerticalTabController::From(
                        tab->controller()->GetBrowserWindowInterface())
                  : nullptr;
  if (!vtc || !vtc->ShouldShowBraveVerticalTabs()) {
    return user_education::HelpBubbleArrow::kTopCenter;
  }
  // Point sideways at vertical tabs, from the web contents side.
  return vtc->IsVerticalTabOnRight()
             ? user_education::HelpBubbleArrow::kRightCenter
             : user_education::HelpBubbleArrow::kLeftCenter;
}

void EnableDuplicateTabHighlight(BrowserWindowInterface* browser) {
  if (browser) {
    browser->GetProfile()->GetPrefs()->SetBoolean(kDuplicateTabShimmerEnabled,
                                                  true);
  }
}

}  // namespace brave_tabs
