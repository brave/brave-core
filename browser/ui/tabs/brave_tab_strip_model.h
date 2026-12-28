/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_TABS_BRAVE_TAB_STRIP_MODEL_H_
#define BRAVE_BROWSER_UI_TABS_BRAVE_TAB_STRIP_MODEL_H_

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/containers/span.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/ui/tabs/tree_tab_drag_hint.h"
#include "brave/components/tabs/public/brave_tab_strip_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_member.h"

class TreeTabModel;
class TreeTabSessionManager;

class BraveTabStripModel : public TabStripModel {
 public:
  explicit BraveTabStripModel(TabStripModelDelegate* delegate,
                              Profile* profile,
                              TabGroupModelFactory* group_model_factory);

  ~BraveTabStripModel() override;

  BraveTabStripModel(const BraveTabStripModel&) = delete;
  BraveTabStripModel operator=(const BraveTabStripModel&) = delete;

  // Activates the tab one step away in the MRU order, as decided by the
  // window's TabCyclingController, which owns the cycling session. Does
  // nothing in windows without one. Callers are responsible for checking
  // prefs::kCtrlTabMru first.
  void CycleToNextMRUTab(
      TabStripUserGestureDetails detail = TabStripUserGestureDetails(
          TabStripUserGestureDetails::GestureType::kOther));
  void CycleToPreviousMRUTab(
      TabStripUserGestureDetails detail = TabStripUserGestureDetails(
          TabStripUserGestureDetails::GestureType::kOther));

  // Exposes a |TabStripModel| api to |BraveTabMenuModel|.
  std::vector<int> GetTabIndicesForCommandAt(int tab_index);

  // Determines the tab that should become active if |tab| closes, skipping
  // |excluded_contents|. For use when a tab closes behind a mode that
  // redirects TabStripModel's real activation elsewhere (e.g. Brave's web
  // panel), so the redirect target must be excluded from being picked as
  // the replacement for an unrelated closing tab. Pass nullptr to exclude
  // nothing and simply ask who would take over from |tab|.
  std::optional<int> DetermineNewSelectedIndexExcluding(
      tabs::TabInterface* tab,
      content::WebContents* excluded_contents) const;

  // Returns true if all tabs at the specified indices are muted.
  bool GetAllTabsMuted(const std::vector<int>& indices) const;

  // Closes the tabs at the specified indices.
  void CloseTabs(
      base::span<int> indices,
      uint32_t close_flags = TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);

  // Can be null when tree tab feature is disabled via flag or pref.
  const TreeTabModel* tree_model() const { return tree_tab_model_.get(); }
  TreeTabModel* tree_model() { return tree_tab_model_.get(); }

  // Sets the collapsed state of a tree tab node. When it changes, notifies
  // observers
  void SetTreeTabNodeCollapsed(const tree_tab::TreeTabNodeId& id,
                               bool collapsed);

  // Returns the tree tab node id wrapping the given group, or nullptr if the
  // group is not wrapped in a tree node (e.g. tree tabs off).
  const tree_tab::TreeTabNodeId* GetTreeTabNodeIdForGroup(
      tab_groups::TabGroupId group_id) const;

  // Returns the recursive tab indices of every tab in the tree tab subtree
  // rooted at |index|, excluding |index| itself. Returns an empty vector if
  // tree tabs are disabled or |index|'s tab has no tree tab descendants. Used
  // by BraveBrowserTabStripController::SelectTab() to expand a mouse click on
  // a tree-tab parent to select its whole subtree.
  std::vector<int> GetTreeTabDescendantIndices(int index);

  // Returns true iff the current selection consists of exactly the active
  // tab and the tree tab descendants returned by
  // GetTreeTabDescendantIndices() for it (no more, no fewer, no other
  // tabs/trees). Always false when tree tabs are disabled or the active tab
  // has no descendants. Used by chrome::CloseTab()/ReloadInternal() to
  // detect an ordinary subtree-selection-on-activate so those commands can
  // be scoped to just the active tab, mirroring how they already handle
  // split tabs.
  bool IsOnlyActiveTabAndTreeDescendantsSelected();

