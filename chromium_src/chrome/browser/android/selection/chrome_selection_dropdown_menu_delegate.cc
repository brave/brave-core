// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "chrome/browser/android/selection/chrome_selection_dropdown_menu_delegate.h"

#include <memory>

#include "base/feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "content/public/browser/context_menu_params.h"
#include "extensions/buildflags/buildflags.h"
#include "ui/base/mojom/menu_source_type.mojom-shared.h"

#define GetSelectionPopupExtraItems GetSelectionPopupExtraItems_ChromiumImpl
#include <chrome/browser/android/selection/chrome_selection_dropdown_menu_delegate.cc>
#undef GetSelectionPopupExtraItems

namespace android {

std::unique_ptr<ui::MenuModel>
ChromeSelectionDropdownMenuDelegate::GetSelectionPopupExtraItems(
    content::RenderFrameHost& render_frame_host,
    const content::ContextMenuParams& params) {
  if (params.source_type == ui::mojom::MenuSourceType::kNone ||
      params.source_type == ui::mojom::MenuSourceType::kMouse ||
      params.source_type == ui::mojom::MenuSourceType::kKeyboard) {
    return GetSelectionPopupExtraItems_ChromiumImpl(render_frame_host, params);
  }

  // The touch selection toolbar shows extension items only.
#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
  if (base::FeatureList::IsEnabled(features::kBraveAndroidExtensions)) {
    auto model = std::make_unique<ChromeSelectionDropdownMenuModel>(
        render_frame_host, params);
    model->PopulateModel();
    return model;
  }
#endif  // BUILDFLAG(ENABLE_EXTENSIONS_CORE)
  return nullptr;
}

}  // namespace android
