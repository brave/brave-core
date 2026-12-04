/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/workspaces/workspace_button_text.h"

#include <optional>
#include <string>

#include "base/strings/utf_string_conversions.h"
#include "brave/grit/brave_generated_resources.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/text_elider.h"

WorkspaceButtonText GetWorkspaceButtonText(
    const std::optional<std::string>& workspace_name) {
  if (!workspace_name) {
    return {.tooltip =
                l10n_util::GetStringUTF16(IDS_TOOLTIP_WORKSPACES_BUTTON)};
  }
  const std::u16string name = base::UTF8ToUTF16(*workspace_name);
  // CHARACTER_BREAK cuts between whole characters, so an emoji or accented
  // letter is never split in half.
  return {.label = gfx::TruncateString(name, kMaxWorkspaceButtonLabelLength,
                                       gfx::CHARACTER_BREAK),
          .tooltip = name};
}
