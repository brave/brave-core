/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_AI_CHAT_DATABASE_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_AI_CHAT_DATABASE_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "base/sequence_checker.h"
#include "base/thread_annotations.h"
#include "base/time/time.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom-forward.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom-forward.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/sync/model/sync_metadata_store.h"
#include "sql/database.h"
#include "sql/init_status.h"
#include "url/gurl.h"

namespace sql {
class Statement;
}  // namespace sql

namespace syncer {
class MetadataBatch;
class MetadataChangeList;
}  // namespace syncer

namespace ai_chat {

extern const int kLowestSupportedDatabaseVersion;
extern const int kCompatibleDatabaseVersionNumber;
extern const int kCurrentDatabaseVersion;

// Identifies a conversation entry whose associated web content was cleared by
// DeleteAssociatedWebContent(), so callers can propagate the change (e.g.
// re-sync the affected entries).
struct ClearedAssociatedContentEntry {
  std::string conversation_uuid;
  std::string entry_uuid;
};

// Persists AI Chat conversations and associated content. Conversations are
// mainly formed of their conversation entries. Edits to conversation entries
// should be handled with removal and re-adding so that other classes can make
// decisions about how it affects the rest of history.
// All data should be stored encrypted.
class AIChatDatabase : public syncer::SyncMetadataStore {
 public:
  AIChatDatabase(const base::FilePath& db_file_path,
                 scoped_refptr<os_crypt_async::Encryptor> encryptor);
  AIChatDatabase(const AIChatDatabase&) = delete;
  AIChatDatabase& operator=(const AIChatDatabase&) = delete;
  ~AIChatDatabase() override;

  // Gets lightweight metadata for all conversations. No high-memory-consuming
  // data is returned. Sync stubs, which are waiting for their metadata record,
  // are not included.
  virtual std::vector<mojom::ConversationPtr> GetAllConversations();

  // Gets all data needed to rehydrate a conversation
  virtual mojom::ConversationArchivePtr GetConversationData(
      std::string_view conversation_uuid);

  // Gets all conversation entries belonging to the thread with the provided
  // uuid.
  virtual std::vector<mojom::ConversationTurnPtr> GetConversationThreadEntries(
      std::string_view thread_uuid);

  // Returns the uuid of the conversation owning |conversation_entry_uuid|, or
  // nullopt if no such entry exists.
  virtual std::optional<std::string> GetConversationUuidForEntry(
      std::string_view conversation_entry_uuid);

  // Returns the uuid of the conversation owning the associated content
  // |content_uuid|, or nullopt if there is no such content or the read failed.
  virtual std::optional<std::string> GetConversationUuidForAssociatedContent(
      std::string_view content_uuid);

  // Returns the uuids of |conversation_uuid|'s entries that sync as records of
  // their own. Edits are left out, since they sync within the entry they edit,
  // and so are thread entries, which don't sync. Returns nullopt if the read
  // failed.
  virtual std::optional<std::vector<std::string>> GetConversationEntryUuids(
      std::string_view conversation_uuid);

  // Returns the entry |conversation_entry_uuid| with its edit revisions
  // attached, or null if there is no such entry. Reads only that entry, unlike
  // GetConversationData(). Returns nullopt only when reading the rows of the
  // entry and its revisions fails. A failed read of their events or files, or
  // a value that fails to decrypt, isn't reported: it reads as missing or
  // blank.
  virtual std::optional<mojom::ConversationTurnPtr>
  GetConversationEntryWithEdits(std::string_view conversation_entry_uuid);

  // Returns the entry |conversation_entry_uuid| without its edit revisions, as
  // GetConversationEntryWithEdits() does otherwise. It reads the entry's row by
  // its primary key alone, so for an entry known to have no revisions it
  // avoids that method's scan of every entry, since nothing is indexed on
  // editing_entry_uuid.
  virtual std::optional<mojom::ConversationTurnPtr>
  GetConversationEntryWithoutEdits(std::string_view conversation_entry_uuid);

  // Returns the page text of each piece of associated content that belongs to
  // the entry |conversation_entry_uuid| and has one, keyed by the content's
  // uuid, or nullopt if the read failed. A value that fails to decrypt reads
  // as blank. Nothing is indexed on the entry uuid, so this scans the
  // associated_content table.
  virtual std::optional<base::flat_map<std::string, std::string>>
  GetAssociatedContentTexts(std::string_view conversation_entry_uuid);

