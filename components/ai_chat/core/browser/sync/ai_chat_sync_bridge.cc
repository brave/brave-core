/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ai_chat/core/browser/sync/ai_chat_sync_bridge.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/containers/map_util.h"
#include "base/containers/to_vector.h"
#include "base/functional/bind.h"
#include "base/hash/hash.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/types/optional_util.h"
#include "base/uuid.h"
#include "brave/components/ai_chat/core/browser/ai_chat_database.h"
#include "brave/components/ai_chat/core/browser/sync/ai_chat_sync_conversions.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/sync/protocol/ai_chat_specifics.pb.h"
#include "components/sync/base/deletion_origin.h"
#include "components/sync/model/conflict_resolution.h"
#include "components/sync/model/data_type_local_change_processor.h"
#include "components/sync/model/metadata_batch.h"
#include "components/sync/model/model_error.h"
#include "components/sync/model/mutable_data_batch.h"
#include "components/sync/model/sync_metadata_store_change_list.h"
#include "components/sync/protocol/entity_data.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_map.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_set.h"
#include "third_party/abseil-cpp/absl/functional/overload.h"

namespace ai_chat {

namespace {

// Looks up a conversation by UUID. Returns nullptr if it does not exist or is
// temporary.
mojom::ConversationPtr FindSyncableConversation(AIChatDatabase& database,
                                                std::string_view uuid) {
  for (auto& conversation : database.GetAllConversations()) {
    if (conversation->uuid == uuid) {
      if (conversation->temporary) {
        return nullptr;
      }
      return std::move(conversation);
    }
  }
  return nullptr;
}

// Maps each stored content row's UUID to its extracted text, so
// EntryToSpecifics can serialize the associated page text (which the archive
// keeps in |associated_content| as ContentArchive rows, separate from the
// per-turn associated-content metadata).
base::flat_map<std::string, std::string> ContentTextsFromArchive(
    const mojom::ConversationArchive& archive) {
  return base::MakeFlatMap<std::string, std::string>(
      archive.associated_content, {},
      [](const mojom::ContentArchivePtr& content) {
        return std::pair(content->content_uuid, content->content);
      });
}

// Serializes |entry| (with its associated content and page texts) and omits
// oversized fields to fit the per-record sync budget. |omission_markers| are
// the hashes the processor keeps for the entry: every value the last record of
// it omitted, including ones this device put back or omitted itself. Only a
// value that's empty here takes its hash, so the hashes go in place of the
// values this device couldn't put back. Returns nullopt when the record is too
// large even after omission, in which case it must not be committed.
std::optional<sync_pb::AIChatConversationSpecifics> BuildCommittableEntry(
    const std::string& conversation_uuid,
    const mojom::ConversationTurn& entry,
    base::Time modified_time,
    const std::vector<mojom::AssociatedContentPtr>& associated_content,
    const base::flat_map<std::string, std::string>& content_texts,
    const sync_pb::AIChatConversationSpecifics_Entry& omission_markers) {
  auto specifics = EntryToSpecifics(conversation_uuid, entry, modified_time,
                                    associated_content, content_texts);
  // Before the size fit, so that the record is measured with them. The fit
  // leaves a hash as it is.
  AddOmissionMarkers(omission_markers, *specifics.mutable_entry());
  if (!FitEntryWithinSyncBudget(specifics.mutable_entry())) {
    return std::nullopt;
  }
  return specifics;
}

// Returns the modified time to send with a local record. A failed read sends
// none, so the record counts as the oldest and can't overwrite another device's
// copy that has a time.
base::Time TimeToSend(
    std::optional<AIChatDatabase::ModifiedTime> modified_time) {
  return modified_time ? modified_time->time() : base::Time();
}

// Reads the modified time of this device's copy of the record |specifics|.
// Returns nullopt when the read fails.
std::optional<AIChatDatabase::ModifiedTime> ReadLocalModifiedTime(
    AIChatDatabase& database,
    const sync_pb::AIChatConversationSpecifics& specifics) {
  switch (specifics.kind_case()) {
    case sync_pb::AIChatConversationSpecifics::kConversation:
      return database.GetConversationModifiedTime(
          specifics.conversation().uuid());
    case sync_pb::AIChatConversationSpecifics::kEntry:
      return database.GetEntryModifiedTime(specifics.entry().uuid());
    case sync_pb::AIChatConversationSpecifics::KIND_NOT_SET:
      return AIChatDatabase::ModifiedTime::NoRow();
  }
}

// Which copy of a record changed last: the one in a remote change, or this
// device's.
enum class NewerCopy {
  kRemote,
  kSameVersion,
  kLocal,
};

// Compares a remote record, which carries |remote_time|, with this device's
// copy, |local|. With no local copy, including a stub conversation, the remote
// one is newer. A null time is unknown and counts as the oldest. Two null times
// count as the same version, because a row saved before the modified_time
// column existed reads null on every device. The exception is a record whose
// sender failed to read its time, which TimeToSend() sends with none, so a
// receiver whose copy is also untimed keeps its own.
NewerCopy FindNewerCopy(base::Time remote_time,
                        const AIChatDatabase::ModifiedTime& local) {
  if (!local.exists() || remote_time > local.time()) {
    return NewerCopy::kRemote;
  }
  return remote_time == local.time() ? NewerCopy::kSameVersion
                                     : NewerCopy::kLocal;
}

// Whether |local|, read again when a kept local copy is about to be sent, is
// still the copy kept with |kept_time|. A failed read counts as not.
bool IsSameLocalCopy(std::optional<AIChatDatabase::ModifiedTime> local,
                     base::Time kept_time) {
  return local && local->exists() && local->time() == kept_time;
}

// Whether any of |entry|'s associated content belongs to a conversation other
// than |entry|'s. An associated content uuid is unique across conversations,
// but AIChatDatabase::AddOrUpdateAssociatedContent() updates only a row in the
// same conversation, so a uuid another conversation holds would collide on
// insert. A failed lookup reads as no owner, which leaves the write to report
// any collision.
bool WouldAssociatedContentCollide(
    AIChatDatabase& database,
    const sync_pb::AIChatConversationSpecifics_Entry& entry) {
  return std::ranges::any_of(
      entry.associated_content(),
      [&](const sync_pb::AIChatAssociatedContentProto& content) {
        const auto owner =
            database.GetConversationUuidForAssociatedContent(content.uuid());
        return owner && *owner != entry.conversation_uuid();
      });
}

// Whether the sender left any of |entry|'s values out of the record to fit the
// size limit, sending a hash of each instead.
bool HasOmittedValues(const sync_pb::AIChatConversationSpecifics_Entry& entry) {
  bool omitted = std::ranges::any_of(
      entry.uploaded_files(), [](const sync_pb::AIChatUploadedFile& file) {
        return file.has_omitted_data_hash();
      });
  ForEachOmittableString(
      entry, [&omitted](const sync_pb::AIChatCompressibleString& value) {
        omitted |= value.has_omitted_content_hash();
      });
  return omitted;
}

// Whether the record doesn't carry |content|'s text: it holds neither a value
// nor a hash that this client knows. A text in a form only a newer client
// knows is treated the same, rather than written blank.
bool IsTextNotCarried(const sync_pb::AIChatAssociatedContentProto& content) {
  return content.last_contents().value_case() ==
         sync_pb::AIChatCompressibleString::VALUE_NOT_SET;
}

// Whether |entry| has associated content whose text the record doesn't carry.
bool HasContentWithoutText(
    const sync_pb::AIChatConversationSpecifics_Entry& entry) {
  return std::ranges::any_of(entry.associated_content(), &IsTextNotCarried);
}

// Returns, keyed by hash, each value this device holds that a sender may omit
// from a record of the entry: the values of |local_entry|, when it's read, and
// of each of its revisions, and |page_texts|, the texts of its associated
// content. Each revision is built into a record as a sender would build it,
// so its values are the ones a sender hashed.
absl::flat_hash_map<uint32_t, std::string> BuildLocalContentByHash(
    const mojom::ConversationTurn* local_entry,
    const base::flat_map<std::string, std::string>& page_texts) {
  absl::flat_hash_map<uint32_t, std::string> content_by_hash;
  auto remember = [&content_by_hash](std::string value) {
    if (!value.empty()) {
      const uint32_t hash = base::PersistentHash(value);
      content_by_hash.try_emplace(hash, std::move(value));
    }
  };
  auto remember_turn = [&remember](const mojom::ConversationTurn& turn) {
    const auto record = TurnToSpecificsEntry(turn);
    ForEachOmittableString(
        record, [&remember](const sync_pb::AIChatCompressibleString& value) {
          if (auto plaintext = ReadCompressibleString(value)) {
            remember(std::move(*plaintext));
          }
        });
    for (const auto& file : record.uploaded_files()) {
      remember(file.data());
    }
  };
  if (local_entry) {
    remember_turn(*local_entry);
    if (local_entry->edits) {
      for (const auto& edit : *local_entry->edits) {
        remember_turn(*edit);
      }
    }
  }
  for (const auto& [uuid, text] : page_texts) {
    remember(text);
  }
  return content_by_hash;
}

// A sender that omits a value to fit the size limit sends a hash of it in its
// place. Fills in |remote_entry| from this device's copy of the entry:
// |local_entry|, when it's read, and |page_texts|, the texts of its associated
// content by uuid.
// - An omitted value with the hash of a value of the entry, of any of its
//   revisions, or of a page text, is put back. Matching by hash puts back only
//   the value the sender had.
// - Associated content whose text the record doesn't carry keeps this
//   device's text. Cleared content carries an empty one.
// An omitted value with no match is newer than any this device holds, since
// only a newer record is written. It decodes as blank rather than as this
// device's older value, and the processor keeps its hash, which this device
// sends in the blank's place (see TrimAllSupportedFieldsFromRemoteSpecifics()).
// Sending the older value instead would overwrite the newer one everywhere.
void FillValuesFromLocal(
    const mojom::ConversationTurn* local_entry,
    const base::flat_map<std::string, std::string>& page_texts,
    sync_pb::AIChatConversationSpecifics_Entry& remote_entry) {
  const auto content_by_hash = BuildLocalContentByHash(local_entry, page_texts);
  ForEachOmittableString(
      &remote_entry,
      [&content_by_hash](sync_pb::AIChatCompressibleString& value) {
        if (!value.has_omitted_content_hash()) {
          return;
        }
        if (const std::string* local = base::FindOrNull(
                content_by_hash, value.omitted_content_hash())) {
          WriteCompressibleString(*local, &value);
        }
      });
  for (auto& file : *remote_entry.mutable_uploaded_files()) {
    if (!file.has_omitted_data_hash()) {
      continue;
    }
    if (const std::string* local =
            base::FindOrNull(content_by_hash, file.omitted_data_hash())) {
      file.set_data(*local);
    }
  }

  for (auto& content : *remote_entry.mutable_associated_content()) {
    if (!IsTextNotCarried(content)) {
      continue;
    }
    if (const std::string* text =
            base::FindOrNull(page_texts, content.uuid())) {
      WriteCompressibleString(*text, content.mutable_last_contents());
    }
  }
}

// Whether |remote_entry|, decoded from a record, has the content of the latest
// revision of |local_entry|, an entry with edit revisions. |local_entry| is
// built into a record the way a sender builds it, and decoded again, so both
// sides hold only what sync carries: a field it doesn't carry can't count as
// a difference. A value the record omitted that this device couldn't put back
// decodes as blank, and matches a latest revision that's blank there too, as
// one written from such a record is. Where the latest revision holds a value
// instead, the sender's newer value differs from it, so the record becomes a
// new revision. The decoded entries are compared rather than the records,
// because a record's gzipped fields can differ for the same text.
bool HasLatestRevisionContent(const mojom::ConversationTurn& local_entry,
                              const mojom::ConversationTurn& remote_entry) {
  // The decoded entry holds no conversation uuid, modified time or associated
  // content, so none is given.
  std::vector<mojom::AssociatedContentPtr> associated_content;
  auto synced_local = SpecificsToEntry(
      EntryToSpecifics(std::string(), local_entry, base::Time(), {}),
      associated_content);
  return synced_local && synced_local->Equals(remote_entry);
}

// Sync sends an edited entry as its latest revision alone, under the original
// entry's uuid, so writing |remote_entry| as it is would delete this device's
// edit revisions, including the original text. Returns the entry to write
// instead: |local|, this device's entry with its revisions, plus |remote_entry|
// as a new latest revision unless it matches the latest one. |remote_time| is
// the time the record carries. Returns |remote_entry| when |local| is null or
// has no revisions.
mojom::ConversationTurnPtr WithLocalEditHistory(
    mojom::ConversationTurnPtr local,
    mojom::ConversationTurnPtr remote_entry,
    base::Time remote_time) {
  if (!local || !local->edits || local->edits->empty()) {
    return remote_entry;
  }

  // |remote_entry| holds a revision's content, so the local entry, which holds
  // the original text, is kept with its revisions. A record whose content
  // matches the latest revision adds none, as when another device changed only
  // the entry's associated content.
  if (!HasLatestRevisionContent(*local, *remote_entry)) {
    // Revisions are ordered by created time, and |remote_entry| has the
    // original entry's. So it's dated when it changed on the sending device,
    // or just after the latest local revision if that's later, to sort last.
    // Otherwise the next record would be compared with the wrong revision.
    remote_entry->created_time =
        std::max(remote_time,
                 local->edits->back()->created_time + base::Microseconds(1));
    remote_entry->uuid = base::Uuid::GenerateRandomV4().AsLowercaseString();
    local->edits->push_back(std::move(remote_entry));
  }
  return local;
}

}  // namespace

AIChatSyncBridge::AIChatSyncBridge(
    std::unique_ptr<syncer::DataTypeLocalChangeProcessor> change_processor,
    RemoteChangesAppliedCallback on_remote_changes_applied)
    : syncer::DataTypeSyncBridge(std::move(change_processor)),
      on_remote_changes_applied_(std::move(on_remote_changes_applied)) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

AIChatSyncBridge::~AIChatSyncBridge() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

void AIChatSyncBridge::SetDatabase(AIChatDatabase* database) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  database_ = database;

