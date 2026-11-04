// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/core/browser/ai_chat_database.h"

#include <stdint.h>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/containers/extend.h"
#include "base/containers/flat_set.h"
#include "base/containers/to_vector.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/path_service.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "brave/components/ai_chat/core/browser/test_utils.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/test_utils.h"
#include "components/os_crypt/async/browser/test_utils.h"
#include "components/sync/model/in_memory_metadata_change_list.h"
#include "components/sync/model/metadata_batch.h"
#include "components/sync/protocol/data_type_state.pb.h"
#include "components/sync/protocol/entity_metadata.pb.h"
#include "mojo/public/cpp/bindings/clone_traits.h"
#include "sql/init_status.h"
#include "sql/meta_table.h"
#include "sql/statement.h"
#include "sql/test/test_helpers.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

namespace ai_chat {

namespace {

// Matches the result of GetConversationModifiedTime() or
// GetEntryModifiedTime() for a row whose modified time is |time|.
MATCHER_P(IsModifiedAt, time, "") {
  return arg && arg->exists() && arg->time() == time;
}

// Matches the result of GetConversationModifiedTime() or
// GetEntryModifiedTime() for no such row, or a stub conversation.
MATCHER(IsNoRow, "") {
  return arg && !arg->exists();
}

// Every table whose rows belong to a single conversation_entry row.
constexpr auto kEntryChildTables = std::to_array<const char*>({
    "associated_content",
    "conversation_entry_event_completion",
    "conversation_entry_event_search_queries",
    "conversation_entry_event_web_sources",
    "conversation_entry_event_inline_search",
    "conversation_entry_event_tool_use",
    "conversation_entry_uploaded_files",
});

mojom::ConversationEntryEventPtr CreateInlineSearchEvent() {
  return mojom::ConversationEntryEvent::NewInlineSearchEvent(
      mojom::InlineSearchEvent::New("inline query", R"({"results": []})"));
}

mojom::ConversationEntryEventPtr CreateToolUseEvent() {
  return mojom::ConversationEntryEvent::NewToolUseEvent(
      mojom::ToolUseEvent::New("test_tool", "tool_id_1", R"({"a": 1})",
                               std::nullopt, std::nullopt, nullptr, false));
}

mojom::ConversationEntryEventPtr CreateWebSourcesEvent() {
  std::vector<mojom::WebSourcePtr> sources;
  sources.push_back(mojom::WebSource::New("source", GURL("https://a.com"),
                                          GURL("https://a.com/favicon.ico"),
                                          std::nullopt, std::nullopt));
  return mojom::ConversationEntryEvent::NewSourcesEvent(
      mojom::WebSourcesEvent::New(std::move(sources),
                                  std::vector<std::string>{}));
}

mojom::ConversationTurnPtr CreateQueryEntry(std::string_view uuid) {
  auto entry = mojom::ConversationTurn::New();
  entry->uuid = std::string(uuid);
  entry->character_type = mojom::CharacterType::HUMAN;
  entry->action_type = mojom::ActionType::QUERY;
  entry->text = "Hello";
  entry->created_time = base::Time::Now();
  return entry;
}

// One page's content, attached to the entry "entry-1".
std::vector<mojom::AssociatedContentPtr> CreatePageContent() {
  std::vector<mojom::AssociatedContentPtr> content;
  content.push_back(mojom::AssociatedContent::New(
      "ac-1", mojom::ContentType::PageContent, "page title", 1,
      GURL("https://example.com"), 50, "entry-1", false));
  return content;
}

std::vector<mojom::UploadedFilePtr> CreateUploadedFile() {
  std::vector<mojom::UploadedFilePtr> files;
  files.push_back(
      mojom::UploadedFile::New("file.png", 3, std::vector<uint8_t>{1, 2, 3},
                               mojom::UploadedFileType::kImage, std::nullopt));
  return files;
}

}  // namespace

class AIChatDatabaseTest : public testing::Test,
                           public testing::WithParamInterface<bool> {
 public:
  AIChatDatabaseTest() = default;

  void SetUp() override {
    CHECK(temp_directory_.CreateUniqueTempDir());
    os_crypt_ = os_crypt_async::GetTestOSCryptAsyncForTesting(
        /*is_sync_for_unittests=*/true);

    base::test::TestFuture<scoped_refptr<os_crypt_async::Encryptor>> future;
    os_crypt_->GetInstance(future.GetCallback());
    db_ = std::make_unique<AIChatDatabase>(db_file_path(), future.Take());

    if (GetParam()) {
      db_->DeleteAllData();
    }
  }

  void TearDown() override {
    // Verify that the db was init successfully and not using default return
    // values.
    EXPECT_TRUE(IsInitOk());

    db_.reset();
    CHECK(temp_directory_.Delete());
  }

  bool IsInitOk() {
    return (db_->db_init_status_.has_value() &&
            db_->db_init_status_.value() == sql::InitStatus::INIT_OK);
  }

  base::FilePath db_file_path() {
    return temp_directory_.GetPath().AppendASCII("ai_chat");
  }

  // Row count of each child table, optionally restricted to the rows owned by
  // |entry_uuid|. Counted directly because orphaned child rows cannot be
  // reached through the read API.
  std::map<std::string, int> CountChildRows(std::string_view entry_uuid = "") {
    std::map<std::string, int> counts;
    for (const char* table : kEntryChildTables) {
      sql::Statement statement(db_->GetDB().GetUniqueStatement(absl::StrFormat(
          "SELECT COUNT(*) FROM %s%s", table,
          entry_uuid.empty() ? "" : " WHERE conversation_entry_uuid=?")));
      CHECK(statement.is_valid());
      if (!entry_uuid.empty()) {
        statement.BindString(0, entry_uuid);
      }
      CHECK(statement.Step());
      counts[table] = statement.ColumnInt(0);
    }
    return counts;
  }

  void ExpectNoChildRows(std::string_view entry_uuid = "") {
    for (const auto& [table, count] : CountChildRows(entry_uuid)) {
      EXPECT_EQ(count, 0) << table << " for entry '" << entry_uuid << "'";
    }
  }

  // Persists a conversation with associated content, an uploaded file, one
  // event of every persisted kind, and an edit of the response carrying a copy
  // of those events plus its own uploaded file. Returns the persisted history.
  std::vector<mojom::ConversationTurnPtr> AddConversationWithEveryChildRow(
      const std::string& conversation_uuid,
      const std::string& edit_uuid) {
    auto history = CreateSampleChatHistory(1u, /*future_hours=*/0,
                                           /*num_uploaded_files_per_query=*/1u);
    auto& response = history[1];
    response->events->push_back(CreateWebSourcesEvent());
    response->events->push_back(CreateInlineSearchEvent());
    response->events->push_back(CreateToolUseEvent());

    // The assistant edit path clones the turn's events into the edit.
    auto edit = response->Clone();
    edit->uuid = edit_uuid;
    edit->uploaded_files = CreateUploadedFile();
    response->edits = std::vector<mojom::ConversationTurnPtr>{};
    response->edits->push_back(std::move(edit));

    std::vector<mojom::AssociatedContentPtr> associated_content;
    associated_content.push_back(mojom::AssociatedContent::New(
        "content", mojom::ContentType::PageContent, "page title", 1,
        GURL("https://example.com/page"), 62, history[0]->uuid.value(), false));
    auto metadata = mojom::Conversation::New(
        conversation_uuid, "title", base::Time::Now(), true, std::nullopt, 0, 0,
        false, std::move(associated_content));

    CHECK(db_->AddConversation(std::move(metadata), {"Page contents"},
                               history[0]->Clone()));
    CHECK(db_->AddConversationEntry(conversation_uuid, response->Clone()));
    return history;
  }

  // Names of the tables holding any rows, other than sql::MetaTable's.
  std::vector<std::string> TablesWithRows() {
    std::vector<std::string> tables;
    sql::Statement names(db_->GetDB().GetUniqueStatement(
        "SELECT name FROM sqlite_master WHERE type='table' AND name!='meta'"));
    CHECK(names.is_valid());
    while (names.Step()) {
      std::string table = names.ColumnString(0);
      sql::Statement count(db_->GetDB().GetUniqueStatement(
          absl::StrFormat("SELECT COUNT(*) FROM %s", table)));
      CHECK(count.Step());
      if (count.ColumnInt(0) > 0) {
        tables.push_back(std::move(table));
      }
    }
    return tables;
  }

  void SetEditingEntryUuid(std::string_view entry_uuid,
                           std::string_view edit_uuid) {
    sql::Statement statement(db_->GetDB().GetUniqueStatement(
        "UPDATE conversation_entry SET editing_entry_uuid=? WHERE uuid=?"));
    CHECK(statement.is_valid());
    statement.BindString(0, edit_uuid);
    statement.BindString(1, entry_uuid);
    CHECK(statement.Run());
  }

  // Inserts a completion event row that no conversation_entry row owns.
  bool InsertOrphanCompletion(std::string_view entry_uuid, int event_order) {
    sql::Statement statement(db_->GetDB().GetUniqueStatement(
        "INSERT INTO conversation_entry_event_completion"
        " (conversation_entry_uuid, event_order, text) VALUES(?, ?, X'00')"));
    statement.BindString(0, entry_uuid);
    statement.BindInt(1, event_order);
    return statement.Run();
  }

 protected:
  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::ScopedTempDir temp_directory_;
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  std::unique_ptr<AIChatDatabase> db_;
};

INSTANTIATE_TEST_SUITE_P(
    ,
    AIChatDatabaseTest,
    // Run all tests with the initial schema and the schema created
    // after calling DeleteAllData, to verify the schemas are the same
    // and no tables are missing or different.
    ::testing::Bool(),
    [](const testing::TestParamInfo<AIChatDatabaseTest::ParamType>& info) {
      return absl::StrFormat("DropTablesFirst_%s", info.param ? "Yes" : "No");
    });

// Functions tested:
// - AddConversation
// - GetAllConversations
// - GetConversationData
// - AddConversationEntry
// - DeleteConversationEntry
// - DeleteConversation
TEST_P(AIChatDatabaseTest, AddAndGetConversationAndEntries) {
  auto now = base::Time::Now();

  // Do this for both associated content and non-associated content
  for (bool has_content : {true, false}) {
    SCOPED_TRACE(testing::Message() << (has_content ? "With" : "Without")
                                    << " associated content");
    const std::string uuid = has_content ? "first" : "second";
    const std::string content_uuid = "content";

    // Persist the first entry (and get the response ready)
    auto history = CreateSampleChatHistory(1u);
    // Edit the prompt to show that the prompt is persisted
    history[0]->prompt = "first entry prompt";
    // Add skill data to test skill persistence
    history[0]->skill =
        mojom::SkillEntry::New("test", "This is a test skill prompt");
    history[1]->near_verification_status =
        mojom::NEARVerificationStatus::New(true);

    // Create the conversation metadata which gets persisted
    // when the first entry is asked to be persisted.
    // Put an incorrect time value to show that the time from the
    // mojom::Conversation is not persisted and instead is taken from the most
    // recent entry.
    const GURL page_url = GURL("https://example.com/page");
    const std::vector<std::string> expected_contents = {"Page contents"};
    std::vector<mojom::AssociatedContentPtr> associated_content;
    if (has_content) {
      associated_content.push_back(mojom::AssociatedContent::New(
          content_uuid, mojom::ContentType::PageContent, "page title", 1,
          page_url, 62, history.front()->uuid.value(), false));
    }
    const mojom::ConversationPtr metadata = mojom::Conversation::New(
        uuid, "title", now - base::Hours(2), true, std::nullopt, 0, 0, false,
        std::move(associated_content));

    EXPECT_TRUE(db_->AddConversation(
        metadata->Clone(),
        has_content ? expected_contents : std::vector<std::string>(),
        history[0]->Clone()));

    // Test getting the conversation metadata
    std::vector<mojom::ConversationPtr> conversations =
        db_->GetAllConversations();
    ASSERT_EQ(conversations.size(), has_content ? 1u : 2u);
    auto& conversation = has_content ? conversations[0] : conversations[1];
    ExpectConversationEquals(FROM_HERE, conversation, metadata);
    EXPECT_EQ(conversation->updated_time, history.front()->created_time);
    EXPECT_TRUE(conversation->has_content);

    // Persist the response entry
    EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));

    // Test getting the conversation entries
    mojom::ConversationArchivePtr result = db_->GetConversationData(uuid);
    ASSERT_TRUE(result);
    ExpectConversationHistoryEquals(FROM_HERE, result->entries, history);
    ASSERT_EQ(result->entries.size(), history.size());

    // Verify skill data was persisted correctly
    ASSERT_TRUE(result->entries[0]->skill);
    EXPECT_EQ(result->entries[0]->skill->shortcut, "test");
    EXPECT_EQ(result->entries[0]->skill->prompt, "This is a test skill prompt");

    // Verify near_verification_status was persisted correctly
    EXPECT_FALSE(result->entries[0]->near_verification_status);
    ASSERT_TRUE(result->entries[1]->near_verification_status);
    EXPECT_TRUE(result->entries[1]->near_verification_status->verified);

    ASSERT_EQ(result->associated_content.size(), has_content ? 1u : 0u);
    if (has_content) {
      EXPECT_EQ(result->associated_content[0]->content_uuid, content_uuid);
      EXPECT_EQ(result->associated_content[0]->content, expected_contents[0]);
    }

    // Add another pair of entries
    auto next_history = CreateSampleChatHistory(1u, 1);
    EXPECT_TRUE(db_->AddConversationEntry(uuid, next_history[0]->Clone()));
    EXPECT_TRUE(db_->AddConversationEntry(uuid, next_history[1]->Clone()));

    // Verify all entries are returned
    mojom::ConversationArchivePtr result_2 = db_->GetConversationData(uuid);
    ASSERT_TRUE(result_2);
    for (auto& entry : next_history) {
      history.push_back(std::move(entry));
    }
    ExpectConversationHistoryEquals(FROM_HERE, result_2->entries, history);
    ASSERT_EQ(result_2->entries.size(), history.size());

    // Verify metadata now has new model key
    conversations = db_->GetAllConversations();
    ASSERT_EQ(conversations.size(), has_content ? 1u : 2u);
    ExpectConversationEquals(
        FROM_HERE, has_content ? conversations[0] : conversations[1], metadata);

    // Edits (delete, re-add and check edit re-construction)

    // Delete the last response
    EXPECT_TRUE(
        db_->DeleteConversationEntry(result_2->entries.back()->uuid.value()));

    // Verify the last entry is gone
    history.pop_back();
    mojom::ConversationArchivePtr result_3 = db_->GetConversationData(uuid);
    ASSERT_TRUE(result_3);
    ExpectConversationHistoryEquals(FROM_HERE, result_3->entries, history);
    ASSERT_EQ(result_3->entries.size(), history.size());

    // Add an edit to the last query
    {
      auto& last_query = result_3->entries.back();
      last_query->edits = std::vector<mojom::ConversationTurnPtr>{};
      last_query->edits->emplace_back(mojom::ConversationTurn::New(
          base::Uuid::GenerateRandomV4().AsLowercaseString(),
          std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
          mojom::ActionType::QUERY, "edited query 1", std::nullopt /* prompt */,
          std::nullopt /* selected_text */, std::nullopt /* events */,
          base::Time::Now() + base::Minutes(121), std::nullopt /* edits */,
          std::nullopt /* uploaded_files */, nullptr /* skill */,
          false /* from_brave_search_SERP */, std::nullopt /* model_key */,
          nullptr /* near_verification_status */,
          std::vector<std::string>{} /* child_thread_uuids */));
      EXPECT_TRUE(db_->DeleteConversationEntry(last_query->uuid.value()));
      EXPECT_TRUE(db_->AddConversationEntry(uuid, last_query->Clone()));
    }
    // Verify the edit is persisted
    mojom::ConversationArchivePtr result_4 = db_->GetConversationData(uuid);
    ASSERT_TRUE(result_4);
    ExpectConversationHistoryEquals(FROM_HERE, result_4->entries,
                                    result_3->entries);
    ASSERT_EQ(result_4->entries.size(), result_3->entries.size());

    // Add another edit to test multiple edits for the same turn
    {
      auto& last_query = result_4->entries.back();
      last_query->edits->emplace_back(mojom::ConversationTurn::New(
          base::Uuid::GenerateRandomV4().AsLowercaseString(),
          std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
          mojom::ActionType::QUERY, "edited query 2", std::nullopt /* prompt */,
          std::nullopt /* selected_text */, std::nullopt /* events */,
          base::Time::Now() + base::Minutes(122), std::nullopt /* edits */,
          std::nullopt /* uploaded_files */, nullptr /* skill */,
          false /* from_brave_search_SERP */, std::nullopt /* model_key */,
          nullptr /* near_verification_status */,
          std::vector<std::string>{} /* child_thread_uuids */));
      EXPECT_TRUE(db_->DeleteConversationEntry(last_query->uuid.value()));
      EXPECT_TRUE(db_->AddConversationEntry(uuid, last_query->Clone()));
    }
    // Verify multiple edits are persisted
    mojom::ConversationArchivePtr result_5 = db_->GetConversationData(uuid);
    ASSERT_TRUE(result_5);
    ExpectConversationHistoryEquals(FROM_HERE, result_5->entries,
                                    result_4->entries);
  }

  // Test deleting conversation (after loop so that we can test conversation
  // entry selection with multiple conversations in the database).
  EXPECT_TRUE(db_->DeleteConversation("second"));
  // Verify no data for deleted conversation
  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData("second");
  EXPECT_EQ(conversation_data->entries.size(), 0u);
  EXPECT_EQ(conversation_data->associated_content.size(), 0u);
  // Verify deleted conversation metadata not returned
  std::vector<mojom::ConversationPtr> conversations =
      db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->uuid, "first");
  // Verify there's still data for other conversations
  mojom::ConversationArchivePtr conversation_data_2 =
      db_->GetConversationData("first");
  EXPECT_GT(conversation_data_2->entries.size(), 0u);
  EXPECT_EQ(conversation_data_2->associated_content.size(), 1u);
  // Delete last conversation
  EXPECT_TRUE(db_->DeleteConversation("first"));
  conversations = db_->GetAllConversations();
  EXPECT_EQ(conversations.size(), 0u);
}

