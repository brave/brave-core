// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_news/common/pref_names.h"

#include <utility>

#include "base/json/values_util.h"
#include "base/test/task_environment.h"
#include "base/test/values_test_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_news::prefs {

class BraveNewsPrefsMigrationTest : public testing::Test {
 public:
  BraveNewsPrefsMigrationTest() {
    RegisterProfilePrefs(pref_service_.registry());
  }

 protected:
  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  TestingPrefServiceSimple pref_service_;
};

TEST_F(BraveNewsPrefsMigrationTest, MigratesLegacyPrefs) {
  pref_service_.SetDict(kBraveNewsSources, base::test::ParseJsonDict(R"({
    "enabled_publisher": true,
    "disabled_publisher": false
  })"));
  pref_service_.SetDict(kBraveNewsChannels, base::test::ParseJsonDict(R"({
    "en_US": {"Top News": true, "Technology": true},
    "ja_JP": {"Business": true}
  })"));
  pref_service_.SetDict(kBraveNewsDirectFeeds, base::test::ParseJsonDict(R"({
    "feed_id": {"source": "https://example.com/feed", "title": "Example"}
  })"));

  MigrateProfilePrefs(&pref_service_);

  const base::Value now = base::TimeToValue(base::Time::Now());
  EXPECT_EQ(
      pref_service_.GetDict(kBraveNewsSources),
      base::DictValue()
          .Set("enabled_publisher", base::DictValue()
                                        .Set("enabled", true)
                                        .Set("changed_at", now.Clone()))
          .Set("disabled_publisher", base::DictValue()
                                         .Set("enabled", false)
                                         .Set("changed_at", now.Clone())));

  EXPECT_EQ(
      pref_service_.GetDict(kBraveNewsChannels),
      base::DictValue()
          .Set("en_US",
               base::DictValue()
                   .Set("Top News", base::DictValue()
                                        .Set("subscribed", true)
                                        .Set("changed_at", now.Clone()))
                   .Set("Technology", base::DictValue()
                                          .Set("subscribed", true)
                                          .Set("changed_at", now.Clone())))
          .Set("ja_JP", base::DictValue().Set(
                            "Business", base::DictValue()
                                            .Set("subscribed", true)
                                            .Set("changed_at", now.Clone()))));

  EXPECT_EQ(pref_service_.GetDict(kBraveNewsDirectFeeds),
            base::DictValue().Set("feed_id",
                                  base::DictValue()
                                      .Set("source", "https://example.com/feed")
                                      .Set("title", "Example")
                                      .Set("changed_at", now.Clone())));
}

TEST_F(BraveNewsPrefsMigrationTest, MigrationIsIdempotent) {
  pref_service_.SetDict(kBraveNewsSources,
                        base::test::ParseJsonDict(R"({"publisher": true})"));
  pref_service_.SetDict(
      kBraveNewsChannels,
      base::test::ParseJsonDict(R"({"en_US": {"Top News": true}})"));
  pref_service_.SetDict(kBraveNewsDirectFeeds, base::test::ParseJsonDict(R"({
    "feed_id": {"source": "https://example.com/feed", "title": "Example"}
  })"));

  MigrateProfilePrefs(&pref_service_);
  const base::Value sources = pref_service_.GetValue(kBraveNewsSources).Clone();
  const base::Value channels =
      pref_service_.GetValue(kBraveNewsChannels).Clone();
  const base::Value direct_feeds =
      pref_service_.GetValue(kBraveNewsDirectFeeds).Clone();

  // Running again later must not bump `changed_at` on already-migrated entries.
  task_environment_.AdvanceClock(base::Days(1));
  MigrateProfilePrefs(&pref_service_);

  EXPECT_EQ(sources, pref_service_.GetValue(kBraveNewsSources));
  EXPECT_EQ(channels, pref_service_.GetValue(kBraveNewsChannels));
  EXPECT_EQ(direct_feeds, pref_service_.GetValue(kBraveNewsDirectFeeds));
}

TEST_F(BraveNewsPrefsMigrationTest, MigratesOnlyLegacyEntries) {
  const base::Value earlier = base::TimeToValue(base::Time::Now());
  task_environment_.AdvanceClock(base::Days(1));
  const base::Value now = base::TimeToValue(base::Time::Now());

  pref_service_.SetDict(
      kBraveNewsSources,
      base::DictValue()
          .Set("legacy", true)
          .Set("current", base::DictValue()
                              .Set("enabled", false)
                              .Set("changed_at", earlier.Clone())));
  pref_service_.SetDict(
      kBraveNewsChannels,
      base::DictValue().Set(
          "en_US",
          base::DictValue()
              .Set("Legacy", true)
              .Set("Current", base::DictValue()
                                  .Set("subscribed", true)
                                  .Set("changed_at", earlier.Clone()))));
  pref_service_.SetDict(
      kBraveNewsDirectFeeds,
      base::DictValue()
          .Set("legacy", base::DictValue().Set("source", "https://a.com/"))
          .Set("current", base::DictValue()
                              .Set("source", "https://b.com/")
                              .Set("changed_at", earlier.Clone())));

  MigrateProfilePrefs(&pref_service_);

  const auto& sources = pref_service_.GetDict(kBraveNewsSources);
  EXPECT_EQ(
      *sources.FindDict("legacy"),
      base::DictValue().Set("enabled", true).Set("changed_at", now.Clone()));
  EXPECT_EQ(*sources.FindDict("current"),
            base::DictValue()
                .Set("enabled", false)
                .Set("changed_at", earlier.Clone()));

  const auto* channels =
      pref_service_.GetDict(kBraveNewsChannels).FindDict("en_US");
  ASSERT_TRUE(channels);
  EXPECT_EQ(
      *channels->FindDict("Legacy"),
      base::DictValue().Set("subscribed", true).Set("changed_at", now.Clone()));
  EXPECT_EQ(*channels->FindDict("Current"),
            base::DictValue()
                .Set("subscribed", true)
                .Set("changed_at", earlier.Clone()));

  const auto& direct_feeds = pref_service_.GetDict(kBraveNewsDirectFeeds);
  EXPECT_EQ(*direct_feeds.FindDict("legacy"),
            base::DictValue()
                .Set("source", "https://a.com/")
                .Set("changed_at", now.Clone()));
  EXPECT_EQ(*direct_feeds.FindDict("current"),
            base::DictValue()
                .Set("source", "https://b.com/")
                .Set("changed_at", earlier.Clone()));
}

