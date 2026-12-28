/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/brave_tab_strip_model.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/brave_tree_tab_strip_collection_delegate.h"
#include "brave/browser/ui/tabs/public/tab_cycling_controller.h"
#include "brave/browser/ui/tabs/tree_tab_model.h"
#include "brave/components/tabs/public/brave_tab_strip_collection.h"
#include "brave/components/tabs/public/tree_tab_node.h"
#include "brave/components/tabs/public/tree_tab_node_tab_collection.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/tab_collection.h"
#include "components/tabs/public/tab_interface.h"
#include "components/tabs/public/tab_strip_collection.h"
#include "components/tabs/public/unpinned_tab_collection.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/models/list_selection_model.h"

namespace {

void CycleMRUTab(TabStripModel& model,
                 TabCyclingController::Direction direction,
                 TabStripUserGestureDetails detail) {
  auto* browser = model.delegate()->GetBrowserWindowInterface();
  // WebUI browser windows have no tab cycling controller.
  auto* controller = browser ? TabCyclingController::From(browser) : nullptr;
  if (!controller) {
    return;
  }

  if (tabs::TabInterface* tab = controller->AdvanceCycle(direction)) {
    model.ActivateTab(tab, detail);
  }
}

}  // namespace

BraveTabStripModel::BraveTabStripModel(
    TabStripModelDelegate* delegate,
    Profile* profile,
    TabGroupModelFactory* group_model_factory)
    : TabStripModel(delegate, profile, group_model_factory) {
  if (base::FeatureList::IsEnabled(tabs::kBraveTreeTab) &&
      delegate->IsNormalWindow()) {
    // Replace the default TabStripCollection with Brave's version
    contents_data_ = std::make_unique<tabs::BraveTabStripCollection>();

    tree_tabs_enabled_.Init(
        brave_tabs::kTreeTabsEnabled, profile->GetPrefs(),
        base::BindRepeating(&BraveTabStripModel::OnTreeTabRelatedPrefChanged,
                            base::Unretained(this)));
    if (tabs::IsUpstreamVerticalTabsForceEnabled()) {
      upstream_vertical_tabs_enabled_.Init(
          prefs::kVerticalTabsEnabled, profile->GetPrefs(),
          base::BindRepeating(&BraveTabStripModel::OnTreeTabRelatedPrefChanged,
                              base::Unretained(this)));
    } else {
      brave_vertical_tabs_enabled_.Init(
          prefs::kBraveVerticalTabsEnabled, profile->GetPrefs(),
          base::BindRepeating(&BraveTabStripModel::OnTreeTabRelatedPrefChanged,
                              base::Unretained(this)));
    }
    OnTreeTabRelatedPrefChanged();
  }
}

BraveTabStripModel::~BraveTabStripModel() = default;

void BraveTabStripModel::SetTreeTabNodeCollapsed(
    const tree_tab::TreeTabNodeId& id,
    bool collapsed) {
  if (!tree_tab_model_) {
    return;
  }

  if (tree_tab_model_->SetCollapsed(id, collapsed)) {
    auto* node = tree_tab_model_->GetNode(id);
    CHECK(node);
    auto change =
        TreeTabChange(id, TreeTabChange::CollapsedStateChangedChange(*node));
    observers_.Notify(&TabStripModelObserver::OnTreeTabChanged, change);
  }
}

std::vector<int> BraveTabStripModel::GetTreeTabDescendantIndices(int index) {
  if (!tree_tab_model_) {
    return {};
  }

  auto* node_collection =
      tabs::TreeTabNodeTabCollection::GetTreeTabNodeCollection(
          GetTabAtIndex(index));
  if (!node_collection) {
    return {};
  }

  std::vector<tree_tab::TreeTabNodeId> descendant_ids;
  node_collection->node().CollectDescendantIds(descendant_ids);

  std::vector<int> descendant_indices;
  for (const auto& id : descendant_ids) {
    auto* node = tree_tab_model_->GetNode(id);
    if (!node) {
      continue;
    }
    for (const tabs::TabInterface* descendant_tab : node->GetTabs()) {
      const int descendant_index = GetIndexOfTab(descendant_tab);
      if (descendant_index != TabStripModel::kNoTab) {
        descendant_indices.push_back(descendant_index);
      }
    }
  }
  return descendant_indices;
}

bool BraveTabStripModel::IsOnlyActiveTabAndTreeDescendantsSelected() {
  const auto& selected_indices =
      selection_model().GetListSelectionModel().selected_indices();
  CHECK(!selected_indices.empty());

  // When automatically selecting a tree tab, active index should be the
  // smallest index of selected indices
  if (active_index() != static_cast<int>(*selected_indices.begin())) {
    return false;
  }

  const std::vector<int> descendant_indices =
      GetTreeTabDescendantIndices(active_index());
  if (descendant_indices.empty()) {
    return false;
  }

  base::flat_set<size_t> expected_indices(descendant_indices.begin(),
                                          descendant_indices.end());

  expected_indices.insert(active_index());
  return selected_indices == expected_indices;
}

