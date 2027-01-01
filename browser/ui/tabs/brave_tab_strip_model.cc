/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/brave_tab_strip_model.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

#include "base/containers/span.h"
#include "base/notreached.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/brave_tree_tab_strip_collection_delegate.h"
#include "brave/browser/ui/tabs/public/tab_cycling_controller.h"
#include "brave/browser/ui/tabs/tree_tab_model.h"
#include "brave/components/tabs/public/brave_tab_strip_collection.h"
#include "brave/components/tabs/public/tree_tab_node.h"
#include "brave/components/tabs/public/tree_tab_node_tab_collection.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "components/tabs/public/tab_strip_collection.h"
#include "components/tabs/public/unpinned_tab_collection.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/models/list_selection_model.h"
#include "ui/gfx/range/range.h"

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

// Returns the tree nodes of the tabs at |moved_indices| that are moved
// independently, i.e. whose parent node isn't moved together, in order.
std::vector<tabs::TabCollection*> GetIndependentlyMovedTreeNodes(
    const TabStripModel& model,
    const std::vector<int>& moved_indices) {
  std::vector<tabs::TabCollection*> nodes;
  for (int index : moved_indices) {
    auto* node =
        tabs::TreeTabNodeTabCollection::GetNearestTreeTabNodeCollection(
            model.GetTabAtIndex(index));
    CHECK(node);
    auto* parent = node->GetParentCollection();
    const bool moved_with_parent =
        parent->type() == tabs::TabCollection::Type::TREE_NODE &&
        std::ranges::contains(
            moved_indices,
            model.GetIndexOfTab(parent->GetTabAtIndexRecursive(0)));
    if (!moved_with_parent && (nodes.empty() || nodes.back() != node)) {
      nodes.push_back(node);
    }
  }
  CHECK(!nodes.empty());
  return nodes;
}

// Returns whether |nodes| are consecutive children of the same parent.
bool AreConsecutiveSiblings(const std::vector<tabs::TabCollection*>& nodes) {
  tabs::TabCollection* parent = nodes.front()->GetParentCollection();
  const size_t first_index =
      parent->GetIndexOfCollection(nodes.front()).value();
  for (size_t i = 1; i < nodes.size(); ++i) {
    if (nodes[i]->GetParentCollection() != parent ||
        parent->GetIndexOfCollection(nodes[i]) != first_index + i) {
      return false;
    }
  }
  return true;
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

base::AutoReset<std::optional<TreeTabDragTarget>>
BraveTabStripModel::ScopedTreeTabDragTarget(TreeTabDragTarget target) {
  CHECK(tree_tab_model_);
  // The delegate is always a BraveTreeTabStripCollectionDelegate while tree
  // tabs are built.
  auto* delegate = static_cast<BraveTreeTabStripCollectionDelegate*>(
      contents_data()->delegate());
  CHECK(delegate);
  return delegate->SetPendingDragTargetForScope(target);
}

std::vector<int> BraveTabStripModel::GetGroupOrSelectedTabIndices(
    std::optional<tab_groups::TabGroupId> group) const {
  std::vector<int> indices;
  if (group) {
    const gfx::Range range = group_model()->GetTabGroup(*group)->ListTabs();
    for (size_t i = range.start(); i < range.end(); ++i) {
      indices.push_back(static_cast<int>(i));
    }
  } else {
    for (size_t index :
         selection_model().GetListSelectionModel().selected_indices()) {
      indices.push_back(static_cast<int>(index));
    }
  }
  CHECK(!indices.empty());
  return indices;
}

bool BraveTabStripModel::IsTreeTabDragTargetSatisfied(
    const TreeTabDragTarget& drag_target,
    std::optional<tab_groups::TabGroupId> dragged_group) {
  // Mirrors BraveTreeTabStripCollectionDelegate::GetDragTargetInsertionPoint():
  // the delegate inserts the moved nodes as consecutive siblings, so check that
  // they are and that they're next to where |drag_target| points.
  CHECK(tree_tab_model_);
  const std::vector<int> dragged_indices =
      GetGroupOrSelectedTabIndices(dragged_group);
  // The hint is never set for pinned tabs.
  CHECK(!IsTabPinned(dragged_indices.front()));

  const std::vector<tabs::TabCollection*> moved_nodes =
      GetIndependentlyMovedTreeNodes(*this, dragged_indices);
  if (!AreConsecutiveSiblings(moved_nodes)) {
    return false;
  }
  tabs::TabCollection* parent = moved_nodes.front()->GetParentCollection();
  const size_t first_index =
      parent->GetIndexOfCollection(moved_nodes.front()).value();
  const size_t last_index = first_index + moved_nodes.size() - 1;

  const tabs::TabInterface* target_tab = drag_target.target.Get();
  if (!target_tab) {
    // Top-level nodes at the end of the strip.
    CHECK_EQ(drag_target.hint, TreeTabDragHint::kSibling);
    return parent == contents_data()->unpinned_collection() &&
           last_index + 1 == parent->ChildCount();
  }

  CHECK(!IsTabPinned(GetIndexOfTab(target_tab)));
  auto* target_node =
      tabs::TreeTabNodeTabCollection::GetNearestTreeTabNodeCollection(
          target_tab);
  CHECK(target_node);
  // Returns whether |target_node| is the sibling at |index| of the moved nodes.
  const auto is_target_node_at = [&](size_t index) {
    return target_node->GetParentCollection() == parent &&
           parent->GetIndexOfCollection(target_node) == index;
  };

  if (GetIndexOfTab(target_tab) > dragged_indices.front()) {
    // The target is below: the moved nodes are placed right before it.
    CHECK_EQ(drag_target.hint, TreeTabDragHint::kSibling);
    return is_target_node_at(last_index + 1);
  }

  switch (drag_target.hint) {
    case TreeTabDragHint::kChild:
      return parent == target_node && first_index == 1;
    case TreeTabDragHint::kSibling:
      return first_index > 0 && is_target_node_at(first_index - 1);
  }
  NOTREACHED();
}

void BraveTabStripModel::MoveTreeTabDraggedTabsInPlace(
    std::optional<tab_groups::TabGroupId> dragged_group) {
  CHECK(tree_tab_model_);
  if (dragged_group) {
    // MoveGroupTo() does nothing when the index doesn't change.
    MoveGroupToImpl(
        *dragged_group,
        static_cast<int>(
            group_model()->GetTabGroup(*dragged_group)->ListTabs().start()));
    return;
  }
  MoveSelectedTabsTo(static_cast<int>(*selection_model()
                                           .GetListSelectionModel()
                                           .selected_indices()
                                           .begin()),
                     std::nullopt);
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

std::optional<int> BraveTabStripModel::DetermineNewSelectedIndexExcluding(
    tabs::TabInterface* tab,
    content::WebContents* excluded_contents) const {
  return DetermineNewSelectedIndex(tab, [this, excluded_contents](int index) {
    return GetWebContentsAt(index) != excluded_contents;
  });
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
  if (!tree_tab_model_) {
    return nullptr;
  }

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
