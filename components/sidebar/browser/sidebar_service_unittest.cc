/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/sidebar/browser/sidebar_service.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/values_test_util.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/sidebar/browser/constants.h"
#include "brave/components/sidebar/browser/pref_names.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_p3a.h"
#include "brave/components/sidebar/common/features.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/components/playlist/core/common/features.h"
#include "brave/components/playlist/core/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/features.h"
#include "brave/components/brave_news/common/pref_names.h"
#endif

using ::testing::Eq;
using ::testing::NiceMock;
using ::testing::Optional;

namespace {

// The default items and order these tests run against. Deliberately *not* the
// production list in SidebarServiceFactory - ordering is browser-layer policy
// and SidebarService takes it as a constructor argument, so exercising a
// different order here is what shows the service doesn't assume production's.
// (A components-layer test target can't depend on //brave/browser regardless.)
//
// So this list isn't meant to track the production one, and doesn't: kChatUI
// sits later here, and kBraveNews is left out because it needs opt-in setup -
// SidebarServiceTestWithBraveNews supplies its own list for that. Note nothing
// forces this list to gain a newly shipped built-in item, unlike the
// static_assert guarding the production one, so new items need a fixture here
// (or a deliberate decision to leave them out, as with kBraveNews).
constexpr sidebar::SidebarItem::BuiltInItemType
    kDefaultBuiltInItemTypesForTest[] = {
#if BUILDFLAG(ENABLE_BRAVE_TALK)
        sidebar::SidebarItem::BuiltInItemType::kBraveTalk,
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
        sidebar::SidebarItem::BuiltInItemType::kWallet,
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
        sidebar::SidebarItem::BuiltInItemType::kChatUI,
#endif
        sidebar::SidebarItem::BuiltInItemType::kBookmarks,
        sidebar::SidebarItem::BuiltInItemType::kReadingList,
#if BUILDFLAG(ENABLE_PLAYLIST)
        sidebar::SidebarItem::BuiltInItemType::kPlaylist,
#endif
};

constexpr char sidebar_all_builtin_visible_json[] = R"({
        "hidden_built_in_items": [  ],
        "item_added_feedback_bubble_shown_count": 3,
        "side_panel_width": 320,
        "sidebar_alignment_changed_for_vertical_tabs": false,
        "sidebar_items": [ {
          "built_in_item_type": 7,
          "type": 0
        }, {
          "built_in_item_type": 2,
          "type": 0
        }, {
          "built_in_item_type": 4,
          "type": 0
        }, {
          "built_in_item_type": 3,
          "type": 0
        }, {
          "built_in_item_type": 1,
          "type": 0
        }, {
          "built_in_item_type": 0,
          "open_in_panel": false,
          "title": "Artificial intelligence - Wikipedia",
          "type": 1,
          "url": "https://en.wikipedia.org/wiki/Artificial_intelligence"
        }, {
          "built_in_item_type": 0,
          "open_in_panel": false,
          "title": "chrome.org",
          "type": 1,
          "url": "https://chrome.org/"
        }, {
          "built_in_item_type": 0,
          "open_in_panel": false,
          "title": "Google Chrome",
          "type": 1,
          "url": "https://www.google.com/chrome/"
        } ],
        "sidebar_show_option": 0
    })";
constexpr char sidebar_builtin_wallet_hidden_json[] = R"({
         "hidden_built_in_items": [ 2 ],
         "item_added_feedback_bubble_shown_count": 3,
         "side_panel_width": 320,
         "sidebar_alignment_changed_for_vertical_tabs": false,
         "sidebar_items": [ {
            "built_in_item_type": 1,
            "type": 0
         }, {
            "built_in_item_type": 3,
            "type": 0
         }, {
            "built_in_item_type": 4,
            "type": 0
         }, {
            "built_in_item_type": 7,
            "type": 0
         }, {
            "built_in_item_type": 0,
            "open_in_panel": false,
            "title": "chrome.org",
            "type": 1,
            "url": "https://chrome.org/"
         }, {
            "built_in_item_type": 0,
            "open_in_panel": false,
            "title": "Artificial intelligence - Wikipedia",
            "type": 1,
            "url": "https://en.wikipedia.org/wiki/Artificial_intelligence"
         }, {
            "built_in_item_type": 0,
            "open_in_panel": false,
            "title": "Google Chrome",
            "type": 1,
            "url": "https://www.google.com/chrome/"
         } ],
         "sidebar_show_option": 0
      })";
constexpr char sidebar_builtin_ai_chat_not_listed_json[] = R"({
         "hidden_built_in_items": [ ],
         "item_added_feedback_bubble_shown_count": 3,
         "side_panel_width": 320,
         "sidebar_alignment_changed_for_vertical_tabs": false,
         "sidebar_items": [ {
            "built_in_item_type": 1,
            "type": 0
         }, {
            "built_in_item_type": 3,
            "type": 0
         }, {
            "built_in_item_type": 4,
            "type": 0
         }, {
            "built_in_item_type": 2,
            "type": 0
         }, {
            "built_in_item_type": 0,
            "open_in_panel": false,
            "title": "chrome.org",
            "type": 1,
            "url": "https://chrome.org/"
         }, {
            "built_in_item_type": 0,
            "open_in_panel": false,
            "title": "Artificial intelligence - Wikipedia",
            "type": 1,
            "url": "https://en.wikipedia.org/wiki/Artificial_intelligence"
         }, {
            "built_in_item_type": 0,
            "open_in_panel": false,
            "title": "Google Chrome",
            "type": 1,
            "url": "https://www.google.com/chrome/"
         } ],
         "sidebar_show_option": 0
      })";
}  // namespace

namespace sidebar {

class MockSidebarServiceObserver : public SidebarService::Observer {
 public:
  MockSidebarServiceObserver() = default;
  ~MockSidebarServiceObserver() override = default;

  MOCK_METHOD(void,
              OnItemAdded,
              (const SidebarItem& item, size_t index),
              (override));
  MOCK_METHOD(void,
              OnWillRemoveItem,
              (const SidebarItem& item, size_t index),
              (override));
  MOCK_METHOD(void,
              OnItemRemoved,
              (const SidebarItem& item, size_t index),
              (override));
  MOCK_METHOD(void,
              OnItemUpdated,
              (const SidebarItem& item, const SidebarItemUpdate& update),
              (override));
  MOCK_METHOD(void,
              OnItemMoved,
              (const SidebarItem& item, size_t from, size_t to),
              (override));
};

class SidebarServiceTest : public testing::Test {
 public:
  SidebarServiceTest() {
    // Pin the flags that gate built-in items so expectations don't depend on
    // their compiled-in defaults.
    std::vector<base::test::FeatureRef> enabled_features;
#if BUILDFLAG(ENABLE_AI_CHAT)
    enabled_features.push_back(ai_chat::features::kAIChat);
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
    enabled_features.push_back(playlist::features::kPlaylist);
#endif
    feature_list_.InitWithFeatures(enabled_features, {});
  }

