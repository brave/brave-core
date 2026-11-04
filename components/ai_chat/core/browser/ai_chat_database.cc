/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ai_chat/core/browser/ai_chat_database.h"

#include <algorithm>
#include <array>
#include <map>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/sequence_checker.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/threading/thread_restrictions.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/proto_conversion.h"
#include "brave/components/ai_chat/core/proto/store.pb.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/sync/model/metadata_batch.h"
#include "components/sync/model/metadata_change_list.h"
#include "components/sync/model/model_error.h"
#include "components/sync/model/sync_metadata_store_change_list.h"
#include "components/sync/protocol/data_type_state.pb.h"
#include "components/sync/protocol/entity_metadata.pb.h"
#include "sql/init_status.h"
#include "sql/meta_table.h"
#include "sql/statement.h"
#include "sql/statement_id.h"
#include "sql/transaction.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

namespace ai_chat {

namespace {

// Workspace content is not web content, so it is never cleared along with
// browsing history.
constexpr int kWorkspaceContentType =
    std::to_underlying(mojom::ContentType::Workspace);

constexpr char kSearchQueriesSeparator[] = "|||";

// Tables whose rows are keyed by - and only reachable through - the uuid of a
// single conversation_entry row.
constexpr auto kEntryEventTables = std::to_array<const char*>({
    "conversation_entry_event_completion",
    "conversation_entry_event_search_queries",
    "conversation_entry_event_web_sources",
    "conversation_entry_event_inline_search",
    "conversation_entry_event_tool_use",
    "conversation_entry_uploaded_files",
});

constexpr char kConversationEntriesQueryTemplate[] =
    "SELECT uuid, thread_uuid, date, entry_text, prompt, character_type, "
    "editing_entry_uuid, action_type, selected_text, model_key, "
    // Note: Column name kept as 'smart_mode_data' for backward compatibility
    // (feature is now called 'skills').
    "smart_mode_data, is_near_verified"
    " FROM conversation_entry"
    " WHERE %s"
    " ORDER BY date ASC";

std::optional<std::string> GetOptionalString(sql::Statement& statement,
                                             int index) {
  if (statement.GetColumnType(index) == sql::ColumnType::kNull) {
    return std::nullopt;
  }
  return std::make_optional(statement.ColumnString(index));
}

void BindOptionalString(sql::Statement& statement,
                        int index,
                        const std::optional<std::string>& value) {
  if (value.has_value() && !value.value().empty()) {
    statement.BindString(index, value.value());
  } else {
    statement.BindNull(index);
  }
}

// Binds a modified_time column, keeping NULL as the only stored form of an
// unknown time.
void BindModifiedTime(sql::Statement& statement, int index, base::Time time) {
  if (time.is_null()) {
    statement.BindNull(index);
  } else {
    statement.BindTime(index, time);
  }
}

// Reads the result of a query for one row's modified_time. Returns nullopt
// when the query fails.
std::optional<AIChatDatabase::ModifiedTime> ReadModifiedTime(
    sql::Statement& statement) {
  if (statement.Step()) {
    // A NULL column reads as 0, which is the null time.
    return AIChatDatabase::ModifiedTime::ForRow(statement.ColumnTime(0));
  }
  if (!statement.Succeeded()) {
    return std::nullopt;
  }
  return AIChatDatabase::ModifiedTime::NoRow();
}

// Returns the latest modified_time of any conversation or entry row, the null
// time when none has one, or nullopt when the read fails. The aggregate MAX()
// skips NULLs.
std::optional<base::Time> ReadLatestModifiedTime(sql::Database& db) {
  static constexpr char kQuery[] =
      "SELECT MAX(modified_time) FROM ("
      " SELECT modified_time FROM conversation"
      " UNION ALL SELECT modified_time FROM conversation_entry)";
  sql::Statement statement(db.GetUniqueStatement(kQuery));
  CHECK(statement.is_valid());
  if (!statement.Step()) {
    return std::nullopt;
  }
  // With no time stored, MAX() is NULL, which reads as 0, the null time.
  return statement.ColumnTime(0);
}

bool MigrateFrom1To2(sql::Database* db) {
  // Add a new column to the associated_content table to store the content type.
  static constexpr char kAddPromptColumnQuery[] =
      "ALTER TABLE conversation_entry ADD COLUMN prompt BLOB";
  sql::Statement statement(db->GetUniqueStatement(kAddPromptColumnQuery));

  return statement.is_valid() && statement.Run();
}

bool MigrateFrom2To3(sql::Database* db) {
  static constexpr char kAddTotalTokenColumnQuery[] =
      "ALTER TABLE conversation ADD COLUMN total_tokens INTEGER DEFAULT 0";
  static constexpr char kAddTrimmedTokenColumnQuery[] =
      "ALTER TABLE conversation ADD COLUMN trimmed_tokens INTEGER DEFAULT 0";
  sql::Statement total_tokens_statement(
      db->GetUniqueStatement(kAddTotalTokenColumnQuery));
  sql::Statement trimmed_tokens_statement(
      db->GetUniqueStatement(kAddTrimmedTokenColumnQuery));
  return total_tokens_statement.is_valid() &&
         trimmed_tokens_statement.is_valid() && total_tokens_statement.Run() &&
         trimmed_tokens_statement.Run();
}

bool MigrateFrom3to4(sql::Database* db) {
  // Check if column exists first
  static constexpr char kCheckColumnQuery[] =
      "PRAGMA table_info(conversation_entry_uploaded_files)";
  sql::Statement check_statement(db->GetUniqueStatement(kCheckColumnQuery));

  while (check_statement.Step()) {
    if (check_statement.ColumnString(1) == "type") {
      // Column already exists, no need to migrate
      return true;
    }
  }

  static constexpr char kAddTypeColumnQuery[] =
      "ALTER TABLE conversation_entry_uploaded_files ADD COLUMN type INTEGER "
      "DEFAULT 0";
  sql::Statement statement(db->GetUniqueStatement(kAddTypeColumnQuery));

  return statement.is_valid() && statement.Run();
}

bool MigrateFrom4to5(sql::Database* db) {
  static constexpr char kAddModelKeyColumnQuery[] =
      "ALTER TABLE conversation_entry ADD COLUMN model_key TEXT DEFAULT NULL";
  sql::Statement statement(db->GetUniqueStatement(kAddModelKeyColumnQuery));

  return statement.is_valid() && statement.Run();
}

bool MigrateFrom5to6(sql::Database* db) {
  static constexpr char kRemoveIsContentRefinedColumnQuery[] =
      "ALTER TABLE associated_content DROP COLUMN is_content_refined";
  sql::Statement statement(
      db->GetUniqueStatement(kRemoveIsContentRefinedColumnQuery));

  return statement.is_valid() && statement.Run();
}

bool MigrateFrom6to7(sql::Database* db) {
  // Step 1: Add the column with a default value of the empty string.
  // We use the empty string as a default value because SQLite doesn't support
  // easily altering columns.
  sql::Statement add_column_statement(db->GetUniqueStatement(
      "ALTER TABLE associated_content ADD COLUMN conversation_entry_uuid TEXT "
      "NOT NULL DEFAULT ''"));
  if (!add_column_statement.is_valid() || !add_column_statement.Run()) {
    DVLOG(1) << "Bailed! " << add_column_statement.is_valid();
    return false;
  }

  // Step 2: Set the conversation_entry_uuid to the first message in the
  // conversation for all associated content.
  sql::Statement update_statement(
      db->GetUniqueStatement("UPDATE associated_content SET "
                             "conversation_entry_uuid = "
                             "  (SELECT uuid "
                             "FROM conversation_entry "
                             "WHERE conversation_entry.conversation_uuid = "
                             "  associated_content.conversation_uuid "
                             "ORDER BY conversation_entry.date ASC LIMIT 1) "
                             "WHERE conversation_entry_uuid=''"));

  return update_statement.is_valid() && update_statement.Run();
}

bool MigrateFrom7to8(sql::Database* db) {
  // Note: Column name kept as 'smart_mode_data' for backward compatibility
  // (feature is now called 'skills').
  static constexpr char kAddSkillColumnQuery[] =
      "ALTER TABLE conversation_entry ADD COLUMN smart_mode_data BLOB";
  sql::Statement statement(db->GetUniqueStatement(kAddSkillColumnQuery));
  return statement.is_valid() && statement.Run();
}

bool MigrateFrom8to9(sql::Database* db) {
  static constexpr char kAddIsNearVerifiedColumnQuery[] =
      "ALTER TABLE conversation_entry ADD COLUMN is_near_verified INTEGER";
  sql::Statement statement(
      db->GetUniqueStatement(kAddIsNearVerifiedColumnQuery));
  return statement.is_valid() && statement.Run();
}

bool MigrateFrom9to10(sql::Database* db) {
  // Check if column already exists — CreateSchema() may have already created
  // the table with this column for databases older than v4 (which didn't have
  // the conversation_entry_uploaded_files table at all).
  if (db->DoesColumnExist("conversation_entry_uploaded_files",
                          "extracted_text")) {
    return true;
  }
  static constexpr char kAddExtractedTextColumnQuery[] =
      "ALTER TABLE conversation_entry_uploaded_files"
      " ADD COLUMN extracted_text BLOB DEFAULT NULL";
  sql::Statement statement(
      db->GetUniqueStatement(kAddExtractedTextColumnQuery));
  return statement.is_valid() && statement.Run();
}

bool MigrateFrom10to11(sql::Database* db) {
  static constexpr char kAddThreadUuidColumnQuery[] =
      "ALTER TABLE conversation_entry ADD COLUMN thread_uuid TEXT DEFAULT "
      "NULL";
  sql::Statement statement(db->GetUniqueStatement(kAddThreadUuidColumnQuery));
  return statement.is_valid() && statement.Run();
}

// Removes child rows that earlier versions left behind: the delete paths did
// not recurse into an entry's edits, which are conversation_entry rows owning
// their own child rows, and did not cover every event table.
bool MigrateFrom11to12(sql::Database* db) {
  for (const char* table : kEntryEventTables) {
    sql::Statement statement(db->GetUniqueStatement(
        absl::StrFormat("DELETE FROM %s WHERE conversation_entry_uuid NOT IN"
                        " (SELECT uuid FROM conversation_entry)",
                        table)));
    if (!statement.is_valid() || !statement.Run()) {
      return false;
    }
  }
  return true;
}

bool MigrateFrom12to13(sql::Database* db) {
  static constexpr char kAddIsSyncStubColumnQuery[] =
      "ALTER TABLE conversation ADD COLUMN is_sync_stub INTEGER NOT NULL "
      "DEFAULT 0";
  sql::Statement statement(db->GetUniqueStatement(kAddIsSyncStubColumnQuery));
  return statement.is_valid() && statement.Run();
}

// Existing rows keep a NULL modified_time, which reads as unknown: sync treats
// those as older than any copy that has a time.
bool MigrateFrom13to14(sql::Database* db) {
  for (const char* table : {"conversation", "conversation_entry"}) {
    sql::Statement statement(db->GetUniqueStatement(absl::StrFormat(
        "ALTER TABLE %s ADD COLUMN modified_time INTEGER", table)));
    if (!statement.is_valid() || !statement.Run()) {
      return false;
    }
  }
  return true;
}

// Key in sql::MetaTable for the serialized DataTypeState.
const char kAIChatDataTypeStateKey[] = "ai_chat_data_type_state";

}  // namespace

// These database versions should roll together unless we develop migrations.
// Lowest version we support migrations from - existing database will be deleted
// if lower.
constexpr int kLowestSupportedDatabaseVersion = 1;

// The oldest version of the schema such that a legacy Brave client using that
// version can still read/write the current database.
constexpr int kCompatibleDatabaseVersionNumber = 7;

// Current version of the database. Increase if breaking changes are made.
constexpr int kCurrentDatabaseVersion = 14;

AIChatDatabase::AIChatDatabase(
    const base::FilePath& db_file_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor)
    : db_file_path_(db_file_path),
      db_(sql::DatabaseOptions().set_page_size(4096).set_cache_size(1000),
          sql::Database::Tag("AIChatDatabase")),
      encryptor_(std::move(encryptor)) {
  // Constructor is the only thing in this class which is not on the same
  // sequence, because it is called on the original thread.
  DETACH_FROM_SEQUENCE(sequence_checker_);
}

AIChatDatabase::~AIChatDatabase() = default;

bool AIChatDatabase::LazyInit(bool re_init) {
  if (!db_init_status_.has_value() || re_init) {
    db_init_status_ = InitInternal();
  }

  return *db_init_status_ == sql::InitStatus::INIT_OK;
}

sql::InitStatus AIChatDatabase::InitInternal() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  base::AssertLongCPUWorkAllowed();
  if (!GetDB().is_open() && !GetDB().Open(db_file_path_)) {
    DVLOG(0) << "Failed to open database at " << db_file_path_.value();
    return sql::InitStatus::INIT_FAILURE;
  }