// An edit is a conversation_entry row of its own which owns its own events and
// uploaded files, so deleting the entry it edits has to delete those too.
TEST_P(AIChatDatabaseTest, DeleteConversationEntryDeletesEditChildRows) {
  const std::string conversation_uuid = "delete_entry";
  const std::string edit_uuid = "edit-uuid";
  auto history = AddConversationWithEveryChildRow(conversation_uuid, edit_uuid);

  auto edit_rows = CountChildRows(edit_uuid);
  EXPECT_EQ(edit_rows["conversation_entry_event_completion"], 2);
  EXPECT_EQ(edit_rows["conversation_entry_event_search_queries"], 1);
  EXPECT_EQ(edit_rows["conversation_entry_event_web_sources"], 1);
  EXPECT_EQ(edit_rows["conversation_entry_event_inline_search"], 1);
  EXPECT_EQ(edit_rows["conversation_entry_event_tool_use"], 1);
  EXPECT_EQ(edit_rows["conversation_entry_uploaded_files"], 1);

  ASSERT_TRUE(db_->DeleteConversationEntry(history[1]->uuid.value()));
  ExpectNoChildRows(edit_uuid);
  ExpectNoChildRows(history[1]->uuid.value());

  // Deleting the only remaining entry should leave nothing behind.
  ASSERT_TRUE(db_->DeleteConversationEntry(history[0]->uuid.value()));
  ExpectNoChildRows();
  EXPECT_EQ(db_->GetConversationData(conversation_uuid)->entries.size(), 0u);
}

// Entry uuids come from the caller, so a cycle of edit references can't be
// ruled out. Deleting has to terminate rather than follow it forever.
TEST_P(AIChatDatabaseTest, DeleteConversationEntryWithCyclicEdit) {
  const std::string conversation_uuid = "cyclic_edit";
  const std::string edit_uuid = "edit-uuid";
  auto history = AddConversationWithEveryChildRow(conversation_uuid, edit_uuid);
  SetEditingEntryUuid(history[1]->uuid.value(), edit_uuid);

  ASSERT_TRUE(db_->DeleteConversationEntry(history[1]->uuid.value()));
  ExpectNoChildRows(edit_uuid);
  ExpectNoChildRows(history[1]->uuid.value());
}

TEST_P(AIChatDatabaseTest, DeleteConversationDeletesAllChildRows) {
  const std::string conversation_uuid = "delete_conversation";
  AddConversationWithEveryChildRow(conversation_uuid, "edit-uuid");

  ASSERT_TRUE(db_->DeleteConversation(conversation_uuid));
  ExpectNoChildRows();
  EXPECT_EQ(db_->GetAllConversations().size(), 0u);
}

TEST_P(AIChatDatabaseTest, ConversationThreadEntries) {
  const std::string uuid = "thread_test";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "thread test", base::Time::Now(), true, std::nullopt, 0, 0, false,
      std::vector<mojom::AssociatedContentPtr>());

  auto history = CreateSampleChatHistory(2u);
  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));

  const std::string thread_uuid = "thread_1";
  history[2]->thread_uuid = thread_uuid;
  history[3]->thread_uuid = thread_uuid;
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[2]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[3]->Clone()));

  // Persist the thread metadata, originating from the first entry
  auto thread = mojom::Thread::New(thread_uuid, uuid, history[0]->uuid.value(),
                                   1000, 500, 0);
  EXPECT_TRUE(db_->AddConversationThread(thread->Clone()));

  auto conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  ASSERT_EQ(conversation_data->entries.size(), 2u);
  for (const auto& entry : conversation_data->entries) {
    EXPECT_NE(entry->uuid, history[2]->uuid);
    EXPECT_NE(entry->uuid, history[3]->uuid);
  }

  // Verify the thread metadata and entry count are returned with the
  // conversation data, and the thread uuid is attached to the origin entry
  ASSERT_EQ(conversation_data->threads.size(), 1u);
  EXPECT_EQ(conversation_data->threads[0]->uuid, thread_uuid);
  EXPECT_EQ(conversation_data->threads[0]->conversation_uuid, uuid);
  EXPECT_EQ(conversation_data->threads[0]->origin_conversation_entry_uuid,
            history[0]->uuid.value());
  EXPECT_EQ(conversation_data->threads[0]->total_tokens, 1000u);
  EXPECT_EQ(conversation_data->threads[0]->trimmed_tokens, 500u);
  EXPECT_EQ(conversation_data->threads[0]->entry_count, 2u);
  EXPECT_EQ(conversation_data->entries[0]->child_thread_uuids,
            std::vector<std::string>{thread_uuid});
  EXPECT_TRUE(conversation_data->entries[1]->child_thread_uuids.empty());

  auto thread_entries = db_->GetConversationThreadEntries(thread_uuid);
  ASSERT_EQ(thread_entries.size(), 2u);
  EXPECT_EQ(thread_entries[0]->uuid, history[2]->uuid);
  EXPECT_EQ(thread_entries[1]->uuid, history[3]->uuid);
  EXPECT_EQ(thread_entries[0]->thread_uuid, thread_uuid);
  EXPECT_EQ(thread_entries[1]->thread_uuid, thread_uuid);

  // Deleting the conversation also deletes its thread metadata rows
  EXPECT_TRUE(db_->DeleteConversation(uuid));
  auto deleted_conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(deleted_conversation_data);
  EXPECT_TRUE(deleted_conversation_data->threads.empty());
}

// Deleting an entry which is a thread's origin also deletes the thread row and
// the thread's entries, transitively including their edits and owned rows.
TEST_P(AIChatDatabaseTest, DeleteConversationEntryRemovesOriginatingThreads) {
  const std::string uuid = "thread_cascade_delete";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "thread cascade delete", base::Time::Now(), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  // Two root question/answer pairs, with a thread branching off each answer.
  auto root_history = CreateSampleChatHistory(2u);
  ASSERT_TRUE(
      db_->AddConversation(metadata->Clone(), {}, root_history[0]->Clone()));
  for (size_t i = 1; i < root_history.size(); i++) {
    ASSERT_TRUE(db_->AddConversationEntry(uuid, root_history[i]->Clone()));
  }

  const std::string thread_uuid = "thread_1";
  const std::string other_thread_uuid = "thread_2";
  ASSERT_TRUE(db_->AddConversationThread(mojom::Thread::New(
      thread_uuid, uuid, root_history[1]->uuid.value(), 0, 0, 0)));
  ASSERT_TRUE(db_->AddConversationThread(mojom::Thread::New(
      other_thread_uuid, uuid, root_history[3]->uuid.value(), 0, 0, 0)));

  // Each thread owns its own question/answer pair.
  auto thread_entries = CreateSampleChatHistory(1u);
  auto other_thread_entries = CreateSampleChatHistory(1u);
  for (auto& entry : thread_entries) {
    entry->thread_uuid = thread_uuid;
    ASSERT_TRUE(db_->AddConversationEntry(uuid, entry->Clone()));
  }
  for (auto& entry : other_thread_entries) {
    entry->thread_uuid = other_thread_uuid;
    ASSERT_TRUE(db_->AddConversationEntry(uuid, entry->Clone()));
  }

  // Deleting the second answer removes its thread and that thread's entries,
  // including their owned rows. The other thread is untouched.
  ASSERT_TRUE(db_->DeleteConversationEntry(root_history[3]->uuid.value()));
  ExpectNoChildRows(root_history[3]->uuid.value());
  for (const auto& entry : other_thread_entries) {
    ExpectNoChildRows(entry->uuid.value());
  }
  EXPECT_TRUE(db_->GetConversationThreadEntries(other_thread_uuid).empty());

  // The other thread must be untouched: its metadata and entries (with their
  // owned rows, including events) survive the delete.
  auto surviving_thread_entries =
      db_->GetConversationThreadEntries(thread_uuid);
  ASSERT_EQ(surviving_thread_entries.size(), 2u);
  EXPECT_EQ(surviving_thread_entries[0]->uuid, thread_entries[0]->uuid);
  EXPECT_EQ(surviving_thread_entries[1]->uuid, thread_entries[1]->uuid);
  ASSERT_TRUE(surviving_thread_entries[1]->events.has_value());
  EXPECT_FALSE(surviving_thread_entries[1]->events->empty());

  auto conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  ASSERT_EQ(conversation_data->threads.size(), 1u);
  EXPECT_EQ(conversation_data->threads[0]->uuid, thread_uuid);
  ASSERT_EQ(conversation_data->entries.size(), 3u);
  for (const auto& entry : conversation_data->entries) {
    EXPECT_NE(entry->uuid, root_history[3]->uuid);
  }

  // Deleting the first answer also removes its thread and its entries.
  ASSERT_TRUE(db_->DeleteConversationEntry(root_history[1]->uuid.value()));
  for (const auto& entry : thread_entries) {
    ExpectNoChildRows(entry->uuid.value());
  }
  EXPECT_TRUE(db_->GetConversationThreadEntries(thread_uuid).empty());
  conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  EXPECT_TRUE(conversation_data->threads.empty());
  ASSERT_EQ(conversation_data->entries.size(), 2u);
  for (const auto& entry : conversation_data->entries) {
    EXPECT_NE(entry->uuid, root_history[1]->uuid);
  }
}

TEST_P(AIChatDatabaseTest, WebSourcesEvent) {
  const std::string uuid = "first";
  const GURL page_url = GURL("https://example.com/page");
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  // Test 2 entries to verify they are recorded against different entries
  auto history = CreateSampleChatHistory(2u);
  {
    std::vector<mojom::WebSourcePtr> sources_first;
    sources_first.emplace_back(
        mojom::WebSource::New("title1", GURL("https://example.com/source1"),
                              GURL("https://www.example.com/source1favicon"),
                              std::nullopt, std::nullopt));
    sources_first.emplace_back(
        mojom::WebSource::New("title2", GURL("https://example.com/source2"),
                              GURL("https://www.example.com/source2favicon"),
                              std::nullopt, std::nullopt));

    std::vector<mojom::WebSourcePtr> sources_second;
    sources_second.emplace_back(
        mojom::WebSource::New("2title1", GURL("https://2example.com/source1"),
                              GURL("https://www.2example.com/source1favicon"),
                              std::nullopt, std::nullopt));
    sources_second.emplace_back(
        mojom::WebSource::New("2title2", GURL("https://2example.com/source2"),
                              GURL("https://www.2example.com/source2favicon"),
                              std::nullopt, std::nullopt));

    history[1]->events->emplace_back(
        mojom::ConversationEntryEvent::NewSourcesEvent(
            mojom::WebSourcesEvent::New(std::move(sources_first),
                                        std::vector<std::string>())));
    history[3]->events->emplace_back(
        mojom::ConversationEntryEvent::NewSourcesEvent(
            mojom::WebSourcesEvent::New(std::move(sources_second),
                                        std::vector<std::string>())));
  }

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[2]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[3]->Clone()));
  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);
}

TEST_P(AIChatDatabaseTest, WebSourcesEvent_Invalid) {
  // More invalid cases are tested in ../common/proto_conversion_unittest.cc
  const std::string uuid = "first";
  const GURL page_url = GURL("https://example.com/page");
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  // Test 2 entries to verify they are recorded against different entries. Make
  // some entries invalid to verify they are not persisted.
  // Test an additional entry with a sources even but no items.
  auto history = CreateSampleChatHistory(3u);
  {
    std::vector<mojom::WebSourcePtr> sources_first;
    sources_first.emplace_back(mojom::WebSource::New(
        "title1", GURL(""), GURL("https://www.example.com/source1favicon"),
        std::nullopt, std::nullopt));
    sources_first.emplace_back(
        mojom::WebSource::New("title2", GURL("https://example.com/source2"),
                              GURL("https://www.example.com/source2favicon"),
                              std::nullopt, std::nullopt));

    std::vector<mojom::WebSourcePtr> sources_second;
    sources_second.emplace_back(
        mojom::WebSource::New("2title1", GURL("https://2example.com/source1"),
                              GURL("https://www.2example.com/source1favicon"),
                              std::nullopt, std::nullopt));
    sources_second.emplace_back(
        mojom::WebSource::New("2title2", GURL("https://2example.com/source2"),
                              GURL(""), std::nullopt, std::nullopt));

    history[1]->events->emplace_back(
        mojom::ConversationEntryEvent::NewSourcesEvent(
            mojom::WebSourcesEvent::New(std::move(sources_first),
                                        std::vector<std::string>())));
    history[3]->events->emplace_back(
        mojom::ConversationEntryEvent::NewSourcesEvent(
            mojom::WebSourcesEvent::New(std::move(sources_second),
                                        std::vector<std::string>())));
    history[5]->events->emplace_back(
        mojom::ConversationEntryEvent::NewSourcesEvent(
            mojom::WebSourcesEvent::New()));
  }

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[2]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[3]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[4]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[5]->Clone()));

  // Update expected data to remove the invalid sources
  history[1]->events->back()->get_sources_event()->sources.erase(
      history[1]->events->back()->get_sources_event()->sources.begin());
  history[3]->events->back()->get_sources_event()->sources.pop_back();
  history[5]->events->pop_back();

  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);
}

TEST_P(AIChatDatabaseTest, ToolUseEvent) {
  const std::string uuid = "first";
  const GURL page_url = GURL("https://example.com/page");
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  // Test 2 entries to verify they are recorded against different entries
  auto history = CreateSampleChatHistory(2u);
  {
    auto tool_event_first = mojom::ToolUseEvent::New(
        "test_tool", "tool_id_123", R"({
      "param1": "value1",
      "param2": 42,
      "param3": true
    })",
        std::vector<mojom::ContentBlockPtr>(), std::nullopt, nullptr, false);

    tool_event_first->output->emplace_back(
        mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("This is a text response")));
    tool_event_first->output->emplace_back(
        mojom::ContentBlock::NewImageContentBlock(mojom::ImageContentBlock::New(
            GURL("data:image/"
                 "png;base64,"
                 "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+"
                 "A8AAQUBAScY42YAAAAASUVORK5CYII="))));

    auto tool_event_second = mojom::ToolUseEvent::New(
        "test_tool_2", "tool_id_456", R"({
      "param1": "value2",
      "param2": 43,
      "param3": false
    })",
        std::vector<mojom::ContentBlockPtr>(), std::nullopt, nullptr, false);

    tool_event_second->output->emplace_back(
        mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("This is a second text response")));
    tool_event_second->output->emplace_back(
        mojom::ContentBlock::NewImageContentBlock(mojom::ImageContentBlock::New(
            GURL("data:image/"
                 "png;base64,"
                 "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+"
                 "A8AAQUBAScY42YAAAAASUVORK5CYII="))));

    auto tool_event_third = mojom::ToolUseEvent::New(
        "test_tool_3", "tool_id_789", R"({
      "param1": "value3",
      "param2": 44,
      "param3": true
    })",
        std::vector<mojom::ContentBlockPtr>(), std::nullopt, nullptr, false);

    tool_event_third->output->emplace_back(
        mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("This is a third text response")));
    tool_event_third->output->emplace_back(
        mojom::ContentBlock::NewImageContentBlock(mojom::ImageContentBlock::New(
            GURL("data:image/"
                 "png;base64,"
                 "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+"
                 "A8AAQUBAScY42YAAAAASUVORK5CYII="))));

    history[1]->events->clear();
    history[1]->events->emplace_back(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            std::move(tool_event_first)));
    history[1]->events->emplace_back(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            std::move(tool_event_second)));

    history[3]->events->clear();
    history[3]->events->emplace_back(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            std::move(tool_event_third)));
  }

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[2]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[3]->Clone()));
  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);
}

TEST_P(AIChatDatabaseTest, ToolUseEvent_Invalid) {
  const std::string uuid = "first";
  const GURL page_url = GURL("https://example.com/page");
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  // Test 2 entries to verify they are recorded against different entries. Make
  // some entries invalid to verify they are not persisted.
  // Test an additional entry with a sources even but no items.
  auto history = CreateSampleChatHistory(1u);
  {
    // Invalid, no id
    auto tool_event_first = mojom::ToolUseEvent::New(
        "test_tool", "", R"({
      "param1": "value1",
      "param2": 42,
      "param3": true
    })",
        std::vector<mojom::ContentBlockPtr>(), std::nullopt, nullptr, false);

    tool_event_first->output->emplace_back(
        mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("This is a text response")));
    tool_event_first->output->emplace_back(
        mojom::ContentBlock::NewImageContentBlock(mojom::ImageContentBlock::New(
            GURL("data:image/"
                 "png;base64,"
                 "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+"
                 "A8AAQUBAScY42YAAAAASUVORK5CYII="))));

    // Invalid, no tool name
    auto tool_event_second = mojom::ToolUseEvent::New(
        "", "tool_id_456", R"({
      "param1": "value2",
      "param2": 43,
      "param3": false
    })",
        std::vector<mojom::ContentBlockPtr>(), std::nullopt, nullptr, false);

    tool_event_second->output->emplace_back(
        mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("This is a text response")));
    tool_event_second->output->emplace_back(
        mojom::ContentBlock::NewImageContentBlock(mojom::ImageContentBlock::New(
            GURL("data:image/"
                 "png;base64,"
                 "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+"
                 "A8AAQUBAScY42YAAAAASUVORK5CYII="))));

    // Valid, and no output
    auto tool_event_third =
        mojom::ToolUseEvent::New("valid_tool_call", "tool_id_456", R"({
      "param1": "value2",
      "param2": 43,
      "param3": false
    })",
                                 std::nullopt, std::nullopt, nullptr, false);

    history[1]->events->clear();
    history[1]->events->emplace_back(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            std::move(tool_event_first)));
    history[1]->events->emplace_back(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            std::move(tool_event_second)));
    history[1]->events->emplace_back(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            std::move(tool_event_third)));
  }

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));

  // Remove the first 2 invalid events from history[1]
  history[1]->events->erase(history[1]->events->begin(),
                            history[1]->events->begin() + 2);

  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);
}

