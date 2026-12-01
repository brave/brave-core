// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_news/browser/sync/brave_news_sync_conversions.h"

#include <string>

#include "base/json/values_util.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_news/browser/brave_news_pref_manager.h"
#include "brave/components/brave_news/common/brave_news.mojom.h"
#include "brave/components/brave_news/common/pref_names.h"
#include "brave/components/brave_news/common/subscriptions_snapshot.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_news {

namespace {

int64_t ToMicros(base::Time time) {
  return time.ToDeltaSinceWindowsEpoch().InMicroseconds();
}

SubscriptionSpecifics MakeChannel(const std::string& locale,
                                  const std::string& channel,
                                  base::Time changed_at) {
  SubscriptionSpecifics specifics;
  specifics.set_changed_at_windows_epoch_micros(ToMicros(changed_at));
  specifics.mutable_channel()->set_locale(locale);
  specifics.mutable_channel()->set_channel(channel);
  return specifics;
}

SubscriptionSpecifics MakePublisher(const std::string& publisher_id,
                                    bool enabled,
                                    base::Time changed_at) {
  SubscriptionSpecifics specifics;
  specifics.set_changed_at_windows_epoch_micros(ToMicros(changed_at));
  specifics.mutable_publisher()->set_publisher_id(publisher_id);
  specifics.mutable_publisher()->set_enabled(enabled);
  return specifics;
}

SubscriptionSpecifics MakeDirectFeed(const std::string& id,
                                     const std::string& url,
                                     const std::string& title,
                                     base::Time changed_at) {
  SubscriptionSpecifics specifics;
  specifics.set_changed_at_windows_epoch_micros(ToMicros(changed_at));
  specifics.mutable_direct_feed()->set_id(id);
  specifics.mutable_direct_feed()->set_source_url(url);
  specifics.mutable_direct_feed()->set_title(title);
  return specifics;
}

}  // namespace

class BraveNewsSyncConversionsTest : public testing::Test {
 public:
  BraveNewsSyncConversionsTest() {
    prefs::RegisterProfilePrefs(pref_service_.registry());
  }

 protected:
  void ExpectSubscriptions(const SubscriptionMap& expected) {
    SubscriptionMap actual = ReadSubscriptionsFromPrefs(pref_service_);
    ASSERT_EQ(expected.size(), actual.size());
    for (const auto& [key, specifics] : expected) {
      auto it = actual.find(key);
      ASSERT_NE(it, actual.end()) << key;
      EXPECT_TRUE(AreSubscriptionsEqual(specifics, it->second)) << key;
    }
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  sync_preferences::TestingPrefServiceSyncable pref_service_;
  BraveNewsPrefManager pref_manager_{pref_service_};
};

TEST_F(BraveNewsSyncConversionsTest, NoSubscriptions) {
  EXPECT_TRUE(ReadSubscriptionsFromPrefs(pref_service_).empty());
}

TEST_F(BraveNewsSyncConversionsTest, ReadsSubscriptionsWrittenByPrefManager) {
  const base::Time subscribed_at = base::Time::Now();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);
  pref_manager_.SetChannelSubscribed("en_US", "Sports", true);
  pref_manager_.SetPublisherSubscribed("enabled", mojom::UserEnabled::ENABLED);
  pref_manager_.SetPublisherSubscribed("disabled",
                                       mojom::UserEnabled::DISABLED);
  auto feed = pref_manager_.AddDirectPublisher(GURL("https://a.com/feed"), "A");
  auto removed_feed =
      pref_manager_.AddDirectPublisher(GURL("https://b.com/feed"), "B");

  // Removed subscriptions aren't read.
  pref_manager_.SetChannelSubscribed("en_US", "Sports", false);
  pref_manager_.SetPublisherSubscribed("enabled",
                                       mojom::UserEnabled::NOT_MODIFIED);
  pref_manager_.SetPublisherSubscribed(removed_feed,
                                       mojom::UserEnabled::DISABLED);

  ExpectSubscriptions({
      {"channel:en_US:Top News",
       MakeChannel("en_US", "Top News", subscribed_at)},
      {"publisher:disabled", MakePublisher("disabled", false, subscribed_at)},
      {"direct_feed:" + feed,
       MakeDirectFeed(feed, "https://a.com/feed", "A", subscribed_at)},
  });
}

