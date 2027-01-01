/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/sidebar/browser/sidebar_service.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/values_test_util.h"
#include "brave/components/sidebar/browser/built_in_item_provider.h"
#include "brave/components/sidebar/browser/constants.h"
#include "brave/components/sidebar/browser/pref_names.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_p3a.h"
#include "brave/components/sidebar/common/features.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

using ::testing::Eq;
using ::testing::NiceMock;
using ::testing::Optional;

namespace {

// The default items and order these tests run against. Deliberately *not* the
// production catalog in ProfileBuiltInItemProvider: which items exist, in what
// order, and whether each is available are the browser layer's answers, which
// SidebarService only ever sees through an injected BuiltInItemProvider. Using
// a different order here is what shows the service doesn't assume production's,
// and a components-layer test target can't depend on //brave/browser anyway.
//
// Unconditional, because BuiltInItemType is: these ids exist in every build, so
// expectations here don't have to be adjusted per buildflag.
constexpr sidebar::SidebarItem::BuiltInItemType
    kDefaultBuiltInItemTypesForTest[] = {
        sidebar::SidebarItem::BuiltInItemType::kBraveTalk,
        sidebar::SidebarItem::BuiltInItemType::kWallet,
        sidebar::SidebarItem::BuiltInItemType::kChatUI,
        sidebar::SidebarItem::BuiltInItemType::kBookmarks,
        sidebar::SidebarItem::BuiltInItemType::kReadingList,
        sidebar::SidebarItem::BuiltInItemType::kPlaylist,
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

// Stands in for the browser layer's catalog. Tests declare which built-in items
// exist and in what order, and can make one unavailable mid-test - which is the
// only thing SidebarService ever learns about policy, opt-in or buildflag
// state, so it is all these tests need to model.
class FakeBuiltInItemProvider : public BuiltInItemProvider {
 public:
  explicit FakeBuiltInItemProvider(
      std::vector<SidebarItem::BuiltInItemType> types)
      : types_(std::move(types)) {}
  ~FakeBuiltInItemProvider() override = default;

  // Synthetic but stable, so expectations can be written against it without
  // reaching for a real feature's title or url.
  static SidebarItem MakeItem(SidebarItem::BuiltInItemType type) {
    return SidebarItem::CreateBuiltInItem(type, u"built-in item",
                                          SidebarItem::PanelType::kSidePanel,
                                          UrlFor(type));
  }

  static GURL UrlFor(SidebarItem::BuiltInItemType type) {
    return GURL(
        base::StrCat({"https://item",
                      base::NumberToString(static_cast<int>(type)), ".test/"}));
  }

  // BuiltInItemProvider:
  std::vector<SidebarItem> GetAvailableItems() const override {
    std::vector<SidebarItem> items;
    for (const auto& type : types_) {
      if (!std::ranges::contains(unavailable_, type)) {
        items.push_back(MakeItem(type));
      }
    }
    return items;
  }

  void SetItemsChangedCallback(base::RepeatingClosure callback) override {
    items_changed_callback_ = std::move(callback);
  }

  // Mirrors a policy or opt-in pref flipping in production: the item stops
  // being offered, and the service is told to re-evaluate.
  void SetAvailable(SidebarItem::BuiltInItemType type, bool available) {
    std::erase(unavailable_, type);
    if (!available) {
      unavailable_.push_back(type);
    }
    if (items_changed_callback_) {
      items_changed_callback_.Run();
    }
  }

 private:
  const std::vector<SidebarItem::BuiltInItemType> types_;
  std::vector<SidebarItem::BuiltInItemType> unavailable_;
  base::RepeatingClosure items_changed_callback_;
};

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
  MOCK_METHOD(void, OnNoteAdded, (const Notes& note), (override));
  MOCK_METHOD(void, OnNoteUpdated, (const Notes& note), (override));
  MOCK_METHOD(void, OnNoteDeleted, (const std::string& id), (override));
};

class SidebarServiceTest : public testing::Test {
 public:
  SidebarServiceTest() = default;
  ~SidebarServiceTest() override = default;

  void SetUp() override {
    SidebarService::RegisterProfilePrefs(
        prefs_.registry(), SidebarService::ShowSidebarOption::kShowAlways);
  }
  void TearDown() override { ResetService(); }

  void InitService() { InitServiceWith(MakeDefaultProvider()); }