TEST_P(AIChatDatabaseTest, InlineSearchEvent) {
  const std::string uuid = "first";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  // Test 2 entries to verify they are recorded against different entries
  auto history = CreateSampleChatHistory(2u);
  history[1]->events->emplace_back(
      mojom::ConversationEntryEvent::NewInlineSearchEvent(
          mojom::InlineSearchEvent::New(
              "brave search",
              R"([{"title":"Result 1","url":"https://example.com"}])")));
  history[3]->events->emplace_back(
      mojom::ConversationEntryEvent::NewInlineSearchEvent(
          mojom::InlineSearchEvent::New(
              "second search",
              R"([{"title":"Result 2","url":"https://example2.com"}])")));

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[2]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[3]->Clone()));
  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);
}

TEST_P(AIChatDatabaseTest, InlineSearchEvent_Invalid) {
  const std::string uuid = "first";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  auto history = CreateSampleChatHistory(1u);
  // Invalid: empty query should not be persisted
  history[1]->events->emplace_back(
      mojom::ConversationEntryEvent::NewInlineSearchEvent(
          mojom::InlineSearchEvent::New(
              "", R"([{"title":"Result 1","url":"https://example.com"}])")));

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));

  // Remove the invalid event from expected history
  history[1]->events->pop_back();

  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);
}

TEST_P(AIChatDatabaseTest, MixedEvents) {
  const std::string uuid = "first";
  const GURL page_url = GURL("https://example.com/page");
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  // Test a mix of completion, sources, and tool use events
  // and verify the order is
  auto history = CreateSampleChatHistory(2u);

  std::vector<mojom::WebSourcePtr> sources_first;
  sources_first.emplace_back(
      mojom::WebSource::New("title1", GURL("https://example.com/source1"),
                            GURL("https://www.example.com/source1favicon"),
                            std::nullopt, std::nullopt));
  sources_first.emplace_back(
      mojom::WebSource::New("title2", GURL("https://example.com/source2"),
                            GURL("https://www.example.com/source2favicon"),
                            std::nullopt, std::nullopt));

  std::vector<mojom::WebSourcePtr> sources_second;
  sources_second.emplace_back(
      mojom::WebSource::New("2title1", GURL("https://2example.com/source1"),
                            GURL("https://www.2example.com/source1favicon"),
                            std::nullopt, std::nullopt));
  sources_second.emplace_back(
      mojom::WebSource::New("2title2", GURL("https://2example.com/source2"),
                            GURL("https://www.2example.com/source2favicon"),
                            std::nullopt, std::nullopt));

  auto tool_event_first =
      mojom::ToolUseEvent::New("test_tool", "tool_id_123", R"({
  "param1": "value1",
  "param2": 42,
  "param3": true
})",
                               std::nullopt, std::nullopt, nullptr, false);

  auto tool_event_second = mojom::ToolUseEvent::New(
      "test_tool_2", "tool_id_456",
      R"({
  "param1": "value2",
  "param2": 43,
  "param3": false,
  "nested": {
    "param1": "value2",
    "param2": 43
  }
})",
      std::vector<mojom::ContentBlockPtr>(), std::nullopt, nullptr, false);
  tool_event_second->output->emplace_back(
      mojom::ContentBlock::NewTextContentBlock(
          mojom::TextContentBlock::New("This is a second text response")));

  history[1]->events->clear();
  history[1]->events->emplace_back(
      mojom::ConversationEntryEvent::NewSourcesEvent(
          mojom::WebSourcesEvent::New(std::move(sources_first),
                                      std::vector<std::string>())));
  history[1]->events->emplace_back(
      mojom::ConversationEntryEvent::NewCompletionEvent(
          mojom::CompletionEvent::New("This is a completion event")));
  auto& tool_event_first_event = history[1]->events->emplace_back(
      mojom::ConversationEntryEvent::NewToolUseEvent(
          std::move(tool_event_first)));
  history[1]->events->emplace_back(
      mojom::ConversationEntryEvent::NewCompletionEvent(
          mojom::CompletionEvent::New("This is a second completion event")));

  history[3]->events->clear();
  history[3]->events->emplace_back(
      mojom::ConversationEntryEvent::NewCompletionEvent(
          mojom::CompletionEvent::New("This is a third completion event")));
  history[3]->events->emplace_back(
      mojom::ConversationEntryEvent::NewSourcesEvent(
          mojom::WebSourcesEvent::New(std::move(sources_second),
                                      std::vector<std::string>())));
  history[3]->events->emplace_back(
      mojom::ConversationEntryEvent::NewToolUseEvent(
          std::move(tool_event_second)));

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[2]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[3]->Clone()));
  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);

  // Add ouptut for the first tool use event and verify it is persisted
  // on the correct event.
  auto& tool_event_first_output =
      tool_event_first_event->get_tool_use_event()->output;
  tool_event_first_output = std::vector<mojom::ContentBlockPtr>();
  tool_event_first_output->emplace_back(
      mojom::ContentBlock::NewTextContentBlock(
          mojom::TextContentBlock::New("This is a text response")));
  tool_event_first_output->emplace_back(
      mojom::ContentBlock::NewImageContentBlock(mojom::ImageContentBlock::New(
          GURL("data:image/"
               "png;base64,"
               "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+"
               "A8AAQUBAScY42YAAAAASUVORK5CYII="))));
  EXPECT_TRUE(db_->UpdateToolUseEvent(
      history[1]->uuid.value(), 2,
      tool_event_first_event->get_tool_use_event()->Clone()));
  conversation_data = db_->GetConversationData(uuid);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);
}

TEST_P(AIChatDatabaseTest, UploadFile) {
  constexpr char kUUID[] = "upload_file_uuid";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      kUUID, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());
  auto history = CreateSampleChatHistory(2u, 0, 3u);

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(kUUID, history[1]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(kUUID, history[2]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(kUUID, history[3]->Clone()));
  mojom::ConversationArchivePtr conversation_data =
      db_->GetConversationData(kUUID);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data->entries,
                                  history);

  ASSERT_EQ(conversation_data->entries.size(), 4u);
  // Delete last pair of history
  EXPECT_TRUE(db_->DeleteConversationEntry(
      conversation_data->entries[3]->uuid.value()));
  EXPECT_TRUE(db_->DeleteConversationEntry(
      conversation_data->entries[2]->uuid.value()));

  history.erase(history.end() - 2, history.end());
  mojom::ConversationArchivePtr conversation_data2 =
      db_->GetConversationData(kUUID);
  ExpectConversationHistoryEquals(FROM_HERE, conversation_data2->entries,
                                  history);

  // Verify extracted_text round-trips for PDF uploaded files.
  // future_hours=1 ensures this entry sorts after the existing ones.
  auto pdf_history = CreateSampleChatHistory(1u, 1, 2u);
  ASSERT_TRUE(pdf_history[0]->uploaded_files);
  (*pdf_history[0]->uploaded_files)[0]->type = mojom::UploadedFileType::kPdf;
  (*pdf_history[0]->uploaded_files)[0]->extracted_text =
      "Extracted text from PDF";
  // Second file keeps extracted_text as nullopt.
  EXPECT_TRUE(db_->AddConversationEntry(kUUID, pdf_history[0]->Clone()));
  history.push_back(std::move(pdf_history[0]));
  auto data = db_->GetConversationData(kUUID);
  ExpectConversationHistoryEquals(FROM_HERE, data->entries, history);

  // Delete the whole conversation contains uploaded image
  EXPECT_TRUE(db_->DeleteConversation(kUUID));
  EXPECT_EQ(db_->GetAllConversations().size(), 0u);
}

TEST_P(AIChatDatabaseTest, UpdateUploadedFiles) {
  constexpr char kUUID[] = "update_uploaded_files_uuid";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      kUUID, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());
  // Two question and answer pairs, each question with one uploaded image.
  auto history = CreateSampleChatHistory(2u, 0, 1u);
  ASSERT_EQ(history.size(), 4u);
  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  for (size_t i = 1; i < history.size(); ++i) {
    EXPECT_TRUE(db_->AddConversationEntry(kUUID, history[i]->Clone()));
  }

  // Screenshots added to the first question once it was persisted join its
  // own file, and the other entries are left as they are.
  ASSERT_TRUE(history[0]->uploaded_files);
  base::Extend(
      *history[0]->uploaded_files,
      CreateSampleUploadedFiles(2, mojom::UploadedFileType::kScreenshot));
  EXPECT_TRUE(db_->UpdateUploadedFiles(
      history[0]->uuid.value(), mojo::Clone(*history[0]->uploaded_files)));
  ExpectConversationHistoryEquals(
      FROM_HERE, db_->GetConversationData(kUUID)->entries, history);

  // Replacing with no files removes them.
  history[2]->uploaded_files.reset();
  EXPECT_TRUE(db_->UpdateUploadedFiles(history[2]->uuid.value(), {}));
  ExpectConversationHistoryEquals(
      FROM_HERE, db_->GetConversationData(kUUID)->entries, history);
}

TEST_P(AIChatDatabaseTest, UpdateUploadedFilesEncryptionFailureKeepsFiles) {
  constexpr char kUUID[] = "update_uploaded_files_failure_uuid";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      kUUID, "title", base::Time::Now(), true, std::nullopt, 0, 0, false,
      std::vector<mojom::AssociatedContentPtr>());
  // One question and answer pair, the question with one uploaded image.
  const auto history = CreateSampleChatHistory(1u, 0, 1u);
  ASSERT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
  ASSERT_TRUE(db_->AddConversationEntry(kUUID, history[1]->Clone()));

  // Files that can't be encrypted aren't stored.
  db_.reset();
  db_ = std::make_unique<AIChatDatabase>(
      db_file_path(), os_crypt_async::GetTestEncryptorWithoutKeysForTesting());
  EXPECT_FALSE(db_->UpdateUploadedFiles(
      history[0]->uuid.value(),
      CreateSampleUploadedFiles(2, mojom::UploadedFileType::kScreenshot)));

  // The entry keeps the files it had.
  db_.reset();
  base::test::TestFuture<scoped_refptr<os_crypt_async::Encryptor>> future;
  os_crypt_->GetInstance(future.GetCallback());
  db_ = std::make_unique<AIChatDatabase>(db_file_path(), future.Take());
  ExpectConversationHistoryEquals(
      FROM_HERE, db_->GetConversationData(kUUID)->entries, history);
}

TEST_P(AIChatDatabaseTest, UpdateConversationTitle) {
  const std::vector<std::string> initial_titles = {"first title", ""};
  for (const auto& initial_title : initial_titles) {
    const std::string uuid =
        base::StrCat({"for_conversation_title_", initial_title});
    const std::string updated_title = "updated title";
    mojom::ConversationPtr metadata = mojom::Conversation::New(
        uuid, initial_title, base::Time::Now(), true, std::nullopt, 0, 0, false,
        std::vector<mojom::AssociatedContentPtr>());

    // Persist the first entry (and get the response ready)
    const auto history = CreateSampleChatHistory(1u);

    EXPECT_TRUE(
        db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));

    // Verify initial title
    std::vector<mojom::ConversationPtr> conversations =
        db_->GetAllConversations();
    // get this conversation
    auto* conversation = GetConversation(FROM_HERE, conversations, uuid);
    ASSERT_TRUE(conversation);
    EXPECT_EQ(conversation->title, initial_title);

    // Update title
    EXPECT_TRUE(db_->UpdateConversationTitle(uuid, updated_title));
    // Verify
    conversations = db_->GetAllConversations();
    conversation = GetConversation(FROM_HERE, conversations, uuid);
    ASSERT_TRUE(conversation);
    EXPECT_EQ(conversation->title, updated_title);
  }
}

TEST_P(AIChatDatabaseTest, UpdateConversationModelKey) {
  const std::vector<std::optional<std::string>> initial_model_keys = {
      "model-1", std::nullopt};
  for (const auto& initial_model_key : initial_model_keys) {
    SCOPED_TRACE(testing::Message() << "With initial model key: "
                                    << initial_model_key.value_or("[null]"));

    const std::string uuid = base::StrCat(
        {"for_conversation_model_key_", initial_model_key.value_or("null")});
    std::optional<std::string> updated_model_key;
    if (initial_model_key.has_value()) {
      updated_model_key = "model-2";
    }
    mojom::ConversationPtr metadata = mojom::Conversation::New(
        uuid, "title", base::Time::Now(), true, initial_model_key, 0, 0, false,
        std::vector<mojom::AssociatedContentPtr>());

    // Persist the first entry (and get the response ready)
    const auto history = CreateSampleChatHistory(1u);

    EXPECT_TRUE(
        db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));

    // Verify initial model key
    std::vector<mojom::ConversationPtr> conversations =
        db_->GetAllConversations();
    auto* conversation = GetConversation(FROM_HERE, conversations, uuid);
    ASSERT_TRUE(conversation);
    EXPECT_EQ(conversation->model_key, initial_model_key);

    // Update model key
    EXPECT_TRUE(db_->UpdateConversationModelKey(uuid, updated_model_key));

    // Verify updated model key
    conversations = db_->GetAllConversations();
    conversation = GetConversation(FROM_HERE, conversations, uuid);
    ASSERT_TRUE(conversation);
    EXPECT_EQ(conversation->model_key, updated_model_key);
  }
}

TEST_P(AIChatDatabaseTest, UpdateConversationTokenInfo) {
  uint64_t initial_total_tokens = 4000;
  uint64_t initial_trimmed_tokens = 800;
  const std::string uuid = "for_token_info";
  uint64_t updated_total_tokens = 5000;
  uint64_t updated_trimmed_tokens = 1200;
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now(), true, std::nullopt,
      initial_total_tokens, initial_trimmed_tokens, false,
      std::vector<mojom::AssociatedContentPtr>());

  // Persist the first entry (and get the response ready)
  const auto history = CreateSampleChatHistory(1u);
  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));

  // Verify initial token info
  std::vector<mojom::ConversationPtr> conversations =
      db_->GetAllConversations();
  // get this conversation
  auto* conversation = GetConversation(FROM_HERE, conversations, uuid);
  ASSERT_TRUE(conversation);
  EXPECT_EQ(conversation->total_tokens, initial_total_tokens);
  EXPECT_EQ(conversation->trimmed_tokens, initial_trimmed_tokens);

  // Update token info
  EXPECT_TRUE(db_->UpdateConversationTokenInfo(uuid, updated_total_tokens,
                                               updated_trimmed_tokens));

  // Verify updated token info
  conversations = db_->GetAllConversations();
  conversation = GetConversation(FROM_HERE, conversations, uuid);
  ASSERT_TRUE(conversation);
  EXPECT_EQ(conversation->total_tokens, updated_total_tokens);
  EXPECT_EQ(conversation->trimmed_tokens, updated_trimmed_tokens);
}

TEST_P(AIChatDatabaseTest, UpdateThreadTokenInfo) {
  const std::string uuid = "for_thread_token_info";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now(), true, std::nullopt, 0, 0, false,
      std::vector<mojom::AssociatedContentPtr>());

  const auto history = CreateSampleChatHistory(1u);
  ASSERT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));

  const std::string thread_uuid = "thread_token_info_1";
  uint64_t initial_total_tokens = 4000;
  uint64_t initial_trimmed_tokens = 800;
  auto thread =
      mojom::Thread::New(thread_uuid, uuid, history[0]->uuid.value(),
                         initial_total_tokens, initial_trimmed_tokens, 0);
  ASSERT_TRUE(db_->AddConversationThread(thread->Clone()));

  // Verify initial token info
  auto conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  ASSERT_EQ(conversation_data->entries.size(), 1u);
  ASSERT_EQ(conversation_data->threads.size(), 1u);
  EXPECT_EQ(conversation_data->threads[0]->uuid, thread_uuid);
  EXPECT_EQ(conversation_data->threads[0]->conversation_uuid, uuid);
  EXPECT_EQ(conversation_data->threads[0]->origin_conversation_entry_uuid,
            history[0]->uuid.value());
  EXPECT_EQ(conversation_data->threads[0]->total_tokens, initial_total_tokens);
  EXPECT_EQ(conversation_data->threads[0]->trimmed_tokens,
            initial_trimmed_tokens);
  // No entries are tagged with the thread, so the count defaults to 0
  EXPECT_EQ(conversation_data->threads[0]->entry_count, 0u);

  // Update token info
  uint64_t updated_total_tokens = 5000;
  uint64_t updated_trimmed_tokens = 1200;
  EXPECT_TRUE(db_->UpdateThreadTokenInfo(thread_uuid, updated_total_tokens,
                                         updated_trimmed_tokens));

  // Verify updated token info
  conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  ASSERT_EQ(conversation_data->entries.size(), 1u);
  ASSERT_EQ(conversation_data->threads.size(), 1u);
  EXPECT_EQ(conversation_data->threads[0]->total_tokens, updated_total_tokens);
  EXPECT_EQ(conversation_data->threads[0]->trimmed_tokens,
            updated_trimmed_tokens);
}

TEST_P(AIChatDatabaseTest, AddConversationThreadOrphanGuard) {
  const std::string uuid = "for_thread_guard";
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now(), true, std::nullopt, 0, 0, false,
      std::vector<mojom::AssociatedContentPtr>());

  const auto history = CreateSampleChatHistory(1u);
  ASSERT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));

  // A thread with an unknown origin conversation entry is rejected and not
  // persisted
  auto thread =
      mojom::Thread::New("thread_guard_1", uuid, "unknown_entry_uuid", 0, 0, 0);
  EXPECT_FALSE(db_->AddConversationThread(std::move(thread)));
  auto conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  EXPECT_TRUE(conversation_data->threads.empty());

  // A thread whose origin entry belongs to a different conversation is
  // rejected and not persisted
  const std::string other_uuid = "for_thread_guard_other";
  mojom::ConversationPtr other_metadata = mojom::Conversation::New(
      other_uuid, "other title", base::Time::Now(), true, std::nullopt, 0, 0,
      false, std::vector<mojom::AssociatedContentPtr>());
  const auto other_history = CreateSampleChatHistory(1u);
  ASSERT_TRUE(db_->AddConversation(other_metadata->Clone(), {},
                                   other_history[0]->Clone()));

  thread = mojom::Thread::New("thread_guard_2", uuid,
                              other_history[0]->uuid.value(), 0, 0, 0);
  EXPECT_FALSE(db_->AddConversationThread(std::move(thread)));
  thread = mojom::Thread::New("thread_guard_3", other_uuid,
                              history[0]->uuid.value(), 0, 0, 0);
  EXPECT_FALSE(db_->AddConversationThread(std::move(thread)));

  conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  EXPECT_TRUE(conversation_data->threads.empty());
  conversation_data = db_->GetConversationData(other_uuid);
  ASSERT_TRUE(conversation_data);
  EXPECT_TRUE(conversation_data->threads.empty());
}