  ~SidebarServiceTest() override = default;

  void SetUp() override {
    SidebarService::RegisterProfilePrefs(
        prefs_.registry(), SidebarService::ShowSidebarOption::kShowAlways);
#if BUILDFLAG(ENABLE_BRAVE_TALK)
    // Register the Brave Talk policy preference that SidebarService now checks
    prefs_.registry()->RegisterBooleanPref(brave_talk::prefs::kDisabledByPolicy,
                                           false);
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
    // Register the Playlist pref that SidebarService observes for the
    // BravePlaylistEnabled policy.
    prefs_.registry()->RegisterBooleanPref(playlist::kPlaylistEnabledPref,
                                           true);
#endif
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
    // Register the Brave News opt-in pref that SidebarService now observes to
    // gate the Brave News item.
    prefs_.registry()->RegisterBooleanPref(brave_news::prefs::kBraveNewsOptedIn,
                                           false);
#endif
  }
  void TearDown() override { ResetService(); }

  void InitService() {
    std::vector<SidebarItem::BuiltInItemType> default_item_types(
        std::begin(kDefaultBuiltInItemTypesForTest),
        std::end(kDefaultBuiltInItemTypesForTest));
    service_ = std::make_unique<SidebarService>(&prefs_, default_item_types);
    service_->AddObserver(&observer_);
  }

  void ResetService() {
    service_->RemoveObserver(&observer_);
    service_.reset();
  }

  PrefService* GetPrefs() { return &prefs_; }

  size_t GetDefaultItemCount() const {
    return std::size(kDefaultBuiltInItemTypesForTest);
  }

  base::test::ScopedFeatureList feature_list_;
  TestingPrefServiceSimple prefs_;
  NiceMock<MockSidebarServiceObserver> observer_;
  std::unique_ptr<SidebarService> service_;
  base::HistogramTester histogram_tester_;
};

TEST_F(SidebarServiceTest, AddRemoveItems) {
  InitService();

  // Check the default items count.
  const auto default_item_count = GetDefaultItemCount();
  ASSERT_EQ(default_item_count, service_->items().size());
  EXPECT_EQ(0UL, service_->GetHiddenDefaultSidebarItems().size());

  // Cache 1st item to compare after removing.
  const SidebarItem item = service_->items()[0];
  EXPECT_TRUE(item.is_built_in_type());

  EXPECT_CALL(observer_, OnWillRemoveItem(item, 0)).Times(1);
  EXPECT_CALL(observer_, OnItemRemoved(item, 0)).Times(1);
  service_->RemoveItemAt(0);
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(default_item_count - 1, service_->items().size());
  EXPECT_EQ(1UL, service_->GetHiddenDefaultSidebarItems().size());

  // Add again.
  // New item will be added as first,
  // according to the defined order
  EXPECT_CALL(observer_, OnItemAdded(item, 0)).Times(1);
  service_->AddItem(item);
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(default_item_count, service_->items().size());
  EXPECT_EQ(0UL, service_->GetHiddenDefaultSidebarItems().size());

  const SidebarItem item2 = SidebarItem::CreateWebTabItem(
      GURL("https://www.brave.com/"), u"brave software");
  EXPECT_TRUE(item2.is_web_type());
  EXPECT_CALL(observer_, OnItemAdded(item2, default_item_count)).Times(1);
  service_->AddItem(item2);
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(default_item_count + 1, service_->items().size());
  // Default item count is not changed.
  EXPECT_EQ(default_item_count,
            service_->GetCurrentlyPresentBuiltInTypes().size());
}

TEST_F(SidebarServiceTest, MoveItem) {
  InitService();

  // Add one more item to test.
  SidebarItem new_item = SidebarItem::CreateWebTabItem(
      GURL("https://www.brave.com/"), u"brave software");
  service_->AddItem(new_item);
  const size_t items_count = service_->items().size();
  EXPECT_EQ(GetDefaultItemCount() + 1, items_count);
  ASSERT_GE(items_count, 3u) << "Need at least 3 items to test MoveItem";

  // Use dynamic indices based on actual item count.
  const size_t last_idx = items_count - 1;
  const size_t mid_idx = items_count / 2;

  // Move item at 0 to middle index.
  SidebarItem item = service_->items()[0];
  EXPECT_CALL(observer_, OnItemMoved(item, 0, mid_idx)).Times(1);
  service_->MoveItem(0, mid_idx);
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(item.url, service_->items()[mid_idx].url);

  // Move item at 0 to last index.
  item = service_->items()[0];
  service_->MoveItem(0, last_idx);
  EXPECT_EQ(item.url, service_->items()[last_idx].url);

  // Move item at last index to 0.
  item = service_->items()[last_idx];
  service_->MoveItem(last_idx, 0);
  EXPECT_EQ(item.url, service_->items()[0].url);

  // Move item at mid to 1.
  item = service_->items()[mid_idx];
  service_->MoveItem(mid_idx, 1);
  EXPECT_EQ(item.url, service_->items()[1].url);
}

TEST(SidebarItemTest, Factories) {
  const auto built_in = SidebarItem::CreateBuiltInItem(
      SidebarItem::BuiltInItemType::kBookmarks, u"title",
      SidebarItem::PanelType::kSidePanel);
  EXPECT_TRUE(built_in.is_built_in_type());
  EXPECT_EQ(SidebarItem::BuiltInItemType::kBookmarks,
            built_in.built_in_item_type);
  EXPECT_EQ(SidebarItem::PanelType::kSidePanel, built_in.panel_type);
  EXPECT_TRUE(built_in.url.is_empty());
  EXPECT_TRUE(built_in.IsValidItem());

  const GURL url("https://abcd.com/");

  const auto web_panel = SidebarItem::CreateWebPanelItem(url, u"title");
  EXPECT_TRUE(web_panel.is_web_type());
  EXPECT_EQ(SidebarItem::BuiltInItemType::kNone, web_panel.built_in_item_type);
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel, web_panel.panel_type);
  EXPECT_EQ(url, web_panel.url);
  EXPECT_TRUE(web_panel.IsValidItem());

