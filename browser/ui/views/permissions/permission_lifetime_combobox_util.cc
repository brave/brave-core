/* Copyright (c) 2027 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/permissions/permission_lifetime_combobox_util.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "brave/browser/ui/views/permissions/permission_lifetime_combobox_view.h"
#include "brave/components/permissions/permission_lifetime_utils.h"
#include "ui/views/view.h"

views::View* AddPermissionLifetimeComboboxIfNeeded(
    views::View* parent,
    base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate) {
  CHECK(parent);
  if (!delegate || !permissions::ShouldShowLifetimeOptions(delegate.get())) {
    return nullptr;
  }

  return parent->AddChildView(
      std::make_unique<PermissionLifetimeComboboxView>(std::move(delegate)));
}