TEST_P(AIChatDatabaseTest, AddOrUpdateAssociatedContent) {
  const std::string uuid = "for_associated_content";
  const std::string content_uuid = "content_uuid";
  const GURL page_url = GURL("https://example.com/page");

  // Note: This is reused for all conversations, as it is moved into the
  // conversation ptr.

  auto history = CreateSampleChatHistory(1u);
  std::vector<mojom::AssociatedContentPtr> associated_content;

  associated_content.push_back(mojom::AssociatedContent::New(
      content_uuid, mojom::ContentType::PageContent, "page title", 1, page_url,
      62, history.front()->uuid.value(), false));

  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::move(associated_content));

  std::vector<std::string> expected_contents = {"First contents"};
  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), expected_contents,
                                   history[0]->Clone()));

  // Verify data is persisted
  mojom::ConversationArchivePtr result = db_->GetConversationData(uuid);
  ASSERT_TRUE(result);
  ASSERT_EQ(result->associated_content.size(), 1u);
  EXPECT_EQ(result->associated_content[0]->content_uuid, content_uuid);
  EXPECT_EQ(result->associated_content[0]->content, expected_contents[0]);
  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  ExpectConversationEquals(FROM_HERE, conversations[0], metadata);

  // Change data and call AddOrUpdateAssociatedContent
  expected_contents[0] = "Second contents";
  metadata->associated_content[0]->content_used_percentage = 50;

  associated_content.clear();
  associated_content.push_back(metadata->associated_content[0]->Clone());
  EXPECT_TRUE(db_->AddOrUpdateAssociatedContent(
      uuid, std::move(associated_content), expected_contents));
  // Verify data is changed
  result = db_->GetConversationData(uuid);
  ASSERT_TRUE(result);
  ASSERT_EQ(result->associated_content.size(), 1u);
  EXPECT_EQ(result->associated_content[0]->content_uuid,
            metadata->associated_content[0]->uuid);
  EXPECT_EQ(result->associated_content[0]->content, expected_contents[0]);
  conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  ExpectConversationEquals(FROM_HERE, conversations[0], metadata);
}

TEST_P(AIChatDatabaseTest, AddOrUpdateAssociatedContent_MultiContent) {
  auto history = CreateSampleChatHistory(1u);
  const std::string uuid = "for_associated_content";
  auto content_1 = mojom::AssociatedContent::New(
      "content_1", mojom::ContentType::PageContent, "one", 1,
      GURL("https://one.com"), 61, history.front()->uuid.value(), false);
  auto content_2 = mojom::AssociatedContent::New(
      "content_2", mojom::ContentType::PageContent, "two", 2,
      GURL("https://two.com"), 62, history.front()->uuid.value(), false);

  // Note: This is reused for all conversations, as it is moved into the
  // conversation ptr.
  std::vector<mojom::AssociatedContentPtr> associated_content;
  associated_content.push_back(content_1->Clone());
  associated_content.push_back(content_2->Clone());

  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::move(associated_content));

  std::vector<std::string> expected_contents = {"First contents",
                                                "Second contents"};
  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), expected_contents,
                                   history[0]->Clone()));

  // Verify data is persisted
  mojom::ConversationArchivePtr result = db_->GetConversationData(uuid);
  ASSERT_TRUE(result);
  ASSERT_EQ(result->associated_content.size(), 2u);
  EXPECT_EQ(result->associated_content[0]->content_uuid, content_1->uuid);
  EXPECT_EQ(result->associated_content[0]->content, expected_contents[0]);
  EXPECT_EQ(result->associated_content[1]->content_uuid, content_2->uuid);
  EXPECT_EQ(result->associated_content[1]->content, expected_contents[1]);

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  ExpectConversationEquals(FROM_HERE, conversations[0], metadata);

  // Change data and call AddOrUpdateAssociatedContent
  expected_contents[0] = "New first contents";
  metadata->associated_content[1]->title = "Updated title!";

  associated_content.clear();
  associated_content.push_back(metadata->associated_content[0]->Clone());
  associated_content.push_back(metadata->associated_content[1]->Clone());

  EXPECT_TRUE(db_->AddOrUpdateAssociatedContent(
      uuid, std::move(associated_content), expected_contents));
  // Verify data is changed
  result = db_->GetConversationData(uuid);
  ASSERT_TRUE(result);
  ASSERT_EQ(result->associated_content.size(), 2u);
  EXPECT_EQ(result->associated_content[0]->content_uuid,
            metadata->associated_content[0]->uuid);
  EXPECT_EQ(result->associated_content[0]->content, expected_contents[0]);
  EXPECT_EQ(result->associated_content[1]->content_uuid,
            metadata->associated_content[1]->uuid);
  EXPECT_EQ(result->associated_content[1]->content, expected_contents[1]);
  conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  ExpectConversationEquals(FROM_HERE, conversations[0], metadata);

  // Delete the associated content
  EXPECT_TRUE(db_->DeleteAssociatedWebContent(
                     base::Time::Now() - base::Hours(3), std::nullopt)
                  .has_value());

  // Verify the associated content is deleted
  result = db_->GetConversationData(uuid);
  ASSERT_TRUE(result);
  EXPECT_EQ(result->associated_content.size(), 0u);

  conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  ASSERT_EQ(conversations[0]->associated_content.size(), 2u);
  EXPECT_EQ(conversations[0]->associated_content[0]->title, "");
  EXPECT_EQ(conversations[0]->associated_content[0]->url, GURL());
  EXPECT_EQ(conversations[0]->associated_content[1]->title, "");
  EXPECT_EQ(conversations[0]->associated_content[1]->url, GURL());
}

TEST_P(AIChatDatabaseTest, DeleteAllData) {
  const std::string uuid = "first";
  const GURL page_url = GURL("https://example.com/page");
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::vector<mojom::AssociatedContentPtr>());

  auto history = CreateSampleChatHistory(1u);

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));

  // Verify data is persisted
  {
    mojom::ConversationArchivePtr result = db_->GetConversationData(uuid);
    ASSERT_TRUE(result);
    ASSERT_EQ(result->entries.size(), 1u);

    ExpectConversationEntryEquals(FROM_HERE, result->entries[0], history[0]);
    auto conversations = db_->GetAllConversations();
    ASSERT_EQ(conversations.size(), 1u);
    ExpectConversationEquals(FROM_HERE, conversations[0], metadata);
  }

  // Delete all data
  db_->DeleteAllData();

  // Verify no data
  {
    auto conversations = db_->GetAllConversations();
    EXPECT_EQ(conversations.size(), 0u);
    mojom::ConversationArchivePtr result = db_->GetConversationData(uuid);
    EXPECT_EQ(result->entries.size(), 0u);
  }
}

// Every table but the sync metadata is emptied, so a table added later fails
// this test until the wipe covers it. The sync metadata changes passed in are
// saved, and the rest of the sync metadata is kept.
TEST_P(AIChatDatabaseTest, DeleteAllDataExceptSyncMetadata) {
  AddConversationWithEveryChildRow("conversation", "edit");
  sync_pb::DataTypeState state;
  state.mutable_progress_marker()->set_token("token");
  ASSERT_TRUE(db_->UpdateDataTypeState(syncer::AI_CHAT_CONVERSATION, state));
  ASSERT_TRUE(db_->UpdateEntityMetadata(syncer::AI_CHAT_CONVERSATION, "e:kept",
                                        sync_pb::EntityMetadata()));
  ASSERT_THAT(TablesWithRows(), testing::Contains("conversation"));

  syncer::InMemoryMetadataChangeList deletions;
  sync_pb::EntityMetadata deleted;
  deleted.set_is_deleted(true);
  deletions.UpdateMetadata("c:conversation", deleted);
  ASSERT_TRUE(db_->DeleteAllDataExceptSyncMetadata(deletions));

  EXPECT_THAT(TablesWithRows(), testing::ElementsAre("ai_chat_sync_metadata"));
  syncer::MetadataBatch saved;
  ASSERT_TRUE(db_->GetAllSyncMetadata(&saved));
  EXPECT_EQ(saved.GetDataTypeState().progress_marker().token(), "token");
  EXPECT_THAT(
      saved.GetAllMetadata(),
      testing::UnorderedElementsAre(
          testing::Pair("c:conversation",
                        testing::Pointee(testing::Property(
                            &sync_pb::EntityMetadata::is_deleted, true))),
          testing::Pair("e:kept", testing::_)));
}

TEST_P(AIChatDatabaseTest, DeleteAssociatedWebContent) {
  GURL page_url = GURL("https://example.com/page");
  std::vector<std::string> expected_contents = {"First contents"};

  // Note: This is reused for all conversations, as it is moved into the
  // conversation ptr. std::move(associated_content) will reset
  // |associated_content| to the empty vector.
  std::vector<mojom::AssociatedContentPtr> associated_content;

  auto history_first = CreateSampleChatHistory(1u, -2);
  // The times in the Conversation are irrelevant, only the times of the entries
  // are persisted.
  associated_content.push_back(mojom::AssociatedContent::New(
      "first-content", mojom::ContentType::PageContent, "page title", 1,
      page_url, 62, history_first.front()->uuid.value(), false));
  mojom::ConversationPtr metadata_first = mojom::Conversation::New(
      "first", "title", base::Time::Now() - base::Hours(2), true, std::nullopt,
      0, 0, false, std::move(associated_content));

  auto history_second = CreateSampleChatHistory(1u, -1);
  associated_content.clear();
  associated_content.push_back(mojom::AssociatedContent::New(
      "second-content", mojom::ContentType::PageContent, "page title", 2,
      page_url, 62, history_second.front()->uuid.value(), false));
  mojom::ConversationPtr metadata_second = mojom::Conversation::New(
      "second", "title", base::Time::Now() - base::Hours(1), true, "model-2", 0,
      0, false, std::move(associated_content));

  EXPECT_TRUE(db_->AddConversation(metadata_first->Clone(), expected_contents,
                                   history_first[0]->Clone()));

  EXPECT_TRUE(db_->AddConversation(metadata_second->Clone(), expected_contents,
                                   history_second[0]->Clone()));

  // Verify data is persisted
  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 2u);
  ExpectConversationEquals(FROM_HERE, conversations[0], metadata_first);
  ExpectConversationEquals(FROM_HERE, conversations[1], metadata_second);

  mojom::ConversationArchivePtr archive_result =
      db_->GetConversationData("first");
  ASSERT_TRUE(archive_result);
  ASSERT_EQ(archive_result->associated_content.size(), 1u);
  EXPECT_EQ(archive_result->associated_content[0]->content_uuid,
            "first-content");
  EXPECT_EQ(archive_result->associated_content[0]->content,
            expected_contents[0]);
  archive_result = db_->GetConversationData("second");
  ASSERT_TRUE(archive_result);
  ASSERT_EQ(archive_result->associated_content.size(), 1u);
  EXPECT_EQ(archive_result->associated_content[0]->content_uuid,
            "second-content");
  EXPECT_EQ(archive_result->associated_content[0]->content,
            expected_contents[0]);

  // Delete associated content to only consider the second conversation
  auto cleared = db_->DeleteAssociatedWebContent(
      base::Time::Now() + base::Minutes(-61), std::nullopt);
  // Only the second conversation's entry was in range, so only its associated
  // content is reported as cleared.
  ASSERT_TRUE(cleared.has_value());
  ASSERT_EQ(cleared->size(), 1u);
  EXPECT_EQ((*cleared)[0].conversation_uuid, "second");
  EXPECT_EQ((*cleared)[0].entry_uuid, history_second.front()->uuid.value());

  // Verify only url, title and content was deleted and only from the second
  // conversation
  conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 2u);
  ExpectConversationEquals(FROM_HERE, conversations[0], metadata_first);
  metadata_second->associated_content[0]->url = GURL();
  metadata_second->associated_content[0]->title = "";
  ExpectConversationEquals(FROM_HERE, conversations[1], metadata_second);

  archive_result = db_->GetConversationData("second");
  ASSERT_TRUE(archive_result);
  EXPECT_TRUE(archive_result->associated_content.empty());
  archive_result = db_->GetConversationData("first");
  ASSERT_TRUE(archive_result);
  ASSERT_EQ(archive_result->associated_content.size(), 1u);
  EXPECT_EQ(archive_result->associated_content[0]->content_uuid,
            "first-content");
  EXPECT_EQ(archive_result->associated_content[0]->content,
            expected_contents[0]);
}

TEST_P(AIChatDatabaseTest, DeleteAssociatedWebContentKeepsWorkspaceContent) {
  auto history = CreateSampleChatHistory(1u, -1);
  const std::string entry_uuid = history.front()->uuid.value();

  std::vector<mojom::AssociatedContentPtr> associated_content;
  associated_content.push_back(mojom::AssociatedContent::New(
      "page-content", mojom::ContentType::PageContent, "page title", 1,
      GURL("https://example.com/page"), 62, entry_uuid, false));
  associated_content.push_back(mojom::AssociatedContent::New(
      "workspace-content", mojom::ContentType::Workspace, "Workspace", 2,
      GURL("workspace://abc"), 100, entry_uuid, false));
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      "conv", "title", base::Time::Now() - base::Hours(1), true, std::nullopt,
      0, 0, false, std::move(associated_content));
  ASSERT_TRUE(db_->AddConversation(
      metadata->Clone(), {"page text", "workspace text"}, history[0]->Clone()));

  auto cleared = db_->DeleteAssociatedWebContent(std::nullopt, std::nullopt);
  // Only the page content's entry is reported as cleared; the workspace
  // content is untouched, so it has nothing to propagate.
  ASSERT_TRUE(cleared.has_value());
  ASSERT_EQ(cleared->size(), 1u);
  EXPECT_EQ((*cleared)[0].conversation_uuid, "conv");
  EXPECT_EQ((*cleared)[0].entry_uuid, entry_uuid);

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  metadata->associated_content[0]->url = GURL();
  metadata->associated_content[0]->title = "";
  ExpectConversationEquals(FROM_HERE, conversations[0], metadata);

  auto archive = db_->GetConversationData("conv");
  ASSERT_TRUE(archive);
  ASSERT_EQ(archive->associated_content.size(), 1u);
  EXPECT_EQ(archive->associated_content[0]->content_uuid, "workspace-content");
  EXPECT_EQ(archive->associated_content[0]->content, "workspace text");

  // Clearing again finds nothing left to clear.
  cleared = db_->DeleteAssociatedWebContent(std::nullopt, std::nullopt);
  ASSERT_TRUE(cleared.has_value());
  EXPECT_TRUE(cleared->empty());
}

TEST_P(AIChatDatabaseTest, GetWorkspaceUrls) {
  const GURL shared_workspace_url(
      "workspace://11111111-1111-4111-8111-111111111111");
  const GURL other_workspace_url(
      "workspace://22222222-2222-4222-8222-222222222222");

  auto history1 = CreateSampleChatHistory(1u, -1);
  std::vector<mojom::AssociatedContentPtr> contents1;
  // The same workspace is referenced twice within one conversation.
  contents1.push_back(mojom::AssociatedContent::New(
      "workspace-content", mojom::ContentType::Workspace, "Workspace", 1,
      shared_workspace_url, 100, history1[0]->uuid.value(), false));
  contents1.push_back(mojom::AssociatedContent::New(
      "workspace-content-2", mojom::ContentType::Workspace, "Workspace", 2,
      shared_workspace_url, 100, history1[0]->uuid.value(), false));
  contents1.push_back(mojom::AssociatedContent::New(
      "page-content", mojom::ContentType::PageContent, "page title", 3,
      GURL("https://example.com/page"), 62, history1[0]->uuid.value(), false));
  contents1.push_back(mojom::AssociatedContent::New(
      "urlless-content", mojom::ContentType::PageContent, "page title", 4,
      GURL(), 62, history1[0]->uuid.value(), false));
  mojom::ConversationPtr metadata1 = mojom::Conversation::New(
      "conv-1", "title", base::Time::Now() - base::Hours(1), true, std::nullopt,
      0, 0, false, std::move(contents1));
  ASSERT_TRUE(db_->AddConversation(
      std::move(metadata1),
      {"workspace text", "workspace text", "page text", "urlless text"},
      history1[0]->Clone()));

  auto history2 = CreateSampleChatHistory(1u, -2);
  std::vector<mojom::AssociatedContentPtr> contents2;
  // A second conversation references the shared workspace and its own.
  contents2.push_back(mojom::AssociatedContent::New(
      "workspace-content-3", mojom::ContentType::Workspace, "Workspace", 1,
      shared_workspace_url, 100, history2[0]->uuid.value(), false));
  contents2.push_back(mojom::AssociatedContent::New(
      "workspace-content-4", mojom::ContentType::Workspace, "Workspace", 2,
      other_workspace_url, 100, history2[0]->uuid.value(), false));
  mojom::ConversationPtr metadata2 = mojom::Conversation::New(
      "conv-2", "title", base::Time::Now() - base::Hours(2), true, std::nullopt,
      0, 0, false, std::move(contents2));
  ASSERT_TRUE(db_->AddConversation(std::move(metadata2),
                                   {"workspace text", "workspace text"},
                                   history2[0]->Clone()));

  // Only workspaces are reported, each once, whatever conversation or entry
  // references them.
  std::optional<base::flat_set<GURL>> urls = db_->GetWorkspaceUrls();
  EXPECT_EQ(urls,
            (base::flat_set<GURL>{shared_workspace_url, other_workspace_url}));

  // Deleting one referencing conversation keeps the still-referenced one.
  ASSERT_TRUE(db_->DeleteConversation("conv-2"));
  urls = db_->GetWorkspaceUrls();
  EXPECT_EQ(urls, base::flat_set<GURL>{shared_workspace_url});
}