void BraveTabStripModel::SetTreeTabSubtreeSelectedOnPress(
    tabs::TabHandle handle) {
  tree_tab_subtree_selected_on_press_ = handle;
}

std::optional<tabs::TabHandle>
BraveTabStripModel::TakeTreeTabSubtreeSelectedOnPress() {
  return std::exchange(tree_tab_subtree_selected_on_press_, std::nullopt);
}

void BraveTabStripModel::CycleToNextMRUTab(TabStripUserGestureDetails detail) {
  CycleMRUTab(*this, TabCyclingController::Direction::kNext, detail);
}

void BraveTabStripModel::CycleToPreviousMRUTab(
    TabStripUserGestureDetails detail) {
  CycleMRUTab(*this, TabCyclingController::Direction::kPrevious, detail);
}

std::vector<int> BraveTabStripModel::GetTabIndicesForCommandAt(int tab_index) {
  return TabStripModel::GetIndicesForCommand(tab_index);
}

tabs::TabInterface* BraveTabStripModel::DetermineReplacementTabExcluding(
    tabs::TabInterface* tab,
    content::WebContents* excluded_contents) const {
  auto is_eligible = [this, excluded_contents](int index) {
    return GetWebContentsAt(index) != excluded_contents;
  };

  // The block of tabs that is leaving, as DetermineNewSelectedIndex() sees it.
  int block_start = GetIndexOfTab(tab);
  int block_size = 1;
  std::optional<int> new_index;
  if (const std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
    // A split leaves as a whole, and the same-collection preference in
    // DetermineNewSelectedIndex() answers with a split sibling without
    // consulting the eligibility predicate - so excluding the other halves by
    // contents would not work. Asking about the split's collection is what
    // keeps them out of the answer.
    tabs::TabCollection* collection =
        contents_data_->GetSplitTabCollection(split.value());
    block_start = GetIndexOfTab(collection->GetTabAtIndexRecursive(0));
    block_size = static_cast<int>(collection->TabCountRecursive());
    new_index = DetermineNewSelectedIndex(collection, is_eligible);
  } else {
    new_index = DetermineNewSelectedIndex(tab, is_eligible);
  }

  if (!new_index.has_value()) {
    return nullptr;
  }

  // DetermineNewSelectedIndex() returns an index valid once the block has
  // actually been removed - this runs before that removal, while the block is
  // still in the strip, so indices at or after it are still |block_size|
  // higher than the returned value.
  const int current_index = new_index.value() >= block_start
                                ? new_index.value() + block_size
                                : new_index.value();
  tabs::TabInterface* replacement = GetTabAtIndex(current_index);

  // The last-resort fallback picks a neighbour without consulting the
  // eligibility predicate, so it can still land on |excluded_contents| - which
  // is what happens when the block is everything else in the strip.
  return replacement->GetContents() == excluded_contents ? nullptr
                                                         : replacement;
}

bool BraveTabStripModel::GetAllTabsMuted(
    const std::vector<int>& indices) const {
  return std::all_of(indices.begin(), indices.end(), [this](int index) {
    return GetWebContentsAt(index)->IsAudioMuted();
  });
}

void BraveTabStripModel::CloseTabs(base::span<int> indices,
                                   uint32_t close_types) {
  std::vector<content::WebContents*> contentses;
  for (const auto& index : indices) {
    contentses.push_back(GetWebContentsAt(index));
  }
  TabStripModel::CloseTabs(contentses, close_types);
}

void BraveTabStripModel::OnTreeTabRelatedPrefChanged() {
  const bool should_build_tree_tabs =
      *tree_tabs_enabled_ && (tabs::IsUpstreamVerticalTabsForceEnabled()
                                  ? *upstream_vertical_tabs_enabled_
                                  : *brave_vertical_tabs_enabled_);
  // Either vertical tabs pref can change without changing the result.
  if (should_build_tree_tabs == !!tree_tab_model_) {
    return;
  }

  if (should_build_tree_tabs) {
    BuildTreeTabs();
  } else {
    FlattenTreeTabs();
  }
}

void BraveTabStripModel::BuildTreeTabs() {
  CHECK(base::FeatureList::IsEnabled(tabs::kBraveTreeTab));
  CHECK(!tree_tab_model_);
  tree_tab_model_ = std::make_unique<TreeTabModel>();

  tree_tab_node_created_subscription_ =
      std::make_unique<base::CallbackListSubscription>(
          tree_tab_model_->RegisterAddTreeTabNodeCallback(
              base::BindRepeating(&BraveTabStripModel::NotifyTreeTabNodeCreated,
                                  base::Unretained(this))));

  tree_tab_node_will_be_destroyed_subscription_ =
      std::make_unique<base::CallbackListSubscription>(
          tree_tab_model_->RegisterWillRemoveTreeTabNodeCallback(
              base::BindRepeating(
                  &BraveTabStripModel::NotifyTreeTabNodeWillBeDestroyed,
                  base::Unretained(this))));

  tree_tab_node_moved_subscription_ =
      std::make_unique<base::CallbackListSubscription>(
          tree_tab_model_->RegisterMovedTreeTabNodeCallback(base::BindRepeating(
              &BraveTabStripModel::NotifyTreeTabNodeReparented,
              base::Unretained(this))));

  tree_tab_node_children_changed_subscription_ =
      std::make_unique<base::CallbackListSubscription>(
          tree_tab_model_->RegisterTreeTabNodeChildrenChangedCallback(
              base::BindRepeating(
                  &BraveTabStripModel::NotifyTreeTabNodeChildrenChanged,
                  base::Unretained(this))));

  contents_data()->SetDelegate(
      std::make_unique<BraveTreeTabStripCollectionDelegate>(
          *contents_data(), tree_tab_model_->GetWeakPtr()));

  auto change = TreeTabChange(TreeTabChange::kTreeInitialized,
                              tree_tab::TreeTabNodeId::CreateEmpty(), nullptr);
  observers_.Notify(&TabStripModelObserver::OnTreeTabChanged, change);
}

