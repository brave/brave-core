/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_SIDEBAR_PROFILE_BUILT_IN_ITEM_PROVIDER_H_
#define BRAVE_BROWSER_UI_SIDEBAR_PROFILE_BUILT_IN_ITEM_PROVIDER_H_

#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "brave/components/sidebar/browser/built_in_item_provider.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "components/prefs/pref_change_registrar.h"

class Profile;

namespace sidebar {

// Defined in built_in_item_catalog.h; forward-declared so a consumer of this
// header does not have to take the catalog with it.
struct BuiltInItemDescriptor;

// Answers, for one profile, which of the built-in items in
// built_in_item_catalog.h it may be offered right now - policy, feature flags,
// opt-in state and profile type - and builds each permitted one into a
// SidebarItem.
//
// Lives in the browser layer because every one of those answers does: grit
// strings, feature buildflags and Profile are all unavailable to
// //brave/components/sidebar, which is why SidebarService takes this as an
// injected BuiltInItemProvider.
//
// To add a built-in item, see BuiltInItemDescriptor in
// built_in_item_catalog.h. Nothing here needs changing.
class ProfileBuiltInItemProvider : public BuiltInItemProvider {
 public:
  explicit ProfileBuiltInItemProvider(Profile* profile);
  ~ProfileBuiltInItemProvider() override;

  ProfileBuiltInItemProvider(const ProfileBuiltInItemProvider&) = delete;
  ProfileBuiltInItemProvider& operator=(const ProfileBuiltInItemProvider&) =
      delete;

  // BuiltInItemProvider:
  std::vector<SidebarItem> GetAvailableItems() const override;
  void SetItemsChangedCallback(base::RepeatingClosure callback) override;

 private:
  // How `descriptor`'s item presents: title, url and panel behaviour.
  SidebarItem MakeItem(const BuiltInItemDescriptor& descriptor) const;

  const raw_ref<Profile> profile_;
  base::RepeatingClosure items_changed_callback_;
  PrefChangeRegistrar pref_change_registrar_;
};

}  // namespace sidebar

#endif  // BRAVE_BROWSER_UI_SIDEBAR_PROFILE_BUILT_IN_ITEM_PROVIDER_H_
