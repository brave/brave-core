/* Copyright (c) 2027 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_PERMISSIONS_PERMISSION_LIFETIME_COMBOBOX_VIEW_H_
#define BRAVE_BROWSER_UI_VIEWS_PERMISSIONS_PERMISSION_LIFETIME_COMBOBOX_VIEW_H_

#include "base/memory/weak_ptr.h"
#include "components/permissions/permission_prompt.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

// A labeled combobox that lets the user choose for how long the permissions of
// a prompt are granted. The selected lifetime is applied to every request of
// the prompt, the initial selection included.
class PermissionLifetimeComboboxView : public views::View {
  METADATA_HEADER(PermissionLifetimeComboboxView, views::View)

 public:
  // Identifies the combobox itself, not this container.
  DECLARE_CLASS_ELEMENT_IDENTIFIER_VALUE(kComboboxId);

  explicit PermissionLifetimeComboboxView(
      base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate);
  PermissionLifetimeComboboxView(const PermissionLifetimeComboboxView&) =
      delete;
  PermissionLifetimeComboboxView& operator=(
      const PermissionLifetimeComboboxView&) = delete;
  ~PermissionLifetimeComboboxView() override;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_PERMISSIONS_PERMISSION_LIFETIME_COMBOBOX_VIEW_H_