  if (sql::MetaTable::RazeIfIncompatible(
          &GetDB(), kLowestSupportedDatabaseVersion, kCurrentDatabaseVersion) ==
      sql::RazeIfIncompatibleResult::kFailed) {
    DVLOG(0) << "Failed to raze incompatible database";
    return sql::InitStatus::INIT_FAILURE;
  }

  sql::Transaction transaction(&GetDB());
  if (!transaction.Begin()) {
    DVLOG(0) << "Failed to begin transaction: " << GetDB().GetErrorMessage();
    return sql::InitStatus::INIT_FAILURE;
  }

  sql::MetaTable meta_table;
  if (!meta_table.Init(&GetDB(), kCurrentDatabaseVersion,
                       kCompatibleDatabaseVersionNumber)) {
    DVLOG(0) << "Failed to init meta table";
    return sql::InitStatus::INIT_FAILURE;
  }

  if (meta_table.GetCompatibleVersionNumber() > kCurrentDatabaseVersion) {
    DVLOG(0) << "AIChat database version is too new.";
    return sql::InitStatus::INIT_TOO_NEW;
  }

  if (!CreateSchema()) {
    DVLOG(0) << "Failure to create tables";
    return sql::InitStatus::INIT_FAILURE;
  }

  if (meta_table.GetVersionNumber() < kCurrentDatabaseVersion) {
    bool migration_success = true;
    int current_version = meta_table.GetVersionNumber();
    if (current_version == 1) {
      migration_success = MigrateFrom1To2(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(2);
      }
      current_version = 2;
    }
    if (migration_success && current_version == 2) {
      migration_success = MigrateFrom2To3(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(3);
      }
      current_version = 3;
    }
    if (migration_success && current_version == 3) {
      migration_success = MigrateFrom3to4(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(4);
      }
      current_version = 4;
    }
    if (migration_success && current_version == 4) {
      migration_success = MigrateFrom4to5(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(5);
      }
      current_version = 5;
    }
    if (migration_success && current_version == 5) {
      migration_success = MigrateFrom5to6(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(6);
      }
      current_version = 6;
    }
    if (migration_success && current_version == 6) {
      migration_success = MigrateFrom6to7(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(7);
      }
      current_version = 7;
    }
    if (migration_success && current_version == 7) {
      migration_success = MigrateFrom7to8(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(8);
      }
      current_version = 8;
    }
    if (migration_success && current_version == 8) {
      migration_success = MigrateFrom8to9(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(9);
      }
      current_version = 9;
    }
    if (migration_success && current_version == 9) {
      migration_success = MigrateFrom9to10(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(10);
      }
      current_version = 10;
    }
    if (migration_success && current_version == 10) {
      migration_success = MigrateFrom10to11(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(11);
      }
      current_version = 11;
    }
    if (migration_success && current_version == 11) {
      migration_success = MigrateFrom11to12(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(12);
      }
      current_version = 12;
    }
    if (migration_success && current_version == 12) {
      migration_success = MigrateFrom12to13(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(13);
      }
      current_version = 13;
    }
    if (migration_success && current_version == 13) {
      migration_success = MigrateFrom13to14(&GetDB());
      if (migration_success) {
        migration_success = meta_table.SetCompatibleVersionNumber(
                                kCompatibleDatabaseVersionNumber) &&
                            meta_table.SetVersionNumber(14);
      }
      current_version = 14;
    }
    // Migration unsuccessful, raze the database and re-init
    if (!migration_success) {
      transaction.Rollback();

      if (db_.Raze()) {
        return InitInternal();
      }
      DVLOG(0) << "Init failure after unsuccessful migration and raze";
      return sql::InitStatus::INIT_FAILURE;
    }
  }

  if (!transaction.Commit()) {
    return sql::InitStatus::INIT_FAILURE;
  }

  // Read on every init, including after a raze. If the read fails, local
  // changes are stamped by the clock alone, so one made after a record from a
  // device whose clock is ahead can lose to that record. That's no reason to
  // fail to open the database.
  std::optional<base::Time> latest_modified_time =
      ReadLatestModifiedTime(GetDB());
  if (!latest_modified_time) {
    DVLOG(0) << "Failed to read the latest modified time: "
             << GetDB().GetErrorMessage();
  }
  latest_modified_time_ = latest_modified_time.value_or(base::Time());

  return sql::InitStatus::INIT_OK;
}

std::vector<mojom::ConversationPtr> AIChatDatabase::GetAllConversations() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return {};
  }

  // All conversation metadata, associated content and most
  // and most recent entry date. 1 row for each associated content.
  static constexpr char kQuery[] =
      "SELECT conversation.uuid, conversation.title, conversation.model_key,"
      "  conversation.total_tokens, conversation.trimmed_tokens,"
      "  last_activity_date.date,"
      "  associated_content.uuid, associated_content.title,"
      "  associated_content.url, associated_content.content_type,"
      "  associated_content.content_used_percentage,"
      "  associated_content.conversation_entry_uuid"
      " FROM conversation"
      " LEFT JOIN associated_content"
      " ON conversation.uuid = associated_content.conversation_uuid"
      " LEFT JOIN ("
      "  SELECT conversation_entry.date AS date, "
      "  conversation_entry.conversation_uuid AS conversation_uuid "
      "  FROM conversation_entry"
      "  GROUP BY conversation_entry.conversation_uuid"
      "  ORDER BY conversation_entry.date desc) "
      " AS last_activity_date"
      " ON last_activity_date.conversation_uuid = conversation.uuid"
      " WHERE NOT conversation.is_sync_stub"
      " ORDER BY conversation.uuid ASC";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());

  std::vector<mojom::ConversationPtr> conversation_list;
  // This/last row's conversation
  mojom::ConversationPtr conversation;

  while (statement.Step()) {
    DVLOG(1) << __func__ << " got a result";
    std::string uuid = statement.ColumnString(0);
    if (conversation && conversation->uuid != uuid) {
      conversation_list.emplace_back(std::move(conversation));
      conversation = nullptr;
    }

    if (!conversation) {
      conversation = mojom::Conversation::New();
    }

    auto index = 1;

    conversation->uuid = uuid;
    conversation->title =
        DecryptOptionalColumnToString(statement, index++).value_or("");
    conversation->model_key = GetOptionalString(statement, index++);
    conversation->total_tokens = statement.ColumnInt(index++);
    conversation->trimmed_tokens = statement.ColumnInt(index++);
    conversation->updated_time = statement.ColumnTime(index++);
    conversation->has_content = true;

    if (statement.GetColumnType(index) != sql::ColumnType::kNull) {
      DVLOG(1) << __func__ << " got associated content";
      auto associated_content = mojom::AssociatedContent::New();
      associated_content->uuid = statement.ColumnString(index++);
      associated_content->title =
          DecryptOptionalColumnToString(statement, index++).value_or("");
      auto url_raw = DecryptOptionalColumnToString(statement, index++);
      if (url_raw.has_value()) {
        associated_content->url = GURL(url_raw.value());
      }
      associated_content->content_type =
          static_cast<mojom::ContentType>(statement.ColumnInt(index++));
      associated_content->content_used_percentage =
          statement.ColumnInt(index++);
      associated_content->conversation_turn_uuid =
          statement.ColumnString(index++);

      conversation->associated_content.push_back(std::move(associated_content));
    }
  }

  // Final row's conversation
  if (conversation) {
    conversation_list.emplace_back(std::move(conversation));
  }

  return conversation_list;
}

mojom::ConversationArchivePtr AIChatDatabase::GetConversationData(
    std::string_view conversation_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return nullptr;
  }

  sql::Statement statement(GetDB().GetCachedStatement(
      SQL_FROM_HERE,
      absl::StrFormat(kConversationEntriesQueryTemplate,
                      "conversation_uuid=? AND thread_uuid IS NULL")));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_uuid);

  auto entries = GetConversationEntries(statement);

  // Attach thread UUIDs to their originating conversation entries.
  auto threads = GetConversationThreads(conversation_uuid);
  for (auto& thread : threads) {
    auto entry_it =
        std::ranges::find(entries, thread->origin_conversation_entry_uuid,
                          &mojom::ConversationTurn::uuid);
    if (entry_it == entries.end()) {
      continue;
    }
    (*entry_it)->child_thread_uuids.emplace_back(thread->uuid);
  }

  return mojom::ConversationArchive::New(
      std::move(entries), std::move(threads),
      GetArchiveContentsForConversation(conversation_uuid));
}

std::optional<std::string> AIChatDatabase::GetConversationUuidForEntry(
    std::string_view conversation_entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  static constexpr char kQuery[] =
      "SELECT conversation_uuid FROM conversation_entry WHERE uuid=?";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_entry_uuid);
  if (!statement.Step()) {
    return std::nullopt;
  }
  return statement.ColumnString(0);
}

std::optional<std::string>
AIChatDatabase::GetConversationUuidForAssociatedContent(
    std::string_view content_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  static constexpr char kQuery[] =
      "SELECT conversation_uuid FROM associated_content WHERE uuid=?";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, content_uuid);
  if (!statement.Step()) {
    return std::nullopt;
  }
  return statement.ColumnString(0);
}

std::optional<std::vector<std::string>>
AIChatDatabase::GetConversationEntryUuids(std::string_view conversation_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  static constexpr char kQuery[] =
      "SELECT uuid FROM conversation_entry WHERE conversation_uuid=? AND "
      "editing_entry_uuid IS NULL AND thread_uuid IS NULL";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_uuid);
  std::vector<std::string> entry_uuids;
  while (statement.Step()) {
    entry_uuids.push_back(statement.ColumnString(0));
  }
  if (!statement.Succeeded()) {
    return std::nullopt;
  }
  return entry_uuids;
}

std::optional<mojom::ConversationTurnPtr>
AIChatDatabase::GetConversationEntryWithEdits(
    std::string_view conversation_entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  // Of these rows, only the entry itself can have no editing_entry_uuid, so
  // GetConversationEntries() returns at most that one, with the others
  // attached as its edits.
  sql::Statement statement(GetDB().GetCachedStatement(
      SQL_FROM_HERE, absl::StrFormat(kConversationEntriesQueryTemplate,
                                     "uuid=? OR editing_entry_uuid=?")));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_entry_uuid);
  statement.BindString(1, conversation_entry_uuid);

  auto entries = GetConversationEntries(statement);
  if (!statement.Succeeded()) {
    return std::nullopt;
  }
  if (entries.empty()) {
    return mojom::ConversationTurnPtr();
  }
  return std::move(entries.front());
}

std::optional<mojom::ConversationTurnPtr>
AIChatDatabase::GetConversationEntryWithoutEdits(
    std::string_view conversation_entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  // An edit row has an editing_entry_uuid, so GetConversationEntries() returns
  // nothing for one, as GetConversationEntryWithEdits() does.
  sql::Statement statement(GetDB().GetCachedStatement(
      SQL_FROM_HERE,
      absl::StrFormat(kConversationEntriesQueryTemplate, "uuid=?")));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_entry_uuid);

  auto entries = GetConversationEntries(statement);
  if (!statement.Succeeded()) {
    return std::nullopt;
  }
  if (entries.empty()) {
    return mojom::ConversationTurnPtr();
  }
  return std::move(entries.front());
}

std::optional<base::flat_map<std::string, std::string>>
AIChatDatabase::GetAssociatedContentTexts(
    std::string_view conversation_entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  static constexpr char kQuery[] =
      "SELECT uuid, last_contents FROM associated_content"
      " WHERE conversation_entry_uuid=? AND last_contents IS NOT NULL";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_entry_uuid);

  std::vector<std::pair<std::string, std::string>> texts;
  while (statement.Step()) {
    texts.emplace_back(statement.ColumnString(0),
                       DecryptColumnToString(statement, 1));
  }
  if (!statement.Succeeded()) {
    return std::nullopt;
  }
  return base::flat_map<std::string, std::string>(std::move(texts));
}

std::optional<base::flat_set<std::string>>
AIChatDatabase::GetEditedEntryUuids() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  static constexpr char kQuery[] =
      "SELECT DISTINCT editing_entry_uuid FROM conversation_entry"
      " WHERE editing_entry_uuid IS NOT NULL";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());

  std::vector<std::string> uuids;
  while (statement.Step()) {
    uuids.push_back(statement.ColumnString(0));
  }
  if (!statement.Succeeded()) {
    return std::nullopt;
  }
  return base::flat_set<std::string>(std::move(uuids));
}

std::optional<AIChatDatabase::ModifiedTime>
AIChatDatabase::GetConversationModifiedTime(
    std::string_view conversation_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  static constexpr char kQuery[] =
      "SELECT modified_time FROM conversation"
      " WHERE uuid=? AND NOT is_sync_stub";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_uuid);
  return ReadModifiedTime(statement);
}