  // Returns the uuids of every entry that has edit revisions, or nullopt if the
  // read failed. Nothing is indexed on editing_entry_uuid, so callers that
  // would otherwise ask per entry should ask once and test against the result.
  virtual std::optional<base::flat_set<std::string>> GetEditedEntryUuids();

  // What GetConversationModifiedTime() and GetEntryModifiedTime() return: a
  // row's modified time, or that there is no such row.
  class ModifiedTime {
   public:
    // There is no such row. A stub conversation, which only holds synced
    // entries until its metadata record arrives, reads as no row.
    static ModifiedTime NoRow() { return ModifiedTime(std::nullopt); }
    // A row modified at |time|. That's null, meaning the oldest, when no time
    // is recorded, as for rows saved before the modified_time column was
    // added.
    static ModifiedTime ForRow(base::Time time) { return ModifiedTime(time); }

    bool exists() const { return row_time_.has_value(); }
    // The row's time, or null when there is no row.
    base::Time time() const { return row_time_.value_or(base::Time()); }

   private:
    explicit ModifiedTime(std::optional<base::Time> row_time)
        : row_time_(row_time) {}

    // nullopt when there is no row.
    std::optional<base::Time> row_time_;
  };

  // These return when a conversation's title or model, or an entry's content,
  // last changed. Sync sends the time with each record, so a receiver can tell
  // which of two copies is newer. ApplyRemoteConversationMetadata() and
  // ApplyRemoteEntry() store the time the record carries. A local write is
  // stamped after every time this database has stored: the current time, or
  // 1µs after the latest stored time when that's later. So a change made after
  // another device's record arrived counts as newer than that record, even
  // when this device's clock is behind. In exchange, a device whose clock is
  // ahead pushes the other devices' later times ahead by at most its lead.
  // Changes made on two devices before either receives the other's are still
  // ordered by their clocks, as in the Chromium types that compare
  // modification times. Token count updates don't move the time. An edit moves
  // the time of the entry it edits, which is the record sync sends. nullopt is
  // returned when the read fails, so that it can't be taken for a missing row
  // or time.
  virtual std::optional<ModifiedTime> GetConversationModifiedTime(
      std::string_view conversation_uuid);
  virtual std::optional<ModifiedTime> GetEntryModifiedTime(
      std::string_view conversation_entry_uuid);

  // Returns new ID for the provided entry and any provided associated content
  virtual bool AddConversation(mojom::ConversationPtr conversation,
                               std::vector<std::string> contents,
                               mojom::ConversationTurnPtr first_entry);

  // Update any properties of associated content metadata or full-text content
  virtual bool AddOrUpdateAssociatedContent(
      std::string_view conversation_uuid,
      std::vector<mojom::AssociatedContentPtr> associated_content,
      std::vector<std::string> contents);

  // Adds a new conversation entry to the conversation with the provided UUID
  virtual bool AddConversationEntry(
      std::string_view conversation_uuid,
      mojom::ConversationTurnPtr entry,
      std::optional<std::string> editing_id = std::nullopt);

  // Adds a new thread's metadata to the database. A no-op if the thread's
  // uuid already exists.
  virtual bool AddConversationThread(mojom::ThreadPtr thread);

  virtual bool UpdateToolUseEvent(std::string_view entry_uuid,
                                  size_t event_order,
                                  mojom::ToolUseEventPtr tool_use_event);

  // Replaces the uploaded files of the entry with |entry_uuid|, e.g. after
  // screenshots were added to it once it was persisted.
  virtual bool UpdateUploadedFiles(
      std::string_view entry_uuid,
      std::vector<mojom::UploadedFilePtr> uploaded_files);

  // Updates the title of the conversation with the provided UUID
  virtual bool UpdateConversationTitle(std::string_view conversation_uuid,
                                       std::string_view title);

  // Updates the model of the conversation with the provided value
  virtual bool UpdateConversationModelKey(std::string_view conversation_uuid,
                                          std::optional<std::string> model_key);

  // Updates the token information of the conversation with the provided UUID
  virtual bool UpdateConversationTokenInfo(std::string_view conversation_uuid,
                                           uint64_t total_tokens,
                                           uint64_t trimmed_tokens);