TEST_F(BraveNewsSyncConversionsTest, WrittenSubscriptionsCanBeReadBack) {
  const base::Time changed_at = base::Time::Now() - base::Days(3);
  const SubscriptionMap subscriptions = {
      {"channel:en_US:Top News", MakeChannel("en_US", "Top News", changed_at)},
      {"channel:ja_JP:Business", MakeChannel("ja_JP", "Business", changed_at)},
      {"publisher:enabled", MakePublisher("enabled", true, changed_at)},
      {"publisher:disabled", MakePublisher("disabled", false, changed_at)},
      {"direct_feed:feed",
       MakeDirectFeed("feed", "https://a.com/feed", "A", changed_at)},
  };

  for (const auto& [key, specifics] : subscriptions) {
    EXPECT_EQ(key, GetSubscriptionStorageKey(specifics));
    WriteSubscriptionToPrefs(pref_service_, specifics);
  }

  ExpectSubscriptions(subscriptions);
}

TEST_F(BraveNewsSyncConversionsTest, WrittenSubscriptionsAreUsedByPrefManager) {
  const base::Time changed_at = base::Time::Now();
  WriteSubscriptionToPrefs(pref_service_,
                           MakeChannel("en_US", "Top News", changed_at));
  WriteSubscriptionToPrefs(pref_service_,
                           MakePublisher("publisher", true, changed_at));
  WriteSubscriptionToPrefs(
      pref_service_,
      MakeDirectFeed("feed", "https://a.com/feed", "A", changed_at));

  auto subscriptions = pref_manager_.GetSubscriptions();
  EXPECT_TRUE(subscriptions.GetChannelSubscribed("en_US", "Top News"));
  EXPECT_TRUE(subscriptions.enabled_publishers().contains("publisher"));
  ASSERT_EQ(1u, subscriptions.direct_feeds().size());
  EXPECT_EQ("feed", subscriptions.direct_feeds()[0].id);
  EXPECT_EQ("A", subscriptions.direct_feeds()[0].title);
}

TEST_F(BraveNewsSyncConversionsTest, DirectFeedWithoutTitleUsesUrl) {
  WriteSubscriptionToPrefs(
      pref_service_,
      MakeDirectFeed("feed", "https://a.com/feed", "", base::Time::Now()));
  auto direct_feeds = pref_manager_.GetSubscriptions().direct_feeds();
  ASSERT_EQ(1u, direct_feeds.size());
  EXPECT_EQ("https://a.com/feed", direct_feeds[0].title);
}

TEST_F(BraveNewsSyncConversionsTest, DeduplicatesDirectFeedsToLowestId) {
  const base::Time older = base::Time::Now();
  const base::Time newer = older + base::Minutes(1);
  WriteSubscriptionToPrefs(
      pref_service_, MakeDirectFeed("b", "https://a.com/feed", "Newer", newer));
  WriteSubscriptionToPrefs(
      pref_service_, MakeDirectFeed("a", "https://a.com/feed", "Older", older));
  WriteSubscriptionToPrefs(
      pref_service_, MakeDirectFeed("c", "https://c.com/feed", "C", older));

  DeduplicateDirectFeeds(pref_service_);

  // The lowest id wins, keeping the newest data. Other feeds are untouched.
  ExpectSubscriptions({
      {"direct_feed:a",
       MakeDirectFeed("a", "https://a.com/feed", "Newer", newer)},
      {"direct_feed:c", MakeDirectFeed("c", "https://c.com/feed", "C", older)},
  });
}

TEST_F(BraveNewsSyncConversionsTest, WritingReplacesExistingSubscription) {
  pref_manager_.SetPublisherSubscribed("publisher",
                                       mojom::UserEnabled::ENABLED);
  WriteSubscriptionToPrefs(
      pref_service_, MakePublisher("publisher", false, base::Time::Now()));

  auto subscriptions = pref_manager_.GetSubscriptions();
  EXPECT_FALSE(subscriptions.enabled_publishers().contains("publisher"));
  EXPECT_TRUE(subscriptions.disabled_publishers().contains("publisher"));
}

TEST_F(BraveNewsSyncConversionsTest, RemovesSubscriptions) {
  const base::Time changed_at = base::Time::Now();
  const auto channel = MakeChannel("en_US", "Top News", changed_at);
  const auto publisher = MakePublisher("publisher", true, changed_at);
  const auto direct_feed =
      MakeDirectFeed("feed", "https://a.com/feed", "A", changed_at);
  for (const auto& specifics : {channel, publisher, direct_feed}) {
    WriteSubscriptionToPrefs(pref_service_, specifics);
  }
  ASSERT_EQ(3u, ReadSubscriptionsFromPrefs(pref_service_).size());

  for (const auto& specifics : {channel, publisher, direct_feed}) {
    RemoveSubscriptionFromPrefs(pref_service_, specifics);
  }
  EXPECT_TRUE(ReadSubscriptionsFromPrefs(pref_service_).empty());
}