std::optional<AIChatDatabase::ModifiedTime>
AIChatDatabase::GetEntryModifiedTime(std::string_view conversation_entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  static constexpr char kQuery[] =
      "SELECT modified_time FROM conversation_entry WHERE uuid=?";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_entry_uuid);
  return ReadModifiedTime(statement);
}

std::vector<mojom::ConversationTurnPtr>
AIChatDatabase::GetConversationThreadEntries(std::string_view thread_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return {};
  }

  sql::Statement statement(GetDB().GetCachedStatement(
      SQL_FROM_HERE,
      absl::StrFormat(kConversationEntriesQueryTemplate, "thread_uuid=?")));
  CHECK(statement.is_valid());
  statement.BindString(0, thread_uuid);

  return GetConversationEntries(statement);
}

std::vector<mojom::ConversationTurnPtr> AIChatDatabase::GetConversationEntries(
    sql::Statement& statement) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  std::vector<mojom::ConversationTurnPtr> history;
  // Map of editing entry id to the edit entry
  std::map<std::string, std::vector<mojom::ConversationTurnPtr>> edits;

  while (statement.Step()) {
    // basic metadata
    std::string entry_uuid = statement.ColumnString(0);
    DVLOG(4) << "Found entry row with id " << entry_uuid;
    int index = 1;
    auto thread_uuid = GetOptionalString(statement, index++);
    auto date = statement.ColumnTime(index++);
    auto text = DecryptOptionalColumnToString(statement, index++).value_or("");
    auto prompt = DecryptOptionalColumnToString(statement, index++);
    auto character_type =
        static_cast<mojom::CharacterType>(statement.ColumnInt(index++));
    auto editing_entry_id = GetOptionalString(statement, index++);
    auto action_type =
        static_cast<mojom::ActionType>(statement.ColumnInt(index++));
    auto selected_text = DecryptOptionalColumnToString(statement, index++);
    auto model_key = GetOptionalString(statement, index++);

    // Deserialize skill data
    mojom::SkillEntryPtr skill = nullptr;
    auto skill_data = DecryptOptionalColumnToString(statement, index++);
    if (skill_data.has_value() && !skill_data.value().empty()) {
      store::SkillEntryProto proto_skill;
      if (proto_skill.ParseFromString(skill_data.value())) {
        skill = DeserializeSkillEntry(proto_skill);
      }
    }

    // Retrieve is_near_verified
    mojom::NEARVerificationStatusPtr near_verification_status;
    if (statement.GetColumnType(index) != sql::ColumnType::kNull) {
      near_verification_status =
          mojom::NEARVerificationStatus::New(statement.ColumnBool(index));
    }
    index++;

    auto entry = mojom::ConversationTurn::New(
        entry_uuid, thread_uuid, character_type, action_type, text, prompt,
        selected_text, std::nullopt, date, std::nullopt, std::nullopt,
        std::move(skill), false, model_key, std::move(near_verification_status),
        std::vector<std::string>{} /* child_thread_uuids */);

    // events
    struct Event {
      int event_order;
      mojom::ConversationEntryEventPtr event;
    };
    std::vector<Event> events;

    // Completion events
    {
      sql::Statement event_statement(
          GetDB().GetCachedStatement(SQL_FROM_HERE,
                                     "SELECT event_order, text"
                                     " FROM conversation_entry_event_completion"
                                     " WHERE conversation_entry_uuid=?"
                                     " ORDER BY event_order ASC"));
      event_statement.BindString(0, entry_uuid);

      while (event_statement.Step()) {
        int event_order = event_statement.ColumnInt(0);
        std::string completion = DecryptColumnToString(event_statement, 1);
        events.emplace_back(Event{
            event_order, mojom::ConversationEntryEvent::NewCompletionEvent(
                             mojom::CompletionEvent::New(completion))});
      }
    }

    // Search Query events
    {
      sql::Statement event_statement(GetDB().GetUniqueStatement(
          "SELECT event_order, queries"
          " FROM conversation_entry_event_search_queries"
          " WHERE conversation_entry_uuid=?"
          " ORDER BY event_order ASC"));
      event_statement.BindString(0, entry_uuid);

      while (event_statement.Step()) {
        int event_order = event_statement.ColumnInt(0);
        auto queries_data = DecryptColumnToString(event_statement, 1);
        std::vector<std::string> queries =
            base::SplitString(queries_data, kSearchQueriesSeparator,
                              base::WhitespaceHandling::TRIM_WHITESPACE,
                              base::SplitResult::SPLIT_WANT_NONEMPTY);
        events.emplace_back(Event{
            event_order, mojom::ConversationEntryEvent::NewSearchQueriesEvent(
                             mojom::SearchQueriesEvent::New(queries))});
      }
    }

    // Web Source events
    {
      sql::Statement event_statement(GetDB().GetUniqueStatement(
          "SELECT event_order, sources_serialized"
          " FROM conversation_entry_event_web_sources"
          " WHERE conversation_entry_uuid=?"
          " ORDER BY event_order ASC"));
      event_statement.BindString(0, entry_uuid);

      while (event_statement.Step()) {
        int event_order = event_statement.ColumnInt(0);
        auto data = DecryptColumnToString(event_statement, 1);
        store::WebSourcesEventProto proto_event;
        if (proto_event.ParseFromString(data)) {
          mojom::WebSourcesEventPtr mojom_event =
              DeserializeWebSourcesEvent(proto_event);
          if (mojom_event->sources.empty()) {
            DVLOG(0) << "Empty WebSourcesEvent found in database for entry "
                     << entry_uuid;
            continue;
          }
          events.emplace_back(
              Event{event_order, mojom::ConversationEntryEvent::NewSourcesEvent(
                                     std::move(mojom_event))});
        }
      }
    }

    // Inline search events
    {
      sql::Statement event_statement(GetDB().GetUniqueStatement(
          "SELECT event_order, search_serialized"
          " FROM conversation_entry_event_inline_search"
          " WHERE conversation_entry_uuid=?"
          " ORDER BY event_order ASC"));
      event_statement.BindString(0, entry_uuid);

      while (event_statement.Step()) {
        int event_order = event_statement.ColumnInt(0);
        auto data = DecryptColumnToString(event_statement, 1);
        store::InlineSearchEventProto proto_event;
        if (proto_event.ParseFromString(data)) {
          mojom::InlineSearchEventPtr mojom_event =
              DeserializeInlineSearchEvent(proto_event);
          if (mojom_event->query.empty()) {
            DVLOG(0) << "Empty InlineSearchEvent found in database for entry "
                     << entry_uuid;
            continue;
          }
          events.emplace_back(Event{
              event_order, mojom::ConversationEntryEvent::NewInlineSearchEvent(
                               std::move(mojom_event))});
        }
      }
    }

    // Tool use events
    {
      sql::Statement event_statement(
          GetDB().GetCachedStatement(SQL_FROM_HERE,
                                     "SELECT event_order, tool_use_serialized"
                                     " FROM conversation_entry_event_tool_use"
                                     " WHERE conversation_entry_uuid=?"
                                     " ORDER BY event_order ASC"));
      event_statement.BindString(0, entry_uuid);

      while (event_statement.Step()) {
        int event_order = event_statement.ColumnInt(0);
        auto data = DecryptColumnToString(event_statement, 1);
        store::ToolUseEventProto proto_event;
        if (proto_event.ParseFromString(data)) {
          mojom::ToolUseEventPtr mojom_event =
              DeserializeToolUseEvent(proto_event);
          if (!mojom_event) {
            DLOG(ERROR) << "Invalid ToolUseEvent found in database for entry "
                        << entry_uuid;
            continue;
          }
          events.emplace_back(
              Event{event_order, mojom::ConversationEntryEvent::NewToolUseEvent(
                                     std::move(mojom_event))});
        }
      }
    }

    // insert events in order
    if (!events.empty()) {
      std::ranges::sort(events, [](const Event& a, const Event& b) {
        return a.event_order < b.event_order;
      });
      entry->events = std::vector<mojom::ConversationEntryEventPtr>{};
      for (auto& event : events) {
        entry->events->emplace_back(std::move(event.event));
      }
    }

    // Uploaded files
    sql::Statement uploaded_file_statement(GetDB().GetUniqueStatement(
        "SELECT filename, filesize, data, type, extracted_text"
        " FROM conversation_entry_uploaded_files"
        " WHERE conversation_entry_uuid=?"
        " ORDER BY file_order ASC"));
    uploaded_file_statement.BindString(0, entry_uuid);

    while (uploaded_file_statement.Step()) {
      auto filename = DecryptColumnToString(uploaded_file_statement, 0);
      int64_t filesize = uploaded_file_statement.ColumnInt64(1);
      auto decrypted_bytes_str =
          DecryptColumnToString(uploaded_file_statement, 2);
      base::span<const uint8_t> raw_bytes =
          base::as_byte_span(decrypted_bytes_str);
      std::vector<uint8_t> data(raw_bytes.begin(), raw_bytes.end());
      auto type = static_cast<mojom::UploadedFileType>(
          uploaded_file_statement.ColumnInt(3));
      auto extracted_text =
          DecryptOptionalColumnToString(uploaded_file_statement, 4);
      if (!entry->uploaded_files) {
        entry->uploaded_files = std::vector<mojom::UploadedFilePtr>{};
      }
      entry->uploaded_files->emplace_back(mojom::UploadedFile::New(
          std::move(filename), filesize, std::move(data), type,
          std::move(extracted_text)));
    }

    // root entry or edited entry
    if (editing_entry_id.has_value()) {
      DVLOG(4) << "Collected edit entry for " << editing_entry_id.value()
               << " with id " << entry_uuid;
      edits[editing_entry_id.value()].emplace_back(std::move(entry));
    } else {
      DVLOG(4) << "Collected entry for " << entry_uuid;
      history.emplace_back(std::move(entry));
    }
  }

  // Reconstruct edits
  for (auto& entry : history) {
    CHECK(entry->uuid.has_value());
    auto id = entry->uuid.value();
    if (edits.count(id)) {
      entry->edits = std::vector<mojom::ConversationTurnPtr>{};
      for (auto& edit : edits[id]) {
        entry->edits->emplace_back(std::move(edit));
      }
    }
  }

  return history;
}

std::vector<mojom::ThreadPtr> AIChatDatabase::GetConversationThreads(
    std::string_view conversation_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  // Join the thread table against per-thread entry stats (count), inferred
  // from conversation entries tagged with the thread's uuid.
  static constexpr char kQuery[] =
      "SELECT thread.uuid,"
      " thread.conversation_uuid,"
      " thread.origin_conversation_entry_uuid,"
      " thread.total_tokens,"
      " thread.trimmed_tokens,"
      " COALESCE(entry_stats.entry_count, 0)"
      " FROM thread"
      " LEFT JOIN ("
      "  SELECT thread_uuid,"
      "   COUNT(*) AS entry_count"
      "  FROM conversation_entry"
      "  WHERE conversation_uuid=? AND thread_uuid IS NOT NULL"
      "  GROUP BY thread_uuid) AS entry_stats"
      " ON entry_stats.thread_uuid = thread.uuid"
      " WHERE thread.conversation_uuid=?";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_uuid);
  statement.BindString(1, conversation_uuid);

  std::vector<mojom::ThreadPtr> threads;
  while (statement.Step()) {
    int index = 0;
    auto thread = mojom::Thread::New();
    thread->uuid = statement.ColumnString(index++);
    thread->conversation_uuid = statement.ColumnString(index++);
    thread->origin_conversation_entry_uuid = statement.ColumnString(index++);
    thread->total_tokens = statement.ColumnInt64(index++);
    thread->trimmed_tokens = statement.ColumnInt64(index++);
    thread->entry_count = static_cast<uint32_t>(statement.ColumnInt(index++));
    threads.emplace_back(std::move(thread));
  }

  return threads;
}

std::vector<mojom::ContentArchivePtr>
AIChatDatabase::GetArchiveContentsForConversation(
    std::string_view conversation_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  static constexpr char kQuery[] =
      "SELECT uuid, last_contents, conversation_entry_uuid"
      " FROM associated_content"
      " WHERE conversation_uuid=?"
      " AND (last_contents IS NOT NULL OR content_type = 2)"
      " ORDER BY uuid ASC";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, conversation_uuid);
  std::vector<mojom::ContentArchivePtr> archive_contents;

  while (statement.Step()) {
    auto content = mojom::ContentArchive::New(
        statement.ColumnString(0), DecryptColumnToString(statement, 1),
        statement.ColumnString(2));
    archive_contents.emplace_back(std::move(content));
  }
  return archive_contents;
}

