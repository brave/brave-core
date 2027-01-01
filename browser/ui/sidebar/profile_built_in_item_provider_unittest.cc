/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/sidebar/profile_built_in_item_provider.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

#include "base/containers/to_vector.h"
#include "base/test/bind.h"
#include "base/test/scoped_feature_list.h"
#include "base/values.h"
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "chrome/test/base/testing_profile.h"
#include "components/prefs/pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/vector_icon_types.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/features.h"
#include "brave/components/brave_news/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/constants.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/common/features.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/components/playlist/core/common/features.h"
#include "brave/components/playlist/core/common/pref_names.h"
#endif

namespace sidebar {

namespace {

using BuiltInItemType = SidebarItem::BuiltInItemType;

std::vector<BuiltInItemType> TypesOf(const std::vector<SidebarItem>& items) {
  return base::ToVector(items, &SidebarItem::built_in_item_type);
}

std::optional<SidebarItem> Find(const std::vector<SidebarItem>& items,
                                BuiltInItemType type) {
  auto iter = std::ranges::find(items, type, &SidebarItem::built_in_item_type);
  if (iter == items.end()) {
    return std::nullopt;
  }
  return *iter;
}

bool Contains(const std::vector<SidebarItem>& items, BuiltInItemType type) {
  return !!Find(items, type);
}

}  // namespace

class ProfileBuiltInItemProviderTest : public testing::Test {
 public:
  ProfileBuiltInItemProviderTest() {
    // Pin the flags that gate built-in items so expectations don't depend on
    // their compiled-in defaults.
    std::vector<base::test::FeatureRef> enabled;
#if BUILDFLAG(ENABLE_AI_CHAT)
    enabled.push_back(ai_chat::features::kAIChat);
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
    enabled.push_back(playlist::features::kPlaylist);
#endif
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    enabled.push_back(brave_news::features::kBraveNewsSidebar);
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    enabled.push_back(brave_wallet::features::kBraveWalletSidePanel);
#endif
    feature_list_.InitWithFeatures(enabled, {});
  }

  ~ProfileBuiltInItemProviderTest() override = default;

  void SetUp() override {
    // The factory registers the sidebar profile prefs, so it has to exist
    // before any TestingProfile does.
    SidebarServiceFactory::GetInstance();
    profile_ = std::make_unique<TestingProfile>();
  }

  TestingProfile* profile() { return profile_.get(); }

  std::vector<SidebarItem> ItemsFor(Profile* profile) {
    return ProfileBuiltInItemProvider(profile).GetAvailableItems();
  }

  std::vector<SidebarItem> Items() { return ItemsFor(profile_.get()); }

