/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_SIDEBAR_BUILT_IN_ITEM_CATALOG_H_
#define BRAVE_BROWSER_UI_SIDEBAR_BUILT_IN_ITEM_CATALOG_H_

#include <optional>
#include <string_view>

#include "base/containers/span.h"
#include "base/memory/raw_ptr_exclusion.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/buildflags/buildflags.h"

static_assert(BUILDFLAG(ENABLE_SIDEBAR));

class Profile;

enum class SidePanelEntryId;

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace sidebar {

// Everything that defines one built-in sidebar item: its identity, how it
// looks, how it opens, and whether a given profile may be offered it. The rows
// live in kBuiltInItems in the .cc, in default display order.
//
// To add a built-in item: give it the next unused value in
// SidebarItem::BuiltInItemType, then add a row to kBuiltInItems. The row is the
// whole change - nothing in //brave/components/sidebar needs reading, and no
// other file in the browser layer needs editing.
struct BuiltInItemDescriptor {
  // The item's persisted id.
  SidebarItem::BuiltInItemType type;

  // Title, from either Brave's or Chromium's generated strings.
  int title_string_id;

  // The item's icon in the sidebar strip. A reference, not a pointer, so a row
  // cannot omit it - an item with no icon is not a thing. The view decides its
  // color and size.
  // RAW_PTR_EXCLUSION: Never allocated by PartitionAlloc (always points to a
  // global), so there is no benefit to using a raw_ptr, only cost.
  RAW_PTR_EXCLUSION const gfx::VectorIcon& icon;

  // How the item opens. kWebPanel and kNone items load `url`.
  SidebarItem::PanelType panel_type;

  // The registered SidePanelEntry a kSidePanel item opens. Set if and only if
  // `panel_type` is kSidePanel - see the static_assert beside the table.
  std::optional<SidePanelEntryId> side_panel_id;

  // Gates `panel_type` only, never whether the item is offered: when this
  // returns false the item still appears, but opens `url` in a tab. For a panel
  // that is still behind a feature flag while the item itself ships. A
  // predicate rather than a `base::Feature*` so the table stays constexpr.
  bool (*is_panel_enabled)() = nullptr;

  // The page the item opens. Empty for an item whose panel is registered
  // rather than loaded from a url.
  std::optional<std::string_view> url;

  // Whether this profile may be offered the item at all, right now: profile
  // type, policy, feature flag and opt-in state, in one answer. Null means
  // always. Compose OutsideGuestSession()/InRegularProfile() rather than
  // spelling a profile check out again.
  bool (*is_available)(Profile* profile) = nullptr;

  // The pref `is_available` depends on. Watched so the sidebar reacts while the
  // browser is running. Empty when `is_available` reads no pref - note that
  // profile type can't change, so a row restricted only by type needs none.
  std::optional<std::string_view> availability_pref;
};

// Every built-in item this build ships, in default display order. Rows for
// items whose feature is compiled out are absent.
base::span<const BuiltInItemDescriptor> GetBuiltInItemCatalog();

// The row for `type`, or nullptr if this build ships none - which is the case
// for SidebarItem::BuiltInItemType::kNone and for any item whose feature is
// compiled out.
const BuiltInItemDescriptor* FindBuiltInItemDescriptor(
    SidebarItem::BuiltInItemType type);

}  // namespace sidebar

#endif  // BRAVE_BROWSER_UI_SIDEBAR_BUILT_IN_ITEM_CATALOG_H_