bool AIChatDatabase::AddConversation(mojom::ConversationPtr conversation,
                                     std::vector<std::string> contents,
                                     mojom::ConversationTurnPtr first_entry) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!conversation->temporary);
  CHECK(!conversation->uuid.empty());
  CHECK(first_entry);
  if (!LazyInit()) {
    return false;
  }

  sql::Transaction transaction(&GetDB());
  CHECK(GetDB().is_open());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin";
    return false;
  }

  // Update, and insert only when no row matched: a hidden stub row can hold
  // the uuid already, when a turn synced from another device arrived after
  // this conversation was deleted. Chromium builds SQLite with
  // SQLITE_OMIT_UPSERT, and INSERT OR REPLACE would reset every column it
  // doesn't name. Clearing is_sync_stub lists the conversation again.
  static constexpr char kUpdateConversationQuery[] =
      "UPDATE conversation SET title=?, model_key=?, total_tokens=?,"
      " trimmed_tokens=?, modified_time=?, is_sync_stub=0 WHERE uuid=?";
  static constexpr char kInsertConversationQuery[] =
      "INSERT INTO conversation(title, model_key, total_tokens, "
      "trimmed_tokens, modified_time, uuid) "
      "VALUES(?, ?, ?, ?, ?, ?)";
  // Taken once, as bind() runs for both statements.
  const base::Time modified_time = NextModifiedTime();
  // Both statements take the same parameters in the same order.
  auto bind = [&](sql::Statement& statement) {
    // Fail on an encryption error rather than bind NULL over a stored title.
    if (conversation->title.empty()) {
      statement.BindNull(0);
    } else if (!BindAndEncryptString(statement, 0, conversation->title)) {
      return false;
    }
    BindOptionalString(statement, 1, conversation->model_key);
    statement.BindInt64(2, conversation->total_tokens);
    statement.BindInt64(3, conversation->trimmed_tokens);
    statement.BindTime(4, modified_time);
    statement.BindString(5, conversation->uuid);
    return true;
  };

  sql::Statement update_statement(
      GetDB().GetUniqueStatement(kUpdateConversationQuery));
  CHECK(update_statement.is_valid());
  if (!bind(update_statement)) {
    return false;
  }
  if (!update_statement.Run()) {
    DVLOG(0) << "Failed to execute 'conversation' update statement: "
             << db_.GetErrorMessage();
    return false;
  }
  if (GetDB().GetLastChangeCount() == 0) {
    sql::Statement insert_statement(
        GetDB().GetUniqueStatement(kInsertConversationQuery));
    CHECK(insert_statement.is_valid());
    if (!bind(insert_statement)) {
      return false;
    }
    if (!insert_statement.Run()) {
      DVLOG(0) << "Failed to execute 'conversation' insert statement: "
               << db_.GetErrorMessage();
      return false;
    }
  }

  if (!conversation->associated_content.empty()) {
    DVLOG(2) << "Adding associated content for conversation "
             << conversation->uuid << " with urls "
             << std::accumulate(conversation->associated_content.begin(),
                                conversation->associated_content.end(),
                                std::string(),
                                [](const auto& a, const auto& b) {
                                  return a + b->url.spec() + ", ";
                                });
    if (!AddOrUpdateAssociatedContent(
            conversation->uuid, std::move(conversation->associated_content),
            contents)) {
      return false;
    }
  }

  if (!AddConversationEntry(conversation->uuid, std::move(first_entry))) {
    return false;
  }

  if (!transaction.Commit()) {
    DVLOG(0) << "Transaction commit failed with reason: "
             << db_.GetErrorMessage();
    return false;
  }

  return true;
}

bool AIChatDatabase::AddOrUpdateAssociatedContent(
    std::string_view conversation_uuid,
    std::vector<mojom::AssociatedContentPtr> associated_content,
    std::vector<std::string> contents) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK_EQ(associated_content.size(), contents.size());

  if (!LazyInit()) {
    return false;
  }

  // Note: This needs to run inside a transaction so its safe to bail out if
  // inserting/updating one AssociatedContent fails.
  sql::Transaction transaction(&GetDB());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin";
    return false;
  }

  CHECK(!conversation_uuid.empty());
  CHECK(!associated_content.empty());

  // Check which content ids already exist for this conversation.
  base::flat_set<std::string> existing_ids_set;
  {
    static constexpr char kSelectExistingAssociatedContentIds[] =
        "SELECT uuid FROM associated_content WHERE conversation_uuid=?";
    sql::Statement select_existing_ids(GetDB().GetCachedStatement(
        SQL_FROM_HERE, kSelectExistingAssociatedContentIds));
    select_existing_ids.BindString(0, conversation_uuid);
    std::vector<std::string> existing_ids;
    while (select_existing_ids.Step()) {
      existing_ids.push_back(select_existing_ids.ColumnString(0));
    }

    // Store as a set for faster lookup. Note: We don't push directly to the set
    // as that is O(n**2) with a base::flat_set.
    existing_ids_set = existing_ids;
  }

  const base::Time modified_time = NextModifiedTime();
  for (size_t i = 0; i < associated_content.size(); ++i) {
    auto& content = associated_content[i];

    // Don't persist content that is not associated with a conversation turn.
    // This can happen if content is attached to a conversation while the server
    // is responding.
    if (!content->conversation_turn_uuid) {
      continue;
    }

    auto content_text = contents.empty() ? "" : std::move(contents[i]);

    sql::Statement insert_or_update_statement;
    bool exists = existing_ids_set.contains(content->uuid);
    // Each new entry saves every content of the conversation again, mostly
    // unchanged, so only a change moves the modified time of the entry that
    // the content belongs to.
    const bool changed =
        !exists ||
        IsAssociatedContentChanged(conversation_uuid, *content, content_text);
    if (exists) {
      DVLOG(4) << "Updating associated content for conversation "
               << conversation_uuid << " with id " << content->uuid;
      static constexpr char kUpdateAssociatedContentQuery[] =
          "UPDATE associated_content"
          " SET title = ?,"
          " url = ?,"
          " content_type = ?,"
          " last_contents = ?,"
          " content_used_percentage = ?,"
          " conversation_entry_uuid = ?"
          " WHERE uuid=? and conversation_uuid=?";
      insert_or_update_statement.Assign(
          GetDB().GetUniqueStatement(kUpdateAssociatedContentQuery));
    } else {
      DVLOG(4) << "Inserting associated content for conversation "
               << conversation_uuid;
      static constexpr char kInsertAssociatedContentQuery[] =
          "INSERT INTO associated_content(title, url,"
          " content_type, last_contents, content_used_percentage, "
          "conversation_entry_uuid,"
          " uuid, conversation_uuid)"
          " VALUES(?, ?, ?, ?, ?, ?, ?, ?) ";
      insert_or_update_statement.Assign(
          GetDB().GetUniqueStatement(kInsertAssociatedContentQuery));
    }

    CHECK(insert_or_update_statement.is_valid())
        << insert_or_update_statement.GetSQLStatement();
    int index = 0;
    BindAndEncryptOptionalString(insert_or_update_statement, index++,
                                 content->title);
    BindAndEncryptOptionalString(insert_or_update_statement, index++,
                                 content->url.spec());
    insert_or_update_statement.BindInt(
        index++, std::to_underlying(content->content_type));
    BindAndEncryptOptionalString(insert_or_update_statement, index++,
                                 content_text);
    insert_or_update_statement.BindInt(index++,
                                       content->content_used_percentage);
    insert_or_update_statement.BindString(
        index++, content->conversation_turn_uuid.value());
    insert_or_update_statement.BindString(index++, content->uuid);
    insert_or_update_statement.BindString(index, conversation_uuid);

    if (!insert_or_update_statement.Run()) {
      DVLOG(0) << "Failed to execute 'associated_content' insert or update "
                  "statement: "
               << db_.GetErrorMessage();
      // Note: This should run inside a transaction, so its safe to bail out
      // here.
      transaction.Rollback();
      return false;
    }

    if (changed && !SetEntryModifiedTime(*content->conversation_turn_uuid,
                                         modified_time)) {
      transaction.Rollback();
      return false;
    }
  }

  if (!transaction.Commit()) {
    DVLOG(0) << "Transaction commit failed with reason: "
             << db_.GetErrorMessage();
    return false;
  }

  return true;
}

bool AIChatDatabase::IsAssociatedContentChanged(
    std::string_view conversation_uuid,
    const mojom::AssociatedContent& content,
    std::string_view content_text) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  static constexpr char kQuery[] =
      "SELECT content_type, content_used_percentage, conversation_entry_uuid,"
      " title, url, last_contents"
      " FROM associated_content WHERE uuid=? AND conversation_uuid=?";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  statement.BindString(0, content.uuid);
  statement.BindString(1, conversation_uuid);
  if (!statement.Step()) {
    return true;
  }
  // Empty strings are stored as NULL. The page text is compared last as it's
  // the largest.
  return statement.ColumnInt(0) != std::to_underlying(content.content_type) ||
         statement.ColumnInt(1) != content.content_used_percentage ||
         statement.ColumnString(2) !=
             content.conversation_turn_uuid.value_or("") ||
         DecryptOptionalColumnToString(statement, 3).value_or("") !=
             content.title ||
         DecryptOptionalColumnToString(statement, 4).value_or("") !=
             content.url.spec() ||
         DecryptOptionalColumnToString(statement, 5).value_or("") !=
             content_text;
}

