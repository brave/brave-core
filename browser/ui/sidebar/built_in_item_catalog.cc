/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/sidebar/built_in_item_catalog.h"

#include <algorithm>
#include <array>

#include "base/feature_list.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/grit/generated_resources.h"
#include "components/grit/brave_components_strings.h"
#include "components/prefs/pref_service.h"

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/constants.h"
#include "brave/components/brave_talk/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/components/playlist/core/browser/utils.h"
#include "brave/components/playlist/core/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/features.h"
#include "brave/components/brave_news/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

namespace sidebar {

namespace {

// The profile-type conditions, named once so a row that needs one composes it
// instead of restating it. A guest session has no persistent profile, so it
// rules out everything a private window does and more.

// Excludes guest sessions only - a private window still offers the item.
bool OutsideGuestSession(Profile* profile) {
  return !profile->IsGuestSession();
}

// Excludes guest sessions and private windows, tor and enterprise-isolated
// among them. maybe_unused because every row that composes it is behind a
// feature buildflag.
[[maybe_unused]] bool InRegularProfile(Profile* profile) {
  return OutsideGuestSession(profile) && !profile->IsIncognitoProfile() &&
         !profile->IsEnterpriseIsolatedModeProfile();
}

#if BUILDFLAG(ENABLE_BRAVE_TALK)
bool IsBraveTalkAvailable(Profile* profile) {
  return !profile->GetPrefs()->GetBoolean(brave_talk::prefs::kDisabledByPolicy);
}
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
bool IsWalletAvailable(Profile* profile) {
  return brave_wallet::IsAllowed(profile->GetPrefs());
}

bool IsWalletSidePanelEnabled() {
  return base::FeatureList::IsEnabled(
      brave_wallet::features::kBraveWalletSidePanel);
}
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

#if BUILDFLAG(ENABLE_PLAYLIST)
bool IsPlaylistAvailable(Profile* profile) {
  return InRegularProfile(profile) &&
         playlist::IsPlaylistAllowed(profile->GetPrefs());
}
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if BUILDFLAG(ENABLE_AI_CHAT)
bool IsChatUIAvailable(Profile* profile) {
  return InRegularProfile(profile) &&
         ai_chat::IsAIChatEnabled(profile->GetPrefs());
}
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
bool IsBraveNewsAvailable(Profile* profile) {
  // Only offer the Brave News item once the user has opted in, mirroring the
  // toolbar Brave News button which is also gated on this pref.
  return InRegularProfile(profile) &&
         base::FeatureList::IsEnabled(
             brave_news::features::kBraveNewsSidebar) &&
         profile->GetPrefs()->GetBoolean(brave_news::prefs::kBraveNewsOptedIn);
}
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

// Every built-in item this build ships, in default display order. One row
// carries an item's identity, presentation, panel behaviour and availability,
// so adding a built-in item is this row plus its id in
// SidebarItem::BuiltInItemType. Nothing else.
constexpr auto kBuiltInItems = std::to_array<BuiltInItemDescriptor>({
#if BUILDFLAG(ENABLE_AI_CHAT)
    {
        .type = SidebarItem::BuiltInItemType::kChatUI,
        .title_string_id = IDS_CHAT_UI_TITLE,
        .icon = kLeoProductBraveLeoIcon,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .side_panel_id = SidePanelEntryId::kChatUI,
        .is_available = &IsChatUIAvailable,
        .availability_pref = ai_chat::prefs::kEnabledByPolicy,
    },
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
#if BUILDFLAG(ENABLE_BRAVE_TALK)
    {
        .type = SidebarItem::BuiltInItemType::kBraveTalk,
        .title_string_id = IDS_SIDEBAR_BRAVE_TALK_ITEM_TITLE,
        .icon = kLeoProductBraveTalkIcon,
        // Brave Talk loads its url in the web panel rather than opening a
        // registered side panel entry, so it has no SidePanelEntryId.
        .panel_type = SidebarItem::PanelType::kWebPanel,
        .url = brave_talk::kBraveTalkURL,
        .is_available = &IsBraveTalkAvailable,
        .availability_pref = brave_talk::prefs::kDisabledByPolicy,
    },
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    {
        .type = SidebarItem::BuiltInItemType::kWallet,
        .title_string_id = IDS_SIDEBAR_WALLET_ITEM_TITLE,
        .icon = kLeoProductBraveWalletIcon,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .side_panel_id = SidePanelEntryId::kWallet,
        .is_panel_enabled = &IsWalletSidePanelEnabled,
        // Keep the wallet page URL even though the panel is registered, so
        // IsURLAlreadyAddedToSidebar() / HiddenDefaultSidebarItemsContains()
        // match brave://wallet and the + bubble does not offer a duplicate
        // web-type shortcut. It is also what the item opens while
        // kBraveWalletSidePanel is off.
        .url = kBraveUIWalletPageURL,
        .is_available = &IsWalletAvailable,
        .availability_pref = brave_wallet::kBraveWalletDisabledByPolicy,
    },
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
    {
        .type = SidebarItem::BuiltInItemType::kBookmarks,
        .title_string_id = IDS_SIDEBAR_BOOKMARKS_ITEM_TITLE,
        .icon = kLeoProductBookmarksIcon,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .side_panel_id = SidePanelEntryId::kBookmarks,
        .is_available = &OutsideGuestSession,
    },
    {
        .type = SidebarItem::BuiltInItemType::kReadingList,
        .title_string_id = IDS_READ_LATER_TITLE,
        .icon = kLeoReadingListIcon,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .side_panel_id = SidePanelEntryId::kReadingList,
        .is_available = &OutsideGuestSession,
    },
#if BUILDFLAG(ENABLE_PLAYLIST)
    {
        .type = SidebarItem::BuiltInItemType::kPlaylist,
        .title_string_id = IDS_SIDEBAR_PLAYLIST_ITEM_TITLE,
        .icon = kLeoProductPlaylistIcon,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .side_panel_id = SidePanelEntryId::kPlaylist,
        .url = kPlaylistURL,
        .is_available = &IsPlaylistAvailable,
        .availability_pref = playlist::kPlaylistEnabledPref,
    },
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    {
        .type = SidebarItem::BuiltInItemType::kBraveNews,
        .title_string_id = IDS_BRAVE_NEWS_TITLE,
        .icon = kLeoProductBraveNewsIcon,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .side_panel_id = SidePanelEntryId::kBraveNews,
        .url = kBraveNewsURL,
        .is_available = &IsBraveNewsAvailable,
        // Show/hide the item as the user opts in or out.
        .availability_pref = brave_news::prefs::kBraveNewsOptedIn,
    },
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)
    {
        .type = SidebarItem::BuiltInItemType::kNotes,
        .title_string_id = IDS_SIDEBAR_NOTES_ITEM_TITLE,
        .icon = kLeoClipboardIcon,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .side_panel_id = SidePanelEntryId::kNotes,
    },
});

// A row's `type` is what every lookup keys on, so a copy-pasted row that keeps
// the type it was copied from would quietly shadow the original.
static_assert(
    [] {
      for (size_t i = 0; i < kBuiltInItems.size(); ++i) {
        for (size_t j = i + 1; j < kBuiltInItems.size(); ++j) {
          if (kBuiltInItems[i].type == kBuiltInItems[j].type) {
            return false;
          }
        }
      }
      return true;
    }(),
    "kBuiltInItems has two rows for the same BuiltInItemType.");

// SidePanelIdFromSideBarItemType() turns `side_panel_id` into a hard
// requirement for a kSidePanel item, and a kWebPanel or kNone item opening a
// registered panel entry would be a contradiction.
static_assert(
    std::ranges::all_of(kBuiltInItems,
                        [](const auto& d) {
                          return (d.panel_type ==
                                  SidebarItem::PanelType::kSidePanel) ==
                                 d.side_panel_id.has_value();
                        }),
    "A kBuiltInItems row has a side_panel_id without PanelType::kSidePanel, "
    "or the other way round.");

}  // namespace

base::span<const BuiltInItemDescriptor> GetBuiltInItemCatalog() {
  return kBuiltInItems;
}

const BuiltInItemDescriptor* FindBuiltInItemDescriptor(
    SidebarItem::BuiltInItemType type) {
  const auto iter =
      std::ranges::find(kBuiltInItems, type, &BuiltInItemDescriptor::type);
  return iter == kBuiltInItems.end() ? nullptr : &*iter;
}

}  // namespace sidebar