  // The initial metadata load + ModelReadyToSync() happens once, on the first
  // attached database. A later re-attach (storage toggled off then on) just
  // re-points |database_|: the change processor keeps its in-memory metadata,
  // and ModelReadyToSync() must not be called a second time.
  if (model_ready_to_sync_) {
    return;
  }

  // Load metadata synchronously (we're on the database sequence).
  auto batch = std::make_unique<syncer::MetadataBatch>();
  if (!database_->GetAllSyncMetadata(batch.get())) {
    ReportError(
        {FROM_HERE, syncer::ModelError::Type::kAIChatFailedToLoadMetadata});
    return;
  }
  model_ready_to_sync_ = true;
  change_processor()->ModelReadyToSync(std::move(batch));
}

void AIChatSyncBridge::ClearDatabase() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  database_ = nullptr;
  // Deliberately does NOT reset |model_ready_to_sync_| or otherwise poke the
  // change processor: the change processor stays "model ready" across a sync
  // stop (ClientTagBasedDataTypeProcessor::OnSyncStopping CHECKs
  // model_ready_to_sync_ is still set), so re-firing ModelReadyToSync() on a
  // later SetDatabase() would hit its CHECK(!model_ready_to_sync_) and crash.
  //
  // Detaching alone therefore leaves sync tracking untouched: after a storage
  // off->on toggle the processor still believes the (now-empty) model is fully
  // synced, so it will not re-download conversations from the server until the
  // next browser start clears the metadata. Making the toggle perform a fresh
  // initial sync is coordinated at the sync-service layer, not here: the AI
  // Chat sync DataTypeController reports kMustStopAndClearData while on-disk
  // storage is off, so the engine stops and clears the type on disable and
  // re-runs initial sync on re-enable. See
  // https://github.com/brave/brave-browser/issues/53978.
}