bool AIChatDatabase::AddConversationEntry(
    std::string_view conversation_uuid,
    mojom::ConversationTurnPtr entry,
    std::optional<std::string> editing_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!conversation_uuid.empty());
  CHECK(entry->uuid.has_value() && !entry->uuid->empty());
  if (!LazyInit()) {
    return false;
  }

  // Verify the conversation exists and get existing model key. We don't
  // want to add orphan conversation entries when the conversation doesn't
  // exist.
  static constexpr char kGetConversationIdQuery[] =
      "SELECT uuid FROM conversation WHERE uuid=?";
  sql::Statement get_conversation_statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kGetConversationIdQuery));
  CHECK(get_conversation_statement.is_valid());
  get_conversation_statement.BindString(0, conversation_uuid);
  if (!get_conversation_statement.Step()) {
    DVLOG(0) << "ID not found in 'conversation' table";
    return false;
  }

  sql::Transaction transaction(&GetDB());
  CHECK(GetDB().is_open());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin";
    return false;
  }

  sql::Statement insert_conversation_entry_statement;

  if (editing_id.has_value()) {
    static constexpr char kInsertEditingConversationEntryQuery[] =
        "INSERT INTO conversation_entry(editing_entry_uuid, uuid,"
        " conversation_uuid, thread_uuid, date, entry_text, prompt,"
        " character_type, action_type, selected_text, model_key,"
        // Note: Column name kept as 'smart_mode_data' for backward
        // compatibility (feature is now called 'skills').
        " smart_mode_data, is_near_verified)"
        " VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
    insert_conversation_entry_statement.Assign(
        GetDB().GetUniqueStatement(kInsertEditingConversationEntryQuery));
  } else {
    static constexpr char kInsertConversationEntryQuery[] =
        "INSERT INTO conversation_entry(uuid, conversation_uuid, thread_uuid,"
        " date, entry_text, prompt, character_type, action_type,"
        " selected_text,"
        // Note: Column name kept as 'smart_mode_data' for backward
        // compatibility (feature is now called 'skills').
        " model_key, smart_mode_data, is_near_verified)"
        " VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
    insert_conversation_entry_statement.Assign(
        GetDB().GetUniqueStatement(kInsertConversationEntryQuery));
  }
  CHECK(insert_conversation_entry_statement.is_valid());

  int index = 0;
  if (editing_id.has_value()) {
    insert_conversation_entry_statement.BindString(index++, editing_id.value());
  }
  insert_conversation_entry_statement.BindString(index++, entry->uuid.value());
  insert_conversation_entry_statement.BindString(index++, conversation_uuid);
  BindOptionalString(insert_conversation_entry_statement, index++,
                     entry->thread_uuid);
  insert_conversation_entry_statement.BindTime(index++, entry->created_time);
  BindAndEncryptOptionalString(insert_conversation_entry_statement, index++,
                               entry->text);
  BindAndEncryptOptionalString(insert_conversation_entry_statement, index++,
                               entry->prompt);
  insert_conversation_entry_statement.BindInt(
      index++, std::to_underlying(entry->character_type));
  insert_conversation_entry_statement.BindInt(
      index++, std::to_underlying(entry->action_type));
  BindAndEncryptOptionalString(insert_conversation_entry_statement, index++,
                               entry->selected_text);
  BindOptionalString(insert_conversation_entry_statement, index++,
                     entry->model_key);

  // Serialize and bind skill data
  if (entry->skill) {
    store::SkillEntryProto proto_skill;
    SerializeSkillEntry(entry->skill, &proto_skill);
    if (!BindAndEncryptString(insert_conversation_entry_statement, index++,
                              proto_skill.SerializeAsString())) {
      return false;
    }
  } else {
    insert_conversation_entry_statement.BindNull(index++);
  }

  // Bind is_near_verified
  if (entry->near_verification_status) {
    insert_conversation_entry_statement.BindBool(
        index++, entry->near_verification_status->verified);
  } else {
    insert_conversation_entry_statement.BindNull(index++);
  }

  if (!insert_conversation_entry_statement.Run()) {
    DVLOG(0) << "Failed to execute 'conversation_entry' insert statement: "
             << db_.GetErrorMessage();
    return false;
  }

  // For an edit, this moves the time of the entry being edited.
  if (!SetEntryModifiedTime(entry->uuid.value(), NextModifiedTime())) {
    return false;
  }

  if (entry->events.has_value()) {
    for (size_t i = 0; i < entry->events->size(); i++) {
      const mojom::ConversationEntryEventPtr& event = entry->events->at(i);
      switch (event->which()) {
        case mojom::ConversationEntryEvent::Tag::kCompletionEvent: {
          sql::Statement event_statement(GetDB().GetCachedStatement(
              SQL_FROM_HERE,
              "INSERT INTO conversation_entry_event_completion"
              " (event_order, text, conversation_entry_uuid)"
              " VALUES(?, ?, ?)"));
          CHECK(event_statement.is_valid());
          event_statement.BindInt(0, static_cast<int>(i));
          if (!BindAndEncryptString(
                  event_statement, 1,
                  event->get_completion_event()->completion)) {
            return false;
          }
          event_statement.BindString(2, entry->uuid.value());
          if (!event_statement.Run()) {
            return false;
          }
          break;
        }
        case mojom::ConversationEntryEvent::Tag::kSearchQueriesEvent: {
          sql::Statement event_statement(GetDB().GetCachedStatement(
              SQL_FROM_HERE,
              "INSERT INTO conversation_entry_event_search_queries"
              " (event_order, queries, conversation_entry_uuid)"
              " VALUES(?, ?, ?)"));
          CHECK(event_statement.is_valid());

          std::string queries_data = base::JoinString(
              event->get_search_queries_event()->search_queries,
              kSearchQueriesSeparator);

          event_statement.BindInt(0, static_cast<int>(i));
          if (!BindAndEncryptString(event_statement, 1, queries_data)) {
            return false;
          }
          event_statement.BindString(2, entry->uuid.value());
          if (!event_statement.Run()) {
            return false;
          }
          break;
        }
        case mojom::ConversationEntryEvent::Tag::kSourcesEvent: {
          sql::Statement event_statement(GetDB().GetCachedStatement(
              SQL_FROM_HERE,
              "INSERT INTO conversation_entry_event_web_sources"
              " (event_order, sources_serialized, conversation_entry_uuid)"
              " VALUES(?, ?, ?)"));
          CHECK(event_statement.is_valid());

          store::WebSourcesEventProto proto_event;
          SerializeWebSourcesEvent(event->get_sources_event(), &proto_event);
          if (proto_event.sources().empty()) {
            DVLOG(1) << "Empty WebSourcesEvent found for persistence";
            break;
          }
          event_statement.BindInt(0, static_cast<int>(i));
          if (!BindAndEncryptString(event_statement, 1,
                                    proto_event.SerializeAsString())) {
            return false;
          }
          event_statement.BindString(2, entry->uuid.value());
          if (!event_statement.Run()) {
            return false;
          }
          break;
        }
        case mojom::ConversationEntryEvent::Tag::kInlineSearchEvent: {
          sql::Statement event_statement(GetDB().GetCachedStatement(
              SQL_FROM_HERE,
              "INSERT INTO conversation_entry_event_inline_search"
              " (event_order, search_serialized, conversation_entry_uuid)"
              " VALUES(?, ?, ?)"));
          CHECK(event_statement.is_valid());

          store::InlineSearchEventProto proto_event;
          SerializeInlineSearchEvent(event->get_inline_search_event(),
                                     &proto_event);
          if (proto_event.query().empty()) {
            DVLOG(1) << "Empty InlineSearchEvent found for persistence";
            break;
          }
          event_statement.BindInt(0, static_cast<int>(i));
          if (!BindAndEncryptString(event_statement, 1,
                                    proto_event.SerializeAsString())) {
            return false;
          }
          event_statement.BindString(2, entry->uuid.value());
          if (!event_statement.Run()) {
            return false;
          }
          break;
        }
        case mojom::ConversationEntryEvent::Tag::kToolUseEvent: {
          sql::Statement event_statement(GetDB().GetCachedStatement(
              SQL_FROM_HERE,
              "INSERT INTO conversation_entry_event_tool_use"
              " (event_order, tool_use_serialized, conversation_entry_uuid)"
              " VALUES(?, ?, ?)"));
          CHECK(event_statement.is_valid());

          store::ToolUseEventProto proto_event;
          if (!SerializeToolUseEvent(event->get_tool_use_event(),
                                     &proto_event)) {
            // If we failed to parse the event, we can ignore the event
            // for now. Perhaps we're persisting the entry whilst it's still
            // partial.
            DLOG(ERROR) << "Invalid ToolUseEvent found for persistence";
            break;
          }
          event_statement.BindInt(0, static_cast<int>(i));
          if (!BindAndEncryptString(event_statement, 1,
                                    proto_event.SerializeAsString())) {
            return false;
          }
          event_statement.BindString(2, entry->uuid.value());
          if (!event_statement.Run()) {
            return false;
          }
          break;
        }
        default: {
          break;
        }
      }
    }
  }

  if (entry->edits.has_value()) {
    for (auto& edit : entry->edits.value()) {
      if (!AddConversationEntry(conversation_uuid, std::move(edit),
                                entry->uuid.value())) {
        return false;
      }
    }
  }

  if (entry->uploaded_files.has_value() &&
      !AddUploadedFiles(entry->uuid.value(), *entry->uploaded_files)) {
    return false;
  }

  if (!transaction.Commit()) {
    DVLOG(0) << "Transaction commit failed with reason: "
             << db_.GetErrorMessage();
    return false;
  }

  return true;
}

bool AIChatDatabase::UpdateUploadedFiles(
    std::string_view entry_uuid,
    std::vector<mojom::UploadedFilePtr> uploaded_files) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DVLOG(4) << __func__ << " for entry_uuid " << entry_uuid;
  if (!LazyInit()) {
    return false;
  }

  sql::Transaction transaction(&GetDB());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin";
    return false;
  }

  static constexpr char kDeleteUploadedFilesQuery[] =
      "DELETE FROM conversation_entry_uploaded_files"
      " WHERE conversation_entry_uuid=?";
  sql::Statement delete_statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kDeleteUploadedFilesQuery));
  CHECK(delete_statement.is_valid());
  delete_statement.BindString(0, entry_uuid);
  if (!delete_statement.Run() ||
      !AddUploadedFiles(entry_uuid, uploaded_files) ||
      !SetEntryModifiedTime(entry_uuid, NextModifiedTime())) {
    return false;
  }

  return transaction.Commit();
}

bool AIChatDatabase::AddUploadedFiles(
    std::string_view entry_uuid,
    base::span<const mojom::UploadedFilePtr> uploaded_files) {
  for (size_t i = 0; i < uploaded_files.size(); ++i) {
    const mojom::UploadedFilePtr& uploaded_file = uploaded_files[i];
    sql::Statement uploaded_file_statement(GetDB().GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT INTO conversation_entry_uploaded_files"
        "(file_order, filename, filesize, data, type,"
        " extracted_text, conversation_entry_uuid)"
        " VALUES(?, ?, ?, ?, ?, ?, ?)"));
    CHECK(uploaded_file_statement.is_valid());
    uploaded_file_statement.BindInt(0, static_cast<int>(i));
    if (!BindAndEncryptString(uploaded_file_statement, 1,
                              uploaded_file->filename)) {
      return false;
    }
    uploaded_file_statement.BindInt64(2, uploaded_file->filesize);
    if (!BindAndEncryptString(
            uploaded_file_statement, 3,
            base::as_string_view(base::span(uploaded_file->data)))) {
      return false;
    }
    uploaded_file_statement.BindInt(4, static_cast<int>(uploaded_file->type));
    BindAndEncryptOptionalString(uploaded_file_statement, 5,
                                 uploaded_file->extracted_text);
    uploaded_file_statement.BindString(6, entry_uuid);
    if (!uploaded_file_statement.Run()) {
      return false;
    }
  }
  return true;
}

bool AIChatDatabase::AddConversationThread(mojom::ThreadPtr thread) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!thread->uuid.empty());
  CHECK(!thread->conversation_uuid.empty());
  CHECK(!thread->origin_conversation_entry_uuid.empty());
  if (!LazyInit()) {
    return false;
  }

  // Verify the conversation and the origin conversation entry both exist
  // (and that the entry belongs to the conversation), in a single query.
  // We don't want to add orphan threads otherwise.
  static constexpr char kGetConversationAndEntryQuery[] =
      "SELECT conversation_entry.uuid FROM conversation_entry"
      " JOIN conversation ON conversation.uuid ="
      " conversation_entry.conversation_uuid"
      " WHERE conversation_entry.uuid=? AND conversation.uuid=?";
  sql::Statement get_conversation_and_entry_statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kGetConversationAndEntryQuery));
  CHECK(get_conversation_and_entry_statement.is_valid());
  get_conversation_and_entry_statement.BindString(
      0, thread->origin_conversation_entry_uuid);
  get_conversation_and_entry_statement.BindString(1, thread->conversation_uuid);
  if (!get_conversation_and_entry_statement.Step()) {
    DVLOG(0) << "Conversation or conversation entry not found";
    return false;
  }

  static constexpr char kInsertThreadQuery[] =
      "INSERT OR IGNORE INTO thread(uuid, conversation_uuid,"
      " origin_conversation_entry_uuid, total_tokens, trimmed_tokens)"
      " VALUES(?, ?, ?, ?, ?)";
  sql::Statement statement(GetDB().GetUniqueStatement(kInsertThreadQuery));
  CHECK(statement.is_valid());

  int index = 0;
  statement.BindString(index++, thread->uuid);
  statement.BindString(index++, thread->conversation_uuid);
  statement.BindString(index++, thread->origin_conversation_entry_uuid);
  statement.BindInt64(index++, thread->total_tokens);
  statement.BindInt64(index++, thread->trimmed_tokens);

  if (!statement.Run()) {
    DVLOG(0) << "Failed to execute 'thread' insert statement: "
             << db_.GetErrorMessage();
    return false;
  }

  return true;
}

bool AIChatDatabase::UpdateToolUseEvent(std::string_view entry_uuid,
                                        size_t event_order,
                                        mojom::ToolUseEventPtr tool_use_event) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DVLOG(4) << __func__ << " for entry_uuid " << entry_uuid
           << " and event_order " << event_order << " and tool_use_event "
           << tool_use_event->id;
  if (!LazyInit()) {
    return false;
  }

  sql::Transaction transaction(&GetDB());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin";
    return false;
  }

  static constexpr char kUpdateToolUseEventQuery[] =
      "UPDATE conversation_entry_event_tool_use"
      " SET tool_use_serialized=?"
      " WHERE conversation_entry_uuid=? AND event_order=?";
  sql::Statement statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kUpdateToolUseEventQuery));
  CHECK(statement.is_valid());

  store::ToolUseEventProto proto_event;
  if (!SerializeToolUseEvent(tool_use_event, &proto_event)) {
    // If we failed to parse the event, we can ignore the event
    // for now. Perhaps we're persisting the entry whilst it's still
    // partial.
    DLOG(ERROR) << "Invalid ToolUseEvent found for persistence";
    return false;
  }

  if (!BindAndEncryptString(statement, 0, proto_event.SerializeAsString())) {
    return false;
  }
  statement.BindString(1, entry_uuid);
  statement.BindInt(2, static_cast<int>(event_order));
  if (!statement.Run()) {
    return false;
  }
  if (GetDB().GetLastChangeCount() > 0 &&
      !SetEntryModifiedTime(entry_uuid, NextModifiedTime())) {
    return false;
  }
  return transaction.Commit();
}

bool AIChatDatabase::UpdateConversationTitle(std::string_view conversation_uuid,
                                             std::string_view title) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DVLOG(4) << __func__ << " for " << conversation_uuid << " with title "
           << title;
  if (!LazyInit()) {
    return false;
  }

  static constexpr char kUpdateConversationTitleQuery[] =
      "UPDATE conversation SET title=?, modified_time=? WHERE uuid=?";
  sql::Statement statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kUpdateConversationTitleQuery));
  CHECK(statement.is_valid());

  if (!BindAndEncryptString(statement, 0, title)) {
    return false;
  }
  statement.BindTime(1, NextModifiedTime());
  statement.BindString(2, conversation_uuid);

  return statement.Run();
}

