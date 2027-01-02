/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_origin/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/testing_profile.h"
#include "components/prefs/pref_service.h"
#include "components/version_info/channel.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gmock/include/gmock/gmock-matchers.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/bubble/bubble_border.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/constants.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#endif

using ::testing::Eq;
using ::testing::Optional;

namespace sidebar {

class MockSidebarModelObserver : public SidebarModel::Observer {
 public:
  MockSidebarModelObserver() = default;
  ~MockSidebarModelObserver() override = default;

  MOCK_METHOD(void,
              OnItemAdded,
              (const SidebarItem& item, size_t index, bool user_gesture),
              (override));
  MOCK_METHOD(void,
              OnItemMoved,
              (const SidebarItem& item, size_t from, size_t to),
              (override));
  MOCK_METHOD(void, OnItemRemoved, (size_t index), (override));
  MOCK_METHOD(void,
              OnActiveIndexChanged,
              (std::optional<size_t> old_index,
               std::optional<size_t> new_index),
              (override));
  MOCK_METHOD(void,
              OnItemUpdated,
              (const SidebarItem& item, const SidebarItemUpdate& update),
              (override));
  MOCK_METHOD(void,
              OnFaviconUpdatedForItem,
              (const SidebarItem& item, const gfx::ImageSkia& image),
              (override));
};

class SidebarModelTest : public testing::Test {
 public:
  SidebarModelTest() {
#if BUILDFLAG(ENABLE_AI_CHAT)
    // SidebarService only creates the Leo item while kAIChat is enabled. Pin
    // it before the profile and SidebarService are created in SetUp().
    scoped_feature_list_.InitAndEnableFeature(ai_chat::features::kAIChat);
#endif
  }

  ~SidebarModelTest() override = default;

  void SetUp() override {
    // Instantiate SidebarServiceFactory before creating TestingProfile
    // as SidebarServiceFactory registers profile prefs.
    SidebarServiceFactory::GetInstance();
    // SidebarModel's ctor asks for the HistoryService. Instantiating the
    // factory before the profile is what makes it hand back null here
    // (ServiceIsNULLWhileTesting) instead of building a real service.
    HistoryServiceFactory::GetInstance();
    profile_ = std::make_unique<TestingProfile>();
    service_ = SidebarServiceFactory::GetForProfile(profile_.get());
    model_ = std::make_unique<SidebarModel>(profile_.get());
    observation_.Observe(model_.get());
  }

  Profile* profile() { return profile_.get(); }
  SidebarModel* model() { return model_.get(); }
  SidebarService* service() { return service_; }