void BraveTabStripModel::FlattenTreeTabs() {
  CHECK(base::FeatureList::IsEnabled(tabs::kBraveTreeTab));

  if (!tree_tab_model_) {
    return;
  }

  contents_data()->SetDelegate(nullptr);
  tree_tab_node_will_be_destroyed_subscription_.reset();
  tree_tab_node_created_subscription_.reset();
  tree_tab_node_moved_subscription_.reset();
  tree_tab_node_children_changed_subscription_.reset();
  tree_tab_model_.reset();

  auto change = TreeTabChange(TreeTabChange::kTreeDestroyed,
                              tree_tab::TreeTabNodeId::CreateEmpty(), nullptr);
  observers_.Notify(&TabStripModelObserver::OnTreeTabChanged, change);
}

void BraveTabStripModel::NotifyTreeTabNodeCreated(
    const tabs::TreeTabNode& node) {
  auto change = TreeTabChange(node.id(), TreeTabChange::CreatedChange(node));
  for (auto& observer : observers_) {
    observer.OnTreeTabChanged(change);
  }
}

void BraveTabStripModel::NotifyTreeTabNodeWillBeDestroyed(
    const tree_tab::TreeTabNodeId& id) {
  auto* node = tree_tab_model_->GetNode(id);
  CHECK(node);
  auto change = TreeTabChange(id, TreeTabChange::WillBeDestroyedChange(*node));
  for (auto& observer : observers_) {
    observer.OnTreeTabChanged(change);
  }
}

void BraveTabStripModel::NotifyTreeTabNodeReparented(
    const tree_tab::TreeTabNodeId& id) {
  auto* node = tree_tab_model_->GetNode(id);
  if (!node) {
    return;
  }
  auto change = TreeTabChange(id, TreeTabChange::ReparentedChange(*node));
  observers_.Notify(&TabStripModelObserver::OnTreeTabChanged, change);
}

void BraveTabStripModel::NotifyTreeTabNodeChildrenChanged(
    const tree_tab::TreeTabNodeId& id) {
  auto change = TreeTabChange(TreeTabChange::kNodeChildrenChanged, id, nullptr);
  observers_.Notify(&TabStripModelObserver::OnTreeTabChanged, change);
}

const tree_tab::TreeTabNodeId* BraveTabStripModel::GetTreeTabNodeIdForGroup(
    tab_groups::TabGroupId group_id) const {
  return static_cast<const tabs::BraveTabStripCollection*>(contents_data_.get())
      ->GetTreeTabNodeIdForGroup(group_id);
}

tabs::TabStripCollection&
BraveTabStripModel::GetTabStripCollectionForTesting() {
  return *contents_data_;
}

void BraveTabStripModel::SetSplitPinnedImplForTesting(
    split_tabs::SplitTabId split,
    bool pinned) {
  auto* split_collection = contents_data_->GetSplitTabCollection(split);
  CHECK(split_collection);
  TabStripModel::SetSplitPinnedImpl(split_collection, pinned);  // IN-TEST
}

std::vector<std::variant<std::unique_ptr<DetachedTab>,
                         std::unique_ptr<DetachedTabCollection>>>
BraveTabStripModel::DetachTabsAndCollectionsForInsertion(
    const std::vector<int>& tab_indices) {
  if (!tree_tab_model_) {
    return TabStripModel::DetachTabsAndCollectionsForInsertion(tab_indices);
  }

  // Hoisting non-selected children out of a moving tab's tree node can shift
  // tab positions (e.g. a hoisted child lands ahead of its former parent), so
  // `tab_indices` may no longer point at the originally-selected tabs once
  // this returns. Resolve the tabs first, then re-derive their indices from
  // the (possibly moved) tabs before detaching.
  const std::vector<tabs::TabInterface*> tabs = GetTabsAtIndices(tab_indices);
  contents_data_->PrepareTreeTabNodesForBatchDetach(tabs);

  std::vector<int> updated_indices;
  updated_indices.reserve(tabs.size());
  for (tabs::TabInterface* tab : tabs) {
    updated_indices.push_back(GetIndexOfTab(tab));
  }
  return TabStripModel::DetachTabsAndCollectionsForInsertion(updated_indices);
}
