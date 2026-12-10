// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_TABS_BRAVE_TREE_TAB_STRIP_COLLECTION_DELEGATE_H_
#define BRAVE_BROWSER_UI_TABS_BRAVE_TREE_TAB_STRIP_COLLECTION_DELEGATE_H_

#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "base/auto_reset.h"
#include "base/containers/flat_set.h"
#include "base/types/expected.h"
#include "brave/browser/ui/tabs/tree_tab_drag_hint.h"
#include "brave/components/tabs/public/brave_tab_strip_collection_delegate.h"

class TreeTabModel;

namespace tabs {
class SplitTabCollection;
class TabGroupTabCollection;
class TreeTabNodeTabCollection;
}  // namespace tabs

// A delegate for BraveTabStripCollection when in tree tab mode.
// This class do pre/post processing for tab manipulation methods so that we can
// keep tabs in a valid tree tab structure.
class BraveTreeTabStripCollectionDelegate
    : public tabs::BraveTabStripCollectionDelegate {
 public:
  BraveTreeTabStripCollectionDelegate(
      tabs::BraveTabStripCollection& collection,
      base::WeakPtr<TreeTabModel> tree_tab_model);
  ~BraveTreeTabStripCollectionDelegate() override;

  // tabs::BraveTabStripCollectionDelegate:
  bool ShouldHandleTabManipulation() const override;
  void AddTabRecursive(tabs::ScopedTab tab,
                       size_t index,
                       std::optional<tab_groups::TabGroupId> new_group_id,
                       bool new_pinned_state,
                       tabs::TabInterface* opener) const override;
  tabs::ScopedTab RemoveTabAtIndexRecursive(size_t index) const override;
  void MoveTabsRecursive(
      const std::vector<int>& tab_indices,
      size_t destination_index,
      std::optional<tab_groups::TabGroupId> new_group_id,
      bool new_pinned_state,
      const tabs::TabCollection::TypeEnumSet retain_collection_types) override;

  void InsertTabCollectionAt(
      std::unique_ptr<tabs::TabCollection> collection,
      int index,
      bool pinned,
      std::optional<tab_groups::TabGroupId> parent_group) override;

  bool CreateSplit(split_tabs::SplitTabId split_id,
                   const std::vector<tabs::TabInterface*>& tabs,
                   split_tabs::SplitTabVisualData visual_data) const override;
  bool Unsplit(split_tabs::SplitTabId split_id) override;
  tabs::TabCollection* GetCollectionForMapping(
      tabs::TabCollection* root_collection) override;
  const tree_tab::TreeTabNodeId* GetTreeTabNodeIdForGroup(
      tab_groups::TabGroupId group_id) const override;
  void PrepareTreeTabNodesForBatchDetach(
      const std::vector<tabs::TabInterface*>& moving_tabs) override;
  bool ShouldDetachAsTreeSubtreeRoot(
      tabs::TabInterface* tab,
      const std::vector<tabs::TabInterface*>& moving_tabs) override;
  void WillDetachTreeTabNodeSubtree(
      tabs::TreeTabNodeTabCollection& subtree_root) override;
  void DidAttachTreeTabNodeSubtree(
      tabs::TreeTabNodeTabCollection& subtree_root) override;

  // Sets the nesting hint consumed by MoveTabsRecursive() calls while the
  // returned object is alive. The hint is reset when it goes out of scope.
  [[nodiscard]] base::AutoReset<std::optional<TreeTabDragTarget>>
  SetPendingDragTargetForScope(TreeTabDragTarget target) {
    return base::AutoReset<std::optional<TreeTabDragTarget>>(
        &pending_drag_target_, target);
  }

 private:
  // Tries to insert |moving_collections| according to |pending_drag_target_|.
  // Returns false without touching |moving_collections| if there's no pending
  // drag target. |destination_index| is an index after the moving tabs were
  // removed.
  bool MaybeInsertWithDragTarget(
      std::vector<std::unique_ptr<tabs::TabCollection>>& moving_collections,
      size_t destination_index);

  // Tries to add the tab to the same tree as the opener. Returns base::ok(void)
  // if successful, base::unexpected(tabs::ScopedTab) so that the tab can be
  // reused from the caller
  using AddTabResult = base::expected<void, tabs::ScopedTab>;
  AddTabResult TryAddTabToSameTreeAsOpener(tabs::ScopedTab tab,
                                           size_t index,
                                           tabs::TabInterface* opener) const;

  // Checks if opener and previous tab collections are in the same tree
  // hierarchy.
  bool AreInSameTreeHierarchy(
      tabs::TabCollection* opener_collection,
      tabs::TabCollection* previous_tab_collection) const;

  // Calculates the target index within the opener collection based on the
  // recursive index.
  std::optional<size_t> CalculateTargetIndexInOpenerCollection(
      tabs::TreeTabNodeTabCollection* opener_collection,
      size_t recursive_index) const;

  // Adds a tab as a tree node to the specified collection at the given index.
  void AddTabAsTreeNodeToCollection(tabs::ScopedTab tab,
                                    tabs::TabCollection* target_collection,
                                    size_t target_index,
                                    size_t expected_recursive_index) const;

  // Wraps a tab with a tree node, inserting before the target node when the
  // position is inside a tree, or into the unpinned collection otherwise.
  void AddTabBeforeTargetNodeOrUnpinnedTabCollection(
      size_t index,
      std::optional<tab_groups::TabGroupId> new_group_id,
      tabs::ScopedTab tab) const;

  // Adds a tab to the unpinned collection and wraps it with a tree node.
  void AddTabToUnpinnedCollectionAsTreeNode(
      size_t index,
      std::optional<tab_groups::TabGroupId> new_group_id,
      tabs::ScopedTab tab) const;

  // Inserts a tree-node wrapper (callbacks + model registration) for detached
  // split/group collections; used by InsertTabCollectionAt.
  void InsertTreeNodeWrapperAt(
      std::unique_ptr<tabs::TreeTabNodeTabCollection> wrapper,
      int index,
      bool pinned,
      std::optional<tab_groups::TabGroupId> parent_group);
  void WrapCollectionInTreeNodeAndInsert(
      std::unique_ptr<tabs::SplitTabCollection> collection,
      int index,
      bool pinned,
      std::optional<tab_groups::TabGroupId> parent_group);
  void WrapCollectionInTreeNodeAndInsert(
      std::unique_ptr<tabs::TabGroupTabCollection> collection,
      int index,
      bool pinned,
      std::optional<tab_groups::TabGroupId> parent_group);

  // Unwraps the tree node and returns the split collection without the tree
  // node wrapper.
  std::unique_ptr<tabs::SplitTabCollection> UnwrapTreeNodeForCollection(
      tabs::SplitTabCollection* collection);

  // Move all direct children of TreeTabNodeTabCollection to its parent at the
  // position of the TreeTabNodeTabCollection. The "current tab" of the given
  // tree tab node collection will be skipped.
  void MoveChildrenOfTreeTabNodeToParent(
      tabs::TreeTabNodeTabCollection* tree_tab_node_collection) const;

  // Move all direct children of TreeTabNodeTabCollection except the
  // "current_tab" to the target TreeTabNodeTabCollection.
  void MoveChildrenOfTreeTabNodeToNode(
      tabs::TreeTabNodeTabCollection* tree_tab_node_collection,
      tabs::TabCollection* target_collection,
      size_t target_index) const;

  // Like MoveChildrenOfTreeTabNodeToParent(), but a child is left nested
  // under |tree_tab_node_collection| when every tab it contains is also in
  // |moving_tabs| - i.e. the child is a connected subtree moving together
  // with its parent, so the hierarchy should be preserved instead of
  // flattened. Children that aren't fully part of the move are hoisted to
  // the parent as before.
  void MoveNonSelectedChildrenOfTreeTabNodeToParent(
      tabs::TreeTabNodeTabCollection* tree_tab_node_collection,
      const base::flat_set<tabs::TabInterface*>& moving_tabs) const;

  // Groups where every tab in the group is in |moving_tabs|, so the move should
  // relocate the whole group collection. Empty when whole-group detection does
  // not apply (e.g. moving into a group or pinning).
  base::flat_set<tab_groups::TabGroupId> GetMovingGroups(
      const std::vector<tabs::TabInterface*>& moving_tabs,
      std::optional<tab_groups::TabGroupId> new_group_id,
      bool new_pinned_state,
      const tabs::TabCollection::TypeEnumSet& retain_collection_types) const;

  // Returns a vector of tabs or collections. Tabs in a moving group are
  // converted into a single collection. And Tabs in a split are converted into
  // a single collection.
  std::vector<std::variant<tabs::TabInterface*, tabs::TabCollection*>>
  CompactMovingTabs(
      const std::vector<tabs::TabInterface*>& moving_tabs,
      const tabs::TabCollection::TypeEnumSet& types_to_compact) const;

  // Returns true if an ancestor of |tree_node| (walking up while still under
  // TreeTabNodeTabCollections) is itself one of |moving_tabs| - i.e.
  // |tree_node| (whether it holds a bare tab, or wraps a group/split) will
  // already be carried along nested when that ancestor is detached as a
  // whole, so it should not be compacted/detached separately.
  bool IsTreeNodeCoveredByMovingAncestor(
      tabs::TreeTabNodeTabCollection* tree_node,
      const base::flat_set<tabs::TabInterface*>& moving_tabs) const;

  // Returns the tab's parent collection in the strip; if the direct parent is
  // a split or group, returns the split/group's parent (e.g. group). This is
  // used to get the closest parent TreeNodeTabCollection
  tabs::TabCollection* GetParentCollectionSkippingTypes(
      tabs::TabInterface* tab,
      const tabs::TabCollection::TypeEnumSet& skipping_types) const;

  // Returns parent TreeTabNodeTabCollection of the given tab. In case the tab's
  // direct parent is not a TreeTabNodeTabCollection, e.g. GROUP, SPLIT, it goes
  // up the tree until it finds a TreeTabNodeTabCollection or reaches the
  // unpinned collection.
  tabs::TreeTabNodeTabCollection* GetParentTreeNodeCollectionOfTab(
      tabs::TabInterface* tab) const;

  // Find the nearest attachable collection from the given tab collection, such
  // as TreeTabNodeTabCollection or UnpinnedTabCollection. It traverses up the
  // tree until it finds such collection.
  tabs::TabCollection* GetAttachableCollectionForTreeTabNode(
      tabs::TabCollection* tab_collection) const;

  // Wraps a detached TabGroupTabCollection in a tree node and attaches it next
  // to the moving tabs' tree position (see MoveTabsIntoGroup).
  void AttachDetachedGroupCollection(
      const std::vector<tabs::TabInterface*>& moving_tabs,
      tab_groups::TabGroupId new_group_id) const;

  // Handles moving tabs into a group: get/attach group, unwrap from tree nodes,
  // add to group, clean up empty tree nodes.
  void MoveTabsIntoGroup(
      const std::vector<tabs::TabInterface*>& moving_tabs,
      size_t destination_index,
      tab_groups::TabGroupId new_group_id,
      const tabs::TabCollection::TypeEnumSet& retain_collection_types);

  // Called when a group has no tabs left: unwrap tree node, notify model,
  // detach group collection, remove wrapper.
  void OnGroupEmpty(tabs::TabGroupTabCollection* group_collection) const;

  // Detaches a single tab from its parent and returns it. Handles cases where
  // the parent is group or tree node.
  tabs::ScopedTab DetachTabFromParent(tabs::TabInterface* tab) const;

  // Detaches a single split from its parent and returns it. Handles cases where
  // the parent is group or tree node.
  std::unique_ptr<tabs::TabCollection> DetachSplitFromParent(
      tabs::SplitTabCollection* collection);

  // Detaches a single tab from its group and returns it. If the group becomes
  // empty, removes the group collection and its tree node wrapper. The tab's
  // parent must be a TabGroupTabCollection.
  tabs::ScopedTab DetachTabOutOfGroup(tabs::TabInterface* tab) const;

  // Handles moving tabs out of a group: remove from group, wrap each in a tree
  // node, insert at destination, remove empty group.
  void MoveTabsOutOfGroup(
      const std::vector<tabs::TabInterface*>& moving_tabs,
      const base::flat_set<tab_groups::TabGroupId>& moving_groups,
      size_t destination_index,
      bool new_pinned_state,
      const tabs::TabCollection::TypeEnumSet& retain_collection_types);

  // Returns true if the given tab is in a pinned collection.
  bool IsTabInPinnedCollection(tabs::TabInterface* tab) const;

  // Pins the given tabs and moves them to the destination index.
  void PinTabs(const std::vector<tabs::TabInterface*>& moving_tabs,
               size_t destination_index);

  // Pins a split whose both tabs are in `split_tab_set`, unwrapping a tree node
  // wrapper if needed. Returns early if the split is already pinned.
  void PinSplit(tabs::TabInterface* moving_tab,
                const std::set<tabs::TabInterface*>& split_tab_set,
                size_t destination_index);

  // Unpins a split from pinned: wraps the split in a tree node and attaches to
  // the unpinned collection at index 0 for a later MoveTabsRecursive pass.
  void UnpinSplit(tabs::TabInterface* moving_tab) const;

  // Unpins the given tabs and moves them to the destination index.
  void UnpinTabs(
      const std::vector<tabs::TabInterface*>& moving_tabs,
      size_t destination_index,
      std::optional<tab_groups::TabGroupId> new_group_id,
      const tabs::TabCollection::TypeEnumSet retain_collection_types);

  // Helpers that manipulate the direct children of |parent|. Observers are
  // notified of the changes by BraveTabStripCollection when the operation is
  // done, in terms of the hierarchy without tree tab node collections.
  void AddTabAndNotify(tabs::TabCollection* parent,
                       tabs::ScopedTab tab,
                       size_t index) const;
  void AddCollectionAndNotify(tabs::TabCollection* parent,
                              std::unique_ptr<tabs::TabCollection> collection,
                              size_t index) const;
  tabs::ScopedTab RemoveTabAndNotify(tabs::TabCollection* parent,
                                     tabs::TabInterface* tab) const;
  std::unique_ptr<tabs::TabCollection> RemoveCollectionAndNotify(
      tabs::TabCollection* parent,
      tabs::TabCollection* collection) const;

  // Moves a direct child of |src_parent| to |dst_parent|, which is an ancestor
  // of |src_parent|. Observers are notified as for AddTabAndNotify().
  void MoveTabToAncestorAndNotify(tabs::TabCollection* src_parent,
                                  tabs::TabInterface* tab,
                                  tabs::TabCollection* dst_parent,
                                  size_t dst_index) const;
  void MoveCollectionToAncestorAndNotify(tabs::TabCollection* src_parent,
                                         tabs::TabCollection* collection,
                                         tabs::TabCollection* dst_parent,
                                         size_t dst_index) const;

  bool in_destruction_ = false;
  bool handling_pinned_state_inconsistency_ = false;

  std::optional<TreeTabDragTarget> pending_drag_target_;

  base::WeakPtr<TreeTabModel> tree_tab_model_;
};

#endif  // BRAVE_BROWSER_UI_TABS_BRAVE_TREE_TAB_STRIP_COLLECTION_DELEGATE_H_
