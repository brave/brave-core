// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_news/browser/sync/brave_news_sync_bridge.h"

#include <memory>
#include <string>
#include <utility>

#include "base/test/run_until.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "brave/components/brave_news/browser/brave_news_pref_manager.h"
#include "brave/components/brave_news/browser/sync/brave_news_sync_conversions.h"
#include "brave/components/brave_news/common/brave_news.mojom.h"
#include "brave/components/brave_news/common/pref_names.h"
#include "brave/components/brave_news/common/subscriptions_snapshot.h"
#include "components/sync/base/data_type.h"
#include "components/sync/model/conflict_resolution.h"
#include "components/sync/model/data_batch.h"
#include "components/sync/model/data_type_store.h"
#include "components/sync/model/entity_change.h"
#include "components/sync/model/metadata_batch.h"
#include "components/sync/protocol/entity_data.h"
#include "components/sync/protocol/entity_specifics.pb.h"
#include "components/sync/test/data_type_store_test_util.h"
#include "components/sync/test/mock_data_type_local_change_processor.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_news {

namespace {

using testing::_;
using testing::NiceMock;
using testing::Pointee;
using testing::Return;
using testing::ReturnRef;

constexpr char kTopNewsKey[] = "channel:en_US:Top News";
constexpr char kPublisherKey[] = "publisher:publisher";

MATCHER_P(HasSubscription, expected, "") {
  return AreSubscriptionsEqual(arg.specifics.brave_news_subscription(),
                               expected);
}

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

syncer::EntityData ToEntityData(const SubscriptionSpecifics& specifics) {
  syncer::EntityData entity_data;
  *entity_data.specifics.mutable_brave_news_subscription() = specifics;
  entity_data.name = GetSubscriptionStorageKey(specifics);
  return entity_data;
}

}  // namespace

class BraveNewsSyncBridgeTest : public testing::Test {
 public:
  BraveNewsSyncBridgeTest() {
    prefs::RegisterProfilePrefs(pref_service_.registry());
    ON_CALL(processor_, IsTrackingMetadata()).WillByDefault(Return(true));
    ON_CALL(processor_, GetPossiblyTrimmedRemoteSpecifics(_))
        .WillByDefault(ReturnRef(empty_specifics_));
    ON_CALL(processor_, ModelReadyToSync)
        .WillByDefault([this](std::unique_ptr<syncer::MetadataBatch>) {
          model_ready_ = true;
        });
  }

 protected:
  // Creates the bridge and waits for it to load its store. The store outlives
  // the bridge, so this can be called again to simulate a restart. Store
  // operations run in order, so a new bridge sees everything the previous one
  // wrote.
  void CreateBridge() {
    bridge_.reset();
    model_ready_ = false;
    bridge_ = std::make_unique<BraveNewsSyncBridge>(
        pref_service_, pref_manager_,
        syncer::DataTypeStoreTestUtil::FactoryForForwardingStore(store_.get()),
        processor_.CreateForwardingProcessor());
    ASSERT_TRUE(base::test::RunUntil([this]() { return model_ready_; }));
  }

  void MergeFullSyncData(syncer::EntityChangeList remote) {
    EXPECT_FALSE(bridge_->MergeFullSyncData(bridge_->CreateMetadataChangeList(),
                                            std::move(remote)));
  }