  base::test::ScopedFeatureList scoped_feature_list_;
  content::BrowserTaskEnvironment browser_task_environment_;
  testing::NiceMock<MockSidebarModelObserver> observer_;
  std::unique_ptr<TestingProfile> profile_;
  std::unique_ptr<SidebarModel> model_;
  base::ScopedObservation<SidebarModel, SidebarModel::Observer> observation_{
      &observer_};
  raw_ptr<SidebarService> service_ = nullptr;
};

TEST_F(SidebarModelTest, ItemsChangedTest) {
  EXPECT_THAT(model()->active_index(), Eq(std::nullopt));

  // Record the initial item count before adding custom items.
  const size_t initial_item_count = service()->items().size();

  // Add custom items to ensure we have enough items for testing moves.
  // We need at least 4 items to test all the move scenarios.
  SidebarItem new_item = SidebarItem::CreateWebTabItem(
      GURL("https://www.brave.com/"), u"brave software");

  service()->AddItem(new_item);

  // The "brave software" item is at the initial_item_count index.
  const size_t brave_item_index = initial_item_count;

  // Add more custom items if needed to reach at least 4 items total.
  while (service()->items().size() < 4) {
    SidebarItem extra_item = SidebarItem::CreateWebTabItem(
        GURL("https://extra" + base::NumberToString(service()->items().size()) +
             ".com/"),
        u"extra item");
    service()->AddItem(extra_item);
  }

  const auto items_count = service()->items().size();
  ASSERT_GE(items_count, 4u) << "Need at least 4 items for move tests";

  // Update the "brave software" item w/ url change.
  SidebarItemUpdate expected_update{brave_item_index, false, true};
  EXPECT_CALL(observer_, OnItemUpdated(testing::_, expected_update)).Times(1);
  service()->UpdateItem(SidebarItem::CreateWebTabItem(
                            GURL("https://www.brave.com/"), u"brave software"),
                        SidebarItem::CreateWebTabItem(
                            GURL("https://brave.com/"), u"brave software"));
  testing::Mock::VerifyAndClearExpectations(&observer_);

  // Update the same item w/o url change.
  expected_update.url_updated = false;
  expected_update.title_updated = true;
  EXPECT_CALL(observer_, OnItemUpdated(testing::_, expected_update)).Times(1);
  service()->UpdateItem(
      SidebarItem::CreateWebTabItem(GURL("https://brave.com/"),
                                    u"brave software"),
      SidebarItem::CreateWebTabItem(GURL("https://brave.com/"), u"brave"));
  testing::Mock::VerifyAndClearExpectations(&observer_);

  // Move item at 1 to at index 2.
  // Total size and active index is not changed when currently active index is
  // -1.
  const size_t items_size = service()->items().size();
  // Cache data at index 1.
  const auto item_data = service()->items()[1];

  EXPECT_CALL(observer_, OnItemMoved(testing::_, 1, 2)).Times(1);
  EXPECT_CALL(observer_, OnActiveIndexChanged(testing::_, testing::_)).Times(0);
  service()->MoveItem(1, 2);
  testing::Mock::VerifyAndClearExpectations(&observer_);

  EXPECT_EQ(item_data.built_in_item_type,
            service()->items()[2].built_in_item_type);
  EXPECT_EQ(item_data.url, service()->items()[2].url);
  EXPECT_EQ(item_data.title, service()->items()[2].title);
  EXPECT_THAT(model()->active_index(), Eq(std::nullopt));
  EXPECT_EQ(items_size, service()->items().size());

  model()->SetActiveIndex(1);
  EXPECT_THAT(model()->active_index(), Optional(1u));

  // Move item at 1 to 2. This causes active index change because item at 1 was
  // active item. After moving, active item index should be 2.
  EXPECT_CALL(observer_, OnItemMoved(testing::_, 1, 2)).Times(1);
  EXPECT_CALL(observer_, OnActiveIndexChanged(Optional(1), Optional(2)))
      .Times(1);
  service()->MoveItem(1, 2);
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_THAT(model()->active_index(), Optional(2u));

  // Moving item from 1 to 0 doesn't affect active index.
  EXPECT_CALL(observer_, OnItemMoved(testing::_, 1, 0)).Times(1);
  EXPECT_CALL(observer_, OnActiveIndexChanged(testing::_, testing::_)).Times(0);
  service()->MoveItem(1, 0);
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_THAT(model()->active_index(), Optional(2u));

  // Moving item from 3 to 0 affect active index. Items behind the active
  // item(at 2) to the front of active index. So, active item is also moved from
  // 2 to 3 index.
  EXPECT_CALL(observer_, OnItemMoved(testing::_, 3, 0)).Times(1);
  EXPECT_CALL(observer_, OnActiveIndexChanged(Optional(2), Optional(3)))
      .Times(1);
  service()->MoveItem(3, 0);
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_THAT(model()->active_index(), Optional(3u));
}

#if BUILDFLAG(ENABLE_BRAVE_TALK)
TEST_F(SidebarModelTest, CanUseNotAddedBuiltInItemInsteadOfTest) {
  GURL talk("https://talk.brave.com/1Ar1vHfLBWX2sAdi");
  // False because builtin talk item is already added.
  EXPECT_FALSE(HiddenDefaultSidebarItemsContains(service(), talk));

  // Remove builtin talk item and check builtin talk item will be used
  // instead of adding |talk| url.
  const auto items = service()->items();
  const auto talk_iter =
      std::ranges::find(items, SidebarItem::BuiltInItemType::kBraveTalk,
                        &SidebarItem::built_in_item_type);
  ASSERT_NE(talk_iter, items.cend());
  service()->RemoveItemAt(std::distance(items.cbegin(), talk_iter));
  EXPECT_TRUE(HiddenDefaultSidebarItemsContains(service(), talk));
}
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

TEST_F(SidebarModelTest, ActiveIndexChangedAfterItemAdded) {
  model()->SetActiveIndex(1);
  EXPECT_THAT(model()->active_index(), Optional(1u));

  SidebarItem item_1 = SidebarItem::CreateWebTabItem(
      GURL("https://www.brave.com/"), u"brave software");

  // Check active index is still 1 when new item is added at 2.
  model()->AddItem(item_1, 2, true);
  EXPECT_THAT(model()->active_index(), Optional(1u));

  SidebarItem item_2 = SidebarItem::CreateWebTabItem(
      GURL("https://www.braves.com/"), u"brave software");

  // Check active index is changed to 2 when new item is added at 1.
  model()->AddItem(item_2, 1, true);
  EXPECT_THAT(model()->active_index(), Optional(2u));
}

// Check that the expected item is top-most.
TEST_F(SidebarModelTest, TopItemTest) {
  const auto first_item = service()->items()[0];
#if BUILDFLAG(ENABLE_AI_CHAT)
  // Leo should be the top item when AI Chat is enabled.
  EXPECT_EQ(first_item.built_in_item_type,
            SidebarItem::BuiltInItemType::kChatUI);
#elif BUILDFLAG(ENABLE_BRAVE_TALK)
  // Brave Talk should be the top item when AI Chat is disabled but Talk is
  // enabled.
  EXPECT_EQ(first_item.built_in_item_type,
            SidebarItem::BuiltInItemType::kBraveTalk);
#else
  // When AI Chat and Brave Talk are disabled, Bookmarks is first
  // (Wallet is only shown when brave_wallet::IsAllowed() returns true).
  EXPECT_EQ(first_item.built_in_item_type,
            SidebarItem::BuiltInItemType::kBookmarks);
#endif
}

// GetDefaultPanelItem() keeps returning a panel item until the last one is
// gone, and picks it by preference rather than display order.
TEST_F(SidebarModelTest, GetDefaultPanelItemTest) {
  const auto has_built_in_panel_item = [this] {
    return std::ranges::any_of(service()->items(), [](const SidebarItem& item) {
      return item.is_built_in_type() && item.opens_in_panel();
    });
  };

  while (has_built_in_panel_item()) {
    EXPECT_TRUE(GetDefaultPanelItem(service()->items()));

    const auto& items = service()->items();
    auto iter = std::ranges::find_if(items, [](const SidebarItem& item) {
      return item.is_built_in_type() && item.opens_in_panel();
    });
    service()->RemoveItemAt(std::distance(items.begin(), iter));
  }

  EXPECT_FALSE(GetDefaultPanelItem(service()->items()));
}

TEST(SidebarUtilTest, SidebarShowOptionsDefaultTest) {
  EXPECT_EQ(SidebarService::ShowSidebarOption::kShowNever,
            GetDefaultShowSidebarOption(version_info::Channel::STABLE));
  constexpr auto kNonStableDefault =
#if BUILDFLAG(IS_BRAVE_ORIGIN_BRANDED)
      SidebarService::ShowSidebarOption::kShowNever;
#else
      SidebarService::ShowSidebarOption::kShowAlways;
#endif
  EXPECT_EQ(kNonStableDefault,
            GetDefaultShowSidebarOption(version_info::Channel::BETA));
  EXPECT_EQ(kNonStableDefault,
            GetDefaultShowSidebarOption(version_info::Channel::CANARY));
}

TEST(SidebarUtilTest, ConvertURLToBuiltInItemURLTest) {
#if BUILDFLAG(ENABLE_BRAVE_TALK)
  EXPECT_EQ(GURL(brave_talk::kBraveTalkURL),
            ConvertURLToBuiltInItemURL(GURL("https://talk.brave.com")));
  EXPECT_EQ(GURL(brave_talk::kBraveTalkURL),
            ConvertURLToBuiltInItemURL(
                GURL("https://talk.brave.com/1Ar1vHfLBWX2sAdi")));
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  EXPECT_EQ(
      GURL(kBraveUIWalletPageURL),
      ConvertURLToBuiltInItemURL(GURL("chrome://wallet/crypto/onboarding")));
#endif

  // Not converted for url that doesn't relavant builtin item.
  GURL brave_com("https://www.brave.com/");
  EXPECT_EQ(brave_com, ConvertURLToBuiltInItemURL(brave_com));
}

TEST(SidebarUtilTest, GetBubbleArrowForSidebarTest) {
  content::BrowserTaskEnvironment task_environment;

  // Create a test profile with prefs
  TestingProfile profile;
  PrefService* prefs = profile.GetPrefs();
  ASSERT_TRUE(prefs);

  // When sidebar is on left (pref is false), bubble should point LEFT
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, false);
  EXPECT_EQ(views::BubbleBorder::LEFT_TOP, GetBubbleArrowForSidebar(prefs));

  // When sidebar is on right (pref is true), bubble should point RIGHT
  prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, true);
  EXPECT_EQ(views::BubbleBorder::RIGHT_TOP, GetBubbleArrowForSidebar(prefs));
}

}  // namespace sidebar