  const auto web_tab = SidebarItem::CreateWebTabItem(url, u"title");
  EXPECT_TRUE(web_tab.is_web_type());
  EXPECT_EQ(SidebarItem::BuiltInItemType::kNone, web_tab.built_in_item_type);
  EXPECT_EQ(SidebarItem::PanelType::kNone, web_tab.panel_type);
  EXPECT_FALSE(web_tab.opens_in_panel());
  EXPECT_TRUE(web_tab.IsValidItem());
}

TEST(SidebarItemTest, SidebarItemValidation) {
  SidebarItem builtin_item;
  EXPECT_FALSE(builtin_item.IsValidItem());

  builtin_item.type = SidebarItem::Type::kTypeBuiltIn;
  builtin_item.title = u"title";
  builtin_item.built_in_item_type = SidebarItem::BuiltInItemType::kNone;

  // builtin item should have have specific builtin item type.
  EXPECT_FALSE(builtin_item.IsValidItem());
  builtin_item.built_in_item_type = SidebarItem::BuiltInItemType::kBookmarks;
  EXPECT_TRUE(builtin_item.IsValidItem());

  // Invalid if title is empty.
  builtin_item.title = u"";
  EXPECT_FALSE(builtin_item.IsValidItem());
  builtin_item.title = u"title";
  EXPECT_TRUE(builtin_item.IsValidItem());

  SidebarItem web_item;
  web_item.type = SidebarItem::Type::kTypeWeb;
  web_item.built_in_item_type = SidebarItem::BuiltInItemType::kNone;
  web_item.url = GURL("https://abcd.com/");
  web_item.title = u"title";
  EXPECT_TRUE(web_item.IsValidItem());
  web_item.built_in_item_type = SidebarItem::BuiltInItemType::kBookmarks;
  EXPECT_FALSE(web_item.IsValidItem());

  // A side panel item needs a built-in item type to resolve its entry.
  web_item.built_in_item_type = SidebarItem::BuiltInItemType::kNone;
  web_item.panel_type = SidebarItem::PanelType::kSidePanel;
  EXPECT_FALSE(web_item.IsValidItem());

  // A web panel item needs a url to load.
  web_item.panel_type = SidebarItem::PanelType::kWebPanel;
  EXPECT_TRUE(web_item.IsValidItem());
  web_item.url = GURL();
  EXPECT_FALSE(web_item.IsValidItem());

  // Same invariants for built-in items.
  builtin_item.panel_type = SidebarItem::PanelType::kSidePanel;
  EXPECT_TRUE(builtin_item.IsValidItem());
  builtin_item.panel_type = SidebarItem::PanelType::kWebPanel;
  EXPECT_FALSE(builtin_item.IsValidItem());
  builtin_item.url = GURL("https://abcd.com/");
  EXPECT_TRUE(builtin_item.IsValidItem());
}

TEST(SidebarFeaturesTest, DefaultTest) {
  EXPECT_FALSE(base::FeatureList::IsEnabled(features::kSidebarWebPanel));
}

TEST_F(SidebarServiceTest, UpdateItem) {
  InitService();

  // Added webtype item at last.
  int last_item_index = service_->items().size() - 1;
  // Builtin type is not editable.
  EXPECT_TRUE(service_->items()[last_item_index].is_built_in_type());
  EXPECT_FALSE(service_->IsEditableItemAt(last_item_index));

  SidebarItem brave_item;
  const GURL brave_url("https://brave.com/");
  const std::u16string brave_title(u"Brave software");
  brave_item.url = brave_url;
  brave_item.title = brave_title;
  brave_item.type = SidebarItem::Type::kTypeWeb;
  brave_item.built_in_item_type = SidebarItem::BuiltInItemType::kNone;
  service_->AddItem(brave_item);
  last_item_index++;
  EXPECT_EQ(brave_url, service_->items()[last_item_index].url);
  EXPECT_TRUE(service_->IsEditableItemAt(last_item_index));

  SidebarItemUpdate update;
  update.index = last_item_index;
  // Update title only.
  update.title_updated = true;
  update.url_updated = false;
  EXPECT_CALL(observer_, OnItemUpdated(testing::_, update)).Times(1);
  service_->UpdateItem(SidebarItem::CreateWebTabItem(brave_url, brave_title),
                       SidebarItem::CreateWebTabItem(brave_url, u"Brave"));
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(u"Brave", service_->items()[last_item_index].title);

  // Update title & url.
  update.title_updated = true;
  update.url_updated = true;
  EXPECT_CALL(observer_, OnItemUpdated(testing::_, update)).Times(1);
  service_->UpdateItem(
      SidebarItem::CreateWebTabItem(brave_url, u"Brave"),
      SidebarItem::CreateWebTabItem(GURL("https://a.com/"), u"a"));
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(u"a", service_->items()[last_item_index].title);
  EXPECT_EQ(GURL("https://a.com/"), service_->items()[last_item_index].url);

  // Added one more webtype item.
  service_->AddItem(brave_item);
  last_item_index++;

  // Trying to update the url that another item already uses and
  // check item is not updated and it still has brave url.
  EXPECT_CALL(observer_, OnItemUpdated(testing::_, testing::_)).Times(0);
  service_->UpdateItem(
      SidebarItem::CreateWebTabItem(brave_url, u"a"),
      SidebarItem::CreateWebTabItem(GURL("https://a.com/"), u"ab"));
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(brave_url, service_->items()[last_item_index].url);

  // Update panel type only (url/title unchanged): switch to a web panel item.
  SidebarItemUpdate panel_update;
  panel_update.index = last_item_index;
  panel_update.title_updated = false;
  panel_update.url_updated = false;
  panel_update.panel_type_updated = true;
  EXPECT_CALL(observer_, OnItemUpdated(testing::_, panel_update)).Times(1);
  service_->UpdateItem(SidebarItem::CreateWebTabItem(brave_url, brave_title),
                       SidebarItem::CreateWebPanelItem(brave_url, brave_title));
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel,
            service_->items()[last_item_index].panel_type);

  // Flip back to a tab item.
  EXPECT_CALL(observer_, OnItemUpdated(testing::_, panel_update)).Times(1);
  service_->UpdateItem(SidebarItem::CreateWebPanelItem(brave_url, brave_title),
                       SidebarItem::CreateWebTabItem(brave_url, brave_title));
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(SidebarItem::PanelType::kNone,
            service_->items()[last_item_index].panel_type);

  // The panel-type choice persists across a reload from prefs.
  service_->UpdateItem(SidebarItem::CreateWebTabItem(brave_url, brave_title),
                       SidebarItem::CreateWebPanelItem(brave_url, brave_title));
  ResetService();
  InitService();
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel,
            service_->items()[last_item_index].panel_type);

  // Update use_mobile_user_agent only (url/title/panel_type unchanged).
  SidebarItemUpdate ua_update;
  ua_update.index = last_item_index;
  ua_update.title_updated = false;
  ua_update.url_updated = false;
  ua_update.panel_type_updated = false;
  ua_update.use_mobile_user_agent_updated = true;
  {
    auto old_item = SidebarItem::CreateWebPanelItem(brave_url, brave_title);
    auto new_item = old_item;
    new_item.use_mobile_user_agent = true;
    EXPECT_CALL(observer_, OnItemUpdated(testing::_, ua_update)).Times(1);
    service_->UpdateItem(old_item, new_item);
    testing::Mock::VerifyAndClearExpectations(&observer_);
    EXPECT_TRUE(service_->items()[last_item_index].use_mobile_user_agent);
  }

  // Flip back to desktop.
  {
    auto old_item = SidebarItem::CreateWebPanelItem(brave_url, brave_title);
    old_item.use_mobile_user_agent = true;
    auto new_item = SidebarItem::CreateWebPanelItem(brave_url, brave_title);
    EXPECT_CALL(observer_, OnItemUpdated(testing::_, ua_update)).Times(1);
    service_->UpdateItem(old_item, new_item);
    testing::Mock::VerifyAndClearExpectations(&observer_);
    EXPECT_FALSE(service_->items()[last_item_index].use_mobile_user_agent);
  }

  // The use_mobile_user_agent choice persists across a reload from prefs.
  {
    auto old_item = SidebarItem::CreateWebPanelItem(brave_url, brave_title);
    auto new_item = old_item;
    new_item.use_mobile_user_agent = true;
    service_->UpdateItem(old_item, new_item);
  }
  ResetService();
  InitService();
  EXPECT_TRUE(service_->items()[last_item_index].use_mobile_user_agent);
}