TEST_P(AIChatDatabaseTest, DeleteAllDataAndGetWorkspaceUrls) {
  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  auto history = CreateSampleChatHistory(1u, -1);
  std::vector<mojom::AssociatedContentPtr> contents;
  contents.push_back(mojom::AssociatedContent::New(
      "workspace-content", mojom::ContentType::Workspace, "Workspace", 1,
      workspace_url, 100, history[0]->uuid.value(), false));
  contents.push_back(mojom::AssociatedContent::New(
      "page-content", mojom::ContentType::PageContent, "page title", 2,
      GURL("https://example.com/page"), 62, history[0]->uuid.value(), false));
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      "conv-1", "title", base::Time::Now() - base::Hours(1), true, std::nullopt,
      0, 0, false, std::move(contents));
  ASSERT_TRUE(db_->AddConversation(std::move(metadata),
                                   {"workspace text", "page text"},
                                   history[0]->Clone()));

  // The workspaces are reported from before the deletion.
  std::optional<base::flat_set<GURL>> urls =
      db_->DeleteAllDataAndGetWorkspaceUrls();
  ASSERT_TRUE(urls.has_value());
  EXPECT_EQ(*urls, base::flat_set<GURL>{workspace_url});
  EXPECT_TRUE(db_->GetAllConversations().empty());
  EXPECT_EQ(db_->GetWorkspaceUrls(), base::flat_set<GURL>());
}

TEST_P(AIChatDatabaseTest, GetWorkspaceUrls_FailsIfAUrlCantBeDecrypted) {
  auto history = CreateSampleChatHistory(1u, -1);
  std::vector<mojom::AssociatedContentPtr> contents;
  contents.push_back(mojom::AssociatedContent::New(
      "workspace-content", mojom::ContentType::Workspace, "Workspace", 1,
      GURL("workspace://11111111-1111-4111-8111-111111111111"), 100,
      history[0]->uuid.value(), false));
  mojom::ConversationPtr metadata = mojom::Conversation::New(
      "conv-1", "title", base::Time::Now() - base::Hours(1), true, std::nullopt,
      0, 0, false, std::move(contents));
  ASSERT_TRUE(db_->AddConversation(std::move(metadata), {"workspace text"},
                                   history[0]->Clone()));

  // The workspace is still referenced, so reporting none would get its data
  // deleted.
  db_.reset();
  db_ = std::make_unique<AIChatDatabase>(
      db_file_path(), os_crypt_async::GetTestEncryptorWithoutKeysForTesting());
  EXPECT_EQ(db_->GetWorkspaceUrls(), std::nullopt);
}

TEST_P(AIChatDatabaseTest, DeleteConversationEntryWithAssociatedContent) {
  const std::string uuid = "test_conversation";
  const GURL page_url = GURL("https://example.com/page");

  // Create conversation with multiple turns
  auto history = CreateSampleChatHistory(3u);

  // Create associated content linked to different turns
  std::vector<mojom::AssociatedContentPtr> associated_content;
  associated_content.push_back(mojom::AssociatedContent::New(
      "content_turn_1", mojom::ContentType::PageContent, "page title 1", 1,
      page_url, 62, history[0]->uuid.value(), false));
  associated_content.push_back(mojom::AssociatedContent::New(
      "content_turn_3", mojom::ContentType::PageContent, "page title 3", 2,
      page_url, 65, history[2]->uuid.value(), false));

  mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "title", base::Time::Now() - base::Hours(2), true, std::nullopt, 0,
      0, false, std::move(associated_content));

  std::vector<std::string> expected_contents = {"Content for turn 1",
                                                "Content for turn 3"};

  // Add conversation with first turn
  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), expected_contents,
                                   history[0]->Clone()));

  // Add remaining turns
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));
  EXPECT_TRUE(db_->AddConversationEntry(uuid, history[2]->Clone()));

  // Verify all data is persisted
  mojom::ConversationArchivePtr archive_result = db_->GetConversationData(uuid);
  ASSERT_EQ(archive_result->entries.size(), 3u);
  ASSERT_EQ(archive_result->associated_content.size(), 2u);

  // Verify associated content exists for both turns
  EXPECT_EQ(archive_result->associated_content[0]->conversation_turn_uuid,
            history[0]->uuid.value());
  EXPECT_EQ(archive_result->associated_content[1]->conversation_turn_uuid,
            history[2]->uuid.value());

  // Delete the first turn (which has associated content)
  EXPECT_TRUE(db_->DeleteConversationEntry(history[0]->uuid.value()));

  // Verify the turn and its associated content are deleted
  archive_result = db_->GetConversationData(uuid);
  ASSERT_EQ(archive_result->entries.size(), 2u);
  ASSERT_EQ(archive_result->associated_content.size(), 1u);

  // Verify only the associated content for turn 3 remains
  EXPECT_EQ(archive_result->associated_content[0]->conversation_turn_uuid,
            history[2]->uuid.value());
  EXPECT_EQ(archive_result->associated_content[0]->content_uuid,
            "content_turn_3");

  // Delete the third turn (which also has associated content)
  EXPECT_TRUE(db_->DeleteConversationEntry(history[2]->uuid.value()));

  // Verify the turn and its associated content are deleted
  archive_result = db_->GetConversationData(uuid);
  ASSERT_EQ(archive_result->entries.size(), 1u);
  EXPECT_EQ(archive_result->associated_content.size(), 0u);

  // Verify the middle turn (without associated content) remains
  EXPECT_EQ(archive_result->entries[0]->uuid.value(), history[1]->uuid.value());
}

TEST_P(AIChatDatabaseTest, ApplyRemoteEntryFailsOnFailedChildInsert) {
  // A child row that fails to insert fails the whole apply and leaves the
  // replaced entry intact, rather than reporting a partial entry as applied.
  auto make_response = [](std::string_view uuid, std::string_view completion) {
    auto response = mojom::ConversationTurn::New();
    response->uuid = std::string(uuid);
    response->character_type = mojom::CharacterType::ASSISTANT;
    response->action_type = mojom::ActionType::RESPONSE;
    response->created_time = base::Time::Now();
    response->events = std::vector<mojom::ConversationEntryEventPtr>();
    response->events->push_back(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(std::string(completion))));
    return response;
  };

  auto original = make_response("entry-1", "Original");
  ASSERT_TRUE(
      db_->ApplyRemoteEntry("conv", original->Clone(), base::Time(), {}, {}));

  // No entry owns this row, so the replace doesn't delete it, and it collides
  // with the edit's first event.
  ASSERT_TRUE(InsertOrphanCompletion("edit-1", /*event_order=*/0));

  auto replacement = make_response("entry-1", "Replaced");
  replacement->edits.emplace();
  replacement->edits->push_back(make_response("edit-1", "Edited"));
  EXPECT_FALSE(db_->ApplyRemoteEntry("conv", std::move(replacement),
                                     base::Time(), {}, {}));

  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->entries.size(), 1u);
  ExpectConversationEntryEquals(FROM_HERE, data->entries[0], original);
}

// Sync metadata tests (non-parameterized, use the same fixture setup pattern).
class AIChatDatabaseSyncTest : public testing::Test {
 public:
  void SetUp() override {
    CHECK(temp_directory_.CreateUniqueTempDir());
    os_crypt_ = os_crypt_async::GetTestOSCryptAsyncForTesting(
        /*is_sync_for_unittests=*/true);
    OpenDatabase();
  }

  void TearDown() override {
    db_.reset();
    CHECK(temp_directory_.Delete());
  }

  base::FilePath db_file_path() {
    return temp_directory_.GetPath().AppendASCII("test_sync_ai_chat.db");
  }

  // Opens the database file, closing it first if it's open, as a browser
  // restart does.
  void OpenDatabase() {
    db_.reset();
    base::test::TestFuture<scoped_refptr<os_crypt_async::Encryptor>> future;
    os_crypt_->GetInstance(future.GetCallback());
    db_ = std::make_unique<AIChatDatabase>(db_file_path(), future.Take());
  }

 protected:
  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::ScopedTempDir temp_directory_;
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  std::unique_ptr<AIChatDatabase> db_;
};

TEST_F(AIChatDatabaseSyncTest, UpdateAndGetEntityMetadata) {
  sync_pb::EntityMetadata metadata;
  metadata.set_creation_time(12345);
  metadata.set_sequence_number(1);

  EXPECT_TRUE(db_->UpdateEntityMetadata(syncer::AI_CHAT_CONVERSATION,
                                        "conv-uuid-1", metadata));

  syncer::MetadataBatch batch;
  ASSERT_TRUE(db_->GetAllSyncMetadata(&batch));
  ASSERT_EQ(batch.GetAllMetadata().size(), 1u);

  const auto& entry = batch.GetAllMetadata().begin();
  EXPECT_EQ(entry->first, "conv-uuid-1");
  EXPECT_EQ(entry->second->creation_time(), 12345);
}

TEST_F(AIChatDatabaseSyncTest, ClearEntityMetadata) {
  sync_pb::EntityMetadata metadata;
  metadata.set_creation_time(1);
  db_->UpdateEntityMetadata(syncer::AI_CHAT_CONVERSATION, "key1", metadata);
  db_->UpdateEntityMetadata(syncer::AI_CHAT_CONVERSATION, "key2", metadata);

  EXPECT_TRUE(db_->ClearEntityMetadata(syncer::AI_CHAT_CONVERSATION, "key1"));

  syncer::MetadataBatch batch;
  ASSERT_TRUE(db_->GetAllSyncMetadata(&batch));
  ASSERT_EQ(batch.GetAllMetadata().size(), 1u);
  EXPECT_EQ(batch.GetAllMetadata().begin()->first, "key2");
}

TEST_F(AIChatDatabaseSyncTest, ClearAllEntityMetadata) {
  sync_pb::EntityMetadata metadata;
  metadata.set_creation_time(1);
  db_->UpdateEntityMetadata(syncer::AI_CHAT_CONVERSATION, "key1", metadata);
  db_->UpdateEntityMetadata(syncer::AI_CHAT_CONVERSATION, "key2", metadata);

  EXPECT_TRUE(db_->ClearAllEntityMetadata());

  syncer::MetadataBatch batch;
  ASSERT_TRUE(db_->GetAllSyncMetadata(&batch));
  EXPECT_TRUE(batch.GetAllMetadata().empty());
}

TEST_F(AIChatDatabaseSyncTest, UpdateAndGetDataTypeState) {
  sync_pb::DataTypeState state;
  state.set_initial_sync_state(sync_pb::DataTypeState::INITIAL_SYNC_DONE);

  EXPECT_TRUE(db_->UpdateDataTypeState(syncer::AI_CHAT_CONVERSATION, state));

  syncer::MetadataBatch batch;
  ASSERT_TRUE(db_->GetAllSyncMetadata(&batch));
  EXPECT_EQ(batch.GetDataTypeState().initial_sync_state(),
            sync_pb::DataTypeState::INITIAL_SYNC_DONE);
}

TEST_F(AIChatDatabaseSyncTest, ClearDataTypeState) {
  sync_pb::DataTypeState state;
  state.set_initial_sync_state(sync_pb::DataTypeState::INITIAL_SYNC_DONE);
  db_->UpdateDataTypeState(syncer::AI_CHAT_CONVERSATION, state);

  EXPECT_TRUE(db_->ClearDataTypeState(syncer::AI_CHAT_CONVERSATION));

  syncer::MetadataBatch batch;
  ASSERT_TRUE(db_->GetAllSyncMetadata(&batch));
  // After clearing, GetDataTypeState returns default (no initial sync).
  EXPECT_EQ(batch.GetDataTypeState().initial_sync_state(),
            sync_pb::DataTypeState::INITIAL_SYNC_STATE_UNSPECIFIED);
}

// Remote-apply path: ApplyRemoteConversationMetadata / ApplyRemoteEntry.

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteConversationMetadataInsertsNew) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "remote-conv";
  conversation->title = "Remote title";
  conversation->model_key = "model-x";
  conversation->total_tokens = 100;
  conversation->trimmed_tokens = 5;

  EXPECT_TRUE(db_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                   base::Time()));

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->uuid, "remote-conv");
  EXPECT_EQ(conversations[0]->title, "Remote title");
  ASSERT_TRUE(conversations[0]->model_key.has_value());
  EXPECT_EQ(*conversations[0]->model_key, "model-x");
  EXPECT_EQ(conversations[0]->total_tokens, 100u);
  EXPECT_EQ(conversations[0]->trimmed_tokens, 5u);
}

TEST_F(AIChatDatabaseSyncTest,
       ApplyRemoteConversationMetadataUpsertPreservesEntries) {
  // Seed a conversation with one entry through the normal local path.
  {
    auto conversation = mojom::Conversation::New();
    conversation->uuid = "conv";
    conversation->title = "Original";
    ASSERT_TRUE(db_->AddConversation(std::move(conversation), {},
                                     CreateQueryEntry("entry-1")));
  }

  // Upsert remote metadata for the same uuid with a changed title/tokens.
  auto updated = mojom::Conversation::New();
  updated->uuid = "conv";
  updated->title = "Updated";
  updated->total_tokens = 42;
  EXPECT_TRUE(
      db_->ApplyRemoteConversationMetadata(std::move(updated), base::Time()));

  // Metadata is updated...
  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->title, "Updated");
  EXPECT_EQ(conversations[0]->total_tokens, 42u);

  // ...and the existing entry survives.
  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->entries.size(), 1u);
  EXPECT_EQ(data->entries[0]->uuid, "entry-1");
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteConversationMetadataTwice) {
  // Replaying this device's own record leaves the row unchanged, which must
  // still take the update path rather than insert a duplicate uuid.
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->title = "Title";
  conversation->total_tokens = 42;
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(conversation->Clone(),
                                                   base::Time()));
  EXPECT_TRUE(db_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                   base::Time()));

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->title, "Title");
  EXPECT_EQ(conversations[0]->total_tokens, 42u);
}

TEST_F(AIChatDatabaseSyncTest,
       ApplyRemoteConversationMetadataEncryptionFailureKeepsTitle) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->title = "Original";
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(conversation->Clone(),
                                                   base::Time()));

  db_.reset();
  db_ = std::make_unique<AIChatDatabase>(
      db_file_path(), os_crypt_async::GetTestEncryptorWithoutKeysForTesting());
  conversation->title = "Updated";
  EXPECT_FALSE(db_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                    base::Time()));

  db_.reset();
  base::test::TestFuture<scoped_refptr<os_crypt_async::Encryptor>> future;
  os_crypt_->GetInstance(future.GetCallback());
  db_ = std::make_unique<AIChatDatabase>(db_file_path(), future.Take());
  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->title, "Original");
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryCreatesStubConversation) {
  auto make_entry = [](std::string_view uuid, std::string_view text) {
    auto entry = mojom::ConversationTurn::New();
    entry->uuid = std::string(uuid);
    entry->character_type = mojom::CharacterType::HUMAN;
    entry->action_type = mojom::ActionType::QUERY;
    entry->text = std::string(text);
    entry->created_time = base::Time::Now();
    return entry;
  };

  // No parent conversation exists yet, so a stub is created to hold the
  // entry, and it still counts as the parent for the next one.
  EXPECT_TRUE(db_->ApplyRemoteEntry("orphan-conv",
                                    make_entry("entry-1", "Orphan entry"),
                                    base::Time(), {}, {}));
  EXPECT_TRUE(db_->ApplyRemoteEntry("orphan-conv",
                                    make_entry("entry-2", "Second entry"),
                                    base::Time(), {}, {}));

  // The stub isn't listed until its metadata record arrives. It reads as no
  // row, so sync writes that record over it, whatever time the record carries.
  EXPECT_TRUE(db_->GetAllConversations().empty());
  EXPECT_THAT(db_->GetConversationModifiedTime("orphan-conv"), IsNoRow());

  auto data = db_->GetConversationData("orphan-conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->entries.size(), 2u);
  EXPECT_EQ(data->entries[0]->uuid, "entry-1");
  EXPECT_EQ(data->entries[0]->text, "Orphan entry");
  EXPECT_EQ(data->entries[1]->uuid, "entry-2");
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryReplacesExistingEntry) {
  auto make_entry = [](const std::string& text) {
    auto entry = mojom::ConversationTurn::New();
    entry->uuid = "entry-1";
    entry->character_type = mojom::CharacterType::HUMAN;
    entry->action_type = mojom::ActionType::QUERY;
    entry->text = text;
    entry->created_time = base::Time::Now();
    return entry;
  };

  EXPECT_TRUE(db_->ApplyRemoteEntry("conv", make_entry("Original"),
                                    base::Time(), {}, {}));
  EXPECT_TRUE(db_->ApplyRemoteEntry("conv", make_entry("Replaced"),
                                    base::Time(), {}, {}));

  // Same uuid is fully replaced, not duplicated.
  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->entries.size(), 1u);
  EXPECT_EQ(data->entries[0]->text, "Replaced");
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryReplacesChildRows) {
  // The query entry carries uploaded files and the response entry carries one
  // event of every kind that lands in its own table. Re-applying a trimmed
  // revision of each must replace those child rows rather than accumulate
  // them.
  auto history =
      CreateSampleChatHistory(1u, 0, /*num_uploaded_files_per_query=*/2u);
  ASSERT_EQ(history.size(), 2u);
  ASSERT_EQ(history[0]->uploaded_files->size(), 2u);
  history[1]->events->push_back(CreateWebSourcesEvent());
  history[1]->events->push_back(CreateInlineSearchEvent());
  history[1]->events->push_back(CreateToolUseEvent());
  ASSERT_EQ(history[1]->events->size(), 6u);

  EXPECT_TRUE(
      db_->ApplyRemoteEntry("conv", history[0]->Clone(), base::Time(), {}, {}));
  EXPECT_TRUE(
      db_->ApplyRemoteEntry("conv", history[1]->Clone(), base::Time(), {}, {}));
  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ExpectConversationHistoryEquals(FROM_HERE, data->entries, history);

  history[0]->uploaded_files->pop_back();
  history[1]->events->erase(history[1]->events->begin() + 1,
                            history[1]->events->end());
  EXPECT_TRUE(
      db_->ApplyRemoteEntry("conv", history[0]->Clone(), base::Time(), {}, {}));
  EXPECT_TRUE(
      db_->ApplyRemoteEntry("conv", history[1]->Clone(), base::Time(), {}, {}));
  auto trimmed_data = db_->GetConversationData("conv");
  ASSERT_TRUE(trimmed_data);
  ExpectConversationHistoryEquals(FROM_HERE, trimmed_data->entries, history);
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryPersistsEdits) {
  // Sync does not carry edit revisions, but a caller that wants to keep the
  // local ones can hand them back in |entry->edits| and ApplyRemoteEntry must
  // write them out as edit rows in order.
  const base::Time now = base::Time::Now();
  auto make_revision = [](std::string_view uuid, std::string_view text,
                          base::Time created_time) {
    auto revision = mojom::ConversationTurn::New();
    revision->uuid = std::string(uuid);
    revision->character_type = mojom::CharacterType::HUMAN;
    revision->action_type = mojom::ActionType::QUERY;
    revision->text = std::string(text);
    revision->created_time = created_time;
    return revision;
  };

  auto entry = make_revision("entry-1", "Original", now);
  entry->edits.emplace();
  entry->edits->push_back(
      make_revision("edit-1", "First revision", now + base::Minutes(1)));
  entry->edits->push_back(
      make_revision("edit-2", "Second revision", now + base::Minutes(2)));
  auto expected = entry->Clone();

  ASSERT_TRUE(
      db_->ApplyRemoteEntry("conv", std::move(entry), base::Time(), {}, {}));

  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->entries.size(), 1u);
  ExpectConversationEntryEquals(FROM_HERE, data->entries[0], expected);
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryReplacesEditChildRows) {
  // An edit row owns its own event rows, keyed by the edit's uuid rather than
  // the head's, so deleting the edit rows flat leaves them behind. The
  // re-insert then collides on PRIMARY KEY(conversation_entry_uuid,
  // event_order) and the stale event is read back instead.
  const base::Time now = base::Time::Now();
  auto make_entry = [&now](std::string_view edit_completion) {
    auto make_response = [](std::string_view uuid, std::string_view completion,
                            base::Time created_time) {
      auto response = mojom::ConversationTurn::New();
      response->uuid = std::string(uuid);
      response->character_type = mojom::CharacterType::ASSISTANT;
      response->action_type = mojom::ActionType::RESPONSE;
      response->created_time = created_time;
      response->events = std::vector<mojom::ConversationEntryEventPtr>();
      response->events->push_back(
          mojom::ConversationEntryEvent::NewCompletionEvent(
              mojom::CompletionEvent::New(std::string(completion))));
      return response;
    };
    auto entry = make_response("entry-1", "Head completion", now);
    entry->edits.emplace();
    entry->edits->push_back(
        make_response("edit-1", edit_completion, now + base::Minutes(1)));
    return entry;
  };

  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", make_entry("Before"), base::Time(),
                                    {}, {}));
  ASSERT_TRUE(
      db_->ApplyRemoteEntry("conv", make_entry("After"), base::Time(), {}, {}));

  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->entries.size(), 1u);
  ExpectConversationEntryEquals(FROM_HERE, data->entries[0],
                                make_entry("After"));
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryKeepsExistingConversation) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->title = "Remote title";
  conversation->model_key = "model-x";
  conversation->total_tokens = 100;
  conversation->trimmed_tokens = 5;
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                   base::Time()));

  EXPECT_TRUE(db_->ApplyRemoteEntry("conv", CreateQueryEntry("entry-1"),
                                    base::Time(), {}, {}));

  // The stub insert must not overwrite metadata that already arrived.
  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->title, "Remote title");
  ASSERT_TRUE(conversations[0]->model_key.has_value());
  EXPECT_EQ(*conversations[0]->model_key, "model-x");
  EXPECT_EQ(conversations[0]->total_tokens, 100u);
  EXPECT_EQ(conversations[0]->trimmed_tokens, 5u);
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteConversationMetadataFillsInStub) {
  // Records can arrive in either order: an entry first leaves a hidden stub
  // row that the metadata record then fills in and lists, without disturbing
  // the entry.
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", CreateQueryEntry("entry-1"),
                                    base::Time(), {}, {}));
  ASSERT_TRUE(db_->GetAllConversations().empty());

  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->title = "Late title";
  conversation->total_tokens = 42;
  EXPECT_TRUE(db_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                   base::Time()));

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->title, "Late title");
  EXPECT_EQ(conversations[0]->total_tokens, 42u);

  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->entries.size(), 1u);
  EXPECT_EQ(data->entries[0]->uuid, "entry-1");
}