  SubscriptionsSnapshot GetSubscriptions() {
    return pref_manager_.GetSubscriptions();
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  sync_preferences::TestingPrefServiceSyncable pref_service_;
  BraveNewsPrefManager pref_manager_{pref_service_};
  std::unique_ptr<syncer::DataTypeStore> store_ =
      syncer::DataTypeStoreTestUtil::CreateInMemoryStoreForTest(
          syncer::BRAVE_NEWS_SUBSCRIPTION);
  const sync_pb::EntitySpecifics empty_specifics_;
  NiceMock<syncer::MockDataTypeLocalChangeProcessor> processor_;
  bool model_ready_ = false;
  std::unique_ptr<BraveNewsSyncBridge> bridge_;
};

TEST_F(BraveNewsSyncBridgeTest, ReportsReadyToSync) {
  EXPECT_CALL(processor_, ModelReadyToSync);
  CreateBridge();
}

TEST_F(BraveNewsSyncBridgeTest, StorageKeyAndClientTagMatch) {
  CreateBridge();
  const auto entity_data =
      ToEntityData(MakeChannel("en_US", "Top News", base::Time::Now()));
  EXPECT_EQ(kTopNewsKey, bridge_->GetStorageKey(entity_data));
  EXPECT_EQ(kTopNewsKey, bridge_->GetClientTag(entity_data));
}

TEST_F(BraveNewsSyncBridgeTest, ValidatesEntityData) {
  CreateBridge();
  EXPECT_TRUE(bridge_->IsEntityDataValid(
      ToEntityData(MakeChannel("en_US", "Top News", base::Time::Now()))));
  EXPECT_FALSE(bridge_->IsEntityDataValid(
      ToEntityData(MakeChannel("", "Top News", base::Time::Now()))));
  EXPECT_FALSE(bridge_->IsEntityDataValid(syncer::EntityData()));
}

TEST_F(BraveNewsSyncBridgeTest, CommitsLocalChanges) {
  CreateBridge();

  const base::Time subscribed_at = base::Time::Now();
  EXPECT_CALL(processor_, Put(kPublisherKey,
                              Pointee(HasSubscription(MakePublisher(
                                  "publisher", true, subscribed_at))),
                              _));
  pref_manager_.SetPublisherSubscribed("publisher",
                                       mojom::UserEnabled::ENABLED);
  testing::Mock::VerifyAndClearExpectations(&processor_);

  task_environment_.AdvanceClock(base::Minutes(1));
  const base::Time changed_at = base::Time::Now();
  EXPECT_CALL(processor_, Put(kPublisherKey,
                              Pointee(HasSubscription(MakePublisher(
                                  "publisher", false, changed_at))),
                              _));
  pref_manager_.SetPublisherSubscribed("publisher",
                                       mojom::UserEnabled::DISABLED);
}

TEST_F(BraveNewsSyncBridgeTest, OnlyCommitsChangedSubscriptions) {
  CreateBridge();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);
  testing::Mock::VerifyAndClearExpectations(&processor_);

  EXPECT_CALL(processor_, Put(kTopNewsKey, _, _)).Times(0);
  EXPECT_CALL(processor_, Put(kPublisherKey, _, _));
  pref_manager_.SetPublisherSubscribed("publisher",
                                       mojom::UserEnabled::ENABLED);
}

TEST_F(BraveNewsSyncBridgeTest, DoesNotCommitWhenNotTrackingMetadata) {
  ON_CALL(processor_, IsTrackingMetadata()).WillByDefault(Return(false));
  CreateBridge();

  EXPECT_CALL(processor_, Put).Times(0);
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);
}

TEST_F(BraveNewsSyncBridgeTest, CommitsChangesMadeBeforeLoading) {
  const base::Time subscribed_at = base::Time::Now();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);

  EXPECT_CALL(processor_, Put(kTopNewsKey,
                              Pointee(HasSubscription(MakeChannel(
                                  "en_US", "Top News", subscribed_at))),
                              _));
  CreateBridge();
}

TEST_F(BraveNewsSyncBridgeTest, RemembersSyncedSubscriptionsAcrossRestarts) {
  CreateBridge();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);

  // Nothing changed, so nothing is committed again.
  EXPECT_CALL(processor_, Put).Times(0);
  CreateBridge();
  testing::Mock::VerifyAndClearExpectations(&processor_);

  // A change made while the bridge wasn't running is.
  bridge_.reset();
  pref_manager_.SetPublisherSubscribed("publisher",
                                       mojom::UserEnabled::ENABLED);
  EXPECT_CALL(processor_, Put(kPublisherKey, _, _));
  CreateBridge();
}