TEST_F(SidebarServiceTest, MoveItemSavedToPrefs) {
  InitService();

  // Add one more item to test.
  const auto expected_item_count = GetDefaultItemCount() + 1;
  SidebarItem new_item = SidebarItem::CreateWebTabItem(
      GURL("https://www.brave.com/"), u"brave software");
  service_->AddItem(new_item);
  ASSERT_EQ(expected_item_count, service_->items().size());

  // Move item at 0 to index 2.
  SidebarItem item = service_->items()[0];
  GURL url = item.url;
  EXPECT_CALL(observer_, OnItemMoved(item, 0, 2)).Times(1);
  service_->MoveItem(0, 2);
  testing::Mock::VerifyAndClearExpectations(&observer_);

  ResetService();
  InitService();
  ASSERT_EQ(expected_item_count, service_->items().size());
  EXPECT_EQ(url, service_->items()[2].url);
}

TEST_F(SidebarServiceTest, HideBuiltInItem) {
  // Have prefs which contain a custom item and hides 1 built-in item
  {
    base::ListValue list;
    list.Append(static_cast<int>(SidebarItem::BuiltInItemType::kBookmarks));
    prefs_.SetList(sidebar::kSidebarHiddenBuiltInItems, std::move(list));
  }
  {
    base::DictValue dict;
    dict.Set(sidebar::kSidebarItemURLKey, "https://custom1.brave.com/");
    dict.Set(sidebar::kSidebarItemTitleKey, "Custom Item 1");
    dict.Set(sidebar::kSidebarItemTypeKey,
             static_cast<int>(SidebarItem::Type::kTypeWeb));
    dict.Set(sidebar::kSidebarItemWebPanelKey, false);

    base::ListValue list;
    list.Append(std::move(dict));
    prefs_.SetList(sidebar::kSidebarItems, std::move(list));
  }

  InitService();
  // None of the items should be the hidden one
  auto items = service_->items();
  EXPECT_FALSE(std::ranges::contains(items,
                                     SidebarItem::BuiltInItemType::kBookmarks,
                                     &SidebarItem::built_in_item_type));
  // Check serialization also perists that
  ResetService();
  InitService();
  items = service_->items();
  EXPECT_FALSE(std::ranges::contains(items,
                                     SidebarItem::BuiltInItemType::kBookmarks,
                                     &SidebarItem::built_in_item_type));
}

TEST_F(SidebarServiceTest, NewDefaultItemAdded) {
  std::vector<SidebarItem::BuiltInItemType> hidden_builtin_types{
      SidebarItem::BuiltInItemType::kBookmarks};
  // Have prefs which contain a custom item and hides 1 built-in item
  {
    base::ListValue list;
    std::ranges::for_each(hidden_builtin_types, [&list](const auto& item) {
      list.Append(static_cast<int>(item));
    });
    prefs_.SetList(sidebar::kSidebarHiddenBuiltInItems, std::move(list));
  }
  {
    base::DictValue dict;
    dict.Set(sidebar::kSidebarItemURLKey, "https://custom1.brave.com/");
    dict.Set(sidebar::kSidebarItemTitleKey, "Custom Item 1");
    dict.Set(sidebar::kSidebarItemTypeKey,
             static_cast<int>(SidebarItem::Type::kTypeWeb));
    dict.Set(sidebar::kSidebarItemWebPanelKey, false);

    base::ListValue list;
    list.Append(std::move(dict));
    prefs_.SetList(sidebar::kSidebarItems, std::move(list));
  }

  InitService();
  // Make sure other default items are present. They are considered not seen yet
  // since kSidebarItems was not default value and did not contain them.
  // None of the items should be the hidden one
  auto items = service_->items();
  EXPECT_FALSE(std::ranges::contains(items,
                                     SidebarItem::BuiltInItemType::kBookmarks,
                                     &SidebarItem::built_in_item_type));
  // All other default items should be present even though not present
  // in kSidebarItems pref.
  std::vector<SidebarItem::BuiltInItemType> default_items;
  std::ranges::copy_if(
      kDefaultBuiltInItemTypesForTest, std::back_inserter(default_items),
      [&hidden_builtin_types](const auto& built_in_type) {
        // Hidden by preference
        return !std::ranges::contains(hidden_builtin_types, built_in_type);
      });

  // There should also be the custom item we added
  EXPECT_EQ(default_items.size() + 1, service_->items().size());

  // Get expected indexes (excluding the hidden items).
  const auto custom_item_index = std::distance(
      items.begin(),
      std::ranges::find(items, SidebarItem::BuiltInItemType::kNone,
                        &SidebarItem::built_in_item_type));

  for (auto built_in_type : default_items) {
    auto expected_index =
        std::distance(std::begin(default_items),
                      std::ranges::find(default_items, built_in_type));
    if (expected_index >= custom_item_index) {
      expected_index++;
    }

    auto iter = std::ranges::find(items, built_in_type,
                                  &SidebarItem::built_in_item_type);
    EXPECT_NE(iter, items.end());
    auto actual_index = std::distance(items.begin(), iter);

    EXPECT_EQ(expected_index, actual_index)
        << "New item with ID " << static_cast<int>(built_in_type)
        << " was inserted at unexpected index";
  }
}