  base::test::ScopedFeatureList feature_list_;
  content::BrowserTaskEnvironment browser_task_environment_;
  std::unique_ptr<TestingProfile> profile_;
};

// The catalog's order, restated here rather than read back from the catalog, so
// that reordering it has to be a deliberate change in two places.
TEST_F(ProfileBuiltInItemProviderTest, DefaultOrder) {
  EXPECT_EQ(TypesOf(Items()), (std::vector<BuiltInItemType>{
#if BUILDFLAG(ENABLE_AI_CHAT)
                                  BuiltInItemType::kChatUI,
#endif
#if BUILDFLAG(ENABLE_BRAVE_TALK)
                                  BuiltInItemType::kBraveTalk,
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
                                  BuiltInItemType::kWallet,
#endif
                                  BuiltInItemType::kBookmarks,
                                  BuiltInItemType::kReadingList,
#if BUILDFLAG(ENABLE_PLAYLIST)
                                  BuiltInItemType::kPlaylist,
#endif
                                  // kBraveNews needs opt-in, so it is absent
                                  // from a fresh profile.
                                  BuiltInItemType::kNotes,
                              }));
}

// Every item the catalog offers is one SidebarService will accept.
TEST_F(ProfileBuiltInItemProviderTest, ItemsAreValid) {
  const auto items = Items();
  ASSERT_FALSE(items.empty());
  for (const auto& item : items) {
    EXPECT_TRUE(item.IsValidItem())
        << static_cast<int>(item.built_in_item_type);
    EXPECT_TRUE(item.is_built_in_type());
  }
}

// Every offered item can be drawn. GetBuiltInItemIcon() CHECKs rather than
// returning a placeholder, so a row whose icon went missing fails here instead
// of the first time the sidebar paints.
TEST_F(ProfileBuiltInItemProviderTest, EveryItemHasAnIcon) {
  const auto items = Items();
  ASSERT_FALSE(items.empty());
  for (const auto& item : items) {
    EXPECT_FALSE(GetBuiltInItemIcon(item.built_in_item_type).is_empty())
        << static_cast<int>(item.built_in_item_type);
  }
}

// A kSidePanel item must resolve to a registered entry, and the panel id must
// round-trip back to the same item - the two directions read one catalog, and
// this is what pins them to each other.
TEST_F(ProfileBuiltInItemProviderTest, SidePanelIdsRoundTrip) {
  const auto items = Items();
  ASSERT_FALSE(items.empty());
  for (const auto& item : items) {
    if (!item.is_side_panel_type()) {
      continue;
    }
    const auto id = SidePanelIdFromSideBarItemType(item.built_in_item_type);
    EXPECT_EQ(item.built_in_item_type, BuiltInItemTypeFromSidePanelId(id))
        << static_cast<int>(item.built_in_item_type);
  }
}

// A guest session has no persistent profile, so it offers neither the items
// backed by one nor anything a private window withholds.
TEST_F(ProfileBuiltInItemProviderTest, GuestSessionExcludesItems) {
  TestingProfile::Builder builder;
  builder.SetGuestSession();
  auto guest_profile = builder.Build();

  const auto items = ItemsFor(guest_profile.get());
  for (const auto type :
       {BuiltInItemType::kBookmarks, BuiltInItemType::kReadingList,
        BuiltInItemType::kChatUI, BuiltInItemType::kPlaylist,
        BuiltInItemType::kBraveNews}) {
    EXPECT_FALSE(Contains(items, type)) << static_cast<int>(type);
  }
}

TEST_F(ProfileBuiltInItemProviderTest, PrivateWindowExcludesItems) {
  auto* otr_profile =
      profile()->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  ASSERT_TRUE(otr_profile->IsIncognitoProfile());

  const auto items = ItemsFor(otr_profile);
  for (const auto type : {BuiltInItemType::kChatUI, BuiltInItemType::kPlaylist,
                          BuiltInItemType::kBraveNews}) {
    EXPECT_FALSE(Contains(items, type)) << static_cast<int>(type);
  }
  // Unlike a guest session, a private window still reads the parent profile's
  // bookmarks and reading list.
  EXPECT_TRUE(Contains(items, BuiltInItemType::kBookmarks));
  EXPECT_TRUE(Contains(items, BuiltInItemType::kReadingList));
}

#if BUILDFLAG(ENABLE_PLAYLIST)
// A pref change that affects availability has to reach the service, or a policy
// update would not take effect until the next launch. Playlist stands in for
// every item with an availability pref - they are all registered from the same
// table.
TEST_F(ProfileBuiltInItemProviderTest, AvailabilityPrefChangeNotifies) {
  ProfileBuiltInItemProvider provider(profile());

  int notifications = 0;
  provider.SetItemsChangedCallback(
      base::BindLambdaForTesting([&notifications] { ++notifications; }));

  profile()->GetTestingPrefService()->SetManagedPref(
      playlist::kPlaylistEnabledPref, base::Value(false));
  EXPECT_EQ(1, notifications);
  EXPECT_FALSE(
      Contains(provider.GetAvailableItems(), BuiltInItemType::kPlaylist));
}

// BravePlaylistEnabled set managed-false hides the item even while the Playlist
// feature flag is on. A non-managed user toggle must not hide it - the user has
// to be able to flip it back.
TEST_F(ProfileBuiltInItemProviderTest, PlaylistHiddenOnlyByPolicy) {
  ASSERT_TRUE(Contains(Items(), BuiltInItemType::kPlaylist));

  profile()->GetPrefs()->SetBoolean(playlist::kPlaylistEnabledPref, false);
  EXPECT_TRUE(Contains(Items(), BuiltInItemType::kPlaylist));

  profile()->GetTestingPrefService()->SetManagedPref(
      playlist::kPlaylistEnabledPref, base::Value(false));
  EXPECT_FALSE(Contains(Items(), BuiltInItemType::kPlaylist));
}
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
// Until the user opts in to Brave News the item is not offered, even with the
// kBraveNewsSidebar feature enabled.
TEST_F(ProfileBuiltInItemProviderTest, BraveNewsRequiresOptIn) {
  EXPECT_FALSE(Contains(Items(), BuiltInItemType::kBraveNews));

  profile()->GetPrefs()->SetBoolean(brave_news::prefs::kBraveNewsOptedIn, true);
  EXPECT_TRUE(Contains(Items(), BuiltInItemType::kBraveNews));

  profile()->GetPrefs()->SetBoolean(brave_news::prefs::kBraveNewsOptedIn,
                                    false);
  EXPECT_FALSE(Contains(Items(), BuiltInItemType::kBraveNews));
}
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

#if BUILDFLAG(ENABLE_BRAVE_TALK)
// Brave Talk is the one built-in item that loads a url in the web panel rather
// than opening a registered side panel entry.
TEST_F(ProfileBuiltInItemProviderTest, BraveTalkIsAWebPanelItem) {
  const auto item = Find(Items(), BuiltInItemType::kBraveTalk);
  ASSERT_TRUE(item);
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel, item->panel_type);
  EXPECT_EQ(GURL(brave_talk::kBraveTalkURL), item->url);
  EXPECT_FALSE(item->is_side_panel_type());
}
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
// The wallet panel is still behind a flag; with it off the item opens the
// wallet page in a tab instead.
TEST_F(ProfileBuiltInItemProviderTest, WalletOpensInTabWithoutSidePanel) {
  {
    const auto item = Find(Items(), BuiltInItemType::kWallet);
    ASSERT_TRUE(item);
    EXPECT_EQ(SidebarItem::PanelType::kSidePanel, item->panel_type);
  }

  base::test::ScopedFeatureList disabled_side_panel;
  disabled_side_panel.InitAndDisableFeature(
      brave_wallet::features::kBraveWalletSidePanel);

  const auto item = Find(Items(), BuiltInItemType::kWallet);
  ASSERT_TRUE(item);
  EXPECT_EQ(SidebarItem::PanelType::kNone, item->panel_type);
  // The url is kept either way, so the + bubble doesn't offer brave://wallet
  // as a duplicate web shortcut.
  EXPECT_FALSE(item->url.is_empty());
}
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

TEST_F(ProfileBuiltInItemProviderTest, NotesIsASidePanelItem) {
  const auto item = Find(Items(), BuiltInItemType::kNotes);
  ASSERT_TRUE(item);
  EXPECT_TRUE(item->IsValidItem());
  EXPECT_TRUE(item->is_built_in_type());
  EXPECT_TRUE(item->is_side_panel_type());
  EXPECT_EQ(SidebarItem::PanelType::kSidePanel, item->panel_type);
}

}  // namespace sidebar
