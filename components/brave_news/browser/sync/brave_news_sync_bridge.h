// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_BRIDGE_H_
#define BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_BRIDGE_H_

#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/brave_news/browser/brave_news_pref_manager.h"
#include "brave/components/brave_news/browser/sync/brave_news_sync_conversions.h"
#include "components/sync/model/data_type_store.h"
#include "components/sync/model/data_type_sync_bridge.h"

class PrefService;

namespace syncer {
class DataTypeLocalChangeProcessor;
class MetadataBatch;
}  // namespace syncer

namespace brave_news {

// Syncs Brave News subscriptions (BRAVE_NEWS_SUBSCRIPTION), one entity per
// channel, publisher or direct feed.
//
// The subscription prefs remain the source of truth: local changes are picked
// up by observing them, and remote changes are written back to them. The
// DataTypeStore holds the sync metadata and the last version of each
// subscription known to sync, which is what local changes are diffed against.
// Conflicts go to whichever side changed most recently (`changed_at`).
class BraveNewsSyncBridge : public syncer::DataTypeSyncBridge,
                            public BraveNewsPrefManager::PrefObserver {
 public:
  BraveNewsSyncBridge(
      PrefService& prefs,
      BraveNewsPrefManager& pref_manager,
      syncer::OnceDataTypeStoreFactory store_factory,
      std::unique_ptr<syncer::DataTypeLocalChangeProcessor> change_processor);
  BraveNewsSyncBridge(const BraveNewsSyncBridge&) = delete;
  BraveNewsSyncBridge& operator=(const BraveNewsSyncBridge&) = delete;
  ~BraveNewsSyncBridge() override;

  // syncer::DataTypeSyncBridge:
  std::unique_ptr<syncer::MetadataChangeList> CreateMetadataChangeList()
      override;
  std::optional<syncer::ModelError> MergeFullSyncData(
      std::unique_ptr<syncer::MetadataChangeList> metadata_change_list,
      syncer::EntityChangeList entity_data) override;
  std::optional<syncer::ModelError> ApplyIncrementalSyncChanges(
      std::unique_ptr<syncer::MetadataChangeList> metadata_change_list,
      syncer::EntityChangeList entity_changes) override;
  std::unique_ptr<syncer::DataBatch> GetDataForCommit(
      StorageKeyList storage_keys) override;
  std::unique_ptr<syncer::DataBatch> GetAllDataForDebugging() override;
  std::string GetClientTag(
      const syncer::EntityData& entity_data) const override;
  std::string GetStorageKey(
      const syncer::EntityData& entity_data) const override;
  syncer::ConflictResolution ResolveConflict(
      const std::string& storage_key,
      const syncer::EntityData& remote_data) const override;
  void ApplyDisableSyncChanges(std::unique_ptr<syncer::MetadataChangeList>
                                   delete_metadata_change_list) override;
  sync_pb::EntitySpecifics TrimAllSupportedFieldsFromRemoteSpecifics(
      const sync_pb::EntitySpecifics& entity_specifics) const override;
  bool IsEntityDataValid(const syncer::EntityData& entity_data) const override;

  // BraveNewsPrefManager::PrefObserver:
  void OnPublishersChanged() override;
  void OnChannelsChanged() override;

 private:
  void OnStoreCreated(const std::optional<syncer::ModelError>& error,
                      std::unique_ptr<syncer::DataTypeStore> store);
  void OnReadAllDataAndMetadata(
      const std::optional<syncer::ModelError>& error,
      std::unique_ptr<syncer::DataTypeStore::RecordList> records,
      std::unique_ptr<syncer::MetadataBatch> metadata_batch);
  void OnCommit(const std::optional<syncer::ModelError>& error);

  // Sends every subscription whose prefs differ from the last version known to
  // sync.
  void CommitLocalChanges();

  // Like CommitLocalChanges(), but adds the changes to |batch|. Returns whether
  // there were any.
  bool CommitDifferences(syncer::DataTypeStore::WriteBatch& batch);

  void CommitWriteBatch(
      std::unique_ptr<syncer::DataTypeStore::WriteBatch> batch);

  // Records |specifics| as the last version of |storage_key| known to sync.
  void SetSyncedSubscription(const std::string& storage_key,
                             const SubscriptionSpecifics& specifics,
                             syncer::DataTypeStore::WriteBatch& batch);

  std::unique_ptr<syncer::EntityData> CreateEntityData(
      const std::string& storage_key,
      const SubscriptionSpecifics& specifics);

  const raw_ref<PrefService> prefs_;

  // The last version of each subscription known to sync, keyed by storage key.
  // Mirrors the data stored in |store_|.
  SubscriptionMap synced_subscriptions_;

  std::unique_ptr<syncer::DataTypeStore> store_;

  // Set while remote changes are written to prefs, so they aren't mistaken for
  // local changes.
  bool applying_remote_changes_ = false;

  base::ScopedObservation<BraveNewsPrefManager,
                          BraveNewsPrefManager::PrefObserver>
      pref_observation_{this};

  base::WeakPtrFactory<BraveNewsSyncBridge> weak_ptr_factory_{this};
};

}  // namespace brave_news

#endif  // BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_SYNC_BRAVE_NEWS_SYNC_BRIDGE_H_