TEST_F(SidebarServiceTest, HidesBuiltInItemsViaPref) {
  // Verify default state
  InitService();
  auto items = service_->items();
  EXPECT_TRUE(std::ranges::contains(items,
                                    SidebarItem::BuiltInItemType::kBookmarks,
                                    &SidebarItem::built_in_item_type));

  // Update pref to hide bookmarks item
  // Make prefs already have old-style builtin items before service
  // initialization.
  {
    base::ListValue list;
    list.Append(static_cast<int>(SidebarItem::BuiltInItemType::kBookmarks));
    prefs_.SetList(sidebar::kSidebarHiddenBuiltInItems, std::move(list));
  }

  // Verify new state doesn't include bookmarks item
  InitService();
  items = service_->items();
  EXPECT_FALSE(std::ranges::contains(items,
                                     SidebarItem::BuiltInItemType::kBookmarks,
                                     &SidebarItem::built_in_item_type));
}

TEST_F(SidebarServiceTest, HidesBuiltInItemsViaService) {
  // Verify default state
  InitService();
  auto items = service_->items();
  auto bookmark_item_index = 0u;
  bool found = false;
  while (bookmark_item_index < items.size()) {
    auto item = items[bookmark_item_index];
    if (item.built_in_item_type == SidebarItem::BuiltInItemType::kBookmarks) {
      found = true;
      break;
    }
    bookmark_item_index++;
  }
  ASSERT_TRUE(found);
  // Update service to hide bookmarks item
  service_->RemoveItemAt(bookmark_item_index);

  // Verify new state doesn't include bookmarks item
  ResetService();
  InitService();
  items = service_->items();
  EXPECT_FALSE(std::ranges::contains(items,
                                     SidebarItem::BuiltInItemType::kBookmarks,
                                     &SidebarItem::built_in_item_type));
}

#if BUILDFLAG(ENABLE_BRAVE_TALK)
// A built-in item's stored url is ignored in favour of the current one, so a
// stale url left in prefs doesn't stick.
TEST_F(SidebarServiceTest, BuiltInItemUpdateTestWithBuiltInItemTypeKey) {
  // Make prefs already have builtin items before service initialization.
  // And it has a stale url stored against the built-in item.
  {
    base::DictValue dict;
    dict.Set(sidebar::kSidebarItemURLKey, "https://deprecated.brave.com/");
    dict.Set(sidebar::kSidebarItemTitleKey, "Brave together");
    dict.Set(sidebar::kSidebarItemTypeKey,
             static_cast<int>(SidebarItem::Type::kTypeBuiltIn));
    dict.Set(sidebar::kSidebarItemBuiltInItemTypeKey,
             static_cast<int>(SidebarItem::BuiltInItemType::kBraveTalk));
    dict.Set(sidebar::kSidebarItemWebPanelKey, true);
    base::ListValue list;
    list.Append(std::move(dict));
    prefs_.SetList(sidebar::kSidebarItems, std::move(list));
  }

  InitService();

  // Check service has updated built-in item. Previously url was deprecated.xxx.
  ASSERT_EQ(GetDefaultItemCount(), service_->items().size());
  EXPECT_EQ(GURL(kBraveTalkURL), service_->items()[0].url);

  // Simulate re-launch and check service has still updated items.
  ResetService();

  InitService();

  // Check service has updated built-in item. Previously url was deprecated.xxx.
  ASSERT_EQ(GetDefaultItemCount(), service_->items().size());
  EXPECT_EQ(GURL(kBraveTalkURL), service_->items()[0].url);
}
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

// A stored built-in item id this version doesn't offer. 5 is retired (was
// kHistory), 0 is kNone, and the rest were never valid. Prefs outlive the
// enum, so loading has to tolerate all of them.
class SidebarServiceUnknownBuiltInItemTest
    : public SidebarServiceTest,
      public testing::WithParamInterface<int> {};

INSTANTIATE_TEST_SUITE_P(All,
                         SidebarServiceUnknownBuiltInItemTest,
                         testing::Values(5, 0, 99, -1));

TEST_P(SidebarServiceUnknownBuiltInItemTest, IsDroppedOnLoad) {
  const int unknown_type = GetParam();
  {
    base::DictValue dict;
    dict.Set(sidebar::kSidebarItemURLKey, "https://deprecated.brave.com/");
    dict.Set(sidebar::kSidebarItemTypeKey,
             static_cast<int>(SidebarItem::Type::kTypeBuiltIn));
    dict.Set(sidebar::kSidebarItemBuiltInItemTypeKey, unknown_type);
    dict.Set(sidebar::kSidebarItemWebPanelKey, true);

    base::ListValue list;
    list.Append(std::move(dict));
    prefs_.SetList(sidebar::kSidebarItems, std::move(list));
  }

  // Not crashing is itself part of what this checks.
  InitService();

  // The unknown item is neither shown nor offered as a hideable default.
  for (const auto& item : service_->items()) {
    EXPECT_NE(unknown_type, static_cast<int>(item.built_in_item_type));
  }
  for (const auto& item : service_->GetHiddenDefaultSidebarItems()) {
    EXPECT_NE(unknown_type, static_cast<int>(item.built_in_item_type));
  }
  // Dropping it doesn't disturb the rest of the defaults, which are all still
  // added as items this profile has not been offered yet.
  EXPECT_EQ(GetDefaultItemCount(), service_->items().size())
      << "unknown built-in item id: " << unknown_type;
}

TEST_F(SidebarServiceTest, SidebarShowOptionsDefaultTestNonStable) {
  InitService();
  EXPECT_EQ(SidebarService::ShowSidebarOption::kShowAlways,
            service_->GetSidebarShowOption());
}