void AIChatSyncBridge::ReportError(const syncer::ModelError& error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  change_processor()->ReportError(error);
}

void AIChatSyncBridge::ForEachLocalEntity(
    base::FunctionRef<bool(const std::string&)> should_include,
    base::FunctionRef<void(std::string, std::unique_ptr<syncer::EntityData>)>
        emit) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(database_);

  for (const auto& conversation : database_->GetAllConversations()) {
    if (conversation->temporary) {
      continue;
    }

    std::string conversation_key =
        base::StrCat({kConversationStorageKeyPrefix, conversation->uuid});

    if (should_include(conversation_key)) {
      emit(std::move(conversation_key),
           CreateEntityDataFromSpecifics(ConversationMetadataToSpecifics(
               *conversation, TimeToSend(database_->GetConversationModifiedTime(
                                  conversation->uuid)))));
    }

    auto archive = database_->GetConversationData(conversation->uuid);
    if (!archive) {
      continue;
    }

    const auto content_texts = ContentTextsFromArchive(*archive);

    for (const auto& entry : archive->entries) {
      if (!entry->uuid) {
        continue;
      }

      std::string entry_key =
          base::StrCat({kEntryStorageKeyPrefix, *entry->uuid});

      // Ask whether the entry is wanted before serializing it — building the
      // specifics gzips every compressible field, which is wasted on a
      // re-merge where the predicate rejects everything already downloaded.
      if (!should_include(entry_key)) {
        continue;
      }

      auto specifics = BuildCommittableEntry(
          conversation->uuid, *entry,
          TimeToSend(database_->GetEntryModifiedTime(*entry->uuid)),
          conversation->associated_content, content_texts,
          GetOmissionMarkers(entry_key));
      if (!specifics) {
        continue;
      }

      emit(std::move(entry_key), CreateEntityDataFromSpecifics(*specifics));
    }
  }
}

