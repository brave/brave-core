/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/android/selection/brave_selection_popup_extra_items.h"

#include "content/public/browser/context_menu_params.h"
#include "ui/base/mojom/menu_source_type.mojom-shared.h"

namespace brave {

bool IsTouchSelectionPopup(const content::ContextMenuParams& params) {
  return params.source_type != ui::mojom::MenuSourceType::kNone &&
         params.source_type != ui::mojom::MenuSourceType::kMouse &&
         params.source_type != ui::mojom::MenuSourceType::kKeyboard;
}

}  // namespace brave