// A show option that is no longer offered - 2 was the retired show-on-click
// option - reads back as the default this profile registered.
TEST_F(SidebarServiceTest, RetiredShowOptionReadsBackAsDefault) {
  constexpr int kRetiredShowOnClick = 2;
  prefs_.SetInteger(kSidebarShowOption, kRetiredShowOnClick);

  InitService();
  EXPECT_EQ(SidebarService::ShowSidebarOption::kShowAlways,
            service_->GetSidebarShowOption());
}

TEST_F(SidebarServiceTest, SidebarEnabledHistogram) {
  InitService();
  histogram_tester_.ExpectUniqueSample(p3a::kSidebarEnabledHistogramName, 1, 1);

  prefs_.SetInteger(
      kSidebarShowOption,
      static_cast<int>(SidebarService::ShowSidebarOption::kShowOnMouseOver));
  histogram_tester_.ExpectUniqueSample(p3a::kSidebarEnabledHistogramName, 1, 2);

  prefs_.SetInteger(
      kSidebarShowOption,
      static_cast<int>(SidebarService::ShowSidebarOption::kShowNever));
  histogram_tester_.ExpectBucketCount(p3a::kSidebarEnabledHistogramName,
                                      INT_MAX - 1, 1);

  prefs_.SetInteger(
      kSidebarShowOption,
      static_cast<int>(SidebarService::ShowSidebarOption::kShowAlways));
  histogram_tester_.ExpectBucketCount(p3a::kSidebarEnabledHistogramName, 1, 3);
  histogram_tester_.ExpectTotalCount(p3a::kSidebarEnabledHistogramName, 4);
}

#if BUILDFLAG(ENABLE_PLAYLIST)
class SidebarServiceTestWithPlaylist : public SidebarServiceTest {
 public:
  SidebarServiceTestWithPlaylist() {
    scoped_feature_list_.InitAndEnableFeature(playlist::features::kPlaylist);
  }
  ~SidebarServiceTestWithPlaylist() override = default;

  bool SidebarHasDefaultPanelItem() const {
    const auto items = service_->items();
    auto iter = std::ranges::find_if(items, [](const SidebarItem& item) {
      return item.is_built_in_type() && item.opens_in_panel();
    });
    return iter != items.end();
  }

  void RemoveAnySidebarPanelItem() {
    const auto items = service_->items();
    auto iter = std::ranges::find_if(items, [](const SidebarItem& item) {
      return item.is_built_in_type() && item.opens_in_panel();
    });
    if (iter == items.end()) {
      return;
    }

    const int index = std::distance(items.begin(), iter);
    service_->RemoveItemAt(index);
  }

  base::test::ScopedFeatureList scoped_feature_list_;
};

// Check GetDefaultPanelItem() returns valid panel item.
TEST_F(SidebarServiceTestWithPlaylist, GetDefaultPanelItem) {
  InitService();

  while (SidebarHasDefaultPanelItem()) {
    EXPECT_TRUE(service_->GetDefaultPanelItem());
    RemoveAnySidebarPanelItem();
  }

  EXPECT_FALSE(service_->GetDefaultPanelItem());
}

namespace {

bool HasPlaylistItem(const std::vector<SidebarItem>& items) {
  return std::ranges::any_of(items, [](const SidebarItem& item) {
    return item.built_in_item_type == SidebarItem::BuiltInItemType::kPlaylist;
  });
}

}  // namespace

// BravePlaylistEnabled policy set managed-false should hide the sidebar item
// even when the Playlist feature flag is on. A non-managed user toggle must
// not hide it.
TEST_F(SidebarServiceTestWithPlaylist, PlaylistHiddenWhenPolicyDisabled) {
  InitService();
  EXPECT_TRUE(HasPlaylistItem(service_->items()));

  // A user toggling the pref via settings is NOT a policy-managed state --
  // the sidebar item must remain so the user can flip it back.
  prefs_.SetUserPref(playlist::kPlaylistEnabledPref, base::Value(false));
  EXPECT_TRUE(HasPlaylistItem(service_->items()));

  // Admin policy forces the pref off -- the item should go away.
  // RefreshBuiltInItems only removes items (matching existing AI Chat / Wallet
  // behavior), so re-enabling mid-session requires a browser restart.
  prefs_.SetManagedPref(playlist::kPlaylistEnabledPref, base::Value(false));
  EXPECT_FALSE(HasPlaylistItem(service_->items()));
}

// If the BravePlaylistEnabled policy is already managed-false at startup, the
// sidebar item should never be added.
TEST_F(SidebarServiceTestWithPlaylist, PlaylistHiddenOnStartupWhenPolicyOff) {
  prefs_.SetManagedPref(playlist::kPlaylistEnabledPref, base::Value(false));
  InitService();
  EXPECT_FALSE(HasPlaylistItem(service_->items()));
}
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
namespace {

bool HasBraveNewsItem(const std::vector<SidebarItem>& items) {
  return std::ranges::any_of(items, [](const SidebarItem& item) {
    return item.built_in_item_type == SidebarItem::BuiltInItemType::kBraveNews;
  });
}

}  // namespace

class SidebarServiceTestWithBraveNews : public SidebarServiceTest {
 public:
  SidebarServiceTestWithBraveNews() {
    scoped_feature_list_.InitAndEnableFeature(
        brave_news::features::kBraveNewsSidebar);
  }
  ~SidebarServiceTestWithBraveNews() override = default;

  // The base fixture's default item list omits Brave News, so provide one that
  // includes it in order to exercise the opt-in gating.
  void InitServiceWithBraveNews() {
    std::vector<SidebarItem::BuiltInItemType> default_item_types{
        SidebarItem::BuiltInItemType::kBraveNews,
        SidebarItem::BuiltInItemType::kBookmarks,
    };
    service_ = std::make_unique<SidebarService>(&prefs_, default_item_types);
    service_->AddObserver(&observer_);
  }

  base::test::ScopedFeatureList scoped_feature_list_;
};

// Until the user opts in to Brave News, the sidebar item must not be shown even
// when the kBraveNewsSidebar feature is enabled.
TEST_F(SidebarServiceTestWithBraveNews, HiddenOnStartupWhenNotOptedIn) {
  InitServiceWithBraveNews();
  EXPECT_FALSE(HasBraveNewsItem(service_->items()));
}

// Once the user has opted in, the item is present on startup.
TEST_F(SidebarServiceTestWithBraveNews, ShownOnStartupWhenOptedIn) {
  prefs_.SetBoolean(brave_news::prefs::kBraveNewsOptedIn, true);
  InitServiceWithBraveNews();
  EXPECT_TRUE(HasBraveNewsItem(service_->items()));
}

