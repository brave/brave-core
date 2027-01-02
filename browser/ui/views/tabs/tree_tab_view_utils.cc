/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/tree_tab_view_utils.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "brave/browser/ui/tabs/brave_tab_strip_model.h"
#include "brave/browser/ui/tabs/tree_tab_drag_hint.h"
#include "brave/browser/ui/tabs/tree_tab_model.h"
#include "brave/components/tabs/public/tree_tab_node.h"
#include "brave/components/tabs/public/tree_tab_node_tab_collection.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_selection_state.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/views/tabs/common/split_tab_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_collection_node.h"
#include "chrome/browser/ui/views/tabs/common/tab_drag_handler.h"
#include "chrome/browser/ui/views/tabs/common/tab_group_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_collection.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/abseil-cpp/absl/functional/overload.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace tree_tab_view_utils {

namespace {

// Same as the indentation of Brave's own vertical tab strip.
constexpr int kOffsetPerLevel = 20;

// How far, in DIPs, the dragged tabs should be moved up or down from the
// bottom of the tab above to become its sibling or child.
constexpr int kNestingZoneThreshold = 3;

void AppendUnwrappedChildren(
    const tabs::TabCollection& collection,
    std::vector<std::reference_wrapper<const tabs::Child>>& out) {
  for (const auto& child : collection.GetChildren()) {
    const auto* child_collection =
        std::get_if<std::unique_ptr<tabs::TabCollection>>(&child);
    if (child_collection &&
        (*child_collection)->type() == tabs::TabCollection::Type::TREE_NODE) {
      AppendUnwrappedChildren(**child_collection, out);
    } else {
      out.push_back(std::cref(child));
    }
  }
}

// Returns the tree tab node directly wrapping |node_data| (a tab, group or
// split). Returns nullptr if it's not wrapped by a tree tab node.
const tabs::TreeTabNode* GetTreeTabNode(const tabs::ConstChildPtr& node_data) {
  const tabs::TreeTabNodeTabCollection* tree_node_collection = std::visit(
      absl::Overload{
          [](const tabs::ConstDanglingUntriagedTabInterface& tab)
              -> const tabs::TreeTabNodeTabCollection* {
            if (!tab) {
              return nullptr;
            }
            return tabs::TreeTabNodeTabCollection::GetTreeTabNodeCollection(
                tab.get());
          },
          [](const tabs::ConstDanglingUntriagedTabCollection& collection)
              -> const tabs::TreeTabNodeTabCollection* {
            if (!collection) {
              return nullptr;
            }
            const tabs::TabCollection* parent =
                collection->GetParentCollection();
            if (parent &&
                parent->type() == tabs::TabCollection::Type::TREE_NODE) {
              return static_cast<const tabs::TreeTabNodeTabCollection*>(parent);
            }
            return nullptr;
          }},
      node_data);

  return tree_node_collection ? &tree_node_collection->node() : nullptr;
}

const TabCollectionNode* GetCollectionNodeForView(const views::View* view) {
  if (const auto* tab_view = views::AsViewClass<TabView>(view)) {
    return tab_view->collection_node();
  }
  if (const auto* group_view = views::AsViewClass<TabGroupView>(view)) {
    return group_view->collection_node();
  }
  if (const auto* split_view = views::AsViewClass<SplitTabView>(view)) {
    return split_view->collection_node();
  }
  return nullptr;
}

// Returns the first tab of |node| (a tab, group or split).
const tabs::TabInterface* GetFirstTabOfNode(const TabCollectionNode& node) {
  const tabs::ConstChildPtr data = node.GetNodeData();
  if (const auto* tab =
          std::get_if<tabs::ConstDanglingUntriagedTabInterface>(&data)) {
    return tab->get();
  }
  return std::get<tabs::ConstDanglingUntriagedTabCollection>(data)
      ->GetTabAtIndexRecursive(0);
}

// Returns whether |collection| has a tab that is not at |dragged_indices|.
bool HasUndraggedTab(const TabStripModel& model,
                     const std::vector<int>& dragged_indices,
                     const tabs::TabCollection& collection) {
  for (size_t i = 0; i < collection.TabCountRecursive(); ++i) {
    if (!std::ranges::contains(
            dragged_indices,
            model.GetIndexOfTab(collection.GetTabAtIndexRecursive(i)))) {
      return true;
    }
  }
  return false;
}

// Returns whether a child subtree of |node| has a tab that is not dragged.
bool HasUndraggedChildSubtree(const TabStripModel& model,
                              const std::vector<int>& dragged_indices,
                              const tabs::TreeTabNodeTabCollection& node) {
  return std::ranges::any_of(node.GetChildren(), [&](const auto& child) {
    const auto* child_collection =
        std::get_if<std::unique_ptr<tabs::TabCollection>>(&child);
    return child_collection &&
           (*child_collection)->type() ==
               tabs::TabCollection::Type::TREE_NODE &&
           HasUndraggedTab(model, dragged_indices, **child_collection);
  });
}

// Returns the index of the closest tab before |index| that isn't dragged, or
// kNoTab if there's none.
int GetClosestUndraggedTabIndexBefore(const std::vector<int>& dragged_indices,
                                      int index) {
  for (int i = index - 1; i >= 0; --i) {
    if (!std::ranges::contains(dragged_indices, i)) {
      return i;
    }
  }
  return TabStripModel::kNoTab;
}

// The visible row right above the drop position in a drag layout.
struct RowAbove {
  raw_ptr<const views::View> view;
  // Excludes the space of the dragged views, which the layout includes.
  gfx::Rect bounds;
};

// Returns the visible row right above |target| (or the end of the container
// when null) among the views that are not dragged, if any.
std::optional<RowAbove> GetRowAbove(TabDragHandler& drag_handler,
                                    const views::ProposedLayout& layout,
                                    const TabCollectionNode* target,
                                    int dragged_height) {
  std::optional<RowAbove> row;
  int offset = 0;
  for (const auto& child_layout : layout.child_layouts) {
    if (target && child_layout.child_view == target->view()) {
      break;
    }
    if (drag_handler.IsViewDragging(*child_layout.child_view)) {
      offset = dragged_height;
      continue;
    }
    if (child_layout.visible) {
      row = RowAbove{child_layout.child_view.get(), child_layout.bounds};
      row->bounds.Offset(0, -offset);
    }
  }
  if (row && row->bounds.height() <= 0) {
    return std::nullopt;
  }
  return row;
}

// Returns whether the dragged tabs should become the first child of
// |above_node| rather than its next sibling. |delta| is how far the dragged
// tabs are below the bottom of |above_node|'s row. The dragged tabs never
// become shallower than the tab above.
bool ShouldNestAsChild(const TabStripModel& model,
                       const std::vector<int>& dragged_indices,
                       const tabs::TreeTabNodeTabCollection& above_node,
                       const tabs::TreeTabNodeTabCollection& dragged_node,
                       int delta) {
  // A sibling can't be placed between the tab above and its children.
  // Undragged descendants of the dragged tabs stay in the subtree too.
  if (HasUndraggedChildSubtree(model, dragged_indices, above_node)) {
    return true;
  }
  // Don't hide the dragged tabs under a collapsed node.
  if (above_node.node().collapsed()) {
    return false;
  }
  if (delta < -kNestingZoneThreshold) {
    return false;
  }
  if (delta > kNestingZoneThreshold) {
    return true;
  }
  // Within the dead band around the rest position, keep the current nesting so
  // that it doesn't flip by a slight move.
  return dragged_node.GetParentCollection() == &above_node;
}

// Returns how the dragged tabs should be nested when dropped right before
// |target| (or at the end of the container when null), or nullopt to keep the
// default behavior. |dragged_indices| are the indices of the dragged tabs.
std::optional<TreeTabDragTarget> GetTreeTabDragTarget(
    TabDragHandler& drag_handler,
    const TabStripModel& model,
    const std::vector<int>& dragged_indices,
    const views::ProposedLayout& layout,
    const TabCollectionNode* target,
    const gfx::Rect& dragged_bounds) {
  const tabs::TabInterface* below_tab =
      target ? GetFirstTabOfNode(*target) : nullptr;
  const int below_index =
      below_tab ? model.GetIndexOfTab(below_tab) : model.count();
  if (below_tab && std::ranges::contains(dragged_indices, below_index)) {
    // E.g. only the first tab of the group below is dragged. The hint can't
    // refer to a moving tab.
    return std::nullopt;
  }

  const int above_index =
      GetClosestUndraggedTabIndexBefore(dragged_indices, below_index);
  if (above_index == TabStripModel::kNoTab || model.IsTabPinned(above_index)) {
    // Siblings of the tab below, or top-level nodes at the end of the strip.
    return TreeTabDragTarget{
        TreeTabDragHint::kSibling,
        below_tab ? below_tab->GetHandle() : tabs::TabHandle()};
  }

  const std::optional<RowAbove> row_above =
      GetRowAbove(drag_handler, layout, target, dragged_bounds.height());
  if (!row_above) {
    return std::nullopt;
  }
  const int delta = dragged_bounds.y() - row_above->bounds.bottom();

  // At the end of the strip, there's no next top-level tab to move past.
  // Dragging well below the last visible row makes the dragged tabs top-level
  // nodes instead, even when the row is a split, a group or a collapsed node.
  if (!target && delta > row_above->bounds.height() / 2) {
    return TreeTabDragTarget{TreeTabDragHint::kSibling, tabs::TabHandle()};
  }

  tabs::TabInterface* above_tab = model.GetTabAtIndex(above_index);
  const TabCollectionNode* above_view_node =
      GetCollectionNodeForView(row_above->view);
  if (!above_view_node ||
      above_view_node->type() != TabCollectionNode::Type::TAB ||
      GetFirstTabOfNode(*above_view_node) != above_tab) {
    // E.g. the tab above is hidden in a collapsed node.
    return std::nullopt;
  }

  // The tab above is a standalone tab, so it's wrapped in a tree node.
  const auto* above_node =
      tabs::TreeTabNodeTabCollection::GetTreeTabNodeCollection(above_tab);
  CHECK(above_node);
  const auto* dragged_node =
      tabs::TreeTabNodeTabCollection::GetNearestTreeTabNodeCollection(
          model.GetTabAtIndex(dragged_indices.front()));
  CHECK(dragged_node);

  return TreeTabDragTarget{ShouldNestAsChild(model, dragged_indices,
                                             *above_node, *dragged_node, delta)
                               ? TreeTabDragHint::kChild
                               : TreeTabDragHint::kSibling,
                           above_tab->GetHandle()};
}

const tabs::TreeTabNode* GetTreeTabNodeForView(const views::View* view) {
  const TabCollectionNode* node = GetCollectionNodeForView(view);
  if (!node) {
    return nullptr;
  }
  // The node's data can dangle when its collection was already destroyed (e.g.
  // a split that is being removed) but the view hasn't been torn down yet.
  // Resolve collections through their handle, which returns null then.
  const tabs::TabCollectionNodeHandle node_handle = node->GetHandle();
  if (const auto* handle =
          std::get_if<tabs::TabCollectionHandle>(&node_handle)) {
    if (!handle->Get()) {
      return nullptr;
    }
  }
  return GetTreeTabNode(node->GetNodeData());
}

const tabs::TreeTabNode* GetTreeTabNodeForTab(const tabs::TabInterface* tab) {
  return tab ? GetTreeTabNode(tabs::ConstChildPtr(tab)) : nullptr;
}

BraveTabStripModel* GetBraveTabStripModel(tabs::TabInterface* tab) {
  if (!tab) {
    return nullptr;
  }

  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  // Tree tab nodes only exist with BraveTabStripModel.
  return browser ? static_cast<BraveTabStripModel*>(browser->GetTabStripModel())
                 : nullptr;
}

// Adds the tabs at |descendant_indices| to the current selection.
void SelectTreeTabDescendants(BraveTabStripModel& model,
                              const std::vector<int>& descendant_indices) {
  std::unordered_set<tabs::TabInterface*> descendants;
  for (int descendant_index : descendant_indices) {
    descendants.insert(model.GetTabAtIndex(descendant_index));
  }
  tabs::TabStripModelSelectionState new_selection = model.selection_model();
  new_selection.AppendTabsToSelection(descendants);
  model.SetSelectionFromModel(std::move(new_selection));
}

}  // namespace