bool AIChatDatabase::UpdateConversationModelKey(
    std::string_view conversation_uuid,
    std::optional<std::string> model_key) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DVLOG(4) << __func__ << " for " << conversation_uuid << " with model_key "
           << model_key.value_or("null");
  if (!LazyInit()) {
    return false;
  }

  // Called for every new entry, mostly with an unchanged model, so only a
  // change is written and moves the modified time.
  static constexpr char kUpdateConversationModelKeyQuery[] =
      "UPDATE conversation SET model_key=?, modified_time=?"
      " WHERE uuid=? AND model_key IS NOT ?";
  sql::Statement statement(GetDB().GetCachedStatement(
      SQL_FROM_HERE, kUpdateConversationModelKeyQuery));
  CHECK(statement.is_valid());

  BindOptionalString(statement, 0, model_key);
  statement.BindTime(1, NextModifiedTime());
  statement.BindString(2, conversation_uuid);
  BindOptionalString(statement, 3, model_key);

  return statement.Run();
}

bool AIChatDatabase::UpdateConversationTokenInfo(
    std::string_view conversation_uuid,
    uint64_t total_tokens,
    uint64_t trimmed_tokens) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DVLOG(4) << __func__ << " for " << conversation_uuid << " with total_tokens "
           << total_tokens << " and trimed_tokens " << trimmed_tokens;
  if (!LazyInit()) {
    return false;
  }

  static constexpr char kUpdateConversationTokenInfoQuery[] =
      "UPDATE conversation SET total_tokens=?, trimmed_tokens=? WHERE uuid=?";
  sql::Statement statement(GetDB().GetCachedStatement(
      SQL_FROM_HERE, kUpdateConversationTokenInfoQuery));
  CHECK(statement.is_valid());

  statement.BindInt64(0, total_tokens);
  statement.BindInt64(1, trimmed_tokens);
  statement.BindString(2, conversation_uuid);

  return statement.Run();
}

bool AIChatDatabase::UpdateThreadTokenInfo(std::string_view thread_uuid,
                                           uint64_t total_tokens,
                                           uint64_t trimmed_tokens) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return false;
  }

  static constexpr char kUpdateThreadTokenInfoQuery[] =
      "UPDATE thread SET total_tokens=?, trimmed_tokens=? WHERE uuid=?";
  sql::Statement statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kUpdateThreadTokenInfoQuery));
  CHECK(statement.is_valid());

  statement.BindInt64(0, total_tokens);
  statement.BindInt64(1, trimmed_tokens);
  statement.BindString(2, thread_uuid);

  return statement.Run();
}

bool AIChatDatabase::DeleteConversation(std::string_view conversation_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return false;
  }

  sql::Transaction transaction(&db_);
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin\n";
    return false;
  }

  // Collect every entry uuid before deleting any of them, so that the
  // statement isn't stepped while its rows are being removed. Edits are
  // included here as well as being reached through the entry they edit, in
  // case an edit's parent row is missing.
  std::vector<std::string> entry_uuids;
  {
    static constexpr char kQuery[] =
        "SELECT uuid FROM conversation_entry WHERE conversation_uuid=?";
    sql::Statement statement(GetDB().GetUniqueStatement(kQuery));
    CHECK(statement.is_valid());
    statement.BindString(0, conversation_uuid);
    while (statement.Step()) {
      entry_uuids.push_back(statement.ColumnString(0));
    }
    if (!statement.Succeeded()) {
      return false;
    }
  }

  for (const auto& entry_uuid : entry_uuids) {
    if (!DeleteEntryAndOwnedRows(entry_uuid,
                                 /*keep_workspace_content=*/false,
                                 /*keep_threads=*/false)) {
      return false;
    }
  }

  // Delete the conversation metadata
  static constexpr char kDeleteAssociatedContentQuery[] =
      "DELETE FROM associated_content WHERE conversation_uuid=?";
  sql::Statement delete_associated_content_statement(
      GetDB().GetUniqueStatement(kDeleteAssociatedContentQuery));
  CHECK(delete_associated_content_statement.is_valid());
  delete_associated_content_statement.BindString(0, conversation_uuid);
  if (!delete_associated_content_statement.Run()) {
    return false;
  }

  static constexpr char kDeleteThreadsQuery[] =
      "DELETE FROM thread WHERE conversation_uuid=?";
  sql::Statement delete_threads_statement(
      GetDB().GetUniqueStatement(kDeleteThreadsQuery));
  CHECK(delete_threads_statement.is_valid());
  delete_threads_statement.BindString(0, conversation_uuid);
  if (!delete_threads_statement.Run()) {
    return false;
  }

  static constexpr char kDeleteConversationQuery[] =
      "DELETE FROM conversation WHERE uuid=?";
  sql::Statement delete_conversation_statement(
      GetDB().GetUniqueStatement(kDeleteConversationQuery));
  CHECK(delete_conversation_statement.is_valid());
  delete_conversation_statement.BindString(0, conversation_uuid);
  if (!delete_conversation_statement.Run()) {
    return false;
  }

  if (!transaction.Commit()) {
    DVLOG(0) << "Transaction commit failed with reason: "
             << db_.GetErrorMessage();
    return false;
  }
  return true;
}

bool AIChatDatabase::DeleteConversationEntry(
    std::string_view conversation_entry_uuid) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return false;
  }

  sql::Transaction transaction(&db_);
  CHECK(!conversation_entry_uuid.empty());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin\n";
    return false;
  }

  if (!DeleteEntryAndOwnedRows(conversation_entry_uuid,
                               /*keep_workspace_content=*/false,
                               /*keep_threads=*/false)) {
    return false;
  }

  if (!transaction.Commit()) {
    DVLOG(0) << "Transaction commit failed with reason: "
             << db_.GetErrorMessage();
    return false;
  }
  return true;
}

bool AIChatDatabase::DeleteEntryAndOwnedRows(
    std::string_view conversation_entry_uuid,
    bool keep_workspace_content,
    bool keep_threads) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  // An edit is a conversation_entry row of its own which owns its own child
  // rows, so it has to be deleted the same way. Walked iteratively with a set
  // of visited uuids because entry uuids come from the caller, so a cycle of
  // editing_entry_uuid references can't be ruled out.
  std::vector<std::string> pending = {std::string(conversation_entry_uuid)};
  base::flat_set<std::string> visited;
  while (!pending.empty()) {
    std::string entry_uuid = std::move(pending.back());
    pending.pop_back();
    if (!visited.insert(entry_uuid).second) {
      continue;
    }

    {
      static constexpr char kQuery[] =
          "SELECT uuid FROM conversation_entry WHERE editing_entry_uuid=?";
      sql::Statement statement(GetDB().GetUniqueStatement(kQuery));
      CHECK(statement.is_valid());
      statement.BindString(0, entry_uuid);
      while (statement.Step()) {
        pending.push_back(statement.ColumnString(0));
      }
      if (!statement.Succeeded()) {
        return false;
      }
    }

    // Unless |keep_threads|, threads originating from this entry are removed
    // along with it, and so are their entries (which are processed through
    // the same worklist, along with their own edits and owned rows). Thread
    // uuids are collected before deleting so the statements aren't stepped
    // while their rows are removed.
    if (!keep_threads) {
      static constexpr char kThreadUuidsQuery[] =
          "SELECT uuid FROM thread WHERE origin_conversation_entry_uuid=?";
      sql::Statement statement(GetDB().GetUniqueStatement(kThreadUuidsQuery));
      CHECK(statement.is_valid());
      statement.BindString(0, entry_uuid);
      std::vector<std::string> thread_uuids;
      while (statement.Step()) {
        thread_uuids.push_back(statement.ColumnString(0));
      }
      if (!statement.Succeeded()) {
        return false;
      }

      for (const std::string& thread_uuid : thread_uuids) {
        static constexpr char kThreadEntryUuidsQuery[] =
            "SELECT uuid FROM conversation_entry WHERE thread_uuid=?";
        sql::Statement entry_statement(
            GetDB().GetUniqueStatement(kThreadEntryUuidsQuery));
        CHECK(entry_statement.is_valid());
        entry_statement.BindString(0, thread_uuid);
        while (entry_statement.Step()) {
          pending.push_back(entry_statement.ColumnString(0));
        }
        if (!entry_statement.Succeeded()) {
          return false;
        }

        static constexpr char kDeleteThreadQuery[] =
            "DELETE FROM thread WHERE uuid=?";
        sql::Statement delete_statement(
            GetDB().GetUniqueStatement(kDeleteThreadQuery));
        CHECK(delete_statement.is_valid());
        delete_statement.BindString(0, thread_uuid);
        if (!delete_statement.Run()) {
          DVLOG(0) << "Failed to delete thread with uuid: " << thread_uuid;
          return false;
        }
      }
    }

    // associated_content is keyed by conversation_entry_uuid but is also
    // scoped by conversation, so it isn't one of kEntryEventTables.
    {
      static constexpr char kDeleteAllQuery[] =
          "DELETE FROM associated_content WHERE conversation_entry_uuid=?";
      static constexpr char kDeleteNonWorkspaceQuery[] =
          "DELETE FROM associated_content WHERE conversation_entry_uuid=?"
          " AND content_type != 2";
      sql::Statement statement;
      if (keep_workspace_content) {
        statement.Assign(GetDB().GetUniqueStatement(kDeleteNonWorkspaceQuery));
      } else {
        statement.Assign(GetDB().GetUniqueStatement(kDeleteAllQuery));
      }
      CHECK(statement.is_valid());
      statement.BindString(0, entry_uuid);
      if (!statement.Run()) {
        DVLOG(0) << "Failed to delete from associated_content for entry uuid: "
                 << entry_uuid;
        return false;
      }
    }

    for (const char* table : kEntryEventTables) {
      sql::Statement statement(GetDB().GetUniqueStatement(absl::StrFormat(
          "DELETE FROM %s WHERE conversation_entry_uuid=?", table)));
      CHECK(statement.is_valid());
      statement.BindString(0, entry_uuid);
      if (!statement.Run()) {
        DVLOG(0) << "Failed to delete from " << table
                 << " for entry uuid: " << entry_uuid;
        return false;
      }
    }

    static constexpr char kDeleteEntryQuery[] =
        "DELETE FROM conversation_entry WHERE uuid=?";
    sql::Statement statement(GetDB().GetUniqueStatement(kDeleteEntryQuery));
    CHECK(statement.is_valid());
    statement.BindString(0, entry_uuid);
    if (!statement.Run()) {
      DVLOG(0) << "Failed to delete from conversation_entry for uuid: "
               << entry_uuid;
      return false;
    }
  }
  return true;
}

std::optional<base::flat_set<GURL>> AIChatDatabase::GetWorkspaceUrls() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }

  // The url is encrypted, so it can't be made distinct by the query.
  static constexpr char kQuery[] =
      "SELECT url FROM associated_content"
      " WHERE content_type = ? AND url IS NOT NULL";
  sql::Statement statement(GetDB().GetUniqueStatement(kQuery));
  CHECK(statement.is_valid());
  statement.BindInt(0, kWorkspaceContentType);

  std::vector<GURL> urls;
  while (statement.Step()) {
    std::optional<std::string> url =
        DecryptOptionalColumnToString(statement, 0);
    // A workspace whose url can't be read is still referenced, so the set
    // would be incomplete.
    if (!url.has_value()) {
      return std::nullopt;
    }
    GURL gurl(*url);
    if (gurl.is_valid()) {
      urls.push_back(std::move(gurl));
    }
  }
  if (!statement.Succeeded()) {
    return std::nullopt;
  }
  return base::flat_set<GURL>(std::move(urls));
}

bool AIChatDatabase::DeleteAllData() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Ignore init failure when deletion. We only need the database to be open.
  LazyInit();

  if (!GetDB().is_open()) {
    return false;
  }

  // Delete everything
  if (!GetDB().Raze()) {
    return false;
  }

  // Re-init the database
  return LazyInit(true);
}

std::optional<base::flat_set<GURL>>
AIChatDatabase::DeleteAllDataAndGetWorkspaceUrls() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Collected first, as nothing references them once the data is gone. Those
  // that can't be read are left for the cleanup at startup, which finds the
  // workspaces with stored data that nothing references.
  std::optional<base::flat_set<GURL>> workspace_urls = GetWorkspaceUrls();
  if (!DeleteAllData()) {
    return std::nullopt;
  }
  return std::move(workspace_urls).value_or(base::flat_set<GURL>());
}

bool AIChatDatabase::DeleteAllDataExceptSyncMetadata(
    syncer::MetadataChangeList& sync_metadata_changes) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return false;
  }
  sql::Transaction transaction(&GetDB());
  if (!transaction.Begin()) {
    return false;
  }
  for (const char* table : kEntryEventTables) {
    if (!GetDB().Execute(absl::StrFormat("DELETE FROM %s", table))) {
      return false;
    }
  }
  for (const char* table :
       {"associated_content", "conversation_entry", "thread", "conversation"}) {
    if (!GetDB().Execute(absl::StrFormat("DELETE FROM %s", table))) {
      return false;
    }
  }
  bool saved = true;
  syncer::SyncMetadataStoreChangeList metadata_store(
      this, syncer::AI_CHAT_CONVERSATION,
      base::BindRepeating(
          [](bool* saved, const syncer::ModelError&) { *saved = false; },
          base::Unretained(&saved)));
  sync_metadata_changes.TransferChangesTo(&metadata_store);
  return saved && transaction.Commit();
}

