// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/browser/ui/views/tabs/common/dragged_tabs_container.h"

namespace gfx {
class Rect;
}  // namespace gfx

namespace views {
struct ProposedLayout;
}  // namespace views

class TabCollectionNode;
class TabDragHandler;

// Tree tab hooks. Defined in brave/browser/ui/views/tabs/tree_tab_view_utils.cc
// so that this upstream target doesn't depend on Brave targets.
namespace tree_tab_view_utils {
bool HandleDraggedTabsIntoPosition(TabDragHandler& drag_handler,
                                   const TabCollectionNode& container,
                                   const views::ProposedLayout& layout,
                                   const TabCollectionNode* target,
                                   const gfx::Rect& dragged_bounds);
}  // namespace tree_tab_view_utils

#include <chrome/browser/ui/views/tabs/common/dragged_tabs_container.cc>
