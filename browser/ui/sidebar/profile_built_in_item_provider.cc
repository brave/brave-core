/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/sidebar/profile_built_in_item_provider.h"

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/types/to_address.h"
#include "brave/browser/ui/sidebar/built_in_item_catalog.h"
#include "chrome/browser/profiles/profile.h"
#include "ui/base/l10n/l10n_util.h"

namespace sidebar {

ProfileBuiltInItemProvider::ProfileBuiltInItemProvider(Profile* profile)
    : profile_(CHECK_DEREF(profile)) {}

ProfileBuiltInItemProvider::~ProfileBuiltInItemProvider() = default;

std::vector<SidebarItem> ProfileBuiltInItemProvider::GetAvailableItems() const {
  std::vector<SidebarItem> items;
  for (const auto& descriptor : GetBuiltInItemCatalog()) {
    // A row with no predicate is offered to every profile.
    if (!descriptor.is_available ||
        descriptor.is_available(base::to_address(profile_))) {
      items.push_back(MakeItem(descriptor));
    }
  }
  return items;
}

void ProfileBuiltInItemProvider::SetItemsChangedCallback(
    base::RepeatingClosure callback) {
  CHECK(!items_changed_callback_) << "Only the owning service subscribes.";
  items_changed_callback_ = std::move(callback);

  // Watch the prefs an is_available predicate reads, so the sidebar reacts to
  // a policy or opt-in change mid-session. What a predicate reads of the
  // profile itself needs no observer - a profile's type never changes.
  pref_change_registrar_.Init(profile_->GetPrefs());
  for (const auto& descriptor : GetBuiltInItemCatalog()) {
    if (descriptor.availability_pref) {
      pref_change_registrar_.Add(*descriptor.availability_pref,
                                 items_changed_callback_);
    }
  }
}

SidebarItem ProfileBuiltInItemProvider::MakeItem(
    const BuiltInItemDescriptor& descriptor) const {
  const bool panel_enabled =
      !descriptor.is_panel_enabled || descriptor.is_panel_enabled();

  return SidebarItem::CreateBuiltInItem(
      descriptor.type, l10n_util::GetStringUTF16(descriptor.title_string_id),
      panel_enabled ? descriptor.panel_type : SidebarItem::PanelType::kNone,
      descriptor.url ? GURL(*descriptor.url) : GURL());
}

}  // namespace sidebar