std::optional<std::vector<ClearedAssociatedContentEntry>>
AIChatDatabase::DeleteAssociatedWebContent(std::optional<base::Time> begin_time,
                                           std::optional<base::Time> end_time) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return std::nullopt;
  }
  DVLOG(4) << "Deleting associated web content for time range "
           << begin_time.value_or(base::Time()) << " to "
           << end_time.value_or(base::Time::Max());

  sql::Transaction transaction(&GetDB());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin";
    return std::nullopt;
  }

  // Collect the entries whose associated content is about to be cleared (only
  // rows that actually still hold content), so the caller can propagate the
  // change. This must run before the UPDATE below.
  std::vector<ClearedAssociatedContentEntry> cleared;
  static constexpr char kSelectQuery[] =
      "SELECT conversation_uuid, conversation_entry_uuid"
      " FROM associated_content"
      " WHERE (url IS NOT NULL OR title IS NOT NULL OR last_contents IS NOT "
      "NULL)"
      "  AND content_type != ?"
      "  AND conversation_uuid IN ("
      "   SELECT conversation_uuid"
      "   FROM conversation_entry"
      "   WHERE date >= ? AND date <= ?)";
  sql::Statement select_statement(GetDB().GetUniqueStatement(kSelectQuery));
  CHECK(select_statement.is_valid());
  select_statement.BindInt(0, kWorkspaceContentType);
  select_statement.BindTime(1, begin_time.value_or(base::Time()));
  select_statement.BindTime(2, end_time.value_or(base::Time::Max()));
  while (select_statement.Step()) {
    cleared.emplace_back(select_statement.ColumnString(0),
                         select_statement.ColumnString(1));
  }
  if (!select_statement.Succeeded()) {
    DVLOG(0) << "Failed to read affected rows for DeleteAssociatedWebContent: "
             << db_.GetErrorMessage();
    return std::nullopt;
  }

  // Set any non-workspace associated content url, title and content to NULL
  // where conversation had any entry between begin_time and end_time.
  static constexpr char kQuery[] =
      "UPDATE associated_content"
      " SET url=NULL, title=NULL, last_contents=NULL"
      " WHERE content_type != ?"
      " AND conversation_uuid IN ("
      "  SELECT conversation_uuid"
      "  FROM conversation_entry"
      "  WHERE date >= ? AND date <= ?)";
  sql::Statement statement(GetDB().GetUniqueStatement(kQuery));
  CHECK(statement.is_valid());
  statement.BindInt(0, kWorkspaceContentType);
  statement.BindTime(1, begin_time.value_or(base::Time()));
  statement.BindTime(2, end_time.value_or(base::Time::Max()));
  if (!statement.Run()) {
    DVLOG(0) << "Failed to execute 'associated_content' update statement for "
                "DeleteAssociatedWebContent: "
             << db_.GetErrorMessage();
    return std::nullopt;
  }

  const base::Time modified_time = NextModifiedTime();
  for (const auto& entry : cleared) {
    if (!SetEntryModifiedTime(entry.entry_uuid, modified_time)) {
      return std::nullopt;
    }
  }

  if (!transaction.Commit()) {
    DVLOG(0) << "Transaction commit failed with reason: "
             << db_.GetErrorMessage();
    return std::nullopt;
  }
  return cleared;
}

sql::Database& AIChatDatabase::GetDB() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return db_;
}

std::string AIChatDatabase::DecryptColumnToString(sql::Statement& statement,
                                                  int index) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto decrypted_value = encryptor_->DecryptData(statement.ColumnBlob(index));
  if (!decrypted_value) {
    DVLOG(0) << "Failed to decrypt value";
    return "";
  }
  return *decrypted_value;
}

std::optional<std::string> AIChatDatabase::DecryptOptionalColumnToString(
    sql::Statement& statement,
    int index) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Don't allow non-BLOB types
  if (statement.GetColumnType(index) != sql::ColumnType::kBlob) {
    return std::nullopt;
  }
  auto decrypted_value = encryptor_->DecryptData(statement.ColumnBlob(index));
  if (!decrypted_value) {
    DVLOG(0) << "Failed to decrypt value";
    return std::nullopt;
  }
  return *decrypted_value;
}

void AIChatDatabase::BindAndEncryptOptionalString(
    sql::Statement& statement,
    int index,
    std::optional<std::string_view> value) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (value.has_value() && !value.value().empty()) {
    auto encrypted_value =
        encryptor_->EncryptString(std::string(value.value()));
    if (!encrypted_value) {
      DVLOG(0) << "Failed to encrypt value";
      statement.BindNull(index);
      return;
    }
    statement.BindBlob(index, *encrypted_value);
  } else {
    statement.BindNull(index);
  }
}

bool AIChatDatabase::BindAndEncryptString(sql::Statement& statement,
                                          int index,
                                          std::string_view value) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  auto encrypted_value = encryptor_->EncryptString(std::string(value));
  if (!encrypted_value) {
    DVLOG(0) << "Failed to encrypt value";
    return false;
  }
  statement.BindBlob(index, *encrypted_value);
  return true;
}