TEST_F(BraveNewsSyncBridgeTest, DeletesRemovedSubscriptions) {
  CreateBridge();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);
  pref_manager_.SetPublisherSubscribed("publisher",
                                       mojom::UserEnabled::ENABLED);
  const std::string feed_id =
      pref_manager_.AddDirectPublisher(GURL("https://a.com/feed"), "A");
  testing::Mock::VerifyAndClearExpectations(&processor_);

  EXPECT_CALL(processor_, Put).Times(0);
  EXPECT_CALL(processor_, Delete(kTopNewsKey, _, _));
  pref_manager_.SetChannelSubscribed("en_US", "Top News", false);
  EXPECT_CALL(processor_, Delete(kPublisherKey, _, _));
  pref_manager_.SetPublisherSubscribed("publisher",
                                       mojom::UserEnabled::NOT_MODIFIED);
  EXPECT_CALL(processor_, Delete("direct_feed:" + feed_id, _, _));
  pref_manager_.SetPublisherSubscribed(feed_id, mojom::UserEnabled::DISABLED);
}

TEST_F(BraveNewsSyncBridgeTest, DeletesSubscriptionsRemovedWhileNotRunning) {
  CreateBridge();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);

  bridge_.reset();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", false);
  EXPECT_CALL(processor_, Delete(kTopNewsKey, _, _));
  CreateBridge();
}

TEST_F(BraveNewsSyncBridgeTest, DeletesSubscriptionsWhenPrefsAreCleared) {
  CreateBridge();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);

  EXPECT_CALL(processor_, Delete(kTopNewsKey, _, _));
  pref_manager_.ClearPrefs();
}

TEST_F(BraveNewsSyncBridgeTest, DisablingSyncKeepsSubscriptions) {
  CreateBridge();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);

  bridge_->ApplyDisableSyncChanges(bridge_->CreateMetadataChangeList());
  EXPECT_TRUE(GetSubscriptions().GetChannelSubscribed("en_US", "Top News"));
  EXPECT_TRUE(
      syncer::DataTypeStoreTestUtil::ReadAllDataAndWait(*store_).empty());

  // When sync is turned back on, the subscription is sent again.
  EXPECT_CALL(processor_, Put(kTopNewsKey, _, _));
  MergeFullSyncData({});
}

TEST_F(BraveNewsSyncBridgeTest, ReturnsDataForCommit) {
  const base::Time subscribed_at = base::Time::Now();
  pref_manager_.SetChannelSubscribed("en_US", "Top News", true);
  CreateBridge();

  auto batch = bridge_->GetDataForCommit({kTopNewsKey, kPublisherKey});
  ASSERT_TRUE(batch->HasNext());
  auto [key, entity_data] = batch->Next();
  EXPECT_EQ(kTopNewsKey, key);
  EXPECT_THAT(*entity_data,
              HasSubscription(MakeChannel("en_US", "Top News", subscribed_at)));
  EXPECT_FALSE(batch->HasNext());
}

TEST_F(BraveNewsSyncBridgeTest, TrimsAllSupportedFields) {
  CreateBridge();
  sync_pb::EntitySpecifics specifics;
  *specifics.mutable_brave_news_subscription() =
      MakeChannel("en_US", "Top News", base::Time::Now());
  EXPECT_EQ(0u, bridge_->TrimAllSupportedFieldsFromRemoteSpecifics(specifics)
                    .ByteSizeLong());

  *specifics.mutable_brave_news_subscription() =
      MakePublisher("publisher", true, base::Time::Now());
  EXPECT_EQ(0u, bridge_->TrimAllSupportedFieldsFromRemoteSpecifics(specifics)
                    .ByteSizeLong());

  auto* direct_feed =
      specifics.mutable_brave_news_subscription()->mutable_direct_feed();
  specifics.mutable_brave_news_subscription()
      ->set_changed_at_windows_epoch_micros(ToMicros(base::Time::Now()));
  direct_feed->set_id("feed");
  direct_feed->set_source_url("https://a.com/feed");
  direct_feed->set_title("A");
  EXPECT_EQ(0u, bridge_->TrimAllSupportedFieldsFromRemoteSpecifics(specifics)
                    .ByteSizeLong());
}

}  // namespace brave_news
