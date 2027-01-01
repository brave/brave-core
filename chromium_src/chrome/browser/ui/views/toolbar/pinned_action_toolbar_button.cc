/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button.h"

#include <optional>

#include "components/vector_icons/vector_icons.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/actions/actions.h"
#include "ui/base/models/image_model.h"

namespace {

// Our insecure download icon is the action item's image. Taking its color from
// there, ahead of the icon update, gives a button the right icon and color as
// soon as it is created.
void BraveUpdateInsecureIconColor(PinnedActionToolbarButton* button,
                                  actions::ActionItem* action_item) {
  const ui::ImageModel image = action_item->GetImage();
  const bool insecure =
      image.IsVectorIcon() && image.GetVectorIcon().vector_icon() ==
                                  &vector_icons::kNotSecureWarningOldIcon;
  button->SetIconEnabledColorsOverride(
      insecure ? std::optional<SkColor>(
                     image.GetVectorIcon().color().ResolveToSkColor(
                         button->GetColorProvider()))
               : std::nullopt);
}

}  // namespace

#include <chrome/browser/ui/views/toolbar/pinned_action_toolbar_button.cc>

bool PinnedActionToolbarButton::ShouldShowMenu() {
  return false;
}