std::vector<std::reference_wrapper<const tabs::Child>> GetUnwrappedChildren(
    const tabs::TabCollection& collection) {
  std::vector<std::reference_wrapper<const tabs::Child>> children;
  AppendUnwrappedChildren(collection, children);
  return children;
}

int GetTreeTabIndent(
    const views::View* view,
    int available_width,
    absl::flat_hash_map<int, int>& offset_per_level_by_tree_height) {
  const tabs::TreeTabNode* node = GetTreeTabNodeForView(view);
  if (!node || !node->level()) {
    return 0;
  }

  // Keep the tab wider than the collapsed tab strip's tab. When there's not
  // enough room, the levels of the tree share the room evenly.
  const int available_width_for_tree =
      std::max(0, available_width -
                      GetLayoutConstant(LayoutConstant::kVerticalTabMinWidth));
  // The offset only depends on the height of the tree |node| belongs to, so
  // it's computed once per tree for the |available_width| of the caller.
  const int tree_height = node->GetTreeHeight();
  auto [it, inserted] =
      offset_per_level_by_tree_height.try_emplace(tree_height, 0);
  if (inserted) {
    const int tree_levels = std::max(1, tree_height + 1);
    it->second = std::min(kOffsetPerLevel,
                          std::max(1, available_width_for_tree / tree_levels));
  }
  return std::clamp(it->second * node->level(), 0, available_width_for_tree);
}