  static std::unique_ptr<FakeBuiltInItemProvider> MakeDefaultProvider() {
    return std::make_unique<FakeBuiltInItemProvider>(
        std::vector(std::begin(kDefaultBuiltInItemTypesForTest),
                    std::end(kDefaultBuiltInItemTypesForTest)));
  }

  // Takes the provider already built so a test can configure it - a different
  // item list, or an item already unavailable - before the service loads.
  void InitServiceWith(std::unique_ptr<FakeBuiltInItemProvider> provider) {
    provider_ = provider.get();
    service_ = std::make_unique<SidebarService>(&prefs_, std::move(provider));
    service_->AddObserver(&observer_);
  }

  void ResetService() {
    service_->RemoveObserver(&observer_);
    provider_ = nullptr;
    service_.reset();
  }

  PrefService* GetPrefs() { return &prefs_; }

  size_t GetDefaultItemCount() const {
    return std::size(kDefaultBuiltInItemTypesForTest);
  }

  TestingPrefServiceSimple prefs_;
  NiceMock<MockSidebarServiceObserver> observer_;
  std::unique_ptr<SidebarService> service_;
  raw_ptr<FakeBuiltInItemProvider> provider_ = nullptr;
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

// A built-in item's stored url is ignored in favour of the one the provider
// supplies now, so a stale url left in prefs doesn't stick.
TEST_F(SidebarServiceTest, BuiltInItemUpdateTestWithBuiltInItemTypeKey) {
  constexpr auto kStoredType = SidebarItem::BuiltInItemType::kBraveTalk;

  // Make prefs already have builtin items before service initialization.
  // And it has a stale url stored against the built-in item.
  {
    base::DictValue dict;
    dict.Set(sidebar::kSidebarItemURLKey, "https://deprecated.brave.com/");
    dict.Set(sidebar::kSidebarItemTitleKey, "Stale title");
    dict.Set(sidebar::kSidebarItemTypeKey,
             static_cast<int>(SidebarItem::Type::kTypeBuiltIn));
    dict.Set(sidebar::kSidebarItemBuiltInItemTypeKey,
             static_cast<int>(kStoredType));
    dict.Set(sidebar::kSidebarItemWebPanelKey, true);
    base::ListValue list;
    list.Append(std::move(dict));
    prefs_.SetList(sidebar::kSidebarItems, std::move(list));
  }

  InitService();

  // Check service has updated built-in item. Previously url was deprecated.xxx.
  ASSERT_EQ(GetDefaultItemCount(), service_->items().size());
  EXPECT_EQ(FakeBuiltInItemProvider::UrlFor(kStoredType),
            service_->items()[0].url);

  // Simulate re-launch and check service has still updated items.
  ResetService();

  InitService();

  // Check service has updated built-in item. Previously url was deprecated.xxx.
  ASSERT_EQ(GetDefaultItemCount(), service_->items().size());
  EXPECT_EQ(FakeBuiltInItemProvider::UrlFor(kStoredType),
            service_->items()[0].url);
}

// A built-in item that stops being available mid-session is dropped from the
// list. In production this is a policy change or an opt-out; the service only
// sees the provider's notification.
TEST_F(SidebarServiceTest, ItemRemovedWhenNoLongerAvailable) {
  constexpr auto kType = SidebarItem::BuiltInItemType::kPlaylist;

  InitService();
  ASSERT_TRUE(std::ranges::contains(service_->items(), kType,
                                    &SidebarItem::built_in_item_type));

  provider_->SetAvailable(kType, false);
  EXPECT_FALSE(std::ranges::contains(service_->items(), kType,
                                     &SidebarItem::built_in_item_type));
  // An unavailable item isn't offered back as a hideable default either.
  EXPECT_FALSE(std::ranges::contains(service_->GetHiddenDefaultSidebarItems(),
                                     kType, &SidebarItem::built_in_item_type));
}

// An item that is already unavailable at startup is never added.
TEST_F(SidebarServiceTest, UnavailableItemNotAddedOnStartup) {
  constexpr auto kType = SidebarItem::BuiltInItemType::kPlaylist;

  auto provider = MakeDefaultProvider();
  provider->SetAvailable(kType, false);
  InitServiceWith(std::move(provider));

  EXPECT_FALSE(std::ranges::contains(service_->items(), kType,
                                     &SidebarItem::built_in_item_type));
  EXPECT_EQ(GetDefaultItemCount() - 1, service_->items().size());
}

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
      SidebarItem::BuiltInItemType::kBraveTalk,
      SidebarItem::BuiltInItemType::kWallet,
      SidebarItem::BuiltInItemType::kChatUI,
      SidebarItem::BuiltInItemType::kBookmarks,
      SidebarItem::BuiltInItemType::kReadingList,
      SidebarItem::BuiltInItemType::kPlaylist,
  }));
}

