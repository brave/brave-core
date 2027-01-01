/* Copyright (c) 2027 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/views/permissions/embedded_permission_prompt_base_view.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/views/permissions/embedded_permission_prompt_view_delegate.h"
#include "components/permissions/permission_prompt.h"
#include "components/strings/grit/components_strings.h"
#include "ui/base/l10n/l10n_util.h"

// Forward declared to avoid adding a compile-time dependency on Brave's
// views. Implementation is provided by
// //brave/browser/ui/views/permissions/permission_lifetime_combobox_util.cc.
views::View* AddPermissionLifetimeComboboxIfNeeded(
    views::View* parent,
    base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate);

namespace {

base::WeakPtr<permissions::PermissionPrompt::Delegate> GetPromptDelegate(
    const base::WeakPtr<EmbeddedPermissionPromptViewDelegate>& view_delegate) {
  if (!view_delegate) {
    return nullptr;
  }
  return view_delegate->GetPermissionPromptDelegate();
}

}  // namespace

#include <chrome/browser/ui/views/permissions/embedded_permission_prompt_base_view.cc>

DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(EmbeddedPermissionPromptBaseView,
                                      kBraveAllowId);

std::vector<EmbeddedPermissionPromptBaseView::ButtonConfiguration>
EmbeddedPermissionPromptBaseView::BraveReplaceAllowThisTimeWithLifetimeOptions(
    std::vector<ButtonConfiguration> buttons) {
  auto prompt_delegate = GetPromptDelegate(delegate());
  if (!prompt_delegate) {
    return buttons;
  }

  auto allow_this_time = std::ranges::find(buttons, ButtonType::kAllowThisTime,
                                           &ButtonConfiguration::type);
  if (allow_this_time == buttons.end()) {
    // This prompt doesn't offer a one-time grant, so it has no decision this
    // class can attach a lifetime to.
    return buttons;
  }

  if (!AddPermissionLifetimeComboboxIfNeeded(this,
                                             std::move(prompt_delegate))) {
    // Lifetime options aren't offered for this request, so there's nothing to
    // collapse "Allow this time" into; leave the buttons as upstream built
    // them.
    return buttons;
  }

  // The combobox states for how long the permission is granted, so a single
  // durable "Allow" replaces any "Allow this time" button.
  const bool offers_durable_allow =
      std::ranges::any_of(buttons, [](const ButtonConfiguration& button) {
        return button.type == ButtonType::kAllow;
      });
  if (offers_durable_allow) {
    buttons.erase(allow_this_time);
  } else {
    // Prompts that only offer a one-time grant, such as the previously denied
    // one, would otherwise be left with no way to allow the permission.
    *allow_this_time = {l10n_util::GetStringUTF16(IDS_PERMISSION_ALLOW),
                        ButtonType::kAllow, allow_this_time->style,
                        kBraveAllowId};
  }

  // erase() may have invalidated |allow_this_time|, so look the durable button
  // up again.
  auto allow = std::ranges::find(buttons, ButtonType::kAllow,
                                 &ButtonConfiguration::type);
  CHECK(allow != buttons.end());
  allow->label = l10n_util::GetStringUTF16(IDS_PERMISSION_ALLOW);

  return buttons;
}