bool IsInCollapsedTreeTabNode(const views::View* view) {
  const tabs::TreeTabNode* node = GetTreeTabNodeForView(view);
  return node && node->GetClosestCollapsedAncestorId().has_value();
}

bool HasTreeTabDescendants(const tabs::TabInterface* tab) {
  const tabs::TreeTabNode* node = GetTreeTabNodeForTab(tab);
  return node && node->height() > 0;
}

bool IsTreeTabNodeCollapsed(const tabs::TabInterface* tab) {
  const tabs::TreeTabNode* node = GetTreeTabNodeForTab(tab);
  return node && node->collapsed();
}

std::u16string GetTreeTabToggleButtonLabel(const tabs::TabInterface* tab) {
  return l10n_util::GetStringUTF16(IsTreeTabNodeCollapsed(tab)
                                       ? IDS_TREE_TAB_EXPAND_BUTTON
                                       : IDS_TREE_TAB_COLLAPSE_BUTTON);
}

void ToggleTreeTabNodeCollapsed(tabs::TabInterface* tab) {
  const tabs::TreeTabNode* node = GetTreeTabNodeForTab(tab);
  BraveTabStripModel* model = GetBraveTabStripModel(tab);
  if (!node || !model) {
    return;
  }
  model->SetTreeTabNodeCollapsed(node->id(), !node->collapsed());
}