std::unique_ptr<syncer::SyncMetadataStoreChangeList>
AIChatSyncBridge::CreateMetadataStoreChangeList() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(database_);
  return std::make_unique<syncer::SyncMetadataStoreChangeList>(
      database_, syncer::AI_CHAT_CONVERSATION,
      base::BindRepeating(&AIChatSyncBridge::ReportError,
                          weak_ptr_factory_.GetWeakPtr()));
}

void AIChatSyncBridge::ApplyMetadataChanges(
    std::unique_ptr<syncer::MetadataChangeList> metadata_change_list) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  metadata_change_list->TransferChangesTo(
      CreateMetadataStoreChangeList().get());
}

std::optional<syncer::ModelError> AIChatSyncBridge::MergeFullSyncData(
    std::unique_ptr<syncer::MetadataChangeList> metadata_change_list,
    syncer::EntityChangeList entity_data) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!database_) {
    // Nothing is stored, so neither is the metadata, and the records download
    // again on the next start.
    metadata_change_list->DropAllChanges();
    return std::nullopt;
  }

  std::optional<KeptLocalCopies> kept_local_copies =
      ApplyRemoteChanges(entity_data, *metadata_change_list);
  if (!kept_local_copies) {
    // First sync runs again on the next start, so no local update is sent
    // this session. That merge keeps a local update made since, which is
    // newer than the server's copy, and sends it then.
    skip_all_local_puts_ = true;
    return syncer::ModelError(
        FROM_HERE, syncer::ModelError::Type::kAIChatFailedToApplyRemoteChange);
  }

  // Track which storage keys we already have from remote so we don't
  // re-upload them, except where ApplyRemoteChanges() kept this device's
  // copy because it's newer.
  absl::flat_hash_set<std::string> remote_storage_keys;
  for (const auto& change : entity_data) {
    if (change->type() != syncer::EntityChange::ACTION_DELETE &&
        !kept_local_copies->contains(change->storage_key())) {
      remote_storage_keys.insert(change->storage_key());
    }
  }

  // Upload every non-temporary local conversation: its metadata plus each of
  // its entries that aren't already present remotely.
  ForEachLocalEntity(
      [&](const std::string& storage_key) {
        return !remote_storage_keys.contains(storage_key);
      },
      [&](std::string storage_key,
          std::unique_ptr<syncer::EntityData> entity_data) {
        change_processor()->Put(std::move(storage_key), std::move(entity_data),
                                metadata_change_list.get());
      });

  ApplyMetadataChanges(std::move(metadata_change_list));
  return std::nullopt;
}

std::optional<syncer::ModelError> AIChatSyncBridge::ApplyIncrementalSyncChanges(
    std::unique_ptr<syncer::MetadataChangeList> metadata_change_list,
    syncer::EntityChangeList entity_changes) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!database_) {
    // Nothing is stored, so neither is the metadata, and the changes download
    // again on the next start.
    metadata_change_list->DropAllChanges();
    return std::nullopt;
  }

  // The processor also calls this with metadata changes alone, for example
  // after every commit. Those are saved like any other batch's.
  std::optional<KeptLocalCopies> kept_local_copies =
      ApplyRemoteChanges(entity_changes, *metadata_change_list);
  if (!kept_local_copies) {
    return syncer::ModelError(
        FROM_HERE, syncer::ModelError::Type::kAIChatFailedToApplyRemoteChange);
  }

  ApplyMetadataChanges(std::move(metadata_change_list));

  // The processor counts a Put() made while it applies remote changes
  // (Sync.LocalChangeDuringRemoteUpdate) and means to make it a CHECK, so the
  // local copies kept are sent from a task that runs once this returns. The
  // batch's metadata is already saved, so a kept copy that task doesn't send
  // stays unsent until it changes again. That happens, for example, after a
  // crash before the task runs, a shutdown queued ahead of it
  // (AIChatSyncBackend::Shutdown() destroys this bridge), or a failed read
  // inside it.
  if (!kept_local_copies->empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&AIChatSyncBridge::PutKeptLocalCopies,
                                  weak_ptr_factory_.GetWeakPtr(),
                                  *std::move(kept_local_copies)));
  }
  return std::nullopt;
}

std::unique_ptr<syncer::DataBatch> AIChatSyncBridge::GetDataForCommit(
    StorageKeyList storage_keys) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  auto batch = std::make_unique<syncer::MutableDataBatch>();
  if (!database_) {
    return batch;
  }
  for (const auto& key : storage_keys) {
    if (key.starts_with(kConversationStorageKeyPrefix)) {
      const std::string uuid = key.substr(kConversationStorageKeyPrefix.size());
      auto conversation = FindSyncableConversation(*database_, uuid);
      if (!conversation) {
        continue;
      }
      auto specifics = ConversationMetadataToSpecifics(
          *conversation,
          TimeToSend(database_->GetConversationModifiedTime(uuid)));
      batch->Put(key, CreateEntityDataFromSpecifics(specifics));
    } else if (key.starts_with(kEntryStorageKeyPrefix)) {
      const std::string entry_uuid = key.substr(kEntryStorageKeyPrefix.size());
      auto conversation_uuid =
          database_->GetConversationUuidForEntry(entry_uuid);
      if (!conversation_uuid) {
        continue;
      }
      auto conversation =
          FindSyncableConversation(*database_, *conversation_uuid);
      if (!conversation) {
        continue;
      }
      auto archive = database_->GetConversationData(*conversation_uuid);
      if (!archive) {
        continue;
      }
      auto it = std::ranges::find(archive->entries, entry_uuid,
                                  &mojom::ConversationTurn::uuid);
      if (it == archive->entries.end()) {
        continue;
      }
      auto specifics = BuildCommittableEntry(
          *conversation_uuid, **it,
          TimeToSend(database_->GetEntryModifiedTime(entry_uuid)),
          conversation->associated_content, ContentTextsFromArchive(*archive),
          GetOmissionMarkers(key));
      if (!specifics) {
        // The entry cannot be made to fit the per-record budget, so there is
        // nothing to commit. Untrack it explicitly rather than leave it out of
        // the batch, which the processor reports as a bridge bug
        // (Sync.DataTypeOrphanMetadata.GetData). Untracking only forgets the
        // entity in memory, so the persisted metadata is cleared too.
        database_->ClearEntityMetadata(syncer::AI_CHAT_CONVERSATION, key);
        change_processor()->UntrackEntityForStorageKey(key);
        continue;
      }
      batch->Put(key, CreateEntityDataFromSpecifics(*specifics));
    }
  }
  return batch;
}