  // The tab whose subtree was selected by the mouse press that is being
  // handled, so that the paired mouse release doesn't treat it as a second
  // click. See tree_tab_view_utils::ActivateTabAndSelectTreeTabSubtree().
  // TakeTreeTabSubtreeSelectedOnPress() returns the value and clears it.
  void SetTreeTabSubtreeSelectedOnPress(tabs::TabHandle handle);
  std::optional<tabs::TabHandle> TakeTreeTabSubtreeSelectedOnPress();

  // Sets the hint used to decide the nesting level of tabs moved by
  // MoveSelectedTabsTo() or MoveGroupTo() calls while the returned object is
  // alive. The hint is reset when it goes out of scope. Tree tabs must be
  // enabled.
  [[nodiscard]] base::AutoReset<std::optional<TreeTabDragTarget>>
  ScopedTreeTabDragTarget(TreeTabDragTarget target);

  // Returns the indices of the tabs in |group| if it's set, or of the selected
  // tabs otherwise, in ascending order.
  std::vector<int> GetGroupOrSelectedTabIndices(
      std::optional<tab_groups::TabGroupId> group) const;

  // Returns true if the dragged tabs (see GetGroupOrSelectedTabIndices()) are
  // already nested in the current tree as |target| requests, i.e. where a move
  // would place them with |target| set. Used to tell whether another move is
  // needed. Tree tabs must be enabled.
  bool IsTreeTabDragTargetSatisfied(
      const TreeTabDragTarget& target,
      std::optional<tab_groups::TabGroupId> dragged_group);

  // Moves the dragged tabs (see GetGroupOrSelectedTabIndices()) to where they
  // already are, so that only their nesting changes as the pending drag target
  // requests.
  void MoveTreeTabDraggedTabsInPlace(
      std::optional<tab_groups::TabGroupId> dragged_group);

  // TabStripModel:
  using TabStripModel::DetachTabsAndCollectionsForInsertion;
  std::vector<std::variant<std::unique_ptr<DetachedTab>,
                           std::unique_ptr<DetachedTabCollection>>>
  DetachTabsAndCollectionsForInsertion(
      const std::vector<int>& tab_indices) override;

 private:
  friend class TreeTabsBrowserTest;
  friend class TreeTabSessionManager;

  void OnTreeTabRelatedPrefChanged();
  void BuildTreeTabs();
  void FlattenTreeTabs();

  void NotifyTreeTabNodeCreated(const tabs::TreeTabNode& node);
  void NotifyTreeTabNodeWillBeDestroyed(const tree_tab::TreeTabNodeId& id);
  void NotifyTreeTabNodeReparented(const tree_tab::TreeTabNodeId& id);
  void NotifyTreeTabNodeChildrenChanged(const tree_tab::TreeTabNodeId& id);

  tabs::BraveTabStripCollection* contents_data() {
    return static_cast<tabs::BraveTabStripCollection*>(contents_data_.get());
  }

  tabs::TabStripCollection& GetTabStripCollectionForTesting();

  void SetSplitPinnedImplForTesting(split_tabs::SplitTabId split, bool pinned);

  std::optional<tabs::TabHandle> tree_tab_subtree_selected_on_press_;

  BooleanPrefMember tree_tabs_enabled_;

  BooleanPrefMember brave_vertical_tabs_enabled_;
  // Chromium's vertical tabs pref (prefs::kVerticalTabsEnabled).
  BooleanPrefMember upstream_vertical_tabs_enabled_;

  // The model for tree tabs hosted within this TabStripModel. When the feature
  // flag is disabled or the feature is turned off via related preferences,
  // this will be null.
  std::unique_ptr<TreeTabModel> tree_tab_model_;

  // Note that we wrapped the subscriptions in a unique_ptr so that we can reset
  // them when the tree tabs are flattened.
  std::unique_ptr<base::CallbackListSubscription>
      tree_tab_node_created_subscription_;
  std::unique_ptr<base::CallbackListSubscription>
      tree_tab_node_will_be_destroyed_subscription_;
  std::unique_ptr<base::CallbackListSubscription>
      tree_tab_node_moved_subscription_;
  std::unique_ptr<base::CallbackListSubscription>
      tree_tab_node_children_changed_subscription_;
};

#endif  // BRAVE_BROWSER_UI_TABS_BRAVE_TAB_STRIP_MODEL_H_
