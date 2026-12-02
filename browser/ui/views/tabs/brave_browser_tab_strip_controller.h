/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_BROWSER_TAB_STRIP_CONTROLLER_H_
#define BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_BROWSER_TAB_STRIP_CONTROLLER_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/time/time.h"
#include "chrome/browser/ui/views/tabs/browser_tab_strip_controller.h"
#include "components/tabs/public/tab_interface.h"
#include "url/gurl.h"

class BraveTab;
class DuplicateTabShimmerController;

namespace tabs {
class TreeTabNode;
}  // namespace tabs

namespace tree_tab {
class TreeTabNodeId;
}  // namespace tree_tab

class BraveBrowserTabStripController : public BrowserTabStripController {
 public:
  BraveBrowserTabStripController(TabStripModel* model,
                                 BrowserView* browser_view);
  BraveBrowserTabStripController(const BraveBrowserTabStripController&) =
      delete;
  BraveBrowserTabStripController& operator=(
      const BraveBrowserTabStripController&) = delete;
  ~BraveBrowserTabStripController() override;

  bool IsCommandEnabledForTab(TabStripModel::ContextMenuCommand command_id,
                              const Tab* tab);

  int GetTreeHeight(const tree_tab::TreeTabNodeId& id) const;
  // Note that this can return nullptr if the tree tab node is not found.
  // There are some cases where TreeTabNodeId set in tab UI isn't cleared when
  // moving tabs to an group, because when the node is removed, the tab in model
  // is in detached state temporarily.
  const tabs::TreeTabNode* GetTreeTabNode(
      const tree_tab::TreeTabNodeId& id) const;
  void SetTreeTabNodeCollapsed(const tree_tab::TreeTabNodeId& id,
                               bool collapsed);
  bool IsInCollapsedTreeTabNode(const tree_tab::TreeTabNodeId& id) const;

  const tree_tab::TreeTabNodeId* GetClosestCollapsedAncestor(
      const tree_tab::TreeTabNodeId& id) const;

  // Returns the tree tab node id wrapping the given group, or nullptr if not
  // wrapped (e.g. tree tabs off). Only valid when model is BraveTabStripModel.
  const tree_tab::TreeTabNodeId* GetTreeTabNodeIdForGroup(
      tab_groups::TabGroupId group_id) const;

  // BrowserTabStripController overrides:
  void OnTreeTabChanged(const TreeTabChange& change) override;

  // BrowserTabStripController overrides:
  void SelectTab(int model_index, const ui::Event& event) override;
  void ExecuteContextMenuCommand(tabs::TabInterface* tab,
                                 TabStripModel::ContextMenuCommand command_id,
                                 int event_flags) override;
  bool IsContextMenuCommandChecked(
      TabStripModel::ContextMenuCommand command_id) override;
  bool IsContextMenuCommandEnabled(
      tabs::TabInterface* tab,
      TabStripModel::ContextMenuCommand command_id) override;
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

 protected:
  // BrowserTabStripController overrides:
  // Instantiate BraveTabMenuModel while base class instantiate
  // TabMenuModel. This let upstream build target avoid dependency
  // to brave target.
  std::unique_ptr<TabMenuModel> CreateTabMenuModel(
      ui::SimpleMenuModel::Delegate* delegate,
      TabMenuModelDelegate* tab_menu_model_delegate,
      TabStripModel* tab_strip_model,
      tabs::TabHandle context_tab) override;

 private:
  bool ShouldShowTreeTabs();

  void ExpandAllCollapsedAncestors(const tree_tab::TreeTabNodeId& id);

  // Plays the duplicate shimmer on the visible views of |tabs|, spreading out
  // from |source|, or, while it's turned off, offers to turn it on.
  void ShimmerDuplicateTabs(tabs::TabInterface* source,
                            const std::vector<tabs::TabInterface*>& tabs);

  // Shows the promo offering to turn on duplicate tab highlighting, anchored to
  // the first of |tab_views|, unless it was already shown and dismissed.
  void MaybeShowDuplicateTabHighlightPromo(
      const std::vector<BraveTab*>& tab_views);

  std::unique_ptr<DuplicateTabShimmerController>
      duplicate_tab_shimmer_controller_;

  // When each tab was last highlighted as a duplicate, and of which page, so it
  // isn't highlighted again for the same page right away.
  struct DuplicateHighlight {
    GURL url;
    base::TimeTicks time;
  };
  base::flat_map<tabs::TabHandle, DuplicateHighlight>
      recent_duplicate_highlights_;

  // Set to the resolved model index right after SelectTab() expands a
  // tree-tab parent's subtree selection on a mouse press, and consumed (read
  // then cleared) by the very next SelectTab() call. Tab::OnMousePressed()
  // only calls SelectTab() on press when the tab wasn't already selected, and
  // Tab::OnMouseReleased() unconditionally calls it again right afterward
  // when no drag occurred - so a first click on a previously-unselected
  // parent produces two SelectTab() calls for the same physical click. Without
  // this, the release call would see the subtree as "already selected" (from
  // the press moments earlier) and mistake it for a deliberate second click,
  // collapsing what it just selected. See SelectTab() for details.
  std::optional<int> tree_tab_subtree_expanded_on_press_index_;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_TABS_BRAVE_BROWSER_TAB_STRIP_CONTROLLER_H_
