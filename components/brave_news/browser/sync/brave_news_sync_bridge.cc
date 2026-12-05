// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_news/browser/sync/brave_news_sync_bridge.h"

#include <set>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/check.h"
#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "components/sync/base/data_type.h"
#include "components/sync/base/deletion_origin.h"
#include "components/sync/model/conflict_resolution.h"
#include "components/sync/model/data_type_local_change_processor.h"
#include "components/sync/model/entity_change.h"
#include "components/sync/model/metadata_batch.h"
#include "components/sync/model/metadata_change_list.h"
#include "components/sync/model/model_error.h"
#include "components/sync/model/mutable_data_batch.h"
#include "components/sync/protocol/entity_data.h"
#include "components/sync/protocol/entity_specifics.pb.h"

namespace brave_news {

namespace {

const SubscriptionSpecifics& GetSpecifics(
    const syncer::EntityData& entity_data) {
  return entity_data.specifics.brave_news_subscription();
}

}  // namespace

BraveNewsSyncBridge::BraveNewsSyncBridge(
    PrefService& prefs,
    BraveNewsPrefManager& pref_manager,
    syncer::OnceDataTypeStoreFactory store_factory,
    std::unique_ptr<syncer::DataTypeLocalChangeProcessor> change_processor)
    : syncer::DataTypeSyncBridge(std::move(change_processor)), prefs_(prefs) {
  pref_observation_.Observe(&pref_manager);
  std::move(store_factory)
      .Run(syncer::BRAVE_NEWS_SUBSCRIPTION,
           base::BindOnce(&BraveNewsSyncBridge::OnStoreCreated,
                          weak_ptr_factory_.GetWeakPtr()));
}

BraveNewsSyncBridge::~BraveNewsSyncBridge() = default;

std::unique_ptr<syncer::MetadataChangeList>
BraveNewsSyncBridge::CreateMetadataChangeList() {
  return syncer::DataTypeStore::WriteBatch::CreateMetadataChangeList();
}

std::optional<syncer::ModelError> BraveNewsSyncBridge::MergeFullSyncData(
    std::unique_ptr<syncer::MetadataChangeList> metadata_change_list,
    syncer::EntityChangeList entity_data) {
  CHECK(store_);
  const SubscriptionMap local_subscriptions =
      ReadSubscriptionsFromPrefs(*prefs_);
  auto batch = store_->CreateWriteBatch(std::move(metadata_change_list));

  {
    base::AutoReset<bool> applying_remote_changes(&applying_remote_changes_,
                                                  true);
    for (const auto& change : entity_data) {
      const std::string& storage_key = change->storage_key();
      const SubscriptionSpecifics& remote = GetSpecifics(change->data());

      const SubscriptionSpecifics* local =
          base::FindOrNull(local_subscriptions, storage_key);
      // Keep the local version if this device changed it more recently; it is
      // committed below, as it differs from what sync has.
      if (!local || GetSubscriptionChangedAt(*local) <=
                        GetSubscriptionChangedAt(remote)) {
        if (!local || !AreSubscriptionsEqual(*local, remote)) {
          WriteSubscriptionToPrefs(*prefs_, remote);
        }
      }
      SetSyncedSubscription(storage_key, remote, *batch);
    }
    DeduplicateDirectFeeds(*prefs_);
  }

  // Sends subscriptions which only exist on this device, local versions which
  // won and the results of deduplication.
  CommitDifferences(*batch);
  CommitWriteBatch(std::move(batch));
  return std::nullopt;
}

std::optional<syncer::ModelError>
BraveNewsSyncBridge::ApplyIncrementalSyncChanges(
    std::unique_ptr<syncer::MetadataChangeList> metadata_change_list,
    syncer::EntityChangeList entity_changes) {
  CHECK(store_);
  auto batch = store_->CreateWriteBatch(std::move(metadata_change_list));

  {
    base::AutoReset<bool> applying_remote_changes(&applying_remote_changes_,
                                                  true);
    for (const auto& change : entity_changes) {
      const std::string& storage_key = change->storage_key();
      switch (change->type()) {
        case syncer::EntityChange::ACTION_ADD:
        case syncer::EntityChange::ACTION_UPDATE: {
          const SubscriptionSpecifics& remote = GetSpecifics(change->data());
          WriteSubscriptionToPrefs(*prefs_, remote);
          SetSyncedSubscription(storage_key, remote, *batch);
          break;
        }
        case syncer::EntityChange::ACTION_DELETE: {
          // The subscription was removed on another device, or merged into
          // a duplicate direct feed.
          auto synced = synced_subscriptions_.find(storage_key);
          if (synced != synced_subscriptions_.end()) {
            RemoveSubscriptionFromPrefs(*prefs_, synced->second);
            synced_subscriptions_.erase(synced);
          }
          batch->DeleteData(storage_key);
          break;
        }
      }
    }
    DeduplicateDirectFeeds(*prefs_);
  }

  // Sends the results of deduplication, if any.
  CommitDifferences(*batch);
  CommitWriteBatch(std::move(batch));
  return std::nullopt;
}

std::unique_ptr<syncer::DataBatch> BraveNewsSyncBridge::GetDataForCommit(
    StorageKeyList storage_keys) {
  SubscriptionMap subscriptions = ReadSubscriptionsFromPrefs(*prefs_);
  auto batch = std::make_unique<syncer::MutableDataBatch>();
  for (const std::string& storage_key : storage_keys) {
    auto it = subscriptions.find(storage_key);
    if (it != subscriptions.end()) {
      batch->Put(storage_key, CreateEntityData(storage_key, it->second));
    }
  }
  return batch;
}

std::unique_ptr<syncer::DataBatch>
BraveNewsSyncBridge::GetAllDataForDebugging() {
  auto batch = std::make_unique<syncer::MutableDataBatch>();
  for (const auto& [storage_key, specifics] :
       ReadSubscriptionsFromPrefs(*prefs_)) {
    auto entity_data = std::make_unique<syncer::EntityData>();
    *entity_data->specifics.mutable_brave_news_subscription() = specifics;
    entity_data->name = storage_key;
    batch->Put(storage_key, std::move(entity_data));
  }
  return batch;
}

std::string BraveNewsSyncBridge::GetClientTag(
    const syncer::EntityData& entity_data) const {
  return GetStorageKey(entity_data);
}

std::string BraveNewsSyncBridge::GetStorageKey(
    const syncer::EntityData& entity_data) const {
  return GetSubscriptionStorageKey(GetSpecifics(entity_data));
}

syncer::ConflictResolution BraveNewsSyncBridge::ResolveConflict(
    const std::string& storage_key,
    const syncer::EntityData& remote_data) const {
  SubscriptionMap subscriptions = ReadSubscriptionsFromPrefs(*prefs_);
  const SubscriptionSpecifics* local =
      base::FindOrNull(subscriptions, storage_key);
  if (!local) {
    // The local entry was removed.
    return syncer::ConflictResolution::kUseRemote;
  }
  if (remote_data.is_deleted()) {
    // Keep the local change rather than losing it to a remote deletion.
    return syncer::ConflictResolution::kUseLocal;
  }
  return GetSubscriptionChangedAt(*local) >
                 GetSubscriptionChangedAt(GetSpecifics(remote_data))
             ? syncer::ConflictResolution::kUseLocal
             : syncer::ConflictResolution::kUseRemote;
}

void BraveNewsSyncBridge::ApplyDisableSyncChanges(
    std::unique_ptr<syncer::MetadataChangeList> delete_metadata_change_list) {
  // Sync was turned off for Brave News. The subscriptions stay as they are on
  // this device, but nothing is known to be synced anymore.
  synced_subscriptions_.clear();
  store_->DeleteAllDataAndMetadata(
      std::move(delete_metadata_change_list),
      base::BindOnce(&BraveNewsSyncBridge::OnCommit,
                     weak_ptr_factory_.GetWeakPtr()));
}

sync_pb::EntitySpecifics
BraveNewsSyncBridge::TrimAllSupportedFieldsFromRemoteSpecifics(
    const sync_pb::EntitySpecifics& entity_specifics) const {
  sync_pb::EntitySpecifics trimmed = entity_specifics;
  SubscriptionSpecifics* specifics = trimmed.mutable_brave_news_subscription();
  specifics->clear_changed_at_windows_epoch_micros();

  switch (specifics->subscription_case()) {
    case SubscriptionSpecifics::kChannel:
      specifics->mutable_channel()->clear_locale();
      specifics->mutable_channel()->clear_channel();
      if (specifics->channel().ByteSizeLong() == 0) {
        specifics->clear_channel();
      }
      break;
    case SubscriptionSpecifics::kPublisher:
      specifics->mutable_publisher()->clear_publisher_id();
      specifics->mutable_publisher()->clear_enabled();
      if (specifics->publisher().ByteSizeLong() == 0) {
        specifics->clear_publisher();
      }
      break;
    case SubscriptionSpecifics::kDirectFeed:
      specifics->mutable_direct_feed()->clear_id();
      specifics->mutable_direct_feed()->clear_source_url();
      specifics->mutable_direct_feed()->clear_title();
      if (specifics->direct_feed().ByteSizeLong() == 0) {
        specifics->clear_direct_feed();
      }
      break;
    case SubscriptionSpecifics::SUBSCRIPTION_NOT_SET:
      break;
  }

  if (specifics->ByteSizeLong() == 0) {
    trimmed.clear_brave_news_subscription();
  }
  return trimmed;
}

bool BraveNewsSyncBridge::IsEntityDataValid(
    const syncer::EntityData& entity_data) const {
  return entity_data.specifics.has_brave_news_subscription() &&
         IsValidSubscription(GetSpecifics(entity_data));
}

void BraveNewsSyncBridge::OnPublishersChanged() {
  CommitLocalChanges();
}

void BraveNewsSyncBridge::OnChannelsChanged() {
  CommitLocalChanges();
}

void BraveNewsSyncBridge::OnStoreCreated(
    const std::optional<syncer::ModelError>& error,
    std::unique_ptr<syncer::DataTypeStore> store) {
  if (error) {
    change_processor()->ReportError(*error);
    return;
  }

  store_ = std::move(store);
  store_->ReadAllDataAndMetadata(
      base::BindOnce(&BraveNewsSyncBridge::OnReadAllDataAndMetadata,
                     weak_ptr_factory_.GetWeakPtr()));
}

void BraveNewsSyncBridge::OnReadAllDataAndMetadata(
    const std::optional<syncer::ModelError>& error,
    std::unique_ptr<syncer::DataTypeStore::RecordList> records,
    std::unique_ptr<syncer::MetadataBatch> metadata_batch) {
  if (error) {
    change_processor()->ReportError(*error);
    return;
  }

  for (const auto& record : *records) {
    SubscriptionSpecifics specifics;
    if (!specifics.ParseFromString(record.value)) {
      change_processor()->ReportError(syncer::ModelError(
          FROM_HERE,
          syncer::ModelError::Type::kBraveNewsFailedToParseSpecifics));
      return;
    }
    synced_subscriptions_.insert_or_assign(record.id, std::move(specifics));
  }

  change_processor()->ModelReadyToSync(std::move(metadata_batch));

  // Pick up anything that changed while the store was loading, or while the
  // browser was running without this bridge (e.g. pref migrations).
  CommitLocalChanges();
}

void BraveNewsSyncBridge::OnCommit(
    const std::optional<syncer::ModelError>& error) {
  if (error) {
    change_processor()->ReportError(*error);
  }
}

void BraveNewsSyncBridge::CommitLocalChanges() {
  if (applying_remote_changes_ || !store_ ||
      !change_processor()->IsTrackingMetadata()) {
    return;
  }

  auto batch = store_->CreateWriteBatch();
  if (CommitDifferences(*batch)) {
    CommitWriteBatch(std::move(batch));
  }
}

bool BraveNewsSyncBridge::CommitDifferences(
    syncer::DataTypeStore::WriteBatch& batch) {
  SubscriptionMap local_subscriptions = ReadSubscriptionsFromPrefs(*prefs_);
  bool changed = false;

  for (const auto& [storage_key, specifics] : local_subscriptions) {
    auto synced = synced_subscriptions_.find(storage_key);
    if (synced != synced_subscriptions_.end() &&
        AreSubscriptionsEqual(synced->second, specifics)) {
      continue;
    }
    change_processor()->Put(storage_key,
                            CreateEntityData(storage_key, specifics),
                            batch.GetMetadataChangeList());
    SetSyncedSubscription(storage_key, specifics, batch);
    changed = true;
  }

  // Subscriptions which were removed.
  std::vector<std::string> removed;
  for (const auto& [storage_key, specifics] : synced_subscriptions_) {
    if (!local_subscriptions.contains(storage_key)) {
      removed.push_back(storage_key);
    }
  }
  for (const std::string& storage_key : removed) {
    change_processor()->Delete(storage_key,
                               syncer::DeletionOrigin::FromLocation(FROM_HERE),
                               batch.GetMetadataChangeList());
    batch.DeleteData(storage_key);
    synced_subscriptions_.erase(storage_key);
    changed = true;
  }

  return changed;
}

void BraveNewsSyncBridge::CommitWriteBatch(
    std::unique_ptr<syncer::DataTypeStore::WriteBatch> batch) {
  store_->CommitWriteBatch(std::move(batch),
                           base::BindOnce(&BraveNewsSyncBridge::OnCommit,
                                          weak_ptr_factory_.GetWeakPtr()));
}

void BraveNewsSyncBridge::SetSyncedSubscription(
    const std::string& storage_key,
    const SubscriptionSpecifics& specifics,
    syncer::DataTypeStore::WriteBatch& batch) {
  synced_subscriptions_.insert_or_assign(storage_key, specifics);
  batch.WriteData(storage_key, specifics.SerializeAsString());
}

std::unique_ptr<syncer::EntityData> BraveNewsSyncBridge::CreateEntityData(
    const std::string& storage_key,
    const SubscriptionSpecifics& specifics) {
  auto entity_data = std::make_unique<syncer::EntityData>();
  // Start from whatever the server sent which this client doesn't understand,
  // so newer clients don't lose data when this one commits.
  entity_data->specifics =
      change_processor()->GetPossiblyTrimmedRemoteSpecifics(storage_key);
  entity_data->specifics.mutable_brave_news_subscription()->MergeFrom(
      specifics);
  entity_data->name = storage_key;
  return entity_data;
}

}  // namespace brave_news