TEST_F(SidebarServiceOrderingTest, LoadFromPrefsAllBuiltInVisible) {
  base::DictValue sidebar =
      base::test::ParseJsonDict(sidebar_all_builtin_visible_json);

  const auto* sidebar_items = sidebar.FindList("sidebar_items");
  CHECK(sidebar_items);

  const std::vector items = {
      SidebarItem::BuiltInItemType::kChatUI,
      SidebarItem::BuiltInItemType::kWallet,
      SidebarItem::BuiltInItemType::kReadingList,
      SidebarItem::BuiltInItemType::kBookmarks,
      SidebarItem::BuiltInItemType::kBraveTalk,
      // Not in the JSON, so it is added as an unseen default - at the end,
      // since it is last in the fixture's default order.
      SidebarItem::BuiltInItemType::kPlaylist,
  };

  LoadFromPrefsTest(std::move(sidebar), items, sidebar_items->size() + 1);
}

TEST_F(SidebarServiceOrderingTest, LoadFromPrefsWalletBuiltInHidden) {
  base::DictValue sidebar =
      base::test::ParseJsonDict(sidebar_builtin_wallet_hidden_json);

  const auto* sidebar_items = sidebar.FindList("sidebar_items");
  CHECK(sidebar_items);

  const std::vector items = {
      SidebarItem::BuiltInItemType::kBraveTalk,
      SidebarItem::BuiltInItemType::kBookmarks,
      SidebarItem::BuiltInItemType::kReadingList,
      SidebarItem::BuiltInItemType::kChatUI,
      // kWallet is in the JSON but the hidden-items pref hides it, so it is
      // absent. kPlaylist is in neither, so it is added as an unseen default.
      SidebarItem::BuiltInItemType::kPlaylist,
  };

  LoadFromPrefsTest(std::move(sidebar), items, sidebar_items->size() + 1);
}