bool AIChatDatabase::CreateSchema() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  static constexpr char kCreateConversationTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation("
      "uuid TEXT PRIMARY KEY NOT NULL,"
      // Encrypted conversation title string
      "title BLOB,"
      "model_key TEXT,"
      "total_tokens INTEGER NOT NULL,"
      "trimmed_tokens INTEGER NOT NULL,"
      // Set while the row only holds synced entries whose conversation
      // metadata record hasn't arrived. GetAllConversations() skips these.
      "is_sync_stub INTEGER NOT NULL DEFAULT 0,"
      // When the title or model last changed, on whichever device changed it.
      // NULL when unknown. See GetConversationModifiedTime().
      "modified_time INTEGER)";
  CHECK(GetDB().IsSQLValid(kCreateConversationTableQuery));
  if (!GetDB().Execute(kCreateConversationTableQuery)) {
    return false;
  }

  // A thread is a sub-conversation that branches off a conversation entry.
  // Mirrors the conversation table (minus model_key) but is scoped to a single
  // conversation and originates from a specific conversation entry.
  static constexpr char kCreateThreadTableQuery[] =
      "CREATE TABLE IF NOT EXISTS thread("
      "uuid TEXT PRIMARY KEY NOT NULL,"
      "conversation_uuid TEXT NOT NULL,"
      "origin_conversation_entry_uuid TEXT NOT NULL,"
      "type TEXT NOT NULL DEFAULT 'normal',"
      // Encrypted thread title string
      "title BLOB,"
      "total_tokens INTEGER NOT NULL,"
      "trimmed_tokens INTEGER NOT NULL)";
  CHECK(GetDB().IsSQLValid(kCreateThreadTableQuery));
  if (!GetDB().Execute(kCreateThreadTableQuery)) {
    return false;
  }

  // AssociatedContent is 1:many with Conversation for future-proofing when
  // we support multiple associated contents per conversation.
  static constexpr char kCreateAssociatedContentTableQuery[] =
      "CREATE TABLE IF NOT EXISTS associated_content("
      "uuid TEXT PRIMARY KEY NOT NULL,"
      "conversation_uuid TEXT NOT NULL,"
      // Encrypted associated content title string
      "title BLOB,"
      // Encrypted url string
      "url BLOB,"
      // Stores AssociatedContent.IsVideo. Future-proofed for multiple content
      // types 0 for regular content 1 for video.
      "content_type INTEGER NOT NULL,"
      // Encrypted string value of the content, so that conversations can be
      // continued.
      "last_contents BLOB,"
      // Don't need REAL for content_used_percentage since
      // we're never using decimal values.
      // UI expects 0 - 100 values.
      "content_used_percentage INTEGER NOT NULL,"
      // The conversation entry that this content is associated with.
      "conversation_entry_uuid TEXT NOT NULL)";
  CHECK(GetDB().IsSQLValid(kCreateAssociatedContentTableQuery));
  if (!GetDB().Execute(kCreateAssociatedContentTableQuery)) {
    return false;
  }

  // AKA ConversationTurn in mojom
  static constexpr char kCreateConversationEntryTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation_entry("
      "uuid TEXT PRIMARY KEY NOT NULL,"
      "conversation_uuid STRING NOT NULL,"
      // The thread this entry belongs to, if any. NULL for root entries.
      "thread_uuid TEXT,"
      "date INTEGER NOT NULL,"
      // Encrypted text string
      // TODO(petemill): move to event only
      "entry_text BLOB,"
      // Encrypted optional user-invisible override prompt
      "prompt BLOB,"
      "character_type INTEGER NOT NULL,"
      // editing_entry points to the ConversationEntry row that is being
      // edited. Edits can be sorted by date.
      "editing_entry_uuid TEXT,"
      "action_type INTEGER,"
      // Encrypted selected text
      "selected_text BLOB,"
      "model_key TEXT,"
      // Encrypted skill data
      // Note: Column name kept as 'smart_mode_data' for backward compatibility
      "smart_mode_data BLOB,"
      "is_near_verified INTEGER,"
      // When this entry or one of its edits last changed, on whichever device
      // changed it. NULL when unknown, and on edit rows. See
      // GetEntryModifiedTime().
      "modified_time INTEGER)";
  // TODO(petemill): Forking can be achieved by associating each
  // ConversationEntry with a parent ConversationEntry.
  // TODO(petemill): Store a model name with each entry to know when
  // a model was changed for a conversation, or for forking-by-model features.
  CHECK(GetDB().IsSQLValid(kCreateConversationEntryTableQuery));
  if (!GetDB().Execute(kCreateConversationEntryTableQuery)) {
    return false;
  }

  // TODO(petemill): Consider storing all conversation entry events in a
  // single table, with serialized data in protocol buffers format. If we need
  // to add search capability for the encrypted data, we could store some
  // generic embeddings in a separate table or column.

  static constexpr char kCreateConversationEntryTextTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation_entry_event_completion("
      "conversation_entry_uuid INTEGER NOT NULL,"
      "event_order INTEGER NOT NULL,"
      // encrypted event text string
      "text BLOB NOT NULL,"
      "PRIMARY KEY(conversation_entry_uuid, event_order)"
      ")";
  CHECK(GetDB().IsSQLValid(kCreateConversationEntryTextTableQuery));
  if (!GetDB().Execute(kCreateConversationEntryTextTableQuery)) {
    return false;
  }

  static constexpr char kCreateSearchQueriesTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation_entry_event_search_queries("
      "conversation_entry_uuid INTEGER NOT NULL,"
      "event_order INTEGER NOT NULL,"
      // encrypted delimited search query strings
      "queries BLOB NOT NULL,"
      "PRIMARY KEY(conversation_entry_uuid, event_order)"
      ")";
  CHECK(GetDB().IsSQLValid(kCreateSearchQueriesTableQuery));
  if (!GetDB().Execute(kCreateSearchQueriesTableQuery)) {
    return false;
  }

  static constexpr char kCreateWebSourcesTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation_entry_event_web_sources("
      "conversation_entry_uuid INTEGER NOT NULL,"
      "event_order INTEGER NOT NULL,"
      // encrypted serialized web source data
      "sources_serialized BLOB NOT NULL,"
      "PRIMARY KEY(conversation_entry_uuid, event_order)"
      ")";
  CHECK(GetDB().IsSQLValid(kCreateWebSourcesTableQuery));
  if (!GetDB().Execute(kCreateWebSourcesTableQuery)) {
    return false;
  }

  static constexpr char kCreateInlineSearchTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation_entry_event_inline_search("
      "conversation_entry_uuid INTEGER NOT NULL,"
      "event_order INTEGER NOT NULL,"
      // encrypted serialized inline search data
      "search_serialized BLOB NOT NULL,"
      "PRIMARY KEY(conversation_entry_uuid, event_order)"
      ")";
  CHECK(GetDB().IsSQLValid(kCreateInlineSearchTableQuery));
  if (!GetDB().Execute(kCreateInlineSearchTableQuery)) {
    return false;
  }

  static constexpr char kCreateToolUseEventsTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation_entry_event_tool_use("
      "conversation_entry_uuid INTEGER NOT NULL,"
      "event_order INTEGER NOT NULL,"
      // encrypted ToolUseEventProto data
      "tool_use_serialized BLOB NOT NULL,"
      "PRIMARY KEY(conversation_entry_uuid, event_order)"
      ")";
  CHECK(GetDB().IsSQLValid(kCreateToolUseEventsTableQuery));
  if (!GetDB().Execute(kCreateToolUseEventsTableQuery)) {
    return false;
  }

  static constexpr char kCreateUploadedFilesTableQuery[] =
      "CREATE TABLE IF NOT EXISTS conversation_entry_uploaded_files("
      "conversation_entry_uuid INTEGER NOT NULL,"
      "file_order INTEGER NOT NULL,"
      // encrypted filename
      "filename BLOB NOT NULL,"
      "filesize INTEGER NOT NULL,"
      // encrypted file byte data
      "data BLOB NOT NULL,"
      // mojom::UploadedFileType
      "type INTEGER NOT NULL,"
      // encrypted extracted text (nullable, for PDFs)
      "extracted_text BLOB DEFAULT NULL,"
      "PRIMARY KEY(conversation_entry_uuid, file_order)"
      ")";
  CHECK(GetDB().IsSQLValid(kCreateUploadedFilesTableQuery));
  if (!GetDB().Execute(kCreateUploadedFilesTableQuery)) {
    return false;
  }

  // Sync metadata table for AI Chat sync.
  static constexpr char kCreateSyncMetadataTableQuery[] =
      "CREATE TABLE IF NOT EXISTS ai_chat_sync_metadata("
      "storage_key TEXT PRIMARY KEY NOT NULL,"
      "value BLOB NOT NULL"
      ")";
  CHECK(GetDB().IsSQLValid(kCreateSyncMetadataTableQuery));
  if (!GetDB().Execute(kCreateSyncMetadataTableQuery)) {
    return false;
  }

  return true;
}

bool AIChatDatabase::ApplyRemoteConversationMetadata(
    mojom::ConversationPtr conversation,
    base::Time modified_time) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(conversation);
  CHECK(!conversation->uuid.empty());
  if (!LazyInit()) {
    return false;
  }

  // A later local change is stamped after the record.
  latest_modified_time_ = std::max(latest_modified_time_, modified_time);

  // Upsert by uuid: update the row in place, and insert only when there is
  // none. Chromium builds SQLite with SQLITE_OMIT_UPSERT, and INSERT OR REPLACE
  // would reset every column it doesn't name, whereas UPDATE keeps them.
  // Neither touches the entry or associated content rows, which sync as their
  // own records. Clearing is_sync_stub lists a stub that ApplyRemoteEntry
  // created ahead of this record.
  static constexpr char kUpdateConversationQuery[] =
      "UPDATE conversation SET title=?, model_key=?, total_tokens=?,"
      " trimmed_tokens=?, modified_time=?, is_sync_stub=0 WHERE uuid=?";
  static constexpr char kInsertConversationQuery[] =
      "INSERT INTO conversation"
      "  (title, model_key, total_tokens, trimmed_tokens, modified_time, uuid)"
      "  VALUES(?, ?, ?, ?, ?, ?)";
  // Both statements take the same parameters in the same order.
  auto bind = [&](sql::Statement& statement) {
    // Fail on an encryption error rather than bind NULL over the stored title.
    if (conversation->title.empty()) {
      statement.BindNull(0);
    } else if (!BindAndEncryptString(statement, 0, conversation->title)) {
      return false;
    }
    BindOptionalString(statement, 1, conversation->model_key);
    statement.BindInt64(2, conversation->total_tokens);
    statement.BindInt64(3, conversation->trimmed_tokens);
    BindModifiedTime(statement, 4, modified_time);
    statement.BindString(5, conversation->uuid);
    return true;
  };

  sql::Statement update_statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kUpdateConversationQuery));
  CHECK(update_statement.is_valid());
  if (!bind(update_statement)) {
    return false;
  }
  if (!update_statement.Run()) {
    DVLOG(0) << "Failed to update remote conversation: "
             << db_.GetErrorMessage();
    return false;
  }
  if (GetDB().GetLastChangeCount() > 0) {
    return true;
  }

  sql::Statement insert_statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kInsertConversationQuery));
  CHECK(insert_statement.is_valid());
  if (!bind(insert_statement)) {
    return false;
  }
  if (!insert_statement.Run()) {
    DVLOG(0) << "Failed to insert remote conversation: "
             << db_.GetErrorMessage();
    return false;
  }
  return true;
}

bool AIChatDatabase::ApplyRemoteEntry(
    std::string_view conversation_uuid,
    mojom::ConversationTurnPtr entry,
    base::Time modified_time,
    std::vector<mojom::AssociatedContentPtr> associated_content,
    std::vector<std::string> contents) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!conversation_uuid.empty());
  CHECK(entry);
  CHECK(entry->uuid.has_value() && !entry->uuid->empty());
  CHECK_EQ(associated_content.size(), contents.size());
  if (!LazyInit()) {
    return false;
  }

  sql::Transaction transaction(&GetDB());
  if (!transaction.Begin()) {
    DVLOG(0) << "Transaction cannot begin";
    return false;
  }

  // AddConversationEntry refuses to create an orphan entry, so make sure the
  // parent row exists first. An entry and its conversation metadata are
  // separate sync records and can arrive in either order: OR IGNORE leaves an
  // existing conversation untouched, and otherwise holds the entry in a stub
  // row that ApplyRemoteConversationMetadata fills in when the metadata
  // record arrives. Until then the stub is hidden from GetAllConversations(),
  // so it can't be shown, replied to, or uploaded with placeholder metadata.
  // GetConversationModifiedTime() reports a stub as no row, so the metadata
  // record is always written over it.
  static constexpr char kInsertStubConversationQuery[] =
      "INSERT OR IGNORE INTO conversation"
      "  (uuid, title, model_key, total_tokens, trimmed_tokens, is_sync_stub)"
      "  VALUES(?, NULL, NULL, 0, 0, 1)";
  sql::Statement stub_statement(
      GetDB().GetCachedStatement(SQL_FROM_HERE, kInsertStubConversationQuery));
  CHECK(stub_statement.is_valid());
  stub_statement.BindString(0, conversation_uuid);
  if (!stub_statement.Run()) {
    DVLOG(0) << "Failed to insert stub conversation: " << db_.GetErrorMessage();
    return false;
  }

  // Full-replace the entry: delete the existing row along with its event,
  // uploaded file, associated content and edit rows, then re-insert. Sync does
  // not carry edit revisions, so the only ones written back are those the
  // caller passes in |entry->edits|. Workspace content is device-local and
  // never synced, so its rows stay attached to the re-inserted entry. Threads
  // originating from the entry are preserved as well: a trivial remote
  // modification of the entry shouldn't clobber them, and when a
  // clobber-worthy remote edit does, the remote deletes the thread sync
  // entities, which removes them separately from this invocation.
  const std::string entry_uuid = *entry->uuid;
  if (!DeleteEntryAndOwnedRows(entry_uuid,
                               /*keep_workspace_content=*/true,
                               /*keep_threads=*/true)) {
    return false;
  }
  if (!AddConversationEntry(conversation_uuid, std::move(entry))) {
    return false;
  }

  // Re-add the synced associated content removed above, with the
  // caller-supplied texts. An empty list means the remote entry has none, and
  // the rows stay deleted.
  if (!associated_content.empty() &&
      !AddOrUpdateAssociatedContent(conversation_uuid,
                                    std::move(associated_content),
                                    std::move(contents))) {
    return false;
  }

  // AddConversationEntry() and AddOrUpdateAssociatedContent() are local write
  // paths that stamp a local time; replace it with the record's own time. A
  // later local change is stamped after the record.
  if (!SetEntryModifiedTime(entry_uuid, modified_time)) {
    return false;
  }
  latest_modified_time_ = std::max(latest_modified_time_, modified_time);

  return transaction.Commit();
}

base::Time AIChatDatabase::NextModifiedTime() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  latest_modified_time_ = std::max(
      base::Time::Now(), latest_modified_time_ + base::Microseconds(1));
  return latest_modified_time_;
}

bool AIChatDatabase::SetEntryModifiedTime(
    std::string_view conversation_entry_uuid,
    base::Time modified_time) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  static constexpr char kQuery[] =
      "UPDATE conversation_entry SET modified_time=?"
      " WHERE uuid=COALESCE("
      "  (SELECT editing_entry_uuid FROM conversation_entry WHERE uuid=?), ?)";
  sql::Statement statement(GetDB().GetCachedStatement(SQL_FROM_HERE, kQuery));
  CHECK(statement.is_valid());
  BindModifiedTime(statement, 0, modified_time);
  statement.BindString(1, conversation_entry_uuid);
  statement.BindString(2, conversation_entry_uuid);
  return statement.Run();
}

bool AIChatDatabase::GetAllSyncMetadata(syncer::MetadataBatch* metadata_batch) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return false;
  }
  DCHECK(metadata_batch);
  if (!GetAllEntityMetadata(metadata_batch)) {
    return false;
  }
  sync_pb::DataTypeState data_type_state;
  if (!GetDataTypeState(&data_type_state)) {
    return false;
  }
  metadata_batch->SetDataTypeState(data_type_state);
  return true;
}

bool AIChatDatabase::ClearAllEntityMetadata() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!LazyInit()) {
    return false;
  }
  sql::Statement s(
      GetDB().GetUniqueStatement("DELETE FROM ai_chat_sync_metadata"));
  return s.Run();
}

bool AIChatDatabase::UpdateEntityMetadata(
    syncer::DataType data_type,
    const std::string& storage_key,
    const sync_pb::EntityMetadata& metadata) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DCHECK_EQ(data_type, syncer::AI_CHAT_CONVERSATION);
  DCHECK(!storage_key.empty());
  if (!LazyInit()) {
    return false;
  }
  sql::Statement s(
      GetDB().GetUniqueStatement("INSERT OR REPLACE INTO ai_chat_sync_metadata "
                                 "(storage_key, value) VALUES(?, ?)"));
  s.BindString(0, storage_key);
  s.BindString(1, metadata.SerializeAsString());
  return s.Run();
}

bool AIChatDatabase::ClearEntityMetadata(syncer::DataType data_type,
                                         const std::string& storage_key) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DCHECK_EQ(data_type, syncer::AI_CHAT_CONVERSATION);
  DCHECK(!storage_key.empty());
  if (!LazyInit()) {
    return false;
  }
  sql::Statement s(GetDB().GetUniqueStatement(
      "DELETE FROM ai_chat_sync_metadata WHERE storage_key=?"));
  s.BindString(0, storage_key);
  return s.Run();
}

bool AIChatDatabase::UpdateDataTypeState(
    syncer::DataType data_type,
    const sync_pb::DataTypeState& data_type_state) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DCHECK_EQ(data_type, syncer::AI_CHAT_CONVERSATION);
  if (!LazyInit()) {
    return false;
  }
  // Store in meta table as the init creates it.
  sql::MetaTable meta_table;
  if (!meta_table.Init(&GetDB(), kCurrentDatabaseVersion,
                       kCompatibleDatabaseVersionNumber)) {
    return false;
  }
  return meta_table.SetValue(kAIChatDataTypeStateKey,
                             data_type_state.SerializeAsString());
}

bool AIChatDatabase::ClearDataTypeState(syncer::DataType data_type) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  DCHECK_EQ(data_type, syncer::AI_CHAT_CONVERSATION);
  if (!LazyInit()) {
    return false;
  }
  sql::MetaTable meta_table;
  if (!meta_table.Init(&GetDB(), kCurrentDatabaseVersion,
                       kCompatibleDatabaseVersionNumber)) {
    return false;
  }
  return meta_table.DeleteKey(kAIChatDataTypeStateKey);
}

bool AIChatDatabase::GetAllEntityMetadata(
    syncer::MetadataBatch* metadata_batch) {
  DCHECK(metadata_batch);
  sql::Statement s(GetDB().GetUniqueStatement(
      "SELECT storage_key, value FROM ai_chat_sync_metadata"));
  while (s.Step()) {
    std::string storage_key = s.ColumnString(0);
    std::string_view serialized_metadata = s.ColumnStringView(1);
    auto entity_metadata = std::make_unique<sync_pb::EntityMetadata>();
    if (!entity_metadata->ParseFromString(serialized_metadata)) {
      DLOG(WARNING) << "Failed to deserialize AI_CHAT_CONVERSATION "
                       "sync_pb::EntityMetadata.";
      return false;
    }
    metadata_batch->AddMetadata(storage_key, std::move(entity_metadata));
  }
  return true;
}

bool AIChatDatabase::GetDataTypeState(sync_pb::DataTypeState* state) {
  sql::MetaTable meta_table;
  if (!meta_table.Init(&GetDB(), kCurrentDatabaseVersion,
                       kCompatibleDatabaseVersionNumber)) {
    return false;
  }
  std::string serialized_state;
  if (!meta_table.GetValue(kAIChatDataTypeStateKey, &serialized_state)) {
    *state = sync_pb::DataTypeState();
    return true;
  }
  return state->ParseFromString(serialized_state);
}

}  // namespace ai_chat