// Opting out mid-session removes the item live (RefreshBuiltInItems only
// removes items, matching the AI Chat / Wallet / Playlist behavior, so the
// item reappears on the next startup once opted in again).
TEST_F(SidebarServiceTestWithBraveNews, HiddenWhenOptedOut) {
  prefs_.SetBoolean(brave_news::prefs::kBraveNewsOptedIn, true);
  InitServiceWithBraveNews();
  EXPECT_TRUE(HasBraveNewsItem(service_->items()));

  prefs_.SetBoolean(brave_news::prefs::kBraveNewsOptedIn, false);
  EXPECT_FALSE(HasBraveNewsItem(service_->items()));
}
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

class SidebarServiceOrderingTest : public SidebarServiceTest {
 public:
  SidebarServiceOrderingTest() = default;
  SidebarServiceOrderingTest(const SidebarServiceOrderingTest&) = delete;
  SidebarServiceOrderingTest& operator=(const SidebarServiceOrderingTest&) =
      delete;
  SidebarServiceOrderingTest(const SidebarServiceOrderingTest&&) = delete;
  SidebarServiceOrderingTest& operator=(const SidebarServiceOrderingTest&&) =
      delete;

  ~SidebarServiceOrderingTest() override = default;

  bool ValidateBuiltInTypesOrdering(
      const std::vector<SidebarItem::BuiltInItemType>& defined_order) {
    size_t srv_items_index = 0, dbt_index = 0;
    const auto default_btin_types_count = defined_order.size();
    std::vector<SidebarItem> only_builtin_types;
    std::ranges::copy_if(
        service_->items(), std::back_inserter(only_builtin_types),
        [](const SidebarItem& item) {
          return item.built_in_item_type != SidebarItem::BuiltInItemType::kNone;
        });

    const auto srv_items_count = only_builtin_types.size();
    while (srv_items_index < srv_items_count &&
           dbt_index < default_btin_types_count) {
      if (only_builtin_types[srv_items_index].built_in_item_type ==
          defined_order[dbt_index]) {
        srv_items_index++;
      }
      dbt_index++;
    }
    return srv_items_index == srv_items_count;
  }

  void LoadFromPrefsTest(
      const base::DictValue& sidebar_prefs,
      const std::vector<SidebarItem::BuiltInItemType>& defined_order,
      const size_t expected_items_loaded) {
    GetPrefs()->Set(kSidebarItems,
                    sidebar_prefs.Find("sidebar_items")->Clone());
    // Which built-in items the user hid is a separate pref, and the fixtures
    // declare it - apply it too, or every hidden item reappears as one this
    // profile has never been offered.
    GetPrefs()->Set(kSidebarHiddenBuiltInItems,
                    sidebar_prefs.Find("hidden_built_in_items")->Clone());

    InitService();

    EXPECT_EQ(expected_items_loaded, service_->items().size());
    EXPECT_TRUE(ValidateBuiltInTypesOrdering(defined_order))
        << "Wrong order detected";
  }
};

TEST_F(SidebarServiceOrderingTest, BuiltInItemsDefaultOrder) {
  InitService();
  EXPECT_EQ(GetDefaultItemCount(), service_->items().size());
  EXPECT_EQ(0UL, service_->GetHiddenDefaultSidebarItems().size());

  EXPECT_TRUE(ValidateBuiltInTypesOrdering({
#if BUILDFLAG(ENABLE_BRAVE_TALK)
      SidebarItem::BuiltInItemType::kBraveTalk,
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      SidebarItem::BuiltInItemType::kWallet,
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
      SidebarItem::BuiltInItemType::kChatUI,
#endif
      SidebarItem::BuiltInItemType::kBookmarks,
      SidebarItem::BuiltInItemType::kReadingList,
#if BUILDFLAG(ENABLE_PLAYLIST)
      SidebarItem::BuiltInItemType::kPlaylist,
#endif
  }));
}

TEST_F(SidebarServiceOrderingTest, LoadFromPrefsAllBuiltInVisible) {
  base::DictValue sidebar =
      base::test::ParseJsonDict(sidebar_all_builtin_visible_json);

  const auto* sidebar_items = sidebar.FindList("sidebar_items");
  CHECK(sidebar_items);

  std::vector items = {
#if BUILDFLAG(ENABLE_AI_CHAT)
      SidebarItem::BuiltInItemType::kChatUI,
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      SidebarItem::BuiltInItemType::kWallet,
#endif
      SidebarItem::BuiltInItemType::kReadingList,
      SidebarItem::BuiltInItemType::kBookmarks,
#if BUILDFLAG(ENABLE_BRAVE_TALK)
      SidebarItem::BuiltInItemType::kBraveTalk,
#endif
  };

  auto expected_count = sidebar_items->size();

#if !BUILDFLAG(ENABLE_AI_CHAT)
  // JSON includes kChatUI, but it won't be loaded when AI Chat is disabled
  expected_count--;
#endif

#if !BUILDFLAG(ENABLE_BRAVE_WALLET)
  // JSON includes kWallet, but it won't be loaded when Wallet is disabled
  expected_count--;
#endif

#if !BUILDFLAG(ENABLE_BRAVE_TALK)
  // JSON includes kBraveTalk, but it won't be loaded when Talk is disabled
  expected_count--;
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
  expected_count++;
  items.push_back(SidebarItem::BuiltInItemType::kPlaylist);
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
  LoadFromPrefsTest(std::move(sidebar), items, expected_count);
}

TEST_F(SidebarServiceOrderingTest, LoadFromPrefsWalletBuiltInHidden) {
  base::DictValue sidebar =
      base::test::ParseJsonDict(sidebar_builtin_wallet_hidden_json);

  const auto* sidebar_items = sidebar.FindList("sidebar_items");
  CHECK(sidebar_items);

  std::vector items = {
#if BUILDFLAG(ENABLE_BRAVE_TALK)
      SidebarItem::BuiltInItemType::kBraveTalk,
#endif
      SidebarItem::BuiltInItemType::kBookmarks,
      SidebarItem::BuiltInItemType::kReadingList,
#if BUILDFLAG(ENABLE_AI_CHAT)
      SidebarItem::BuiltInItemType::kChatUI,
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
      SidebarItem::BuiltInItemType::kPlaylist,
#endif
  };

  auto expected_count = sidebar_items->size();

#if !BUILDFLAG(ENABLE_AI_CHAT)
  // JSON includes kChatUI, but it won't be loaded when AI Chat is disabled
  expected_count--;
#endif

#if !BUILDFLAG(ENABLE_BRAVE_TALK)
  // JSON includes kBraveTalk, but it won't be loaded when Talk is disabled
  expected_count--;
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
  // kPlaylist isn't in the JSON, so it's added as an unseen default. It is
  // already last in `items`, so only the count needs adjusting.
  expected_count++;
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

  LoadFromPrefsTest(std::move(sidebar), items, expected_count);
}

