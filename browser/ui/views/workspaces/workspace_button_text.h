/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACE_BUTTON_TEXT_H_
#define BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACE_BUTTON_TEXT_H_

#include <cstddef>
#include <string>

#include "base/types/optional_ref.h"

// Longest label the spaces button shows, counting the ellipsis. Names are
// chosen by the person and have no length limit, so without a cap a long one
// would crowd out the tabs or the toolbar.
inline constexpr size_t kMaxWorkspaceButtonLabelLength = 15;

// What the spaces button shows for a window.
struct WorkspaceButtonText {
  // Empty for an unmanaged window, which leaves just the icon.
  std::u16string label;
  std::u16string tooltip;
};

// |workspace_name| is the name of the space shown in the window, or nullopt
// for an unmanaged window. A name longer than the cap is cut short with an
// ellipsis, and the tooltip then carries it in full.
WorkspaceButtonText GetWorkspaceButtonText(
    base::optional_ref<const std::string> workspace_name);

#endif  // BRAVE_BROWSER_UI_VIEWS_WORKSPACES_WORKSPACE_BUTTON_TEXT_H_