// A conversation another device deleted is saved again by this device's next
// turn. A turn from a third device that arrived after the delete may hold the
// uuid in a hidden stub row by then, which adding the conversation fills in and
// lists, rather than colliding with it.
TEST_F(AIChatDatabaseSyncTest, AddConversationFillsInStub) {
  auto remote_entry = mojom::ConversationTurn::New();
  remote_entry->uuid = "remote-entry";
  remote_entry->character_type = mojom::CharacterType::HUMAN;
  remote_entry->action_type = mojom::ActionType::QUERY;
  remote_entry->text = "From a third device";
  remote_entry->created_time = base::Time::Now();
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", std::move(remote_entry),
                                    base::Time(), {}, {}));
  ASSERT_TRUE(db_->GetAllConversations().empty());

  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->title = "Title";
  auto local_entry = mojom::ConversationTurn::New();
  local_entry->uuid = "local-entry";
  local_entry->character_type = mojom::CharacterType::HUMAN;
  local_entry->action_type = mojom::ActionType::QUERY;
  local_entry->text = "From this device";
  local_entry->created_time = base::Time::Now();
  EXPECT_TRUE(db_->AddConversation(std::move(conversation), {},
                                   std::move(local_entry)));

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->title, "Title");
  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  EXPECT_THAT(base::ToVector(data->entries, &mojom::ConversationTurn::uuid),
              testing::UnorderedElementsAre("remote-entry", "local-entry"));
}

// Adding a conversation updates a row that already has its uuid, so when the
// title can't be encrypted, adding it fails rather than clear the stored title.
TEST_F(AIChatDatabaseSyncTest, AddConversationEncryptionFailureKeepsTitle) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->title = "Original";
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(conversation->Clone(),
                                                   base::Time()));

  db_.reset();
  db_ = std::make_unique<AIChatDatabase>(
      db_file_path(), os_crypt_async::GetTestEncryptorWithoutKeysForTesting());
  conversation->title = "Updated";
  auto entry = mojom::ConversationTurn::New();
  entry->uuid = "entry";
  entry->character_type = mojom::CharacterType::HUMAN;
  entry->action_type = mojom::ActionType::QUERY;
  entry->text = "From this device";
  entry->created_time = base::Time::Now();
  EXPECT_FALSE(
      db_->AddConversation(std::move(conversation), {}, std::move(entry)));

  db_.reset();
  base::test::TestFuture<scoped_refptr<os_crypt_async::Encryptor>> future;
  os_crypt_->GetInstance(future.GetCallback());
  db_ = std::make_unique<AIChatDatabase>(db_file_path(), future.Take());
  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->title, "Original");
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryPersistsAssociatedContent) {
  std::vector<mojom::AssociatedContentPtr> associated_content;
  auto content = mojom::AssociatedContent::New();
  content->uuid = "ac-1";
  content->content_type = mojom::ContentType::PageContent;
  content->url = GURL("https://example.com");
  content->content_used_percentage = 50;
  content->conversation_turn_uuid = "entry-1";
  associated_content.push_back(std::move(content));
  std::vector<std::string> contents = {"page text"};

  EXPECT_TRUE(db_->ApplyRemoteEntry("conv", CreateQueryEntry("entry-1"),
                                    base::Time(), std::move(associated_content),
                                    std::move(contents)));

  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->associated_content.size(), 1u);
  EXPECT_EQ(data->associated_content[0]->content_uuid, "ac-1");
  EXPECT_EQ(data->associated_content[0]->content, "page text");
  EXPECT_EQ(data->associated_content[0]->conversation_turn_uuid, "entry-1");
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryKeepsWorkspaceContent) {
  // Sync never carries Workspace content, so a remote entry can't include it.
  // Replacing the entry must keep this device's Workspace rows while still
  // replacing the synced content.
  auto entry = CreateQueryEntry("entry-1");

  auto make_content = [](std::string_view uuid, mojom::ContentType type,
                         std::string_view url) {
    auto content = mojom::AssociatedContent::New();
    content->uuid = std::string(uuid);
    content->content_type = type;
    content->title = "Title";
    content->url = GURL(url);
    content->content_used_percentage = 50;
    content->conversation_turn_uuid = "entry-1";
    return content;
  };

  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->associated_content.push_back(make_content(
      "workspace-ac", mojom::ContentType::Workspace, "https://workspace.test"));
  conversation->associated_content.push_back(make_content(
      "page-ac", mojom::ContentType::PageContent, "https://example.com"));
  ASSERT_TRUE(db_->AddConversation(std::move(conversation),
                                   {"workspace text", "page text"},
                                   entry->Clone()));

  std::vector<mojom::AssociatedContentPtr> remote_content;
  remote_content.push_back(make_content(
      "page-ac", mojom::ContentType::PageContent, "https://example.com"));
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", entry->Clone(), base::Time(),
                                    std::move(remote_content),
                                    {"updated page text"}));

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  const auto& listed_content = conversations[0]->associated_content;
  EXPECT_EQ(listed_content.size(), 2u);
  auto workspace = std::ranges::find(listed_content, "workspace-ac",
                                     &mojom::AssociatedContent::uuid);
  ASSERT_NE(workspace, listed_content.end());
  EXPECT_EQ((*workspace)->content_type, mojom::ContentType::Workspace);
  EXPECT_EQ((*workspace)->title, "Title");
  EXPECT_EQ((*workspace)->url, GURL("https://workspace.test"));
  EXPECT_EQ((*workspace)->content_used_percentage, 50);
  EXPECT_EQ((*workspace)->conversation_turn_uuid, "entry-1");

  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->associated_content.size(), 2u);
  EXPECT_EQ(data->associated_content[0]->content_uuid, "page-ac");
  EXPECT_EQ(data->associated_content[0]->content, "updated page text");
  EXPECT_EQ(data->associated_content[1]->content_uuid, "workspace-ac");
  EXPECT_EQ(data->associated_content[1]->content, "workspace text");

  // Deleting the entry locally still deletes its Workspace content.
  ASSERT_TRUE(db_->DeleteConversationEntry("entry-1"));
  data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  EXPECT_TRUE(data->associated_content.empty());
}

// Threads which originate from a replaced entry are device-local data (sync
// doesn't carry them), so they must survive the replace along with the
// thread's entries.
TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryKeepsOriginatingThreads) {
  const std::string thread_uuid = "thread_1";
  auto entry = mojom::ConversationTurn::New();
  entry->uuid = "entry-1";
  entry->character_type = mojom::CharacterType::HUMAN;
  entry->action_type = mojom::ActionType::QUERY;
  entry->text = "Hello";
  entry->created_time = base::Time::Now();

  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(
      db_->AddConversation(std::move(conversation), {}, entry->Clone()));

  ASSERT_TRUE(db_->AddConversationThread(
      mojom::Thread::New(thread_uuid, "conv", "entry-1", 0, 0, 0)));

  auto thread_entries = CreateSampleChatHistory(1u);
  for (auto& thread_entry : thread_entries) {
    thread_entry->thread_uuid = thread_uuid;
    ASSERT_TRUE(db_->AddConversationEntry("conv", thread_entry->Clone()));
  }

  // Replace the origin entry as sync would, with different text.
  auto remote_entry = entry->Clone();
  remote_entry->text = "Replaced";
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", std::move(remote_entry),
                                    base::Time::Now(), {}, {}));

  auto data = db_->GetConversationData("conv");
  ASSERT_TRUE(data);
  ASSERT_EQ(data->threads.size(), 1u);
  EXPECT_EQ(data->threads[0]->uuid, thread_uuid);
  EXPECT_EQ(data->threads[0]->entry_count, 2u);
  ASSERT_EQ(data->entries.size(), 1u);
  EXPECT_EQ(data->entries[0]->child_thread_uuids,
            std::vector<std::string>{thread_uuid});

  auto persisted_thread_entries =
      db_->GetConversationThreadEntries(thread_uuid);
  ASSERT_EQ(persisted_thread_entries.size(), 2u);
  EXPECT_EQ(persisted_thread_entries[0]->uuid, thread_entries[0]->uuid);
  EXPECT_EQ(persisted_thread_entries[1]->uuid, thread_entries[1]->uuid);
}

TEST_F(AIChatDatabaseSyncTest, GetConversationUuidForEntry) {
  auto conv_a = mojom::Conversation::New();
  conv_a->uuid = "conv-a";
  ASSERT_TRUE(db_->AddConversation(std::move(conv_a), {},
                                   CreateQueryEntry("entry-a1")));
  ASSERT_TRUE(
      db_->AddConversationEntry("conv-a", CreateQueryEntry("entry-a2")));
  auto conv_b = mojom::Conversation::New();
  conv_b->uuid = "conv-b";
  ASSERT_TRUE(db_->AddConversation(std::move(conv_b), {},
                                   CreateQueryEntry("entry-b1")));

  EXPECT_EQ(db_->GetConversationUuidForEntry("entry-a1"), "conv-a");
  EXPECT_EQ(db_->GetConversationUuidForEntry("entry-a2"), "conv-a");
  EXPECT_EQ(db_->GetConversationUuidForEntry("entry-b1"), "conv-b");
  EXPECT_EQ(db_->GetConversationUuidForEntry("no-such-entry"), std::nullopt);
}

TEST_F(AIChatDatabaseSyncTest, GetConversationUuidForAssociatedContent) {
  auto make_content = [](std::string_view uuid, std::string_view entry_uuid) {
    auto content = mojom::AssociatedContent::New();
    content->uuid = std::string(uuid);
    content->content_type = mojom::ContentType::PageContent;
    content->title = "Page";
    content->url = GURL("https://example.com");
    content->conversation_turn_uuid = std::string(entry_uuid);
    return content;
  };

  auto conv_a = mojom::Conversation::New();
  conv_a->uuid = "conv-a";
  conv_a->associated_content.push_back(make_content("content-a", "entry-a"));
  ASSERT_TRUE(db_->AddConversation(std::move(conv_a), {"Page text"},
                                   CreateQueryEntry("entry-a")));
  auto conv_b = mojom::Conversation::New();
  conv_b->uuid = "conv-b";
  conv_b->associated_content.push_back(make_content("content-b", "entry-b"));
  ASSERT_TRUE(db_->AddConversation(std::move(conv_b), {"Page text"},
                                   CreateQueryEntry("entry-b")));

  EXPECT_EQ(db_->GetConversationUuidForAssociatedContent("content-a"),
            "conv-a");
  EXPECT_EQ(db_->GetConversationUuidForAssociatedContent("content-b"),
            "conv-b");
  EXPECT_EQ(db_->GetConversationUuidForAssociatedContent("no-such-content"),
            std::nullopt);
}

TEST_F(AIChatDatabaseSyncTest, GetConversationEntryUuids) {
  auto edited_entry = CreateQueryEntry("entry-a1");
  edited_entry->edits = std::vector<mojom::ConversationTurnPtr>();
  edited_entry->edits->push_back(CreateQueryEntry("edit-a1"));
  auto conv_a = mojom::Conversation::New();
  conv_a->uuid = "conv-a";
  ASSERT_TRUE(
      db_->AddConversation(std::move(conv_a), {}, std::move(edited_entry)));
  ASSERT_TRUE(
      db_->AddConversationEntry("conv-a", CreateQueryEntry("entry-a2")));
  ASSERT_TRUE(db_->AddConversationThread(
      mojom::Thread::New("thread-a", "conv-a", "entry-a1", 0, 0, 0)));
  auto thread_entry = CreateQueryEntry("thread-entry-a");
  thread_entry->thread_uuid = "thread-a";
  ASSERT_TRUE(db_->AddConversationEntry("conv-a", std::move(thread_entry)));

  auto conv_b = mojom::Conversation::New();
  conv_b->uuid = "conv-b";
  ASSERT_TRUE(db_->AddConversation(std::move(conv_b), {},
                                   CreateQueryEntry("entry-b1")));

  // The edit and the thread entry aren't records of their own.
  auto entry_uuids = db_->GetConversationEntryUuids("conv-a");
  ASSERT_TRUE(entry_uuids);
  std::ranges::sort(*entry_uuids);
  EXPECT_EQ(*entry_uuids, (std::vector<std::string>{"entry-a1", "entry-a2"}));
  EXPECT_EQ(db_->GetConversationEntryUuids("no-such-conversation"),
            std::vector<std::string>());
}

TEST_F(AIChatDatabaseSyncTest, GetEditedEntryUuids) {
  EXPECT_THAT(db_->GetEditedEntryUuids(),
              testing::Optional(testing::IsEmpty()));

  auto make_edited_entry = [](std::string_view uuid, size_t edit_count) {
    auto entry = CreateQueryEntry(uuid);
    entry->edits.emplace();
    for (size_t i = 0; i < edit_count; ++i) {
      entry->edits->push_back(CreateQueryEntry(
          base::StrCat({uuid, "-edit-", base::NumberToString(i)})));
    }
    return entry;
  };
  auto conv_a = mojom::Conversation::New();
  conv_a->uuid = "conv-a";
  ASSERT_TRUE(db_->AddConversation(std::move(conv_a), {},
                                   make_edited_entry("edited-twice", 2)));
  ASSERT_TRUE(db_->AddConversationEntry("conv-a", CreateQueryEntry("plain")));
  auto conv_b = mojom::Conversation::New();
  conv_b->uuid = "conv-b";
  ASSERT_TRUE(db_->AddConversation(std::move(conv_b), {},
                                   make_edited_entry("edited-once", 1)));

  // Each edited entry is listed once, whatever its number of revisions.
  EXPECT_THAT(
      db_->GetEditedEntryUuids(),
      testing::Optional(testing::ElementsAre("edited-once", "edited-twice")));
}