void ExpandCollapsedTreeTabAncestors(tabs::TabInterface* tab) {
  if (!tab) {
    return;
  }

  // |tab| could be in a split or a group wrapped by a tree tab node.
  tabs::TreeTabNodeTabCollection* tree_node_collection =
      tabs::TreeTabNodeTabCollection::GetNearestTreeTabNodeCollection(tab);
  BraveTabStripModel* model = GetBraveTabStripModel(tab);
  if (!tree_node_collection || !model) {
    return;
  }

  const tabs::TreeTabNode& node = tree_node_collection->node();
  while (auto collapsed_ancestor = node.GetClosestCollapsedAncestorId()) {
    model->SetTreeTabNodeCollapsed(*collapsed_ancestor, false);
    CHECK(node.GetClosestCollapsedAncestorId() != collapsed_ancestor)
        << "Failed to expand.";
  }
}

void ExpandCollapsedTreeTabAncestorsAsync(tabs::TabInterface* tab) {
  if (!tab) {
    return;
  }

  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](tabs::TabHandle handle) {
                       // Another tab could've been activated in the meantime.
                       if (auto* tab = handle.Get();
                           tab && tab->IsActivated()) {
                         ExpandCollapsedTreeTabAncestors(tab);
                       }
                     },
                     tab->GetHandle()));
}

