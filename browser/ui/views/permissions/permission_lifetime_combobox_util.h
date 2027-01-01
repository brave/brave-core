/* Copyright (c) 2027 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_PERMISSIONS_PERMISSION_LIFETIME_COMBOBOX_UTIL_H_
#define BRAVE_BROWSER_UI_VIEWS_PERMISSIONS_PERMISSION_LIFETIME_COMBOBOX_UTIL_H_

#include "base/memory/weak_ptr.h"
#include "components/permissions/permission_prompt.h"

namespace views {
class View;
}  // namespace views

// Adds a PermissionLifetimeComboboxView to |parent| when all the requests of
// |delegate| support a lifetime. Returns the added view, or nullptr when the
// prompt must not offer lifetime options.
views::View* AddPermissionLifetimeComboboxIfNeeded(
    views::View* parent,
    base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate);

#endif  // BRAVE_BROWSER_UI_VIEWS_PERMISSIONS_PERMISSION_LIFETIME_COMBOBOX_UTIL_H_