std::unique_ptr<syncer::DataBatch> AIChatSyncBridge::GetAllDataForDebugging() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  auto batch = std::make_unique<syncer::MutableDataBatch>();
  if (!database_) {
    return batch;
  }

  ForEachLocalEntity([](const std::string&) { return true; },
                     [&](std::string storage_key,
                         std::unique_ptr<syncer::EntityData> entity_data) {
                       batch->Put(std::move(storage_key),
                                  std::move(entity_data));
                     });

  return batch;
}

std::string AIChatSyncBridge::GetClientTag(
    const syncer::EntityData& entity_data) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return GetClientTagFromSpecifics(
      entity_data.specifics.ai_chat_conversation());
}

std::string AIChatSyncBridge::GetStorageKey(
    const syncer::EntityData& entity_data) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return GetStorageKeyFromSpecifics(
      entity_data.specifics.ai_chat_conversation());
}

bool AIChatSyncBridge::IsEntityDataValid(
    const syncer::EntityData& entity_data) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!entity_data.specifics.has_ai_chat_conversation()) {
    return false;
  }
  const auto& specifics = entity_data.specifics.ai_chat_conversation();
  if (specifics.has_conversation()) {
    return !specifics.conversation().uuid().empty();
  }
  if (specifics.has_entry()) {
    return !specifics.entry().uuid().empty() &&
           !specifics.entry().conversation_uuid().empty();
  }
  return false;
}

syncer::ConflictResolution AIChatSyncBridge::ResolveConflict(
    const std::string& storage_key,
    const syncer::EntityData& remote_data) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // A tombstone carries no time, so the local change wins, as in the default
  // implementation. With no database, there is no local time to compare.
  if (remote_data.is_deleted() || !database_) {
    return DataTypeSyncBridge::ResolveConflict(storage_key, remote_data);
  }

  // The processor asks only when this device has a change it hasn't committed
  // yet. kUseRemote drops that commit and passes the record to
  // ApplyIncrementalSyncChanges(), so the answer follows what that does with
  // the record. For a newer local copy it would only queue the copy again. For
  // the same version it would write nothing, and the local change, such as new
  // token counts, would never be sent.
  const auto& specifics = remote_data.specifics.ai_chat_conversation();
  auto local = ReadLocalModifiedTime(*database_, specifics);
  if (!local) {
    // ApplyIncrementalSyncChanges() then reads again, and fails the batch if
    // it can't.
    return syncer::ConflictResolution::kUseRemote;
  }
  switch (FindNewerCopy(GetModifiedTimeFromSpecifics(specifics), *local)) {
    case NewerCopy::kRemote:
      return syncer::ConflictResolution::kUseRemote;
    case NewerCopy::kSameVersion:
    case NewerCopy::kLocal:
      return syncer::ConflictResolution::kUseLocal;
  }
}

sync_pb::EntitySpecifics
AIChatSyncBridge::TrimAllSupportedFieldsFromRemoteSpecifics(
    const sync_pb::EntitySpecifics& entity_specifics) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Other bridges keep here the fields only a newer client knows, so that
  // this client doesn't drop them when it sends the record. This bridge keeps
  // something else, for a similar reason: the hash of each value the record's
  // sender omitted to fit the size limit (ExtractOmissionMarkers()). The
  // processor saves what this returns with the record's sync metadata whenever
  // the record arrives or this device Put()s it, and GetOmissionMarkers()
  // reads it back. A value this device couldn't put back is stored blank, and
  // its hash is sent in the blank's place (AddOmissionMarkers()), so that the
  // value isn't overwritten with a blank on devices that hold it. Unlike
  // PasswordSyncBridge, the bridge doesn't download every record again when
  // the cache holds a field it supports: this cache always holds supported
  // fields, so that check would always fire.
  const auto& specifics = entity_specifics.ai_chat_conversation();
  if (!specifics.has_entry()) {
    return sync_pb::EntitySpecifics();
  }
  auto markers = ExtractOmissionMarkers(specifics.entry());
  if (!markers) {
    return sync_pb::EntitySpecifics();
  }
  sync_pb::EntitySpecifics trimmed;
  *trimmed.mutable_ai_chat_conversation()->mutable_entry() =
      std::move(*markers);
  return trimmed;
}

const sync_pb::AIChatConversationSpecifics_Entry&
AIChatSyncBridge::GetOmissionMarkers(const std::string& storage_key) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The processor keeps them only while it tracks records.
  if (!change_processor()->IsTrackingMetadata()) {
    return sync_pb::AIChatConversationSpecifics_Entry::default_instance();
  }
  return change_processor()
      ->GetPossiblyTrimmedRemoteSpecifics(storage_key)
      .ai_chat_conversation()
      .entry();
}

void AIChatSyncBridge::ApplyDisableSyncChanges(
    std::unique_ptr<syncer::MetadataChangeList> delete_metadata_change_list) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Clearing every row covers each change the list holds.
  delete_metadata_change_list->DropAllChanges();
  if (!database_) {
    return;
  }
  database_->ClearAllEntityMetadata();
  database_->ClearDataTypeState(syncer::AI_CHAT_CONVERSATION);
}