TEST_F(AIChatDatabaseSyncTest, GetConversationEntryWithEdits) {
  auto edited = CreateQueryEntry("edited-entry");
  edited->text = "Original";
  auto edit = CreateQueryEntry("edit-1");
  edit->text = "Revised";
  edit->created_time = base::Time::Now() + base::Minutes(1);
  edited->edits.emplace();
  edited->edits->push_back(std::move(edit));
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(
      db_->AddConversation(std::move(conversation), {}, std::move(edited)));
  ASSERT_TRUE(
      db_->AddConversationEntry("conv", CreateQueryEntry("plain-entry")));

  auto entry = db_->GetConversationEntryWithEdits("edited-entry");
  ASSERT_TRUE(entry && *entry);
  EXPECT_EQ((*entry)->text, "Original");
  ASSERT_TRUE((*entry)->edits);
  ASSERT_EQ((*entry)->edits->size(), 1u);
  EXPECT_EQ((*entry)->edits->at(0)->text, "Revised");

  // An unedited entry comes back with no revisions. An edit row isn't itself
  // an entry, so it reads as no such entry.
  auto plain = db_->GetConversationEntryWithEdits("plain-entry");
  ASSERT_TRUE(plain && *plain);
  EXPECT_FALSE((*plain)->edits);
  for (std::string_view uuid : {"edit-1", "no-such-entry"}) {
    auto missing = db_->GetConversationEntryWithEdits(uuid);
    ASSERT_TRUE(missing);
    EXPECT_FALSE(*missing);
  }
}

TEST_F(AIChatDatabaseSyncTest, GetConversationEntryWithoutEdits) {
  auto edited = CreateQueryEntry("edited-entry");
  edited->text = "Original";
  auto edit = CreateQueryEntry("edit-1");
  edit->text = "Revised";
  edit->created_time = base::Time::Now() + base::Minutes(1);
  edited->edits.emplace();
  edited->edits->push_back(std::move(edit));
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(
      db_->AddConversation(std::move(conversation), {}, std::move(edited)));
  auto plain_entry = CreateQueryEntry("plain-entry");
  plain_entry->text = "Plain";
  ASSERT_TRUE(db_->AddConversationEntry("conv", std::move(plain_entry)));

  auto plain = db_->GetConversationEntryWithoutEdits("plain-entry");
  ASSERT_TRUE(plain && *plain);
  EXPECT_EQ((*plain)->text, "Plain");
  EXPECT_FALSE((*plain)->edits);

  // An edited entry comes back as its original row alone.
  auto entry = db_->GetConversationEntryWithoutEdits("edited-entry");
  ASSERT_TRUE(entry && *entry);
  EXPECT_EQ((*entry)->text, "Original");
  EXPECT_FALSE((*entry)->edits);

  // An edit row isn't itself an entry, so it reads as no such entry.
  for (std::string_view uuid : {"edit-1", "no-such-entry"}) {
    auto missing = db_->GetConversationEntryWithoutEdits(uuid);
    ASSERT_TRUE(missing);
    EXPECT_FALSE(*missing);
  }
}

TEST_F(AIChatDatabaseSyncTest, GetAssociatedContentTexts) {
  auto make_content = [](std::string_view uuid, std::string_view entry_uuid) {
    auto content = mojom::AssociatedContent::New();
    content->uuid = std::string(uuid);
    content->content_type = mojom::ContentType::PageContent;
    content->title = "Page";
    content->url = GURL("https://example.com");
    content->conversation_turn_uuid = std::string(entry_uuid);
    return content;
  };
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->associated_content.push_back(
      make_content("content-1", "entry-1"));
  conversation->associated_content.push_back(
      make_content("content-2", "entry-1"));
  conversation->associated_content.push_back(
      make_content("content-3", "entry-1"));
  conversation->associated_content.push_back(
      make_content("content-4", "entry-2"));
  ASSERT_TRUE(db_->AddConversation(std::move(conversation),
                                   {"Page one", "Page two", "", "Page four"},
                                   CreateQueryEntry("entry-1")));
  ASSERT_TRUE(db_->AddConversationEntry("conv", CreateQueryEntry("entry-2")));

  // Content with no text is left out.
  EXPECT_THAT(db_->GetAssociatedContentTexts("entry-1"),
              testing::Optional(testing::ElementsAre(
                  testing::Pair("content-1", "Page one"),
                  testing::Pair("content-2", "Page two"))));
  EXPECT_THAT(db_->GetAssociatedContentTexts("entry-2"),
              testing::Optional(testing::ElementsAre(
                  testing::Pair("content-4", "Page four"))));
  EXPECT_THAT(db_->GetAssociatedContentTexts("no-such-entry"),
              testing::Optional(testing::IsEmpty()));
}

// No such row reads as no row, not as a failed read.
TEST_F(AIChatDatabaseSyncTest, MissingRowReadsAsNoRow) {
  EXPECT_THAT(db_->GetConversationModifiedTime("no-such-conv"), IsNoRow());
  EXPECT_THAT(db_->GetEntryModifiedTime("no-such-entry"), IsNoRow());
}

TEST_F(AIChatDatabaseSyncTest, ConversationChangesSetModifiedTime) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(db_->AddConversation(std::move(conversation), {},
                                   CreateQueryEntry("entry-1")));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(base::Time::Now()));

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->UpdateConversationTitle("conv", "Renamed"));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(base::Time::Now()));

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->UpdateConversationModelKey("conv", "model-x"));
  const base::Time model_changed = base::Time::Now();
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(model_changed));

  // Each new entry saves the model again, and token counts change with every
  // reply. Neither should make this copy newer than another device's rename.
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->UpdateConversationModelKey("conv", "model-x"));
  ASSERT_TRUE(db_->UpdateConversationTokenInfo("conv", 100, 10));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(model_changed));

  auto conversations = db_->GetAllConversations();
  ASSERT_EQ(conversations.size(), 1u);
  EXPECT_EQ(conversations[0]->model_key, "model-x");
  EXPECT_EQ(conversations[0]->total_tokens, 100u);
}

TEST_F(AIChatDatabaseSyncTest, AddConversationEntrySetsModifiedTime) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(db_->AddConversation(std::move(conversation), {},
                                   CreateQueryEntry("entry-1")));
  // Stamped 1µs after the conversation, which is stamped first.
  const base::Time added = base::Time::Now() + base::Microseconds(1);
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(added));

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->AddConversationEntry("conv", CreateQueryEntry("entry-2")));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-2"),
              IsModifiedAt(base::Time::Now()));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(added));

  // An edit is saved by removing the entry and adding it back with the edit.
  // Sync sends the edited entry under the original entry's uuid, so that's
  // the entry whose time moves. Adding the entry and then its edit each stamp
  // it, so it ends 1µs after the current time.
  task_environment_.FastForwardBy(base::Minutes(1));
  auto edited = CreateQueryEntry("entry-1");
  edited->edits.emplace();
  edited->edits->push_back(CreateQueryEntry("edit-1"));
  ASSERT_TRUE(db_->DeleteConversationEntry("entry-1"));
  ASSERT_TRUE(db_->AddConversationEntry("conv", std::move(edited)));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"),
              IsModifiedAt(base::Time::Now() + base::Microseconds(1)));
}

TEST_F(AIChatDatabaseSyncTest, AssociatedContentChangesSetEntryModifiedTime) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  conversation->associated_content = CreatePageContent();
  ASSERT_TRUE(db_->AddConversation(std::move(conversation), {"page text"},
                                   CreateQueryEntry("entry-1")));
  const std::optional<AIChatDatabase::ModifiedTime> added =
      db_->GetEntryModifiedTime("entry-1");
  ASSERT_TRUE(added);

  // Each new entry saves all of the conversation's content again. Content
  // that hasn't changed leaves its entry's time alone.
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->AddOrUpdateAssociatedContent("conv", CreatePageContent(),
                                                {"page text"}));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"),
              IsModifiedAt(added->time()));

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->AddOrUpdateAssociatedContent("conv", CreatePageContent(),
                                                {"updated page text"}));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"),
              IsModifiedAt(base::Time::Now()));

  task_environment_.FastForwardBy(base::Minutes(1));
  auto changed_title = CreatePageContent();
  changed_title[0]->title = "new title";
  ASSERT_TRUE(db_->AddOrUpdateAssociatedContent(
      "conv", std::move(changed_title), {"updated page text"}));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"),
              IsModifiedAt(base::Time::Now()));

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->DeleteAssociatedWebContent(std::nullopt, std::nullopt));
  const base::Time cleared = base::Time::Now();
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(cleared));

  // Nothing is left to clear.
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->DeleteAssociatedWebContent(std::nullopt, std::nullopt));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(cleared));
}

TEST_F(AIChatDatabaseSyncTest, UpdateUploadedFilesSetsEntryModifiedTime) {
  auto entry = mojom::ConversationTurn::New();
  entry->uuid = "entry-1";
  entry->character_type = mojom::CharacterType::HUMAN;
  entry->action_type = mojom::ActionType::QUERY;
  entry->text = "Question";
  entry->created_time = base::Time::Now();
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(
      db_->AddConversation(std::move(conversation), {}, std::move(entry)));

  // Sync sends the files with the entry, so another device must see the
  // entry as changed.
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->UpdateUploadedFiles(
      "entry-1",
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot)));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"),
              IsModifiedAt(base::Time::Now()));
}

TEST_F(AIChatDatabaseSyncTest, UpdateToolUseEventSetsEntryModifiedTime) {
  auto response = mojom::ConversationTurn::New();
  response->uuid = "entry-1";
  response->character_type = mojom::CharacterType::ASSISTANT;
  response->action_type = mojom::ActionType::RESPONSE;
  response->created_time = base::Time::Now();
  response->events.emplace();
  response->events->push_back(CreateToolUseEvent());
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(
      db_->AddConversation(std::move(conversation), {}, std::move(response)));

  auto tool_use_with_output = [] {
    auto tool_use = CreateToolUseEvent()->get_tool_use_event()->Clone();
    tool_use->output.emplace();
    tool_use->output->push_back(mojom::ContentBlock::NewTextContentBlock(
        mojom::TextContentBlock::New("tool output")));
    return tool_use;
  };

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->UpdateToolUseEvent("entry-1", 0, tool_use_with_output()));
  const base::Time updated = base::Time::Now();
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(updated));

  // An update that matches no stored event changes nothing.
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->UpdateToolUseEvent("entry-1", 5, tool_use_with_output()));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(updated));
}

TEST_F(AIChatDatabaseSyncTest,
       ApplyRemoteConversationMetadataStoresRecordTime) {
  // The record's own time is stored, not the time it arrived.
  const base::Time record_time = base::Time::Now() - base::Days(1);
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(
      db_->ApplyRemoteConversationMetadata(conversation->Clone(), record_time));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(record_time));

  // A record without a time leaves none.
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                   base::Time()));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(base::Time()));
}

TEST_F(AIChatDatabaseSyncTest, ApplyRemoteEntryStoresRecordTime) {
  // Writing the entry's edits and associated content goes through the local
  // write paths, which set the current time. The record's own time must win.
  const base::Time record_time = base::Time::Now() - base::Days(1);
  auto make_entry = [] {
    auto entry = CreateQueryEntry("entry-1");
    entry->edits.emplace();
    entry->edits->push_back(CreateQueryEntry("edit-1"));
    return entry;
  };
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", make_entry(), record_time,
                                    CreatePageContent(), {"page text"}));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(record_time));

  // A record without a time leaves none.
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", make_entry(), base::Time(),
                                    CreatePageContent(), {"page text"}));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-1"), IsModifiedAt(base::Time()));
}

// Another device's clock is ahead of this one's. A rename made here after its
// record arrived is still the later change, so it's stamped 1µs after the
// record's time rather than with this device's clock.
TEST_F(AIChatDatabaseSyncTest, LocalChangeIsStampedAfterANewerRecord) {
  const base::Time record_time = base::Time::Now() + base::Minutes(10);
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(std::move(conversation),
                                                   record_time));

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->UpdateConversationTitle("conv", "Renamed"));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(record_time + base::Microseconds(1)));
}

// An edit deletes the entry and adds it back, so the entry's stored time is
// gone when the edit is stamped. The edit is still stamped after the record
// it follows.
TEST_F(AIChatDatabaseSyncTest, EditIsStampedAfterANewerRecord) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(db_->AddConversation(std::move(conversation), {},
                                   CreateQueryEntry("entry-1")));
  const base::Time record_time = base::Time::Now() + base::Minutes(10);
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", CreateQueryEntry("entry-1"),
                                    record_time, {}, {}));

  task_environment_.FastForwardBy(base::Minutes(1));
  auto edited = CreateQueryEntry("entry-1");
  edited->edits.emplace();
  edited->edits->push_back(CreateQueryEntry("edit-1"));
  ASSERT_TRUE(db_->DeleteConversationEntry("entry-1"));
  ASSERT_TRUE(db_->AddConversationEntry("conv", std::move(edited)));
  const std::optional<AIChatDatabase::ModifiedTime> edit_time =
      db_->GetEntryModifiedTime("entry-1");
  ASSERT_TRUE(edit_time);
  ASSERT_TRUE(edit_time->exists());
  EXPECT_GT(edit_time->time(), record_time);
}

// The latest stored time, from either table, is read again when the database
// opens, so a change made after a restart is still stamped after it.
TEST_F(AIChatDatabaseSyncTest, LatestModifiedTimeIsReadOnOpen) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(
      std::move(conversation), base::Time::Now() + base::Minutes(5)));
  const base::Time entry_time = base::Time::Now() + base::Minutes(10);
  ASSERT_TRUE(db_->ApplyRemoteEntry("conv", CreateQueryEntry("entry-1"),
                                    entry_time, {}, {}));

  OpenDatabase();
  ASSERT_TRUE(db_->UpdateConversationTitle("conv", "Renamed"));
  const base::Time renamed = entry_time + base::Microseconds(1);
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"), IsModifiedAt(renamed));

  OpenDatabase();
  ASSERT_TRUE(db_->AddConversationEntry("conv", CreateQueryEntry("entry-2")));
  EXPECT_THAT(db_->GetEntryModifiedTime("entry-2"),
              IsModifiedAt(renamed + base::Microseconds(1)));
}

// Two changes in the same instant get different times, so the second counts
// as newer than the first.
TEST_F(AIChatDatabaseSyncTest, LocalChangesInOneInstantGetIncreasingTimes) {
  auto conversation = mojom::Conversation::New();
  conversation->uuid = "conv";
  ASSERT_TRUE(db_->ApplyRemoteConversationMetadata(
      std::move(conversation), base::Time::Now() - base::Days(1)));

  ASSERT_TRUE(db_->UpdateConversationTitle("conv", "First"));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(base::Time::Now()));
  ASSERT_TRUE(db_->UpdateConversationTitle("conv", "Second"));
  EXPECT_THAT(db_->GetConversationModifiedTime("conv"),
              IsModifiedAt(base::Time::Now() + base::Microseconds(1)));
}

// Test the migration for each version upgrade
class AIChatDatabaseMigrationTest : public testing::Test,
                                    public testing::WithParamInterface<int> {
 public:
  AIChatDatabaseMigrationTest() = default;

  void SetUp() override {
    CHECK(temp_directory_.CreateUniqueTempDir());
    database_dump_location_ = database_dump_location_.AppendASCII("brave")
                                  .AppendASCII("components")
                                  .AppendASCII("test")
                                  .AppendASCII("data")
                                  .AppendASCII("ai_chat");
    os_crypt_ = os_crypt_async::GetTestOSCryptAsyncForTesting(
        /*is_sync_for_unittests=*/true);

    // Create database when os_crypt is ready
    base::test::TestFuture<scoped_refptr<os_crypt_async::Encryptor>> future;
    os_crypt_->GetInstance(future.GetCallback());
    CreateDatabase(
        absl::StrFormat("aichat_database_dump_version_%d.sql", version()));
    db_ = std::make_unique<AIChatDatabase>(db_file_path(), future.Take());
  }

  void TearDown() override {
    // Verify that the db was init successfully and not using default return
    // values.
    EXPECT_TRUE(IsInitOk());
    db_.reset();
    // Verify current version of database is latest
    sql::Database db(sql::Database::Tag("AIChatDatabase"));
    sql::MetaTable meta_table;
    ASSERT_TRUE(db.Open(db_file_path()));
    ASSERT_TRUE(meta_table.Init(&db, kCurrentDatabaseVersion,
                                kCompatibleDatabaseVersionNumber));
    EXPECT_EQ(kCompatibleDatabaseVersionNumber,
              meta_table.GetCompatibleVersionNumber());
    EXPECT_EQ(kCurrentDatabaseVersion, meta_table.GetVersionNumber());
    db.Close();
    ASSERT_TRUE(temp_directory_.Delete());
  }

  // Creates the database from |sql_file|.
  void CreateDatabase(std::string_view sql_file) {
    base::FilePath database_dump =
        base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT);
    database_dump =
        database_dump.Append(database_dump_location_).AppendASCII(sql_file);
    ASSERT_TRUE(sql::test::CreateDatabaseFromSQL(db_file_path(), database_dump))
        << "Could not create database from sql dump file at: "
        << database_dump.value();
  }

  bool IsInitOk() {
    return db_->db_init_status_.has_value() &&
           db_->db_init_status_.value() == sql::InitStatus::INIT_OK;
  }

  base::FilePath db_file_path() {
    return temp_directory_.GetPath().AppendASCII("test_ai_chat.db");
  }

  // Returns the database version for the test.
  int version() const { return GetParam(); }

  int CountRowsForEntry(std::string_view table, std::string_view entry_uuid) {
    sql::Statement statement(db_->GetDB().GetUniqueStatement(absl::StrFormat(
        "SELECT COUNT(*) FROM %s WHERE conversation_entry_uuid=?", table)));
    CHECK(statement.is_valid());
    statement.BindString(0, entry_uuid);
    CHECK(statement.Step());
    return statement.ColumnInt(0);
  }

 protected:
  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::FilePath database_dump_location_;
  base::ScopedTempDir temp_directory_;
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  std::unique_ptr<AIChatDatabase> db_;
};

INSTANTIATE_TEST_SUITE_P(
    ,
    AIChatDatabaseMigrationTest,
    testing::Range(kLowestSupportedDatabaseVersion, kCurrentDatabaseVersion),
    [](const testing::TestParamInfo<AIChatDatabaseMigrationTest::ParamType>&
           info) {
      return absl::StrFormat("From_v%d_to_v%d", info.param,
                             kCurrentDatabaseVersion);
    });