  // Updates the token information of the thread with the provided UUID
  virtual bool UpdateThreadTokenInfo(std::string_view thread_uuid,
                                     uint64_t total_tokens,
                                     uint64_t trimmed_tokens);

  // Deletes the conversation with the provided UUID
  virtual bool DeleteConversation(std::string_view conversation_uuid);

  // Deletes the conversation entry with the provided ID and all associated
  // edits and events, along with any threads originating from it and those
  // threads' entries.
  virtual bool DeleteConversationEntry(
      std::string_view conversation_entry_uuid);

  // Returns the distinct workspace://<uuid> URLs referenced by any
  // conversation's associated content, or std::nullopt if they can't all be
  // read, e.g. the database can't be opened or a url can't be decrypted.
  virtual std::optional<base::flat_set<GURL>> GetWorkspaceUrls();

  // Drops all data and tables in the database, and re-creates empty tables
  virtual bool DeleteAllData();

  // DeleteAllData(), returning the GetWorkspaceUrls() the deleted data
  // referenced so their data can be deleted too, or std::nullopt if the
  // deletion failed (in which case the data may still reference them).
  std::optional<base::flat_set<GURL>> DeleteAllDataAndGetWorkspaceUrls();

  // Deletes every conversation and everything it owns, and saves
  // `sync_metadata_changes`, in one transaction. Other sync metadata is kept.
  // AI Chat sync uses this to delete every conversation along with the
  // deletions it will send, which wait in the sync metadata until they're sent.
  bool DeleteAllDataExceptSyncMetadata(
      syncer::MetadataChangeList& sync_metadata_changes);

  // Clears (sets to NULL) the url/title/last_contents of associated content for
  // every conversation that has an entry dated within [begin_time, end_time].
  // Workspace content is not web content and is left untouched. Returns the
  // entries whose content was actually cleared, so callers can propagate the
  // change; returns std::nullopt if the operation failed.
  virtual std::optional<std::vector<ClearedAssociatedContentEntry>>
  DeleteAssociatedWebContent(std::optional<base::Time> begin_time,
                             std::optional<base::Time> end_time);

  // Applies a remote conversation metadata record from sync. Upserts the
  // conversation row only, turning a stub into a listed conversation;
  // existing entries and associated content are left untouched (they sync as
  // independent records).
  // |modified_time| is the time the record carries, not the current time:
  // with the current time, this device's copy would look newer than the
  // server's and be uploaded again for nothing.
  // Precondition: the caller has validated the record. Sync enforces this via
  // AIChatSyncBridge::IsEntityDataValid(), which rejects an empty uuid before
  // an entity reaches the bridge's apply path.
  virtual bool ApplyRemoteConversationMetadata(
      mojom::ConversationPtr conversation,
      base::Time modified_time);

  // Applies a remote conversation entry from sync, replacing any local entry
  // with the same uuid along with its event, uploaded file, associated
  // content and edit rows. Workspace associated content is device-local and
  // is kept. If the parent conversation does not exist yet a stub row is
  // created, hidden from GetAllConversations() until a metadata record fills
  // it in.
  // |modified_time| is the time the record carries, stored for the same reason
  // as in ApplyRemoteConversationMetadata().
  // |associated_content| is the per-entry content metadata and |contents| a
  // parallel vector of texts for each row's last_contents column. Sync may omit
  // data to fit its size budget, so the caller is responsible for fully
  // reconstructing |entry| and |associated_content| before calling this.
  // Precondition: the caller has validated the record. Sync enforces this via
  // AIChatSyncBridge::IsEntityDataValid(), which rejects an empty entry or
  // conversation uuid before an entity reaches the bridge's apply path.
  virtual bool ApplyRemoteEntry(
      std::string_view conversation_uuid,
      mojom::ConversationTurnPtr entry,
      base::Time modified_time,
      std::vector<mojom::AssociatedContentPtr> associated_content,
      std::vector<std::string> contents);

  // Reads all sync metadata (entity metadata + data type state) into the batch.
  bool GetAllSyncMetadata(syncer::MetadataBatch* metadata_batch);

  // Deletes all entity metadata (but not data type state).
  bool ClearAllEntityMetadata();