void AIChatSyncBridge::OnConversationAdded(const std::string& uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!change_processor()->IsTrackingMetadata()) {
    return;
  }
  PutConversationMetadata(uuid);
}

void AIChatSyncBridge::OnConversationModified(const std::string& uuid) {
  OnConversationAdded(uuid);
}

void AIChatSyncBridge::OnConversationDeleted(const std::string& uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!database_ || !change_processor()->IsTrackingMetadata()) {
    return;
  }
  auto metadata_change_list = CreateMetadataStoreChangeList();

  // Emit a Delete for every entry of the conversation BEFORE deleting the
  // conversation itself. This must run while the entries still exist in the
  // database.
  if (auto archive = database_->GetConversationData(uuid)) {
    for (const auto& entry : archive->entries) {
      if (!entry->uuid) {
        continue;
      }
      change_processor()->Delete(
          base::StrCat({kEntryStorageKeyPrefix, *entry->uuid}),
          syncer::DeletionOrigin::Unspecified(), metadata_change_list.get());
    }
  }

  change_processor()->Delete(
      base::StrCat({kConversationStorageKeyPrefix, uuid}),
      syncer::DeletionOrigin::Unspecified(), metadata_change_list.get());
}

void AIChatSyncBridge::OnConversationEntryAdded(
    const std::string& conversation_uuid,
    const std::string& entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!change_processor()->IsTrackingMetadata()) {
    return;
  }
  PutEntry(conversation_uuid, entry_uuid);
}

void AIChatSyncBridge::OnConversationEntryModified(
    const std::string& conversation_uuid,
    const std::string& entry_uuid) {
  OnConversationEntryAdded(conversation_uuid, entry_uuid);
}

void AIChatSyncBridge::OnConversationEntryDeleted(
    const std::string& entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!database_ || !change_processor()->IsTrackingMetadata()) {
    return;
  }
  auto metadata_change_list = CreateMetadataStoreChangeList();
  change_processor()->Delete(base::StrCat({kEntryStorageKeyPrefix, entry_uuid}),
                             syncer::DeletionOrigin::Unspecified(),
                             metadata_change_list.get());
}

bool AIChatSyncBridge::IsTrackingRecords() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return database_ && change_processor()->IsTrackingMetadata();
}

bool AIChatSyncBridge::DeleteAllConversations() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(IsTrackingRecords());
  // Held in memory, to be saved with the conversations' deletion.
  std::unique_ptr<syncer::MetadataChangeList> metadata_change_list =
      CreateMetadataChangeList();
  for (const std::string& storage_key :
       change_processor()->GetAllTrackedStorageKeys()) {
    change_processor()->Delete(storage_key,
                               syncer::DeletionOrigin::Unspecified(),
                               metadata_change_list.get());
  }
  if (!database_->DeleteAllDataExceptSyncMetadata(*metadata_change_list)) {
    metadata_change_list->DropAllChanges();
    ReportError(
        {FROM_HERE, syncer::ModelError::Type::kAIChatFailedToDeleteAllData});
    return false;
  }
  return true;
}

std::optional<AIChatSyncBridge::KeptLocalCopies>
AIChatSyncBridge::ApplyRemoteChanges(
    const syncer::EntityChangeList& changes,
    syncer::MetadataChangeList& metadata_change_list) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The processor calls with no changes after every commit. Those need no
  // reads.
  if (changes.empty()) {
    return KeptLocalCopies();
  }

  // Read once for the batch: editing_entry_uuid has no index, so asking for
  // each record would add a scan of the whole table to every record, and a
  // first sync applies every record. A failed read fails the batch at its
  // first record: taken for "no revisions", it would let the writes delete
  // them.
  const std::optional<base::flat_set<std::string>> edited_entry_uuids =
      database_->GetEditedEntryUuids();
  base::flat_set<std::string> affected_conversation_uuids;
  KeptLocalCopies kept_local_copies;
  base::flat_set<std::string> deleted_conversation_uuids;

  // The first change not written, which is end() once all are. Changes are
  // written in order, stopping at the first that fails.
  auto first_unapplied = changes.begin();
  if (edited_entry_uuids) {
    // Not std::ranges::find_if_not(): its predicate must give the same result
    // for the same change, and this one writes to the database.
    first_unapplied = std::find_if_not(
        changes.begin(), changes.end(), [&](const auto& change) {
          return ApplyRemoteChange(*change, *edited_entry_uuids,
                                   metadata_change_list)
              .transform([&](AppliedChange applied) {
                std::visit(
                    absl::Overload{
                        [](std::monostate) {},
                        [&](ChangedConversation& changed) {
                          affected_conversation_uuids.insert(
                              std::move(changed.uuid));
                        },
                        [&](DeletedConversation& deleted) {
                          affected_conversation_uuids.insert(deleted.uuid);
                          deleted_conversation_uuids.insert(
                              std::move(deleted.uuid));
                        },
                        [&](const KeptLocalCopy& kept) {
                          kept_local_copies.emplace(change->storage_key(),
                                                    kept.local_time);
                        },
                    },
                    applied);
                return true;
              })
              .value_or(false);
        });
  }

  const bool all_applied = first_unapplied == changes.end();
  if (!all_applied) {
    // Leave the batch unsaved, so it downloads again on the next start.
    // The records from the failed one on weren't written, so a local update
    // must not save their new versions either.
    metadata_change_list.DropAllChanges();
    for (const auto& change :
         std::ranges::subrange(first_unapplied, changes.end())) {
      storage_keys_skipping_local_puts_.insert(change->storage_key());
    }
  }

  NotifyRemoteChangesApplied(std::move(affected_conversation_uuids),
                             std::move(deleted_conversation_uuids));

  if (!all_applied) {
    return std::nullopt;
  }
  return kept_local_copies;
}