void ActivateTabAndSelectTreeTabSubtree(
    TabStripModel& tab_strip_model,
    int index,
    const TabStripUserGestureDetails& detail) {
  auto* model = static_cast<BraveTabStripModel*>(&tab_strip_model);
  if (!model->tree_model()) {
    model->ActivateTabAt(index, detail);
    return;
  }

  // Consumed at most once, so that it can't leak into an unrelated later call
  // (e.g. when a drag intervenes and the paired release never arrives).
  tabs::TabInterface* tab = model->GetTabAtIndex(index);
  const std::optional<tabs::TabHandle> selected_on_press =
      model->TakeTreeTabSubtreeSelectedOnPress();

  // Only a plain mouse click on a tree tab parent selects its subtree.
  std::vector<int> descendant_indices;
  if (detail.type == TabStripUserGestureDetails::GestureType::kMouse) {
    descendant_indices = model->GetTreeTabDescendantIndices(index);
  }

  if (descendant_indices.empty()) {
    model->ActivateTabAt(index, detail);
    return;
  }

  // A mouse press calls this for a not-yet-selected tab, and a mouse release
  // always does when no drag occurred. So this is a press if |tab| isn't
  // selected yet. The selection is expanded on press so that a drag, which
  // reads the selection when it starts, moves the subtree.
  const bool is_press = !model->IsTabSelected(index);

  // The release of the click that expanded the subtree on press isn't a second
  // click, so it must not collapse the subtree. Otherwise, a click on a tab
  // whose whole subtree is already selected collapses the selection to the tab.
  const bool subtree_already_selected =
      !is_press && selected_on_press != tab->GetHandle() &&
      std::ranges::all_of(descendant_indices, [&](int descendant_index) {
        return model->IsTabSelected(descendant_index);
      });

  model->ActivateTabAt(index, detail);
  if (subtree_already_selected) {
    return;
  }

  SelectTreeTabDescendants(*model, descendant_indices);
  if (is_press) {
    model->SetTreeTabSubtreeSelectedOnPress(tab->GetHandle());
  }
}

bool HandleDraggedTabsIntoPosition(TabDragHandler& drag_handler,
                                   const TabCollectionNode& container,
                                   const views::ProposedLayout& layout,
                                   const TabCollectionNode* target,
                                   const gfx::Rect& dragged_bounds) {
  auto* model =
      static_cast<BraveTabStripModel*>(drag_handler.GetTabStripModel());
  // Set when a group is dragged by its header, which moves the group's tabs
  // rather than the selected tabs.
  const std::optional<tab_groups::TabGroupId> dragged_group =
      drag_handler.GetDraggingGroupHeaderIdForTreeTabs();
  if (!model->tree_model() ||
      container.type() != TabCollectionNode::Type::UNPINNED ||
      drag_handler.IsDraggingPinnedTabs() ||
      (drag_handler.IsDraggingGroups() && !dragged_group) ||
      // Upstream doesn't move the focused group.
      (dragged_group && model->GetFocusedGroup() == dragged_group)) {
    return drag_handler.HandleDraggedTabsIntoPosition(container, target);
  }

  const std::vector<int> dragged_indices =
      model->GetGroupOrSelectedTabIndices(dragged_group);
  const std::optional<TreeTabDragTarget> drag_target = GetTreeTabDragTarget(
      drag_handler, *model, dragged_indices, layout, target, dragged_bounds);
  if (!drag_target) {
    return drag_handler.HandleDraggedTabsIntoPosition(container, target);
  }

  auto scoped_drag_target = model->ScopedTreeTabDragTarget(*drag_target);
  const bool handled =
      drag_handler.HandleDraggedTabsIntoPosition(container, target);
  // MoveGroupTo() doesn't move the group when the index doesn't change, even
  // though the drag is handled.
  if ((handled && !dragged_group) ||
      model->IsTreeTabDragTargetSatisfied(*drag_target, dragged_group)) {
    return handled;
  }
  // The index doesn't change but the nesting level does.
  model->MoveTreeTabDraggedTabsInPlace(dragged_group);
  return true;
}

}  // namespace tree_tab_view_utils
