/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_SIDEBAR_BROWSER_BUILT_IN_ITEM_PROVIDER_H_
#define BRAVE_COMPONENTS_SIDEBAR_BROWSER_BUILT_IN_ITEM_PROVIDER_H_

#include <vector>

#include "base/functional/callback_forward.h"
#include "brave/components/sidebar/browser/sidebar_item.h"

namespace sidebar {

// Supplies the built-in items a profile offers. Which items exist, how they are
// presented, and whether each is permitted right now are all decided outside
// this component - they depend on feature buildflags, policy prefs, opt-in
// state, localized strings and profile type - so SidebarService takes them from
// a provider rather than knowing about Wallet, Playlist, Leo, News or Talk
// itself.
class BuiltInItemProvider {
 public:
  virtual ~BuiltInItemProvider() = default;

  // The built-in items this profile may show right now, in default display
  // order. Items whose feature is compiled out, blocked by policy, or not yet
  // opted into are absent. An item's position in the result is where it should
  // land if SidebarService has to insert it fresh.
  //
  // The result can change mid-session - see SetItemsChangedCallback().
  virtual std::vector<SidebarItem> GetAvailableItems() const = 0;

  // Invoked whenever the result of GetAvailableItems() may have changed.
  //
  // SidebarService calls this once, from its constructor: the provider has to
  // exist before the service that owns it, so the subscription can't be a
  // constructor argument. A plain callback rather than an observer list because
  // the owning service is the only subscriber there can be.
  virtual void SetItemsChangedCallback(base::RepeatingClosure callback) = 0;
};

}  // namespace sidebar

#endif  // BRAVE_COMPONENTS_SIDEBAR_BROWSER_BUILT_IN_ITEM_PROVIDER_H_