// Tests the migration of the database from version() to kCurrentVersionNumber
TEST_P(AIChatDatabaseMigrationTest, MigrationToVCurrent) {
  if (version() == kCurrentDatabaseVersion) {
    return;
  }

  // V2 Specific Migration checks
  {
    // Verify we have existing entries
    auto conversations = db_->GetAllConversations();
    ASSERT_GT(conversations.size(), 0u);
    auto first_conversation_data =
        db_->GetConversationData(conversations[0]->uuid);
    ASSERT_TRUE(first_conversation_data);
    EXPECT_GT(first_conversation_data->entries.size(), 0u);
    // ConversationEntry table changed, check it persists correctly
    auto now = base::Time::Now();
    const std::string uuid = "migrationtest";
    const mojom::ConversationPtr metadata = mojom::Conversation::New(
        uuid, "title", now - base::Hours(2), true, std::nullopt, 0, 0, false,
        std::vector<mojom::AssociatedContentPtr>());

    // Persist the first entry (and get the response ready)
    auto history = CreateSampleChatHistory(1u);
    // Edit the prompt to show that the prompt is persisted
    history[0]->prompt = "first entry prompt";

    EXPECT_TRUE(
        db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
    // Persist the response entry
    EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));

    // Test getting the conversation entries
    mojom::ConversationArchivePtr result = db_->GetConversationData(uuid);
    ASSERT_TRUE(result);
    ExpectConversationHistoryEquals(FROM_HERE, result->entries, history);

    // Add another pair of entries
    auto next_history = CreateSampleChatHistory(1u, 1);
    EXPECT_TRUE(db_->AddConversationEntry(uuid, next_history[0]->Clone()));
    EXPECT_TRUE(db_->AddConversationEntry(uuid, next_history[1]->Clone()));

    // Verify all entries are returned
    mojom::ConversationArchivePtr result_2 = db_->GetConversationData(uuid);
    ASSERT_TRUE(result_2);
    for (auto& entry : next_history) {
      history.push_back(std::move(entry));
    }
    ExpectConversationHistoryEquals(FROM_HERE, result_2->entries, history);
  }

  // V3 Specific Migration checks
  {
    // Make sure conversations have the default value after migration
    auto existing_conversations = db_->GetAllConversations();
    ASSERT_EQ(existing_conversations.size(), 3u);
    EXPECT_EQ(existing_conversations[0]->total_tokens, 0u);
    EXPECT_EQ(existing_conversations[0]->trimmed_tokens, 0u);
    EXPECT_EQ(existing_conversations[1]->total_tokens, 0u);
    EXPECT_EQ(existing_conversations[1]->trimmed_tokens, 0u);
    // This one was created above and not from
    // test/data/ai_chat/aichat_database_dump_version_[%i].sql
    EXPECT_EQ(existing_conversations[2]->total_tokens, 0u);
    EXPECT_EQ(existing_conversations[2]->trimmed_tokens, 0u);

    auto history = CreateSampleChatHistory(1u);

    // Create site info with the new token field
    const std::string uuid = "migrationtest2";
    const std::string content_uuid = "content_uuid";
    std::vector<mojom::AssociatedContentPtr> associated_content;
    associated_content.push_back(mojom::AssociatedContent::New(
        content_uuid, mojom::ContentType::PageContent, "test title", 1,
        GURL("https://example.com"), 62, history.front()->uuid.value(), false));

    uint64_t expected_total_tokens = 3770;
    uint64_t expected_trimmed_tokens = 100;
    auto metadata = mojom::Conversation::New(
        uuid, "title", base::Time::Now(), true, std::nullopt,
        expected_total_tokens, expected_trimmed_tokens, false,
        std::move(associated_content));

    // Add a conversation entry
    std::vector<std::string> expected_contents = {"Test content"};
    EXPECT_TRUE(db_->AddConversation(metadata->Clone(), expected_contents,
                                     history[0]->Clone()));

    // Verify the token values were properly stored after migration
    auto conversations = db_->GetAllConversations();
    auto* test_conversation = GetConversation(FROM_HERE, conversations, uuid);
    ASSERT_TRUE(test_conversation);
    EXPECT_EQ(test_conversation->total_tokens, expected_total_tokens);
    EXPECT_EQ(test_conversation->trimmed_tokens, expected_trimmed_tokens);
  }

  // V4 Specific Migration checks
  {
    if (version() == 3) {
      auto conversation_with_image =
          db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1");
      ASSERT_TRUE(conversation_with_image);
      ASSERT_EQ(conversation_with_image->entries.size(), 2u);
      ASSERT_TRUE(conversation_with_image->entries[0]->uploaded_files);
      ASSERT_TRUE(conversation_with_image->entries[1]->uploaded_files);
      ASSERT_EQ(conversation_with_image->entries[0]->uploaded_files->size(),
                2u);
      ASSERT_EQ(conversation_with_image->entries[1]->uploaded_files->size(),
                1u);
      EXPECT_EQ(
          conversation_with_image->entries[0]->uploaded_files->at(0)->type,
          mojom::UploadedFileType::kImage);
      EXPECT_EQ(
          conversation_with_image->entries[0]->uploaded_files->at(1)->type,
          mojom::UploadedFileType::kImage);
      EXPECT_EQ(
          conversation_with_image->entries[1]->uploaded_files->at(0)->type,
          mojom::UploadedFileType::kImage);
    }

    // Verify the newly added entry with files after migration have `type`
    // persisted.
    auto history = CreateSampleChatHistory(1u, 0, 3u);
    EXPECT_TRUE(
        db_->AddConversationEntry("migrationtest2", history[0]->Clone()));
    auto test_conversation = db_->GetConversationData("migrationtest2");
    ASSERT_TRUE(test_conversation);
    ASSERT_EQ(test_conversation->entries.size(), 2u);
    ASSERT_TRUE(test_conversation->entries[1]->uploaded_files);
    ASSERT_TRUE(history[0]->uploaded_files);
    EXPECT_EQ(test_conversation->entries[1]->uploaded_files->size(),
              history[0]->uploaded_files->size());
    for (size_t i = 0;
         i < test_conversation->entries[1]->uploaded_files->size(); ++i) {
      EXPECT_EQ(test_conversation->entries[1]->uploaded_files->at(i)->type,
                history[0]->uploaded_files->at(i)->type);
    }
  }

  // V5 Specific Migration checks
  {
    // Verify existing entries have model_key field added with NULL.
    if (version() == 4) {
      // Get conversation with specific UUID
      auto conversation_data =
          db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1");
      ASSERT_TRUE(conversation_data);
      ASSERT_GT(conversation_data->entries.size(), 0u);

      // Check all entries in this conversation have null model_key (default
      // value)
      for (const auto& entry : conversation_data->entries) {
        EXPECT_FALSE(entry->model_key.has_value()) << *entry->uuid;
      }
    }

    // Create a new conversation with two entries.
    const std::string uuid = "model_key_test";
    const std::string conversation_model_key = "automatic";
    mojom::ConversationPtr metadata = mojom::Conversation::New(
        uuid, "title", base::Time::Now(), true, conversation_model_key, 0, 0,
        false, std::vector<mojom::AssociatedContentPtr>());

    auto history = CreateSampleChatHistory(1u);
    EXPECT_TRUE(db_->AddConversation(
        metadata->Clone(), std::vector<std::string>(), history[0]->Clone()));

    EXPECT_TRUE(db_->AddConversationEntry(uuid, history[1]->Clone()));

    // Verify model_keys are stored correctly in both conversation and entry
    // level.
    // 1. Conversation-level model_key persistence
    auto conversations = db_->GetAllConversations();
    auto* conversation = GetConversation(FROM_HERE, conversations, uuid);
    ASSERT_TRUE(conversation);
    EXPECT_EQ(conversation->model_key, conversation_model_key);

    // 2. Entry-level model_key persistence
    const std::string entry_model_key = kChatAutomaticModelKey;
    auto conversation_data = db_->GetConversationData(uuid);
    ASSERT_TRUE(conversation_data);
    ASSERT_EQ(conversation_data->entries.size(), 2u);
    EXPECT_FALSE(conversation_data->entries[0]->model_key);
    EXPECT_EQ(conversation_data->entries[1]->model_key, entry_model_key);
  }

  // V6 Specific Migration checks
  {
    // Nothing really to check here, just making sure we can still load data.
    // This migration only drops a column, and its removed from the model too.
    if (version() == 5) {
      // Get conversation with specific UUID
      auto conversation_data =
          db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1");
      ASSERT_TRUE(conversation_data);
    }

    const std::string uuid = "is_content_refined_test";

    mojom::ConversationPtr metadata = mojom::Conversation::New(
        uuid, "title", base::Time::Now(), true, std::nullopt, 0, 0, false,
        std::vector<mojom::AssociatedContentPtr>());
    auto history = CreateSampleChatHistory(1u);

    metadata->associated_content.push_back(mojom::AssociatedContent::New(
        "1234", mojom::ContentType::PageContent, "title", 1,
        GURL("https://example.com"), 100, history.front()->uuid.value(),
        false));

    EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {"Hello world!"},
                                     history[0]->Clone()));

    auto data = db_->GetConversationData(uuid);
    ASSERT_TRUE(data);
    ASSERT_EQ(data->associated_content.size(), 1u);
    EXPECT_EQ(data->associated_content[0]->content, "Hello world!");
  }

  // V7 Specific Migration checks
  {
    if (version() == 6) {
      ASSERT_TRUE(
          db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1"));
      ASSERT_TRUE(
          db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc2"));
    }

    auto conversation_data_1 =
        db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1");
    ASSERT_TRUE(conversation_data_1);
    ASSERT_FALSE(conversation_data_1->associated_content.empty());
    ASSERT_FALSE(conversation_data_1->entries.empty());
    EXPECT_EQ(
        conversation_data_1->associated_content[0]->conversation_turn_uuid,
        conversation_data_1->entries[0]->uuid.value());

    auto conversation_data_2 =
        db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc2");
    ASSERT_TRUE(conversation_data_2);
    ASSERT_FALSE(conversation_data_2->associated_content.empty());
    ASSERT_FALSE(conversation_data_2->entries.empty());
    EXPECT_EQ(
        conversation_data_2->associated_content[0]->conversation_turn_uuid,
        conversation_data_2->entries[0]->uuid.value());
  }

  // V10 Specific Migration checks
  {
    // Verify existing uploaded files have extracted_text as nullopt.
    if (version() >= 4 && version() <= 9) {
      auto conversation_data =
          db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1");
      ASSERT_TRUE(conversation_data);
      for (const auto& entry : conversation_data->entries) {
        if (entry->uploaded_files) {
          for (const auto& file : *entry->uploaded_files) {
            EXPECT_FALSE(file->extracted_text.has_value());
          }
        }
      }
    }

    // Verify new entries with extracted_text can be persisted and
    // retrieved.
    const std::string uuid = "extracted_text_test";
    mojom::ConversationPtr metadata = mojom::Conversation::New(
        uuid, "pdf extraction test", base::Time::Now(), true, std::nullopt, 0,
        0, false, std::vector<mojom::AssociatedContentPtr>());

    auto history = CreateSampleChatHistory(1u, 0, 2u);
    ASSERT_TRUE(history[0]->uploaded_files);
    ASSERT_EQ(history[0]->uploaded_files->size(), 2u);
    (*history[0]->uploaded_files)[0]->type = mojom::UploadedFileType::kPdf;
    (*history[0]->uploaded_files)[0]->extracted_text =
        "Extracted PDF text content";
    // Second file has no extracted text (nullopt).

    EXPECT_TRUE(
        db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));
    auto conversation_data = db_->GetConversationData(uuid);
    ASSERT_TRUE(conversation_data);
    ASSERT_EQ(conversation_data->entries.size(), 1u);
    auto& entry = conversation_data->entries[0];
    ASSERT_TRUE(entry->uploaded_files);
    ASSERT_EQ(entry->uploaded_files->size(), 2u);
    ASSERT_TRUE(entry->uploaded_files->at(0)->extracted_text.has_value());
    EXPECT_EQ(*entry->uploaded_files->at(0)->extracted_text,
              "Extracted PDF text content");
    EXPECT_FALSE(entry->uploaded_files->at(1)->extracted_text.has_value());
  }

  // V11 Specific Migration checks
  {
    // Verify existing entries have thread_uuid as nullopt after migration.
    if (version() <= 10) {
      auto conversation_data =
          db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1");
      ASSERT_TRUE(conversation_data);
      ASSERT_GT(conversation_data->entries.size(), 0u);
      for (const auto& entry : conversation_data->entries) {
        EXPECT_FALSE(entry->thread_uuid.has_value());
      }
    }
  }
}

TEST_P(AIChatDatabaseMigrationTest, Migration_Version7To8_SkillColumn) {
  // Create and persist a conversation entry before migration
  auto history = CreateSampleChatHistory(1u);
  const std::string uuid = "migration_test_v7_to_v8";
  const mojom::ConversationPtr metadata = mojom::Conversation::New(
      uuid, "migration test title", base::Time::Now(), true, std::nullopt, 0, 0,
      false, std::vector<mojom::AssociatedContentPtr>());

  EXPECT_TRUE(db_->AddConversation(metadata->Clone(), {}, history[0]->Clone()));

  // Skip this test if we're already at the target version or higher
  if (version() >= 8) {
    return;
  }

  // This test verifies that migration from version 7 to 8 correctly adds
  // the smart_mode_data column (backward compability column name for skill
  // feature) to the conversation_entry table.

  // Verify the conversation was created
  auto conversations = db_->GetAllConversations();
  EXPECT_GT(conversations.size(), 0u);

  auto conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  ASSERT_EQ(conversation_data->entries.size(), 1u);

  // After migration (which happens automatically when the test database
  // is initialized), verify that entries can still be retrieved correctly
  // and that the skill field is properly handled (should be null
  // for pre-migration data)
  EXPECT_FALSE(conversation_data->entries[0]->skill);

  // Test that new entries can be added with skill data after migration
  auto new_history = CreateSampleChatHistory(1u);
  new_history[0]->skill =
      mojom::SkillEntry::New("summarize", "Please summarize this content");

  EXPECT_TRUE(db_->AddConversationEntry(uuid, new_history[0]->Clone()));

  // Verify the new entry was stored with skill data
  conversation_data = db_->GetConversationData(uuid);
  ASSERT_TRUE(conversation_data);
  ASSERT_EQ(conversation_data->entries.size(), 2u);

  // Check that the new entry has the skill data
  auto& latest_entry = conversation_data->entries[1];
  ASSERT_TRUE(latest_entry->skill);
  EXPECT_EQ(latest_entry->skill->shortcut, "summarize");
  EXPECT_EQ(latest_entry->skill->prompt, "Please summarize this content");
}

TEST_P(AIChatDatabaseMigrationTest, Migration_Version11To12_OrphanedChildRows) {
  // Triggers the migration, which happens on first use.
  ASSERT_GT(db_->GetAllConversations().size(), 0u);

  // Only the v11 dump carries rows left behind by the old delete paths.
  if (version() != 11) {
    return;
  }

  for (const char* table : kEntryChildTables) {
    EXPECT_EQ(CountRowsForEntry(table, "orphan-edit-uuid"), 0) << table;
  }

  // Rows that still have their conversation entry are left alone.
  auto conversation_data =
      db_->GetConversationData("1ae484fe-ab33-4f42-8813-14080e4addc1");
  ASSERT_TRUE(conversation_data);
  ASSERT_EQ(conversation_data->entries.size(), 2u);
  ASSERT_TRUE(conversation_data->entries[0]->uploaded_files);
  EXPECT_EQ(conversation_data->entries[0]->uploaded_files->size(), 2u);
  ASSERT_TRUE(conversation_data->entries[1]->events);
  EXPECT_EQ(conversation_data->entries[1]->events->size(), 1u);
}

TEST_P(AIChatDatabaseMigrationTest, Migration_Version12To13_SyncStubColumn) {
  // Existing conversations aren't stubs, so they stay listed.
  auto conversations = db_->GetAllConversations();
  EXPECT_NE(
      std::ranges::find(conversations, "1ae484fe-ab33-4f42-8813-14080e4addc1",
                        &mojom::Conversation::uuid),
      conversations.end());

  // The migrated column holds the stub flag: hidden until metadata arrives.
  ASSERT_TRUE(db_->ApplyRemoteEntry("stub-conv", CreateQueryEntry("stub-entry"),
                                    base::Time(), {}, {}));
  EXPECT_EQ(db_->GetAllConversations().size(), conversations.size());

  auto metadata = mojom::Conversation::New();
  metadata->uuid = "stub-conv";
  metadata->title = "Title";
  ASSERT_TRUE(
      db_->ApplyRemoteConversationMetadata(std::move(metadata), base::Time()));
  EXPECT_EQ(db_->GetAllConversations().size(), conversations.size() + 1);
}

TEST_P(AIChatDatabaseMigrationTest,
       Migration_Version13To14_ModifiedTimeColumns) {
  constexpr char kConversationUuid[] = "1ae484fe-ab33-4f42-8813-14080e4addc1";
  constexpr char kEntryUuid[] = "5616a89c-7f56-4e7d-8e74-f882b76623a7";
  ASSERT_EQ(db_->GetConversationUuidForEntry(kEntryUuid), kConversationUuid);

  // Rows from before the columns existed have no time, which sync treats as
  // the oldest.
  EXPECT_THAT(db_->GetConversationModifiedTime(kConversationUuid),
              IsModifiedAt(base::Time()));
  EXPECT_THAT(db_->GetEntryModifiedTime(kEntryUuid),
              IsModifiedAt(base::Time()));

  // The migrated columns hold the time of a local change.
  ASSERT_TRUE(db_->UpdateConversationTitle(kConversationUuid, "Renamed"));
  EXPECT_THAT(db_->GetConversationModifiedTime(kConversationUuid),
              IsModifiedAt(base::Time::Now()));
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_TRUE(db_->AddConversationEntry(kConversationUuid,
                                        CreateQueryEntry("new-entry")));
  EXPECT_THAT(db_->GetEntryModifiedTime("new-entry"),
              IsModifiedAt(base::Time::Now()));
}

}  // namespace ai_chat
