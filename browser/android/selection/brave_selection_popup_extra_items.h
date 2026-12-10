/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_ANDROID_SELECTION_BRAVE_SELECTION_POPUP_EXTRA_ITEMS_H_
#define BRAVE_BROWSER_ANDROID_SELECTION_BRAVE_SELECTION_POPUP_EXTRA_ITEMS_H_

#include <memory>

#include "base/feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "content/public/browser/context_menu_params.h"
#include "extensions/buildflags/buildflags.h"
#include "ui/base/models/menu_model.h"
#include "ui/base/mojom/menu_source_type.mojom-shared.h"

namespace content {
class RenderFrameHost;
}  // namespace content

namespace brave {

inline bool IsTouchSelectionPopup(const content::ContextMenuParams& params) {
  return params.source_type != ui::mojom::MenuSourceType::kNone &&
         params.source_type != ui::mojom::MenuSourceType::kMouse &&
         params.source_type != ui::mojom::MenuSourceType::kKeyboard;
}

// The touch selection toolbar shows extension items only. `Model` is
// upstream's file-local ChromeSelectionDropdownMenuModel.
template <typename Model>
std::unique_ptr<ui::MenuModel> GetTouchSelectionPopupItems(
    content::RenderFrameHost& render_frame_host,
    const content::ContextMenuParams& params) {
#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
  if (base::FeatureList::IsEnabled(features::kBraveAndroidExtensions)) {
    auto model = std::make_unique<Model>(render_frame_host, params);
    model->PopulateModel();
    return model;
  }
#endif  // BUILDFLAG(ENABLE_EXTENSIONS_CORE)
  return nullptr;
}

}  // namespace brave

#endif  // BRAVE_BROWSER_ANDROID_SELECTION_BRAVE_SELECTION_POPUP_EXTRA_ITEMS_H_