TEST_F(SidebarServiceOrderingTest, LoadFromPrefsAIChatBuiltInNotListed) {
  base::DictValue sidebar =
      base::test::ParseJsonDict(sidebar_builtin_ai_chat_not_listed_json);

  const auto* sidebar_items = sidebar.FindList("sidebar_items");
  CHECK(sidebar_items);

  const std::vector items = {
      SidebarItem::BuiltInItemType::kBraveTalk,
      SidebarItem::BuiltInItemType::kBookmarks,
      // Not listed in the JSON, so it is inserted at its default index, which
      // puts it ahead of the stored items that follow.
      SidebarItem::BuiltInItemType::kChatUI,
      SidebarItem::BuiltInItemType::kReadingList,
      SidebarItem::BuiltInItemType::kWallet,
      // Also unlisted, and last in the fixture's default order.
      SidebarItem::BuiltInItemType::kPlaylist,
  };

  LoadFromPrefsTest(std::move(sidebar), items, sidebar_items->size() + 2);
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

TEST_F(SidebarServiceTest, AddDeleteNotes) {
  InitService();
  EXPECT_TRUE(service_->GetNotes().empty());

  Notes note1;
  note1.id = "note-1";
  note1.title = "First Note";
  note1.content = "Hello Brave Sidebar";
  note1.timestamp = 1700000000;

  EXPECT_CALL(observer_, OnNoteAdded(testing::Field(&Notes::id, "note-1")))
      .Times(1);
  service_->AddNote(note1);
  testing::Mock::VerifyAndClearExpectations(&observer_);

  ASSERT_EQ(1u, service_->GetNotes().size());
  EXPECT_EQ("note-1", service_->GetNotes()[0].id);
  EXPECT_EQ("First Note", service_->GetNotes()[0].title);
  EXPECT_EQ("Hello Brave Sidebar", service_->GetNotes()[0].content);
  EXPECT_EQ(1700000000, service_->GetNotes()[0].timestamp);

  // Deleting a non-existent ID should not notify observers or alter state.
  EXPECT_CALL(observer_, OnNoteDeleted(testing::_)).Times(0);
  service_->DeleteNote("non-existent");
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_EQ(1u, service_->GetNotes().size());

  // Deleting an existing ID removes the note and notifies observers.
  EXPECT_CALL(observer_, OnNoteDeleted("note-1")).Times(1);
  service_->DeleteNote("note-1");
  testing::Mock::VerifyAndClearExpectations(&observer_);
  EXPECT_TRUE(service_->GetNotes().empty());
}

TEST_F(SidebarServiceTest, UpdateNotes) {
  InitService();

  Notes note;
  note.id = "note-1";
  note.title = "Original Title";
  note.content = "Original content";
  note.timestamp = 1700000000;
  service_->AddNote(note);

  ASSERT_EQ(1u, service_->GetNotes().size());

  Notes missing_note;
  missing_note.id = "non-existent";
  missing_note.title = "Missing Title";
  missing_note.content = "Missing content";
  missing_note.timestamp = 1700000999;

  EXPECT_CALL(observer_, OnNoteUpdated(testing::_)).Times(0);
  service_->UpdateNote(missing_note);
  testing::Mock::VerifyAndClearExpectations(&observer_);

  ASSERT_EQ(1u, service_->GetNotes().size());
  EXPECT_EQ("note-1", service_->GetNotes()[0].id);
  EXPECT_EQ("Original Title", service_->GetNotes()[0].title);
  EXPECT_EQ("Original content", service_->GetNotes()[0].content);
  EXPECT_EQ(1700000000, service_->GetNotes()[0].timestamp);

  Notes updated_note;
  updated_note.id = "note-1";
  updated_note.title = "Updated Title";
  updated_note.content = "Updated content";
  updated_note.timestamp = 1700001234;

  EXPECT_CALL(observer_, OnNoteUpdated(testing::_)).Times(1);
  service_->UpdateNote(updated_note);
  testing::Mock::VerifyAndClearExpectations(&observer_);

  ASSERT_EQ(1u, service_->GetNotes().size());
  EXPECT_EQ("Updated Title", service_->GetNotes()[0].title);
  EXPECT_EQ("Updated content", service_->GetNotes()[0].content);
  EXPECT_EQ(1700001234, service_->GetNotes()[0].timestamp);

  ResetService();
  InitService();

  ASSERT_EQ(1u, service_->GetNotes().size());
  EXPECT_EQ("note-1", service_->GetNotes()[0].id);
  EXPECT_EQ("Updated Title", service_->GetNotes()[0].title);
  EXPECT_EQ("Updated content", service_->GetNotes()[0].content);
  EXPECT_EQ(1700001234, service_->GetNotes()[0].timestamp);
}

TEST_F(SidebarServiceTest, NotesSavedToPrefs) {
  InitService();

  Notes note1;
  note1.id = "note-1";
  note1.title = "Persistent Title";
  note1.content = "Saved across restarts";
  note1.timestamp = 1700000123;

  Notes note2;
  note2.id = "note-2";
  note2.title = "Second Note";
  note2.content = "More content";
  note2.timestamp = 1700000456;

  service_->AddNote(note1);
  service_->AddNote(note2);
  ASSERT_EQ(2u, service_->GetNotes().size());

  // Simulate browser restart by recreating SidebarService with the same prefs.
  ResetService();
  InitService();

  ASSERT_EQ(2u, service_->GetNotes().size());
  EXPECT_EQ("note-1", service_->GetNotes()[0].id);
  EXPECT_EQ("Persistent Title", service_->GetNotes()[0].title);
  EXPECT_EQ("Saved across restarts", service_->GetNotes()[0].content);
  EXPECT_EQ(1700000123, service_->GetNotes()[0].timestamp);

  EXPECT_EQ("note-2", service_->GetNotes()[1].id);
  EXPECT_EQ("Second Note", service_->GetNotes()[1].title);
  EXPECT_EQ("More content", service_->GetNotes()[1].content);
  EXPECT_EQ(1700000456, service_->GetNotes()[1].timestamp);

  // Delete one note and verify the deletion persists across restart.
  service_->DeleteNote("note-1");
  ResetService();
  InitService();

  ASSERT_EQ(1u, service_->GetNotes().size());
  EXPECT_EQ("note-2", service_->GetNotes()[0].id);
}

}  // namespace sidebar