TEST_F(BraveNewsSyncConversionsTest, SkipsMalformedEntries) {
  const base::Value changed_at = base::TimeToValue(base::Time::Now());
  pref_service_.SetDict(
      prefs::kBraveNewsChannels,
      base::DictValue()
          .Set("en_US", base::DictValue()
                            .Set("Legacy bool", true)
                            .Set("Unsubscribed",
                                 base::DictValue().Set("subscribed", false)))
          .Set("not_a_dict", 1));
  pref_service_.SetDict(
      prefs::kBraveNewsSources,
      base::DictValue()
          .Set("legacy_bool", true)
          .Set("no_enabled",
               base::DictValue().Set("changed_at", changed_at.Clone())));
  pref_service_.SetDict(
      prefs::kBraveNewsDirectFeeds,
      base::DictValue()
          .Set("no_title",
               base::DictValue().Set("source", "https://b.com/feed"))
          .Set("no_source", base::DictValue().Set("title", "C")));

  EXPECT_TRUE(ReadSubscriptionsFromPrefs(pref_service_).empty());
}

TEST_F(BraveNewsSyncConversionsTest, IsValidSubscription) {
  const base::Time now = base::Time::Now();
  EXPECT_TRUE(IsValidSubscription(MakeChannel("en_US", "Top News", now)));
  EXPECT_FALSE(IsValidSubscription(MakeChannel("", "Top News", now)));
  EXPECT_FALSE(IsValidSubscription(MakeChannel("en_US", "", now)));

  EXPECT_TRUE(IsValidSubscription(MakePublisher("publisher", true, now)));
  EXPECT_TRUE(IsValidSubscription(MakePublisher("publisher", false, now)));
  EXPECT_FALSE(IsValidSubscription(MakePublisher("", true, now)));
  SubscriptionSpecifics publisher_without_state;
  publisher_without_state.mutable_publisher()->set_publisher_id("publisher");
  EXPECT_FALSE(IsValidSubscription(publisher_without_state));

  EXPECT_TRUE(
      IsValidSubscription(MakeDirectFeed("id", "https://a.com/", "A", now)));
  EXPECT_TRUE(
      IsValidSubscription(MakeDirectFeed("id", "http://a.com/", "A", now)));
  EXPECT_FALSE(
      IsValidSubscription(MakeDirectFeed("", "https://a.com/", "A", now)));
  EXPECT_FALSE(
      IsValidSubscription(MakeDirectFeed("id", "not a url", "A", now)));
  EXPECT_FALSE(IsValidSubscription(
      MakeDirectFeed("id", "file:///etc/passwd", "A", now)));

  EXPECT_FALSE(IsValidSubscription(SubscriptionSpecifics()));
}

TEST_F(BraveNewsSyncConversionsTest, StorageKeysAreDistinct) {
  const base::Time now = base::Time::Now();
  EXPECT_NE(GetSubscriptionStorageKey(MakeChannel("en_US", "News", now)),
            GetSubscriptionStorageKey(MakeChannel("en_CA", "News", now)));
  EXPECT_NE(GetSubscriptionStorageKey(MakeChannel("en_US", "News", now)),
            GetSubscriptionStorageKey(MakePublisher("News", true, now)));
  // The key only depends on what identifies the subscription.
  EXPECT_EQ(GetSubscriptionStorageKey(MakePublisher("id", true, now)),
            GetSubscriptionStorageKey(
                MakePublisher("id", false, now + base::Days(1))));
  EXPECT_EQ(GetSubscriptionStorageKey(
                MakeDirectFeed("id", "https://a.com/feed", "A", now)),
            GetSubscriptionStorageKey(
                MakeDirectFeed("id", "https://b.com/feed", "B", now)));
  EXPECT_NE(GetSubscriptionStorageKey(
                MakeDirectFeed("a", "https://a.com/feed", "A", now)),
            GetSubscriptionStorageKey(
                MakeDirectFeed("b", "https://a.com/feed", "A", now)));
}

}  // namespace brave_news