std::optional<AIChatSyncBridge::AppliedChange>
AIChatSyncBridge::ApplyRemoteChange(
    const syncer::EntityChange& change,
    const base::flat_set<std::string>& edited_entry_uuids,
    syncer::MetadataChangeList& metadata_change_list) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (change.type() == syncer::EntityChange::ACTION_DELETE) {
    return ApplyRemoteTombstone(change.storage_key(), metadata_change_list);
  }
  const auto& specifics = change.data().specifics.ai_chat_conversation();
  auto local = ReadLocalModifiedTime(*database_, specifics);
  if (!local) {
    // Taking the failed read for no local copy would write the record over a
    // local copy that may be newer.
    return std::nullopt;
  }
  const base::Time modified_time = GetModifiedTimeFromSpecifics(specifics);
  switch (FindNewerCopy(modified_time, *local)) {
    case NewerCopy::kRemote:
      break;
    case NewerCopy::kSameVersion:
      // Already stored, as when this device's own records come back in a
      // first-sync merge. Token counts don't move a conversation's time, so
      // token counts changed alone on another device end here too. They're
      // written with that device's next rename or model change, and otherwise
      // update with this device's next reply.
      return std::monostate();
    case NewerCopy::kLocal:
      // Kept, and sent by the caller so the server catches up.
      return KeptLocalCopy{.local_time = local->time()};
  }
  // The functions a record goes to return an empty uuid when they wrote
  // nothing.
  const auto to_applied_change =
      [](std::string conversation_uuid) -> AppliedChange {
    if (conversation_uuid.empty()) {
      return std::monostate();
    }
    return ChangedConversation{.uuid = std::move(conversation_uuid)};
  };
  return (specifics.has_conversation()
              ? ApplyRemoteConversationMetadataRecord(specifics, modified_time)
              : ApplyRemoteEntryRecord(specifics, modified_time,
                                       local->exists(), edited_entry_uuids))
      .transform(to_applied_change);
}

bool AIChatSyncBridge::ShouldSkipLocalPut(
    const std::string& storage_key) const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return skip_all_local_puts_ ||
         storage_keys_skipping_local_puts_.contains(storage_key);
}

std::optional<std::string>
AIChatSyncBridge::ApplyRemoteConversationMetadataRecord(
    const sync_pb::AIChatConversationSpecifics& specifics,
    base::Time modified_time) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  auto conversation = SpecificsToConversationMetadata(specifics);
  if (!conversation) {
    return "";
  }

  std::string uuid = conversation->uuid;
  if (!database_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                  modified_time)) {
    return std::nullopt;
  }
  return uuid;
}

std::optional<std::string> AIChatSyncBridge::ApplyRemoteEntryRecord(
    const sync_pb::AIChatConversationSpecifics& specifics,
    base::Time modified_time,
    bool has_local_entry,
    const base::flat_set<std::string>& edited_entry_uuids) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  if (!specifics.has_entry()) {
    return "";
  }
  const sync_pb::AIChatConversationSpecifics_Entry& remote_entry =
      specifics.entry();
  const std::string& conversation_uuid = remote_entry.conversation_uuid();

  // Only the uuids matter, so this comes before the local reads.
  if (WouldAssociatedContentCollide(*database_, remote_entry)) {
    return "";
  }

  // Read this device's entry only when the record omits a value or the
  // snapshot says the entry has revisions, and once for both uses. With no
  // local entry, as when a tombstone in the same batch deleted it, there is
  // nothing to read. A failed read fails the batch, even for a record that
  // would then be skipped as undecodable.
  const bool has_omitted_values = HasOmittedValues(remote_entry);
  const bool has_revisions = edited_entry_uuids.contains(remote_entry.uuid());
  mojom::ConversationTurnPtr local_entry;
  if (has_local_entry && (has_omitted_values || has_revisions)) {
    // Reading revisions scans every entry, since nothing is indexed on
    // editing_entry_uuid, so an entry without them is read by its uuid alone.
    auto read =
        has_revisions
            ? database_->GetConversationEntryWithEdits(remote_entry.uuid())
            : database_->GetConversationEntryWithoutEdits(remote_entry.uuid());
    if (!read) {
      // Taking the failed read for no local entry would let the write blank
      // omitted values and delete revisions.
      return std::nullopt;
    }
    local_entry = std::move(*read);
  }

  // An omitted value decodes as blank, and so does page text the record
  // doesn't carry, so they're filled in from this device's copy, in a copy of
  // the record, before it's decoded.
  std::optional<sync_pb::AIChatConversationSpecifics> specifics_copy;
  if (has_local_entry &&
      (has_omitted_values || HasContentWithoutText(remote_entry))) {
    // This scans the associated_content table, but only for a newer record
    // that needs it and has a local entry.
    auto page_texts = database_->GetAssociatedContentTexts(remote_entry.uuid());
    if (!page_texts) {
      return std::nullopt;
    }
    specifics_copy.emplace(specifics);
    FillValuesFromLocal(local_entry.get(), *page_texts,
                        *specifics_copy->mutable_entry());
  }

  std::vector<mojom::AssociatedContentPtr> associated_content;
  base::flat_map<std::string, std::string> associated_content_texts;
  auto entry = SpecificsToEntry(specifics_copy ? *specifics_copy : specifics,
                                associated_content, &associated_content_texts);
  if (!entry) {
    return "";
  }

  entry = WithLocalEditHistory(std::move(local_entry), std::move(entry),
                               modified_time);

  auto contents = base::ToVector(associated_content, [&](const auto& content) {
    return base::OptionalFromPtr(
               base::FindOrNull(associated_content_texts, content->uuid))
        .value_or("");
  });
  if (!database_->ApplyRemoteEntry(conversation_uuid, std::move(entry),
                                   modified_time, std::move(associated_content),
                                   std::move(contents))) {
    return std::nullopt;
  }
  return conversation_uuid;
}