TEST_F(SidebarServiceOrderingTest, LoadFromPrefsAIChatBuiltInNotListed) {
  base::DictValue sidebar =
      base::test::ParseJsonDict(sidebar_builtin_ai_chat_not_listed_json);

  const auto* sidebar_items = sidebar.FindList("sidebar_items");
  CHECK(sidebar_items);

  std::vector items = {
#if BUILDFLAG(ENABLE_BRAVE_TALK)
      SidebarItem::BuiltInItemType::kBraveTalk,
#endif
      SidebarItem::BuiltInItemType::kBookmarks,
#if BUILDFLAG(ENABLE_AI_CHAT)
      SidebarItem::BuiltInItemType::kChatUI,
#endif
      SidebarItem::BuiltInItemType::kReadingList,
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      SidebarItem::BuiltInItemType::kWallet,
#endif
  };

  auto expected_count = sidebar_items->size();
#if BUILDFLAG(ENABLE_AI_CHAT)
  // AI Chat is not listed in JSON but will be added
  expected_count++;
#endif

#if !BUILDFLAG(ENABLE_BRAVE_WALLET)
  // JSON includes kWallet, but it won't be loaded when Wallet is disabled
  expected_count--;
#endif

#if !BUILDFLAG(ENABLE_BRAVE_TALK)
  // JSON includes kBraveTalk, but it won't be loaded when Talk is disabled
  expected_count--;
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
  expected_count++;
  items.push_back(SidebarItem::BuiltInItemType::kPlaylist);
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

  LoadFromPrefsTest(std::move(sidebar), items, expected_count);
}

class SidebarServiceWithoutWebPanelTest : public SidebarServiceTest {
 public:
  SidebarServiceWithoutWebPanelTest() {
    scoped_feature_list_.InitAndDisableFeature(features::kSidebarWebPanel);
  }
  ~SidebarServiceWithoutWebPanelTest() override = default;

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// is_web_panel_type() is always false if feature is disabled.
TEST_F(SidebarServiceWithoutWebPanelTest, WebPanelItemTest) {
  InitService();

  const GURL item_url("https://www.brave.com/");
  const std::u16string item_title(u"brave software");

  const auto tab_item = SidebarItem::CreateWebTabItem(item_url, item_title);
  EXPECT_TRUE(tab_item.is_web_type());
  service_->AddItem(tab_item);
  const int web_type_item_index = service_->items().size() - 1;

  const auto panel_item = SidebarItem::CreateWebPanelItem(item_url, item_title);
  EXPECT_FALSE(panel_item.is_web_panel_type());
  EXPECT_FALSE(panel_item.opens_in_panel());
  service_->AddItem(panel_item);
  const int web_panel_type_item_index = web_type_item_index + 1;

  ResetService();
  InitService();

  // Check it's not web panel type.
  EXPECT_TRUE(service_->items()[web_type_item_index].is_web_type());
  EXPECT_FALSE(
      service_->items()[web_panel_type_item_index].is_web_panel_type());
  // The declared type still round-trips, so enabling the feature later restores
  // the panel behavior.
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel,
            service_->items()[web_panel_type_item_index].panel_type);
}

#if BUILDFLAG(ENABLE_BRAVE_TALK)
// Brave Talk is declared as a web panel item, but opens in a tab while the
// feature is disabled.
TEST_F(SidebarServiceWithoutWebPanelTest, BraveTalkPanelTypeTest) {
  InitService();

  const auto& items = service_->items();
  auto talk_iter =
      std::ranges::find(items, SidebarItem::BuiltInItemType::kBraveTalk,
                        &SidebarItem::built_in_item_type);
  ASSERT_NE(talk_iter, items.end());
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel, talk_iter->panel_type);
  EXPECT_FALSE(talk_iter->is_side_panel_type());
  EXPECT_FALSE(talk_iter->is_web_panel_type());
  EXPECT_FALSE(talk_iter->opens_in_panel());
}
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

class SidebarServiceWithWebPanelTest : public SidebarServiceTest {
 public:
  SidebarServiceWithWebPanelTest() {
    scoped_feature_list_.InitAndEnableFeature(features::kSidebarWebPanel);
  }
  ~SidebarServiceWithWebPanelTest() override = default;

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

TEST_F(SidebarServiceWithWebPanelTest, WebPanelItemTest) {
  InitService();

  const GURL item_url("https://www.brave.com/");
  const std::u16string item_title(u"brave software");

  const auto tab_item = SidebarItem::CreateWebTabItem(item_url, item_title);
  EXPECT_TRUE(tab_item.is_web_type());
  service_->AddItem(tab_item);
  const int web_type_item_index = service_->items().size() - 1;

  const auto panel_item = SidebarItem::CreateWebPanelItem(item_url, item_title);
  EXPECT_TRUE(panel_item.is_web_type());
  EXPECT_TRUE(panel_item.is_web_panel_type());
  service_->AddItem(panel_item);
  const int web_panel_type_item_index = web_type_item_index + 1;

  ResetService();
  InitService();

  // Check web panel type is preserved.
  EXPECT_TRUE(service_->items()[web_type_item_index].is_web_type());
  EXPECT_TRUE(service_->items()[web_panel_type_item_index].is_web_panel_type());
}

#if BUILDFLAG(ENABLE_BRAVE_TALK)
TEST_F(SidebarServiceWithWebPanelTest, BraveTalkPanelTypeTest) {
  InitService();

  const auto& items = service_->items();
  auto talk_iter =
      std::ranges::find(items, SidebarItem::BuiltInItemType::kBraveTalk,
                        &SidebarItem::built_in_item_type);
  ASSERT_NE(talk_iter, items.end());
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel, talk_iter->panel_type);
  // It opens the web panel, not a side panel entry - it has no panel id.
  EXPECT_FALSE(talk_iter->is_side_panel_type());
  EXPECT_TRUE(talk_iter->is_web_panel_type());
  EXPECT_TRUE(talk_iter->opens_in_panel());
}
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

}  // namespace sidebar
