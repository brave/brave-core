/* Copyright (c) 2027 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/permissions/permission_lifetime_combobox_view.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/permissions/permission_lifetime_options.h"
#include "brave/components/permissions/permission_lifetime_utils.h"
#include "components/grit/brave_components_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/combobox_model.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/controls/combobox/combobox.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/style/typography.h"
#include "ui/views/view_class_properties.h"

namespace {

// Shows the permission lifetime options and applies the selected value to all
// permissions currently visible in the prompt.
class PermissionLifetimeCombobox : public views::Combobox,
                                   public ui::ComboboxModel {
  METADATA_HEADER(PermissionLifetimeCombobox, views::Combobox)
 public:
  explicit PermissionLifetimeCombobox(
      base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate)
      : delegate_(std::move(delegate)),
        lifetime_options_(permissions::CreatePermissionLifetimeOptions()) {
    SetCallback(base::BindRepeating(&PermissionLifetimeCombobox::OnItemSelected,
                                    base::Unretained(this)));
    SetModel(this);
    OnItemSelected();
    SetAccessibleName(l10n_util::GetStringUTF16(
        IDS_PERMISSIONS_BUBBLE_LIFETIME_COMBOBOX_LABEL));
    SetProperty(views::kElementIdentifierKey,
                PermissionLifetimeComboboxView::kComboboxId);
  }

  PermissionLifetimeCombobox(const PermissionLifetimeCombobox&) = delete;
  PermissionLifetimeCombobox& operator=(const PermissionLifetimeCombobox&) =
      delete;

  // ui::ComboboxModel:
  size_t GetItemCount() const override { return lifetime_options_.size(); }

  std::u16string GetItemAt(size_t index) const override {
    return lifetime_options_[index].label;
  }

 private:
  void OnItemSelected() {
    if (!delegate_) {
      return;
    }
    permissions::SetRequestsLifetime(
        lifetime_options_, GetSelectedIndex().value(), delegate_.get());
  }

  base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate_;
  std::vector<permissions::PermissionLifetimeOption> lifetime_options_;
};

BEGIN_METADATA(PermissionLifetimeCombobox)
END_METADATA

}  // namespace

DEFINE_CLASS_ELEMENT_IDENTIFIER_VALUE(PermissionLifetimeComboboxView,
                                      kComboboxId);

PermissionLifetimeComboboxView::PermissionLifetimeComboboxView(
    base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate) {
  // A single line container for the label and the combobox.
  SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      views::LayoutProvider::Get()->GetDistanceMetric(
          views::DISTANCE_RELATED_BUTTON_HORIZONTAL)));

  auto label = std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_PERMISSIONS_BUBBLE_LIFETIME_COMBOBOX_LABEL),
      views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY);
  label->SetMultiLine(true);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  AddChildView(std::move(label));

  auto* combobox = AddChildView(
      std::make_unique<PermissionLifetimeCombobox>(std::move(delegate)));
  static_cast<views::BoxLayout*>(GetLayoutManager())
      ->SetFlexForView(combobox, 1);
}

PermissionLifetimeComboboxView::~PermissionLifetimeComboboxView() = default;

BEGIN_METADATA(PermissionLifetimeComboboxView)
END_METADATA