TEST_F(BraveNewsPrefsMigrationTest, MalformedEntriesAreLeftAlone) {
  pref_service_.SetDict(kBraveNewsSources, base::test::ParseJsonDict(R"({
    "publisher": true,
    "not_a_bool": 1
  })"));
  pref_service_.SetDict(kBraveNewsChannels, base::test::ParseJsonDict(R"({
    "en_US": {"Top News": true},
    "not_a_dict": 1
  })"));
  pref_service_.SetDict(kBraveNewsDirectFeeds, base::test::ParseJsonDict(R"({
    "feed_id": {"source": "https://example.com/feed", "title": "Example"},
    "not_a_dict": "https://example.com/other"
  })"));

  MigrateProfilePrefs(&pref_service_);

  const auto& sources = pref_service_.GetDict(kBraveNewsSources);
  EXPECT_TRUE(sources.FindDict("publisher"));
  EXPECT_EQ(1, sources.FindInt("not_a_bool"));
  const auto& channels = pref_service_.GetDict(kBraveNewsChannels);
  EXPECT_TRUE(channels.FindDictByDottedPath("en_US.Top News"));
  EXPECT_EQ(1, channels.FindInt("not_a_dict"));
  const auto& direct_feeds = pref_service_.GetDict(kBraveNewsDirectFeeds);
  EXPECT_TRUE(
      direct_feeds.FindDict("feed_id")->contains(kBraveNewsKeyChangedAt));
  EXPECT_EQ("https://example.com/other",
            *direct_feeds.FindString("not_a_dict"));
}

TEST_F(BraveNewsPrefsMigrationTest, EmptyPrefsAreUnchanged) {
  MigrateProfilePrefs(&pref_service_);

  EXPECT_FALSE(pref_service_.HasPrefPath(kBraveNewsSources));
  EXPECT_FALSE(pref_service_.HasPrefPath(kBraveNewsChannels));
  EXPECT_FALSE(pref_service_.HasPrefPath(kBraveNewsDirectFeeds));
}

TEST_F(BraveNewsPrefsMigrationTest, RemovesExpiredTombstones) {
  const base::Time now = base::Time::Now();
  auto tombstone = [](base::Time removed_at) {
    return base::DictValue()
        .Set(kBraveNewsKeyDeleted, true)
        .Set(kBraveNewsKeyChangedAt, base::TimeToValue(removed_at));
  };
  const base::Time expired = now - kTombstoneLifetime - base::Days(1);
  const base::Time recent = now - kTombstoneLifetime + base::Days(1);
  const auto live =
      base::DictValue()
          .Set(kBraveNewsSourcesKeyEnabled, true)
          .Set(kBraveNewsKeyChangedAt, base::TimeToValue(expired));

  pref_service_.SetDict(kBraveNewsSources,
                        base::DictValue()
                            .Set("expired", tombstone(expired))
                            .Set("recent", tombstone(recent))
                            .Set("live", live.Clone()));
  pref_service_.SetDict(
      kBraveNewsChannels,
      base::DictValue().Set("en_US", base::DictValue()
                                         .Set("Expired", tombstone(expired))
                                         .Set("Recent", tombstone(recent))));
  pref_service_.SetDict(kBraveNewsDirectFeeds,
                        base::DictValue()
                            .Set("expired", tombstone(expired))
                            .Set("recent", tombstone(recent)));

  MigrateProfilePrefs(&pref_service_);

  EXPECT_EQ(pref_service_.GetDict(kBraveNewsSources),
            base::DictValue()
                .Set("recent", tombstone(recent))
                .Set("live", live.Clone()));
  EXPECT_EQ(pref_service_.GetDict(kBraveNewsChannels),
            base::DictValue().Set(
                "en_US", base::DictValue().Set("Recent", tombstone(recent))));
  EXPECT_EQ(pref_service_.GetDict(kBraveNewsDirectFeeds),
            base::DictValue().Set("recent", tombstone(recent)));
}

}  // namespace brave_news::prefs