std::optional<AIChatSyncBridge::AppliedChange>
AIChatSyncBridge::ApplyRemoteTombstone(
    std::string_view storage_key,
    syncer::MetadataChangeList& metadata_change_list) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Tombstones bypass IsEntityDataValid(), so the uuid taken from the storage
  // key isn't validated. Skip an empty one rather than pass it to the
  // database, which requires a non-empty uuid.
  if (auto uuid =
          base::RemovePrefix(storage_key, kConversationStorageKeyPrefix)) {
    if (uuid->empty()) {
      return std::monostate();
    }
    // The device that deleted the conversation sent tombstones only for the
    // entries it had. An entry it never received would stay on the server and
    // reach other devices as part of a hidden stub conversation, so delete
    // this device's entries from sync too. The processor has already stopped
    // tracking any entry whose tombstone is in this batch, and ignores its
    // Delete(). The entries are read before the rows go, and the processor is
    // told only once they're gone.
    auto entry_uuids = database_->GetConversationEntryUuids(*uuid);
    if (!entry_uuids || !database_->DeleteConversation(*uuid)) {
      return std::nullopt;
    }
    for (const auto& entry_uuid : *entry_uuids) {
      change_processor()->Delete(
          base::StrCat({kEntryStorageKeyPrefix, entry_uuid}),
          syncer::DeletionOrigin::Unspecified(), &metadata_change_list);
    }
    return DeletedConversation{.uuid = std::string(*uuid)};
  }
  if (auto uuid = base::RemovePrefix(storage_key, kEntryStorageKeyPrefix)) {
    if (uuid->empty()) {
      return std::monostate();
    }
    // A tombstone carries only the entry's uuid, so look up its conversation
    // while the row is still there.
    auto conversation_uuid = database_->GetConversationUuidForEntry(*uuid);
    if (!database_->DeleteConversationEntry(*uuid)) {
      return std::nullopt;
    }
    if (!conversation_uuid) {
      return std::monostate();
    }
    return ChangedConversation{.uuid = *std::move(conversation_uuid)};
  }
  return std::monostate();
}

void AIChatSyncBridge::NotifyRemoteChangesApplied(
    base::flat_set<std::string> affected_conversation_uuids,
    base::flat_set<std::string> deleted_conversation_uuids) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!affected_conversation_uuids.empty()) {
    on_remote_changes_applied_.Run(
        std::move(affected_conversation_uuids).extract(),
        std::move(deleted_conversation_uuids).extract());
  }
}

void AIChatSyncBridge::PutKeptLocalCopies(KeptLocalCopies kept_local_copies) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!database_ || !change_processor()->IsTrackingMetadata()) {
    return;
  }
  // A local change or a newer remote record may have replaced a copy since it
  // was kept. A local change sends itself, and a remote record needn't be sent
  // back, so only a copy that is still the one kept is sent.
  for (const auto& [storage_key, modified_time] : kept_local_copies) {
    if (auto uuid =
            base::RemovePrefix(storage_key, kConversationStorageKeyPrefix)) {
      if (IsSameLocalCopy(database_->GetConversationModifiedTime(*uuid),
                          modified_time)) {
        PutConversationMetadata(std::string(*uuid));
      }
    } else if (auto entry_uuid =
                   base::RemovePrefix(storage_key, kEntryStorageKeyPrefix)) {
      if (!IsSameLocalCopy(database_->GetEntryModifiedTime(*entry_uuid),
                           modified_time)) {
        continue;
      }
      if (auto conversation_uuid =
              database_->GetConversationUuidForEntry(*entry_uuid)) {
        PutEntry(*conversation_uuid, std::string(*entry_uuid));
      }
    }
  }
}

void AIChatSyncBridge::PutConversationMetadata(const std::string& uuid) {
  std::string storage_key = base::StrCat({kConversationStorageKeyPrefix, uuid});
  if (!database_ || ShouldSkipLocalPut(storage_key)) {
    return;
  }
  auto conversation = FindSyncableConversation(*database_, uuid);
  if (!conversation) {
    return;
  }
  auto specifics = ConversationMetadataToSpecifics(
      *conversation, TimeToSend(database_->GetConversationModifiedTime(uuid)));
  auto metadata_change_list = CreateMetadataStoreChangeList();
  change_processor()->Put(storage_key, CreateEntityDataFromSpecifics(specifics),
                          metadata_change_list.get());
}

void AIChatSyncBridge::PutEntry(const std::string& conversation_uuid,
                                const std::string& entry_uuid) {
  std::string storage_key = base::StrCat({kEntryStorageKeyPrefix, entry_uuid});
  if (!database_ || ShouldSkipLocalPut(storage_key)) {
    return;
  }
  auto conversation = FindSyncableConversation(*database_, conversation_uuid);
  if (!conversation) {
    return;
  }
  auto archive = database_->GetConversationData(conversation_uuid);
  if (!archive) {
    return;
  }
  auto it = std::ranges::find(archive->entries, entry_uuid,
                              &mojom::ConversationTurn::uuid);
  if (it == archive->entries.end()) {
    return;
  }
  auto specifics = BuildCommittableEntry(
      conversation_uuid, **it,
      TimeToSend(database_->GetEntryModifiedTime(entry_uuid)),
      conversation->associated_content, ContentTextsFromArchive(*archive),
      GetOmissionMarkers(storage_key));
  if (!specifics) {
    // Too large to commit even after omitting every omittable field, so there
    // is nothing to Put. Leave the entity tracked: untracking one committed
    // earlier would turn a later local delete into a no-op and strand the
    // server's copy. GetDataForCommit() untracks it if a commit asks for it.
    return;
  }
  auto metadata_change_list = CreateMetadataStoreChangeList();
  change_processor()->Put(storage_key,
                          CreateEntityDataFromSpecifics(*specifics),
                          metadata_change_list.get());
}

}  // namespace ai_chat