  // syncer::SyncMetadataStore:
  bool UpdateEntityMetadata(syncer::DataType data_type,
                            const std::string& storage_key,
                            const sync_pb::EntityMetadata& metadata) override;
  bool ClearEntityMetadata(syncer::DataType data_type,
                           const std::string& storage_key) override;
  bool UpdateDataTypeState(
      syncer::DataType data_type,
      const sync_pb::DataTypeState& data_type_state) override;
  bool ClearDataTypeState(syncer::DataType data_type) override;

 private:
  friend class AIChatDatabaseTest;
  friend class AIChatDatabaseMigrationTest;

  sql::Database& GetDB();

  // Initializes the database if it hasn't been initialized yet. If |re_init|
  // is true, it will forget previous intiialization state and attempt to
  // re-initialize the database (e.g. after a table deletion).
  bool LazyInit(bool re_init = false);
  sql::InitStatus InitInternal();

  std::vector<mojom::ConversationTurnPtr> GetConversationEntries(
      sql::Statement& statement);
  std::vector<mojom::ThreadPtr> GetConversationThreads(
      std::string_view conversation_uuid);
  std::vector<mojom::ContentArchivePtr> GetArchiveContentsForConversation(
      std::string_view conversation_uuid);

  bool GetAllEntityMetadata(syncer::MetadataBatch* metadata_batch);
  bool GetDataTypeState(sync_pb::DataTypeState* state);

  std::string DecryptColumnToString(sql::Statement& statement, int index);
  std::optional<std::string> DecryptOptionalColumnToString(
      sql::Statement& statement,
      int index);
  void BindAndEncryptOptionalString(sql::Statement& statement,
                                    int index,
                                    std::optional<std::string_view> value);
  bool BindAndEncryptString(sql::Statement& statement,
                            int index,
                            std::string_view value);

  bool CreateSchema();

  // Inserts |uploaded_files| for the entry with |entry_uuid|, in order. Must be
  // called within a transaction.
  bool AddUploadedFiles(
      std::string_view entry_uuid,
      base::span<const mojom::UploadedFilePtr> uploaded_files);

  // Deletes a conversation entry, everything that belongs to it, and
  // transitively each of its edits. Also deletes each thread which originates
  // from a deleted entry, along with all of its entries. With
  // |keep_workspace_content|, the entry's Workspace associated content rows
  // are left in place, and with |keep_threads|, those threads are, for
  // callers which replace rather than remove an entry. Must be called within
  // a transaction.
  bool DeleteEntryAndOwnedRows(std::string_view conversation_entry_uuid,
                               bool keep_workspace_content,
                               bool keep_threads);

  // Returns the modified time for a local write, and records it as
  // |latest_modified_time_|: the current time, or 1µs after
  // |latest_modified_time_| when that's later. This is a hybrid logical
  // clock. A local change is stamped after every time this device has stored,
  // so it counts as newer than any record received before it, even when this
  // device's clock is behind the sender's. The time must be strictly later:
  // an equal time would count as the same version, so the other device would
  // keep its own copy. It's database-wide rather than per record because an
  // edit deletes the entry, and its time, before adding it back.
  base::Time NextModifiedTime();

  // Sets the time GetEntryModifiedTime() returns. For an edit, that's the time
  // of the entry it edits, since sync sends an edited entry as one record
  // under the original entry's uuid.
  bool SetEntryModifiedTime(std::string_view conversation_entry_uuid,
                            base::Time modified_time);

  // Returns whether |content| and |content_text| differ from the stored row in
  // any field sync sends. A missing row counts as different.
  bool IsAssociatedContentChanged(std::string_view conversation_uuid,
                                  const mojom::AssociatedContent& content,
                                  std::string_view content_text);

  // The directory storing the database.
  const base::FilePath db_file_path_;

  // The underlying SQL database
  sql::Database db_ GUARDED_BY_CONTEXT(sequence_checker_);
  scoped_refptr<os_crypt_async::Encryptor> encryptor_
      GUARDED_BY_CONTEXT(sequence_checker_);
  // The initialization status of the database. It's not set if never attempted.
  std::optional<sql::InitStatus> db_init_status_ = std::nullopt;

  // The latest modified time this database has stored or NextModifiedTime()
  // has handed out. Read from the tables on each init. A write that then
  // stores another time, or fails, may still raise it. That's harmless, as it
  // only has to be at least every stored time.
  base::Time latest_modified_time_ GUARDED_BY_CONTEXT(sequence_checker_);

  // Verifies that all operations happen on the same sequence.
  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_AI_CHAT_DATABASE_H_
