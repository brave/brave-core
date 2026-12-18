/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/sidebar/profile_built_in_item_provider.h"

#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/feature_list.h"
#include "base/types/to_address.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/grit/generated_resources.h"
#include "components/grit/brave_components_strings.h"
#include "components/prefs/pref_service.h"
#include "ui/base/l10n/l10n_util.h"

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

// Everything that defines one built-in item. Declared in the header only as an
// incomplete type - what a built-in item is made of is nobody else's business.
struct BuiltInItemDescriptor {
  // The item's persisted id.
  SidebarItem::BuiltInItemType type;

  // Title, from either Brave's or Chromium's generated strings.
  int title_string_id;

  // How the item opens. A kSidePanel item resolves its SidePanelEntry from
  // `type` and needs no url of its own; kWebPanel and kNone items load `url`.
  SidebarItem::PanelType panel_type;

  // Gates `panel_type` only, never whether the item is offered: when this
  // returns false the item still appears, but opens in a tab. For a panel
  // that is still behind a feature flag while the item itself ships. A
  // predicate rather than a `base::Feature*` so the table stays constexpr - a
  // raw pointer member is not allowed, and raw_ptr is not usable in constant
  // evaluation.
  bool (*is_panel_enabled)() = nullptr;

  // The page the item opens. Empty for an item whose panel is registered
  // rather than loaded from a url.
  std::optional<std::string_view> url;

  // Whether this profile may be offered the item at all, right now: profile
  // type, policy, feature flag and opt-in state, in one answer. Null means
  // always. Compose OutsideGestSession()/InRegularProfile() rather than
  // spelling a profile check out again.
  bool (*is_available)(Profile* profile) = nullptr;

  // The pref `is_available` depends on. Watched so the sidebar reacts while the
  // browser is running. Empty when `is_available` reads no pref - note that
  // profile type can't change, so a row restricted only by type needs none.
  std::optional<std::string_view> availability_pref;
};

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

// Every built-in item this build ships, in default display order. This is the
// single place that defines them: one row carries an item's identity,
// presentation, availability and the pref that availability depends on, so
// adding a built-in item is one row here plus
//   - its id in SidebarItem::BuiltInItemType,
//   - its SidePanelEntryId mapping in sidebar_utils.cc, if it opens a side
//     panel,
//   - its icon in sidebar_items_contents_view.cc.
// Nothing else, and nothing in //brave/components/sidebar beyond the id.
constexpr auto kBuiltInItems = std::to_array<BuiltInItemDescriptor>({
#if BUILDFLAG(ENABLE_AI_CHAT)
    {
        .type = SidebarItem::BuiltInItemType::kChatUI,
        .title_string_id = IDS_CHAT_UI_TITLE,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .is_available = &IsChatUIAvailable,
        .availability_pref = ai_chat::prefs::kEnabledByPolicy,
    },
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
#if BUILDFLAG(ENABLE_BRAVE_TALK)
    {
        .type = SidebarItem::BuiltInItemType::kBraveTalk,
        .title_string_id = IDS_SIDEBAR_BRAVE_TALK_ITEM_TITLE,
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
        .panel_type = SidebarItem::PanelType::kSidePanel,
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
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .is_available = &OutsideGuestSession,
    },
    {
        .type = SidebarItem::BuiltInItemType::kReadingList,
        .title_string_id = IDS_READ_LATER_TITLE,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .is_available = &OutsideGuestSession,
    },
#if BUILDFLAG(ENABLE_PLAYLIST)
    {
        .type = SidebarItem::BuiltInItemType::kPlaylist,
        .title_string_id = IDS_SIDEBAR_PLAYLIST_ITEM_TITLE,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .url = kPlaylistURL,
        .is_available = &IsPlaylistAvailable,
        .availability_pref = playlist::kPlaylistEnabledPref,
    },
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    {
        .type = SidebarItem::BuiltInItemType::kBraveNews,
        .title_string_id = IDS_BRAVE_NEWS_TITLE,
        .panel_type = SidebarItem::PanelType::kSidePanel,
        .url = kBraveNewsURL,
        .is_available = &IsBraveNewsAvailable,
        // Show/hide the item as the user opts in or out.
        .availability_pref = brave_news::prefs::kBraveNewsOptedIn,
    },
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)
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

}  // namespace

ProfileBuiltInItemProvider::ProfileBuiltInItemProvider(Profile* profile)
    : profile_(CHECK_DEREF(profile)) {}

ProfileBuiltInItemProvider::~ProfileBuiltInItemProvider() = default;

std::vector<SidebarItem> ProfileBuiltInItemProvider::GetAvailableItems() const {
  std::vector<SidebarItem> items;
  for (const auto& descriptor : kBuiltInItems) {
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
  for (const auto& descriptor : kBuiltInItems) {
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
