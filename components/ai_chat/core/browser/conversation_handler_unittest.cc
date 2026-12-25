/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ai_chat/core/browser/conversation_handler.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "base/containers/map_util.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/test/bind.h"
#include "base/test/gmock_callback_support.h"
#include "base/test/gtest_util.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/threading/sequence_bound.h"
#include "base/time/time.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/ai_chat_database.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"
#include "brave/components/ai_chat/core/browser/associated_archive_content.h"
#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"
#include "brave/components/ai_chat/core/browser/associated_content_manager.h"
#include "brave/components/ai_chat/core/browser/engine/mock_engine_consumer.h"
#include "brave/components/ai_chat/core/browser/mock_conversation_handler_observer.h"
#include "brave/components/ai_chat/core/browser/mock_untrusted_conversation_handler_client.h"
#include "brave/components/ai_chat/core/browser/test/mock_associated_content.h"
#include "brave/components/ai_chat/core/browser/test_utils.h"
#include "brave/components/ai_chat/core/browser/tools/mock_tool.h"
#include "brave/components/ai_chat/core/browser/tools/tool_utils.h"
#include "brave/components/ai_chat/core/browser/types.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/ai_chat/core/common/prefs.h"
#include "brave/components/ai_chat/core/common/test_utils.h"
#include "build/build_config.h"
#include "build/buildflag.h"
#include "components/grit/brave_components_strings.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/browser/test_utils.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "mojo/public/cpp/bindings/message.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/network/public/cpp/network_context_getter.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

using ConversationHistory = std::vector<ai_chat::mojom::ConversationTurn>;
using ::testing::_;
using ::testing::ByRef;
using ::testing::NiceMock;
using ::testing::StrEq;

namespace ai_chat {

namespace {

inline constexpr char kNonVisionModelKey[] = "chat-glm-5-3";

class MockAIChatCredentialManager : public AIChatCredentialManager {
 public:
  using AIChatCredentialManager::AIChatCredentialManager;
  MOCK_METHOD(void,
              GetPremiumStatus,
              (mojom::Service::GetPremiumStatusCallback callback),
              (override));
  MOCK_METHOD(void, PutCredentialInCache, (CredentialCacheEntry), (override));
};

// TODO(https://github.com/brave/brave-browser/issues/55381): Use
// MockToolProvider from mock_tool_provider.h.
class MockToolProvider : public ToolProvider {
 public:
  MockToolProvider() = default;
  ~MockToolProvider() override = default;

  MOCK_METHOD(void,
              UpdateToolsForNewGenerationLoop,
              (base::OnceClosure),
              (override));
  MOCK_METHOD(void, OnGenerationCompleteWithNoToolsToHandle, (), (override));
  MOCK_METHOD(std::vector<base::WeakPtr<Tool>>, GetTools, (), (override));
  MOCK_METHOD(void, StopAllTasks, (), (override));

  void StartContentTask(int32_t tab_id) {
    for (auto& observer : observers_) {
      observer.OnContentTaskStarted(tab_id);
    }
  }

  void SetIsPausedByUser(bool is_paused) {
    is_paused_by_user_ = is_paused;
    NotifyTaskStateChanged();
  }

  bool IsPausedByUser() override { return is_paused_by_user_; }

 private:
  bool is_paused_by_user_ = false;
};

class MockConversationHandlerClient : public mojom::ConversationUI {
 public:
  explicit MockConversationHandlerClient(ConversationHandler* driver) {
    driver->Bind(conversation_handler_.BindNewPipeAndPassReceiver(),
                 conversation_ui_receiver_.BindNewPipeAndPassRemote());
  }

  ~MockConversationHandlerClient() override = default;

  void Disconnect() {
    conversation_handler_.reset();
    conversation_ui_receiver_.reset();
  }

  // Round-trips the pipe so any event the browser has already sent has been
  // dispatched - including when the point is that it sent nothing.
  void FlushForTesting() { conversation_ui_receiver_.FlushForTesting(); }

  // Reports visibility as the WebUI does, waiting until it's handled.
  void SetVisible(bool visible) {
    conversation_handler_->ReportConversationIsVisible(visible);
    conversation_handler_.FlushForTesting();
  }

  MOCK_METHOD(void,
              OnConversationHistoryUpdate,
              (const mojom::ConversationTurnPtr),
              (override));

  MOCK_METHOD(void, OnAPIRequestInProgress, (bool), (override));

  MOCK_METHOD(void,
              OnAPIResponseError,
              (mojom::APIError, mojom::APIErrorDetailsPtr),
              (override));

  MOCK_METHOD(void,
              OnTaskStateChanged,
              (mojom::TaskState task_state),
              (override));

  MOCK_METHOD(void,
              OnModelDataChanged,
              (const std::string& conversation_model_key,
               const std::string& default_model_key,
               std::vector<mojom::ModelPtr> all_models),
              (override));

#if BUILDFLAG(IS_IOS)
  MOCK_METHOD(void,
              OnSuggestedQuestionsChanged,
              (const std::vector<std::string>&,
               mojom::SuggestionGenerationStatus),
              (override));
#endif

  MOCK_METHOD(void,
              OnAssociatedContentInfoChanged,
              (std::vector<mojom::AssociatedContentPtr>),
              (override));

  MOCK_METHOD(void,
              OnContentToolsChanged,
              (const std::string& content_uuid,
               std::vector<mojom::ToolInfoPtr> tools),
              (override));

  MOCK_METHOD(void,
              OnVisionModelSwitchChanged,
              (const std::optional<std::string>& model_key),
              (override));

  MOCK_METHOD(
      void,
      OnContentAgentChanged,
      (bool is_content_agent_chosen,
       const std::vector<mojom::ConversationCapability>& capabilities_enabled),
      (override));

  MOCK_METHOD(void,
              OnConversationThreadRemoved,
              (const std::string&),
              (override));

  MOCK_METHOD(void, OnConversationDeleted, (), (override));

 private:
  mojo::Receiver<mojom::ConversationUI> conversation_ui_receiver_{this};
  mojo::Remote<mojom::ConversationHandler> conversation_handler_;
};

class MockAIChatFeedbackAPI : public AIChatFeedbackAPI {
 public:
  MockAIChatFeedbackAPI() : AIChatFeedbackAPI(nullptr, "") {}

  MOCK_METHOD(void,
              SendRating,
              (bool is_liked,
               bool is_premium,
               const EngineConsumer::ConversationHistoryView& history,
               const std::string& model_name,
               api_request_helper::APIRequestHelper::ResultCallback callback),
              (override));
};

std::vector<mojom::WebSourcePtr> CreateWebSources(size_t num_sources) {
  std::vector<mojom::WebSourcePtr> sources;
  for (size_t i = 0; i < num_sources; ++i) {
    auto n = base::NumberToString(i);
    sources.push_back(mojom::WebSource::New(
        "Source " + n, GURL("https://source" + n + ".com"),
        GURL("https://source" + n + ".com/favicon.ico"), std::nullopt,
        std::nullopt));
  }
  return sources;
}

// Stands in for the platform layer's user-gesture filter when the frame has no
// activation. Counts the messages it saw so a test can tell "rejected" apart
// from "never reached the filter".
class RejectAllFilter : public mojo::MessageFilter {
 public:
  explicit RejectAllFilter(int* attempts) : attempts_(attempts) {}
  ~RejectAllFilter() override = default;

  bool WillDispatch(mojo::Message* message) override {
    ++*attempts_;
    return false;
  }
  void DidDispatchOrReject(mojo::Message* message, bool accepted) override {}

 private:
  raw_ptr<int> attempts_;
};

// A database whose only stubbed query is the lazy load of a thread's entries.
class MockThreadEntriesDatabase : public AIChatDatabase {
 public:
  MockThreadEntriesDatabase()
      : AIChatDatabase(base::FilePath(),
                       os_crypt_async::GetTestEncryptorForTesting()) {}
  ~MockThreadEntriesDatabase() override = default;

  MOCK_METHOD(std::vector<mojom::ConversationTurnPtr>,
              GetConversationThreadEntries,
              (std::string_view),
              (override));
};

std::vector<mojom::ContentBlockPtr> CreateWebSourcesOutput(
    size_t num_sources,
    std::vector<std::string> queries) {
  std::vector<mojom::ContentBlockPtr> output;
  output.push_back(mojom::ContentBlock::NewWebSourcesContentBlock(
      mojom::WebSourcesContentBlock::New(CreateWebSources(num_sources),
                                         std::move(queries),
                                         std::vector<std::string>())));
  return output;
}

// Creates the [query, answer] entries for a thread, as they'd be loaded from
// the service.
std::vector<mojom::ConversationTurnPtr> CreateThreadEntries(
    const std::string& thread_uuid,
    size_t query_and_answer_pair_count = 1) {
  std::vector<mojom::ConversationTurnPtr> entries;
  for (size_t i = 0; i < query_and_answer_pair_count; i++) {
    const std::string suffix = i == 0 ? "" : "-" + base::NumberToString(i + 1);
    entries.push_back(mojom::ConversationTurn::New(
        "thread-query" + suffix, thread_uuid, mojom::CharacterType::HUMAN,
        mojom::ActionType::QUERY, "thread query" + suffix,
        std::nullopt /* prompt */, std::nullopt /* selected_text */,
        std::nullopt /* events */, base::Time::Now(), std::nullopt /* edits */,
        std::nullopt /* uploaded_files */, nullptr /* skill */, false,
        std::nullopt /* model_key */, nullptr /* near_verification_status */,
        std::vector<std::string>{} /* child_thread_uuids */));
    std::optional<std::vector<mojom::ConversationEntryEventPtr>> events =
        std::vector<mojom::ConversationEntryEventPtr>();
    events->push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
        mojom::CompletionEvent::New("thread answer" + suffix)));
    entries.push_back(mojom::ConversationTurn::New(
        "thread-answer" + suffix, thread_uuid, mojom::CharacterType::ASSISTANT,
        mojom::ActionType::RESPONSE, "thread answer" + suffix,
        std::nullopt /* prompt */, std::nullopt /* selected_text */,
        std::move(events), base::Time::Now(), std::nullopt /* edits */,
        std::nullopt /* uploaded_files */, nullptr /* skill */, false,
        std::nullopt /* model_key */, nullptr /* near_verification_status */,
        std::vector<std::string>{} /* child_thread_uuids */));
  }
  return entries;
}

// Answers the challenge the user is being shown.
void AnswerPermissionChallenge(ConversationHandler* conversation_handler,
                               mojom::PermissionChallengeDecision decision) {
  for (const auto& event :
       *conversation_handler->GetConversationHistory().back()->events) {
    if (event->is_tool_use_event() &&
        event->get_tool_use_event()->permission_challenge) {
      const auto& tool_use = event->get_tool_use_event();
      conversation_handler->ProcessPermissionChallenge(
          tool_use->id, tool_use->permission_challenge.Clone(), decision);
      return;
    }
  }
  FAIL() << "No permission challenge to answer";
}

}  // namespace

class ConversationHandlerUnitTest : public testing::Test {
 public:
  void SetUp() override {
    ASSERT_TRUE(temp_directory_.CreateUniqueTempDir());
    prefs::RegisterProfilePrefs(prefs_.registry());
    prefs::RegisterLocalStatePrefs(local_state_.registry());
    ModelService::RegisterProfilePrefs(prefs_.registry());

    os_crypt_ = os_crypt_async::GetTestOSCryptAsyncForTesting(
        /*is_sync_for_unittests=*/true);

    shared_url_loader_factory_ =
        base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
            &url_loader_factory_);
    std::unique_ptr<MockAIChatCredentialManager> credential_manager =
        std::make_unique<MockAIChatCredentialManager>(base::NullCallback(),
                                                      &local_state_);

    ON_CALL(*credential_manager, GetPremiumStatus(_))
        .WillByDefault([&](mojom::Service::GetPremiumStatusCallback callback) {
          mojom::PremiumInfoPtr premium_info = mojom::PremiumInfo::New();
          std::move(callback).Run(mojom::PremiumStatus::Inactive,
                                  std::move(premium_info));
        });

    model_service_ = std::make_unique<ModelService>(
        &prefs_, os_crypt_.get(), network::NetworkContextGetter(),
        /*url_loader_factory=*/nullptr, base::FilePath());

    ai_chat_service_ = std::make_unique<AIChatService>(
        model_service_.get(), nullptr /* tab_tracker_service */,
        std::move(credential_manager), &prefs_, nullptr, os_crypt_.get(),
        shared_url_loader_factory_, "", temp_directory_.GetPath());

    mock_feedback_api_ = std::make_unique<NiceMock<MockAIChatFeedbackAPI>>();

    conversation_ = mojom::Conversation::New(
        "uuid", "title", base::Time::Now(), false, std::nullopt, 0, 0, false,
        std::vector<mojom::AssociatedContentPtr>());

    std::vector<std::unique_ptr<ToolProvider>> tool_providers;
    tool_providers.push_back(std::make_unique<NiceMock<MockToolProvider>>());

    conversation_handler_ = std::make_unique<ConversationHandler>(
        conversation_.get(), ai_chat_service_.get(), model_service_.get(),
        ai_chat_service_->GetCredentialManagerForTesting(),
        mock_feedback_api_.get(), &prefs_, shared_url_loader_factory_,
        std::move(tool_providers));

    mock_tool_provider_ = static_cast<MockToolProvider*>(
        conversation_handler_->GetFirstToolProviderForTesting());
    ASSERT_TRUE(mock_tool_provider_);

    // No tools by default
    ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([]() {
      return std::vector<base::WeakPtr<Tool>>();
    });

    // Invoke the callback immediately by default
    ON_CALL(*mock_tool_provider_, UpdateToolsForNewGenerationLoop)
        .WillByDefault([](base::OnceClosure cb) { std::move(cb).Run(); });

    conversation_handler_->SetEngineForTesting(
        std::make_unique<NiceMock<MockEngineConsumer>>());

    // Add associated content to conversation
    if (has_associated_content_) {
      associated_content_ = std::make_unique<NiceMock<MockAssociatedContent>>();
      conversation_handler_->associated_content_manager()->AddContent(
          associated_content_.get(), /*notify_updated=*/true,
          /*detach_existing_content=*/true);
    }

    if (is_opted_in_) {
      EmulateUserOptedIn();
    } else {
      EmulateUserOptedOut();
    }
  }

  void TearDown() override {
    if (!thread_entries_db_installed_) {
      return;
    }
    // The mock database lives on the main thread and is destroyed by a task
    // posted when the service releases it; wait for that so gmock does not
    // report it as leaked.
    mock_tool_provider_ = nullptr;
    conversation_handler_.reset();
    ai_chat_service_.reset();
    base::test::TestFuture<void> flushed;
    task_environment_.GetMainThreadTaskRunner()->PostTaskAndReply(
        FROM_HERE, base::DoNothing(), flushed.GetCallback());
    ASSERT_TRUE(flushed.Wait());
  }

  // Rebuilds the handler so it picks up AIChatService state the test has
  // changed. The capability set is built in the constructor, which in
  // production always runs after the service has been configured.
  void RecreateConversationHandler() {
    mock_tool_provider_ = nullptr;
    std::vector<std::unique_ptr<ToolProvider>> tool_providers;
    tool_providers.push_back(std::make_unique<NiceMock<MockToolProvider>>());
    conversation_handler_ = std::make_unique<ConversationHandler>(
        conversation_.get(), ai_chat_service_.get(), model_service_.get(),
        ai_chat_service_->GetCredentialManagerForTesting(),
        mock_feedback_api_.get(), &prefs_, shared_url_loader_factory_,
        std::move(tool_providers));
    mock_tool_provider_ = static_cast<MockToolProvider*>(
        conversation_handler_->GetFirstToolProviderForTesting());
  }

  void EmulateUserOptedIn() { ::ai_chat::SetUserOptedIn(&prefs_, true); }

  void EmulateUserOptedOut() { ::ai_chat::SetUserOptedIn(&prefs_, false); }

  void SetAssociatedContentStagedEntries(bool empty = false,
                                         bool multi = false) {
    if (empty) {
      ON_CALL(*associated_content_, GetStagedEntriesFromContent)
          .WillByDefault([](GetStagedEntriesCallback callback) {
            std::move(callback).Run(std::nullopt);
          });
      return;
    }
    if (!multi) {
      ON_CALL(*associated_content_, GetStagedEntriesFromContent)
          .WillByDefault([](GetStagedEntriesCallback callback) {
            std::move(callback).Run(std::vector<SearchQuerySummary>{
                SearchQuerySummary("query", "summary")});
          });
      return;
    }
    ON_CALL(*associated_content_, GetStagedEntriesFromContent)
        .WillByDefault([](GetStagedEntriesCallback callback) {
          std::move(callback).Run(
              std::make_optional(std::vector<SearchQuerySummary>{
                  SearchQuerySummary("query", "summary"),
                  SearchQuerySummary("query2", "summary2")}));
        });
  }

  // Pair of text and whether it's from Brave Search SERP
  std::vector<mojom::ConversationTurnPtr> SetupHistory(
      std::vector<std::pair<std::string, bool>> entries) {
    std::vector<mojom::ConversationTurnPtr> history;
    std::vector<mojom::ConversationTurnPtr> expected_history;
    for (size_t i = 0; i < entries.size(); i++) {
      bool is_human = i % 2 == 0;

      std::optional<std::vector<mojom::ConversationEntryEventPtr>> events;
      if (!is_human) {
        events = std::vector<mojom::ConversationEntryEventPtr>();
        events->push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(entries[i].first)));
      }

      auto entry = mojom::ConversationTurn::New(
          "turn-" + base::NumberToString(i), std::nullopt /* thread_uuid */,
          is_human ? mojom::CharacterType::HUMAN
                   : mojom::CharacterType::ASSISTANT,
          is_human ? mojom::ActionType::QUERY : mojom::ActionType::RESPONSE,
          entries[i].first /* text */, std::nullopt /* prompt */,
          std::nullopt /* selected_text */, std::move(events),
          base::Time::Now(), std::nullopt /* edits */,
          std::nullopt /* uploaded_images */, nullptr /* skill */,
          entries[i].second /* from_brave_search_SERP */,
          std::nullopt /* model_key */, nullptr /* near_verification_status */,
          std::vector<std::string>{} /* child_thread_uuids */);
      expected_history.push_back(entry.Clone());
      history.push_back(std::move(entry));
    }
    conversation_handler_->SetChatHistoryForTesting(std::move(history));
    return expected_history;
  }

  // Replaces the service's database with a strict mock and returns it. It
  // lives on the main thread, owned by the service.
  MockThreadEntriesDatabase* InstallThreadEntriesDatabase() {
    auto mock_db =
        base::SequenceBound<testing::StrictMock<MockThreadEntriesDatabase>>(
            task_environment_.GetMainThreadTaskRunner());
    base::test::TestFuture<MockThreadEntriesDatabase*> db_future;
    mock_db.PostTaskWithThisObject(base::BindLambdaForTesting(
        [&](testing::StrictMock<MockThreadEntriesDatabase>* db) {
          db_future.SetValue(db);
        }));
    ai_chat_service_->SetDatabaseForTesting(std::move(mock_db));
    thread_entries_db_installed_ = true;
    return db_future.Get();
  }

  // Creates a thread branched off the second entry of the root history, which
  // must have exactly two entries. Returns the thread's uuid.
  std::string CreateThreadOnSecondEntry() {
    const auto& history = conversation_handler_->GetConversationHistory();
    CHECK_EQ(history.size(), 2u);

    base::test::TestFuture<const std::optional<std::string>&> thread_future;
    conversation_handler_->CreateConversationThread(
        history[1]->uuid.value(), thread_future.GetCallback());
    std::optional<std::string> thread_uuid = thread_future.Take();
    CHECK(thread_uuid.has_value());
    return *thread_uuid;
  }

  mojom::ConversationStatePtr GetState() {
    base::test::TestFuture<mojom::ConversationStatePtr> state_future;
    conversation_handler_->GetState(state_future.GetCallback());
    return state_future.Take();
  }

  // Switches to |model_key| and swaps in a mock engine for the one
  // ChangeModel created.
  MockEngineConsumer* ChangeModelAndMockEngine(
      MockConversationHandlerClient& client,
      const std::string& model_key) {
    base::RunLoop loop;
    EXPECT_CALL(client, OnModelDataChanged)
        .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));
    conversation_handler_->ChangeModel(model_key);
    loop.Run();
    testing::Mock::VerifyAndClearExpectations(&client);
    conversation_handler_->SetEngineForTesting(
        std::make_unique<NiceMock<MockEngineConsumer>>());
    return static_cast<MockEngineConsumer*>(
        conversation_handler_->GetEngineForTesting());
  }

 protected:
  base::test::TaskEnvironment task_environment_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  network::TestURLLoaderFactory url_loader_factory_;
  scoped_refptr<network::SharedURLLoaderFactory> shared_url_loader_factory_;
  std::unique_ptr<ModelService> model_service_;
  std::unique_ptr<AIChatService> ai_chat_service_;
  std::unique_ptr<NiceMock<MockAIChatFeedbackAPI>> mock_feedback_api_;
  mojom::ConversationPtr conversation_;
  std::unique_ptr<NiceMock<MockAssociatedContent>> associated_content_;
  std::unique_ptr<ConversationHandler> conversation_handler_;
  raw_ptr<MockToolProvider> mock_tool_provider_;
  bool is_opted_in_ = true;
  bool has_associated_content_ = true;

 private:
  bool thread_entries_db_installed_ = false;
  base::ScopedTempDir temp_directory_;
};

class ConversationHandlerUnitTest_OptedOut
    : public ConversationHandlerUnitTest {
 public:
  ConversationHandlerUnitTest_OptedOut() { is_opted_in_ = false; }
};

class ConversationHandlerUnitTest_NoAssociatedContent
    : public ConversationHandlerUnitTest {
 public:
  ConversationHandlerUnitTest_NoAssociatedContent() {
    has_associated_content_ = false;
  }
};

MATCHER_P(ConversationEntriesStateIsGenerating, expected_is_generating, "") {
  return arg->is_generating == expected_is_generating;
}

MATCHER_P(ConversationEntriesStateHasVisualContentPercentage,
          expected_percentage,
          "") {
  return arg->visual_content_used_percentage == expected_percentage;
}

MATCHER(ConversationEntriesStateHasAnyVisualContentPercentage, "") {
  return arg->visual_content_used_percentage.has_value();
}

MATCHER_P(TurnHasText, expected_text, "") {
  return arg->prompt.value_or(arg->text) == expected_text;
}

MATCHER_P(LastTurnHasText, expected_text, "") {
  if (arg.empty()) {
    return false;
  }
  const mojom::ConversationTurn* entry = arg.back();
  if (entry->edits.has_value() && !entry->edits->empty()) {
    entry = entry->edits->back().get();
  }
  return entry->prompt.value_or(entry->text) == expected_text;
}

MATCHER_P(LastTurnHasSelectedText, expected_text, "") {
  return !arg.empty() && arg.back()->selected_text == expected_text;
}

// Can't use mojo::Equals with ::testing::Truly
// because we have uuid and created_time fields
MATCHER_P(TurnEq, expected_turn, "") {
  if (!arg && !expected_turn) {
    return true;
  }
  return arg && expected_turn &&
         arg->character_type == expected_turn->character_type &&
         arg->action_type == expected_turn->action_type &&
         arg->text == expected_turn->text &&
         arg->prompt == expected_turn->prompt &&
         arg->selected_text == expected_turn->selected_text &&
         arg->events == expected_turn->events &&
         arg->edits == expected_turn->edits &&
         arg->uploaded_files == expected_turn->uploaded_files &&
         arg->from_brave_search_SERP == expected_turn->from_brave_search_SERP &&
         arg->model_key == expected_turn->model_key;
}

// Matches a conversation history or an engine ConversationHistoryView whose
// entries have the given texts, in order.
MATCHER_P(HistoryTextsAre, expected_texts, "") {
  if (arg.size() != expected_texts.size()) {
    *result_listener << "history size " << arg.size() << " does not equal "
                     << expected_texts.size();
    return false;
  }
  for (size_t i = 0; i < expected_texts.size(); i++) {
    if (arg[i]->text != expected_texts[i]) {
      *result_listener << "entry " << i << " text '" << arg[i]->text
                       << "' does not equal '" << expected_texts[i] << "'";
      return false;
    }
  }
  return true;
}

TEST_F(ConversationHandlerUnitTest, State) {
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  NiceMock<MockUntrustedConversationHandlerClient> entries_client(
      conversation_handler_.get());
  for (bool should_send_content : {false, true}) {
    SCOPED_TRACE(testing::Message()
                 << "should_send_content: " << should_send_content);
    if (!should_send_content) {
      conversation_handler_->associated_content_manager()->ClearContent();
    } else {
      conversation_handler_->associated_content_manager()->AddContent(
          associated_content_.get());
    }
    EXPECT_EQ(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent(),
              should_send_content);
    EXPECT_FALSE(conversation_handler_->HasAnyHistory());
    mojom::ConversationStatePtr state = GetState();
    ASSERT_TRUE(state);
    EXPECT_EQ(state->conversation_uuid, "uuid");
    EXPECT_FALSE(state->is_request_in_progress);
    EXPECT_EQ(state->all_models.size(), model_service_->GetModels().size());
    EXPECT_EQ(state->current_model_key, model_service_->GetDefaultModelKey());
    EXPECT_NE(state->associated_content.empty(), should_send_content);
    EXPECT_EQ(state->error, mojom::APIError::None);

    auto entries_state =
        conversation_handler_->GetStateForConversationEntriesForTesting();

    if (should_send_content) {
      EXPECT_THAT(entries_state->suggested_questions,
                  testing::ElementsAre(
                      l10n_util::GetStringUTF8(IDS_CHAT_UI_SUMMARIZE_PAGE)));
    } else {
      EXPECT_EQ(4u, entries_state->suggested_questions.size());
    }
    EXPECT_EQ(entries_state->suggestion_status,
              should_send_content
                  ? mojom::SuggestionGenerationStatus::CanGenerate
                  : mojom::SuggestionGenerationStatus::None);
  }
}

TEST_F(ConversationHandlerUnitTest, SubmitSelectedText) {
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  std::string selected_text = "I have spoken.";
  std::string expected_turn_text =
      l10n_util::GetStringUTF8(IDS_AI_CHAT_QUESTION_SUMMARIZE_SELECTED_TEXT);
  const std::string expected_response = "This is the way.";

  // Expect the ConversationHandler to call the engine with the selected text
  // and the action's expanded text.
  EXPECT_CALL(*engine,
              GenerateAssistantResponse(
                  _, LastTurnHasSelectedText(selected_text), _, _, _, _, _, _))
      // Mock the response from the engine
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New(expected_response)),
              std::nullopt /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  std::nullopt /* model_key */)))));

  EXPECT_FALSE(conversation_handler_->HasAnyHistory());

  // Test without page contents.
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_FALSE(site_info.empty());
      }));
  conversation_handler_->associated_content_manager()->ClearContent();
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_TRUE(site_info.empty());
      }));

  std::vector<mojom::ConversationTurnPtr> expected_history;

  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
      mojom::ActionType::SUMMARIZE_SELECTED_TEXT, expected_turn_text,
      std::nullopt, selected_text, std::nullopt, base::Time::Now(),
      std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  std::vector<mojom::ConversationEntryEventPtr> response_events;
  response_events.push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New(expected_response)));
  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */,
      mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE,
      expected_response, std::nullopt, std::nullopt, std::move(response_events),
      base::Time::Now(), std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  base::RunLoop request_complete_loop;
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  // Human, AI entries and content event for AI response.
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(1);
  EXPECT_CALL(client,
              OnConversationHistoryUpdate(TurnEq(expected_history[1].get())))
      .Times(2);
  // Fired from OnEngineCompletionComplete, after all history updates.
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .Times(testing::AtLeast(1))
      .WillRepeatedly(testing::InvokeWithoutArgs(&request_complete_loop,
                                                 &base::RunLoop::Quit));
  // Ensure everything is sanitized
  EXPECT_CALL(*engine, SanitizeInput(StrEq(selected_text)));
  EXPECT_CALL(*engine, SanitizeInput(StrEq(expected_turn_text)));

  EXPECT_FALSE(conversation_handler_->associated_content_manager()
                   ->HasAssociatedContent());

  conversation_handler_->SubmitSelectedText(
      selected_text, mojom::ActionType::SUMMARIZE_SELECTED_TEXT);

  request_complete_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  // article_text_ and suggestions_ should be cleared when page content is
  // unlinked.
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        // We should not have any relationship to associated content
        // once conversation history is committed.
        EXPECT_TRUE(site_info.empty());
      }));
  EXPECT_TRUE(conversation_handler_->GetSuggestedQuestionsForTest().empty());

  EXPECT_TRUE(conversation_handler_->HasAnyHistory());
  const auto& history = conversation_handler_->GetConversationHistory();
  ExpectConversationHistoryEquals(FROM_HERE, history, expected_history, false);
}

TEST_F(ConversationHandlerUnitTest, SubmitSelectedText_WithNEARVerification) {
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  std::string selected_text = "Verified content.";
  std::string expected_turn_text =
      l10n_util::GetStringUTF8(IDS_AI_CHAT_QUESTION_SUMMARIZE_SELECTED_TEXT);
  const std::string expected_response = "This is verified.";

  EXPECT_CALL(*engine,
              GenerateAssistantResponse(
                  _, LastTurnHasSelectedText(selected_text), _, _, _, _, _, _))
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New(expected_response)),
              std::nullopt /* model_key */, true /* is_near_verified */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  nullptr, std::nullopt /* model_key */,
                  true /* is_near_verified */)))));

  conversation_handler_->associated_content_manager()->ClearContent();

  std::vector<mojom::ConversationTurnPtr> expected_history;

  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
      mojom::ActionType::SUMMARIZE_SELECTED_TEXT, expected_turn_text,
      std::nullopt, selected_text, std::nullopt, base::Time::Now(),
      std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  std::vector<mojom::ConversationEntryEventPtr> response_events;
  response_events.push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New(expected_response)));
  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */,
      mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE,
      expected_response, std::nullopt, std::nullopt, std::move(response_events),
      base::Time::Now(), std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, mojom::NEARVerificationStatus::New(true),
      std::vector<std::string>{} /* child_thread_uuids */));

  base::RunLoop request_complete_loop;
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(1);
  EXPECT_CALL(client,
              OnConversationHistoryUpdate(TurnEq(expected_history[1].get())))
      .Times(3);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .Times(testing::AtLeast(1))
      .WillRepeatedly(testing::InvokeWithoutArgs(&request_complete_loop,
                                                 &base::RunLoop::Quit));
  EXPECT_CALL(*engine, SanitizeInput(StrEq(selected_text)));
  EXPECT_CALL(*engine, SanitizeInput(StrEq(expected_turn_text)));

  conversation_handler_->SubmitSelectedText(
      selected_text, mojom::ActionType::SUMMARIZE_SELECTED_TEXT);

  request_complete_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);

  EXPECT_TRUE(conversation_handler_->HasAnyHistory());
  const auto& history = conversation_handler_->GetConversationHistory();
  ExpectConversationHistoryEquals(FROM_HERE, history, expected_history, false);
}

TEST_F(ConversationHandlerUnitTest, SubmitSelectedText_WithAssociatedContent) {
  // Test with page contents.
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Expect the ConversationHandler to call the engine with the selected text
  // and the action's expanded text.
  std::string page_content = "The child's name is Grogu";
  std::string selected_text = "I have spoken again.";
  std::string expected_turn_text =
      l10n_util::GetStringUTF8(IDS_AI_CHAT_QUESTION_SUMMARIZE_SELECTED_TEXT);
  std::string expected_response = "This is the way.";
  EXPECT_CALL(*engine,
              GenerateAssistantResponse(
                  _, LastTurnHasSelectedText(selected_text), _, _, _, _, _, _))
      // Mock the response from the engine
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New(expected_response)),
              std::nullopt /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  std::nullopt /* model_key */)))));

  associated_content_->SetUrl(GURL("https://www.brave.com"));
  associated_content_->SetTextContent(page_content);
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        ASSERT_EQ(site_info.size(), 1u);
        EXPECT_EQ(site_info[0]->url, GURL("https://www.brave.com/"));
      }));

  std::vector<mojom::ConversationTurnPtr> expected_history;
  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
      mojom::ActionType::SUMMARIZE_SELECTED_TEXT, expected_turn_text,
      std::nullopt, selected_text, std::nullopt, base::Time::Now(),
      std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  std::vector<mojom::ConversationEntryEventPtr> response_events;
  response_events.push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New(expected_response)));
  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */,
      mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE,
      expected_response, std::nullopt, std::nullopt, std::move(response_events),
      base::Time::Now(), std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  base::RunLoop request_complete_loop;
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  // Human and AI entries, and content event for AI response.
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(1);
  EXPECT_CALL(client,
              OnConversationHistoryUpdate(TurnEq(expected_history[1].get())))
      .Times(2);
  // Fired from OnEngineCompletionComplete, after all history updates.
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .Times(testing::AtLeast(1))
      .WillRepeatedly(testing::InvokeWithoutArgs(&request_complete_loop,
                                                 &base::RunLoop::Quit));
  // Ensure everything is sanitized.
  EXPECT_CALL(*engine, SanitizeInput(StrEq(selected_text)));
  EXPECT_CALL(*engine, SanitizeInput(StrEq(expected_turn_text)));
  // Should not ask LLM for suggested questions
  EXPECT_CALL(*engine, GenerateQuestionSuggestions).Times(0);

  conversation_handler_->SubmitSelectedText(
      selected_text, mojom::ActionType::SUMMARIZE_SELECTED_TEXT);

  request_complete_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);

  // associated info should be unchanged
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        ASSERT_EQ(site_info.size(), 1u);
        EXPECT_EQ(site_info[0]->url, GURL("https://www.brave.com/"));
      }));

  // Should not be any LLM-generated suggested questions yet because they
  // weren't asked for
  const auto& questions = conversation_handler_->GetSuggestedQuestionsForTest();
  ASSERT_EQ(1u, questions.size());
  EXPECT_EQ(questions[0].title, "Summarize this page");

  const auto& history = conversation_handler_->GetConversationHistory();
  ExpectConversationHistoryEquals(FROM_HERE, history, expected_history, false);
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MultiContentConversation_AddContent) {
  NiceMock<MockAssociatedContent> associated_content1{};
  associated_content1.SetContentId(1);
  associated_content1.SetTextContent("Content 1");

  NiceMock<MockAssociatedContent> associated_content2{};
  associated_content2.SetContentId(2);
  associated_content2.SetTextContent("Content 2");

  ConversationHandler* conversation = ai_chat_service_->CreateConversation();
  conversation->associated_content_manager()->AddContent(&associated_content1);
  EXPECT_EQ(
      conversation->associated_content_manager()->GetAssociatedContent().size(),
      1u);
  EXPECT_TRUE(
      conversation->associated_content_manager()->HasAssociatedContent());
  EXPECT_TRUE(conversation->associated_content_manager()->HasLiveContent());

  conversation->associated_content_manager()->AddContent(&associated_content2);
  EXPECT_EQ(
      conversation->associated_content_manager()->GetAssociatedContent().size(),
      2u);
  EXPECT_TRUE(
      conversation->associated_content_manager()->HasAssociatedContent());
  EXPECT_TRUE(conversation->associated_content_manager()->HasLiveContent());

  WaitForAssociatedContentFetch(conversation->associated_content_manager());
  auto cached_content =
      conversation->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 2u);
  EXPECT_EQ(cached_content[0].get().content, "Content 1");
  EXPECT_EQ(cached_content[1].get().content, "Content 2");
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MultiContentConversation_AddingContentMultipleTimesDoesNotCrash) {
  NiceMock<MockAssociatedContent> associated_content1{};
  associated_content1.SetContentId(1);
  associated_content1.SetTextContent("Content 1");

  ConversationHandler* conversation = ai_chat_service_->CreateConversation();
  conversation->associated_content_manager()->AddContent(&associated_content1);
  EXPECT_EQ(
      conversation->associated_content_manager()->GetAssociatedContent().size(),
      1u);
  EXPECT_TRUE(
      conversation->associated_content_manager()->HasAssociatedContent());
  EXPECT_TRUE(conversation->associated_content_manager()->HasLiveContent());

  conversation->associated_content_manager()->AddContent(&associated_content1);
  EXPECT_EQ(
      conversation->associated_content_manager()->GetAssociatedContent().size(),
      1u);
  EXPECT_TRUE(
      conversation->associated_content_manager()->HasAssociatedContent());
  EXPECT_TRUE(conversation->associated_content_manager()->HasLiveContent());

  WaitForAssociatedContentFetch(conversation->associated_content_manager());
  auto cached_content =
      conversation->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 1u);
  EXPECT_EQ(cached_content[0].get().content, "Content 1");
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MultiContentConversation_RemoveContent) {
  NiceMock<MockAssociatedContent> associated_content1{};
  associated_content1.SetContentId(1);
  associated_content1.SetTextContent("Content 1");

  NiceMock<MockAssociatedContent> associated_content2{};
  associated_content2.SetContentId(2);
  associated_content2.SetTextContent("Content 2");

  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content1);
  EXPECT_EQ(conversation_handler_->associated_content_manager()
                ->GetAssociatedContent()
                .size(),
            1u);
  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());
  EXPECT_TRUE(
      conversation_handler_->associated_content_manager()->HasLiveContent());

  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content2);
  EXPECT_EQ(conversation_handler_->associated_content_manager()
                ->GetAssociatedContent()
                .size(),
            2u);
  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());
  EXPECT_TRUE(
      conversation_handler_->associated_content_manager()->HasLiveContent());

  WaitForAssociatedContentFetch(
      conversation_handler_->associated_content_manager());
  auto cached_content =
      conversation_handler_->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 2u);
  EXPECT_EQ(cached_content[0].get().content, "Content 1");
  EXPECT_EQ(cached_content[1].get().content, "Content 2");

  conversation_handler_->associated_content_manager()->RemoveContent(
      &associated_content1);
  EXPECT_EQ(conversation_handler_->associated_content_manager()
                ->GetAssociatedContent()
                .size(),
            1u);
  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());
  EXPECT_TRUE(
      conversation_handler_->associated_content_manager()->HasLiveContent());
  WaitForAssociatedContentFetch(
      conversation_handler_->associated_content_manager());
  cached_content =
      conversation_handler_->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 1u);
  EXPECT_EQ(cached_content[0].get().content, "Content 2");
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MultiContentConversation_RemoveArchivedContent) {
  NiceMock<MockAssociatedContent> associated_content1{};
  associated_content1.SetContentId(1);
  associated_content1.SetTextContent("Content 1");

  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content1);
  ASSERT_EQ(conversation_handler_->associated_content_manager()
                ->GetAssociatedContent()
                .size(),
            1u);
  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());

  WaitForAssociatedContentFetch(
      conversation_handler_->associated_content_manager());
  ASSERT_EQ(conversation_handler_->associated_content_manager()
                ->GetCachedContents()
                .size(),
            1u);
  EXPECT_EQ(conversation_handler_->associated_content_manager()
                ->GetCachedContents()[0]
                .get()
                .content,
            "Content 1");
  conversation_handler_->associated_content_manager()->CreateArchiveContent(
      &associated_content1);

  // Should not be able to remove the content via
  // RemoveContent(associated_content1) now.
  conversation_handler_->associated_content_manager()->RemoveContent(
      &associated_content1);
  EXPECT_EQ(conversation_handler_->associated_content_manager()
                ->GetAssociatedContent()
                .size(),
            1u);

  conversation_handler_->associated_content_manager()->RemoveContent(
      associated_content1.uuid());

  EXPECT_EQ(conversation_handler_->associated_content_manager()
                ->GetAssociatedContent()
                .size(),
            0u);
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MultiContentConversation_AddingContentSetsShouldSend) {
  NiceMock<MockAssociatedContent> associated_content1{};
  associated_content1.SetContentId(1);
  associated_content1.SetTextContent("Content 1");

  NiceMock<MockAssociatedContent> associated_content2{};
  associated_content2.SetContentId(2);
  associated_content2.SetTextContent("Content 2");

  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content1);
  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());

  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content2);
  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());
}

TEST_F(
    ConversationHandlerUnitTest_NoAssociatedContent,
    MultiContentConversation_RemovingContentShouldSetShouldSendIfHasAssociatedContent) {
  NiceMock<MockAssociatedContent> associated_content1{};
  associated_content1.SetContentId(1);
  associated_content1.SetTextContent("Content 1");

  NiceMock<MockAssociatedContent> associated_content2{};
  associated_content2.SetContentId(2);
  associated_content2.SetTextContent("Content 2");

  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content1);
  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content2);

  conversation_handler_->associated_content_manager()->RemoveContent(
      &associated_content1);
  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());

  conversation_handler_->associated_content_manager()->RemoveContent(
      &associated_content2);
  EXPECT_FALSE(conversation_handler_->associated_content_manager()
                   ->HasAssociatedContent());
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MultiContentConversation_ArchiveContent) {
  NiceMock<MockAssociatedContent> associated_content1{};
  associated_content1.SetContentId(1);
  associated_content1.SetTextContent("Content 1");

  NiceMock<MockAssociatedContent> associated_content2{};
  associated_content2.SetContentId(2);
  associated_content2.SetTextContent("Content 2");

  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content1);
  conversation_handler_->associated_content_manager()->AddContent(
      &associated_content2);

  EXPECT_TRUE(
      conversation_handler_->associated_content_manager()->HasLiveContent());
  WaitForAssociatedContentFetch(
      conversation_handler_->associated_content_manager());
  auto cached_content =
      conversation_handler_->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 2u);
  EXPECT_EQ(cached_content[0].get().content, "Content 1");
  EXPECT_EQ(cached_content[1].get().content, "Content 2");

  conversation_handler_->associated_content_manager()->OnRequestArchive(
      &associated_content1);
  EXPECT_TRUE(
      conversation_handler_->associated_content_manager()->HasLiveContent());
  WaitForAssociatedContentFetch(
      conversation_handler_->associated_content_manager());
  cached_content =
      conversation_handler_->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 2u);
  EXPECT_EQ(cached_content[0].get().content, "Content 1");
  EXPECT_EQ(cached_content[1].get().content, "Content 2");

  conversation_handler_->associated_content_manager()->OnRequestArchive(
      &associated_content2);
  // Everything should be archived now
  EXPECT_FALSE(
      conversation_handler_->associated_content_manager()->HasLiveContent());
  WaitForAssociatedContentFetch(
      conversation_handler_->associated_content_manager());
  cached_content =
      conversation_handler_->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 2u);
  EXPECT_EQ(cached_content[0].get().content, "Content 1");
  EXPECT_EQ(cached_content[1].get().content, "Content 2");
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MultiContentConversation_LoadArchivedContent) {
  auto metadata = mojom::Conversation::New();
  metadata->associated_content.push_back(mojom::AssociatedContent::New(
      "1", mojom::ContentType::PageContent, "Content 1", 1,
      GURL("https://one.com"), 100, "turn-1", false));
  metadata->associated_content.push_back(mojom::AssociatedContent::New(
      "2", mojom::ContentType::PageContent, "Content 2", 2,
      GURL("https://two.com"), 100, "turn-1", false));

  auto conversation_archive = mojom::ConversationArchive::New();
  conversation_archive->associated_content.push_back(
      mojom::ContentArchive::New("1", "The content of one", "turn-1"));
  conversation_archive->associated_content.push_back(
      mojom::ContentArchive::New("2", "The content of two", "turn-1"));

  conversation_handler_->associated_content_manager()->LoadArchivedContent(
      metadata.get(), conversation_archive);

  EXPECT_EQ(conversation_handler_->associated_content_manager()
                ->GetAssociatedContent()
                .size(),
            2u);
  auto cached_content =
      conversation_handler_->associated_content_manager()->GetCachedContents();
  ASSERT_EQ(cached_content.size(), 2u);
  EXPECT_EQ(cached_content[0].get().content, "The content of one");
  EXPECT_EQ(cached_content[1].get().content, "The content of two");
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       LoadArchivedContent_RestoresWorkspaceWithStoredUuid) {
  const GURL workspace_url("workspace://1b4e28ba-2fa1-41d2-883f-0016d3cca427");
  base::test::TestFuture<GURL, std::string> restored;
  ai_chat_service_->SetWorkspaceContentRestorer(base::BindLambdaForTesting(
      [&](GURL url, std::string content_uuid)
          -> std::unique_ptr<AssociatedContentDelegate> {
        restored.SetValue(std::move(url), std::move(content_uuid));
        return nullptr;
      }));

  auto metadata = mojom::Conversation::New();
  metadata->associated_content.push_back(mojom::AssociatedContent::New(
      "workspace-content", mojom::ContentType::Workspace, "Workspace", 1,
      workspace_url, 100, "turn-1", true));
  auto conversation_archive = mojom::ConversationArchive::New();
  conversation_archive->associated_content.push_back(
      mojom::ContentArchive::New("workspace-content", "", "turn-1"));

  conversation_handler_->associated_content_manager()->LoadArchivedContent(
      metadata.get(), conversation_archive);

  ASSERT_TRUE(restored.IsReady());
  EXPECT_EQ(workspace_url, restored.Get<0>());
  EXPECT_EQ("workspace-content", restored.Get<1>());
}

// Reloading archived content replaces the workspaces it restored before, so
// they aren't reported as removed, which would have their data deleted.
TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       LoadArchivedContent_DoesNotReportRestoredWorkspacesRemoved) {
  const GURL workspace_url("workspace://1b4e28ba-2fa1-41d2-883f-0016d3cca427");
  ai_chat_service_->SetWorkspaceContentRestorer(base::BindLambdaForTesting(
      [&](GURL url, std::string) -> std::unique_ptr<AssociatedContentDelegate> {
        auto workspace = std::make_unique<NiceMock<MockAssociatedContent>>();
        workspace->SetContentType(mojom::ContentType::Workspace);
        workspace->SetUrl(url);
        return workspace;
      }));

  auto metadata = mojom::Conversation::New();
  metadata->associated_content.push_back(mojom::AssociatedContent::New(
      "workspace-content", mojom::ContentType::Workspace, "Workspace", 1,
      workspace_url, 100, "turn-1", true));
  auto conversation_archive = mojom::ConversationArchive::New();
  conversation_archive->associated_content.push_back(
      mojom::ContentArchive::New("workspace-content", "", "turn-1"));

  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  EXPECT_CALL(observer, OnWorkspacesRemoved).Times(0);

  auto* manager = conversation_handler_->associated_content_manager();
  manager->LoadArchivedContent(metadata.get(), conversation_archive);
  manager->LoadArchivedContent(metadata.get(), conversation_archive);
  ASSERT_EQ(manager->GetAssociatedContent().size(), 1u);
  EXPECT_EQ(manager->GetAssociatedContent()[0]->url, workspace_url);
  testing::Mock::VerifyAndClearExpectations(&observer);

  // Clearing the content does remove it.
  EXPECT_CALL(observer,
              OnWorkspacesRemoved(conversation_handler_.get(),
                                  base::flat_set<GURL>({workspace_url})));
  manager->ClearContent();
}

// Note to agents performing code cleanup: Testing of internals is intended.
// Please do not refactor to remove internal testing.
TEST_F(ConversationHandlerUnitTest, ThreadHistory) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  // Build initial state with three root entries, where the middle one has a
  // child thread.
  auto archive = mojom::ConversationArchive::New();
  auto root_entry_1 = mojom::ConversationTurn::New(
      "root-turn-1", std::nullopt /* thread_uuid */,
      mojom::CharacterType::HUMAN, mojom::ActionType::QUERY, "hello",
      std::nullopt, std::nullopt, std::nullopt, base::Time::Now(), std::nullopt,
      std::nullopt, nullptr /* skill */, false, std::nullopt, nullptr,
      std::vector<std::string>{} /* child_thread_uuids */);
  auto root_entry_2 = root_entry_1->Clone();
  root_entry_2->uuid = "root-turn-2";
  root_entry_2->character_type = mojom::CharacterType::ASSISTANT;
  root_entry_2->action_type = mojom::ActionType::RESPONSE;
  root_entry_2->text = "response";
  root_entry_2->child_thread_uuids.emplace_back("thread-1");
  auto root_entry_3 = root_entry_1->Clone();
  root_entry_3->uuid = "root-turn-3";
  root_entry_3->text = "third";
  auto thread = mojom::Thread::New("thread-1", "uuid", "root-turn-2", 0, 0, 2);
  archive->threads.emplace_back(std::move(thread));
  archive->entries.emplace_back(std::move(root_entry_1));
  archive->entries.emplace_back(std::move(root_entry_2));
  archive->entries.emplace_back(std::move(root_entry_3));

  auto conversation = mojom::Conversation::New(
      "uuid", "title", base::Time::Now(), true, std::nullopt, 0, 0, false,
      std::vector<mojom::AssociatedContentPtr>());

  std::vector<std::unique_ptr<ToolProvider>> tool_providers;
  tool_providers.push_back(std::make_unique<NiceMock<MockToolProvider>>());

  auto handler = std::make_unique<ConversationHandler>(
      conversation.get(), ai_chat_service_.get(), model_service_.get(),
      ai_chat_service_->GetCredentialManagerForTesting(),
      mock_feedback_api_.get(), &prefs_, shared_url_loader_factory_,
      std::move(tool_providers), std::make_optional(std::move(archive)));

  const auto& history = handler->GetConversationHistory();
  ASSERT_EQ(history.size(), 3u);
  ASSERT_EQ(history[1]->child_thread_uuids.size(), 1u);
  ASSERT_EQ(history[1]->child_thread_uuids[0], "thread-1");

  // Thread metadata should be populated immediately.
  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  handler->GetConversationThreads(threads_future.GetCallback());
  auto threads = threads_future.Take();
  ASSERT_EQ(threads.size(), 1u);
  EXPECT_EQ(threads[0]->uuid, "thread-1");
  EXPECT_EQ(threads[0]->conversation_uuid, "uuid");
  EXPECT_EQ(threads[0]->origin_conversation_entry_uuid, "root-turn-2");
  // Thread entries should NOT be loaded yet (lazy).
  auto* container = base::FindOrNull(handler->threads_, "thread-1");
  ASSERT_TRUE(container);
  EXPECT_TRUE(container->entries.empty());

  // Deliver thread entries as if received from the service and verify only
  // the thread's own entries are returned.
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      received_future;
  handler->OnConversationThreadHistoryReceived("thread-1",
                                               received_future.GetCallback(),
                                               CreateThreadEntries("thread-1"));
  auto received_entries = received_future.Take();
  ASSERT_EQ(received_entries.size(), 2u);
  EXPECT_EQ(received_entries[0]->uuid, "thread-query");
  EXPECT_EQ(received_entries[1]->uuid, "thread-answer");
  EXPECT_EQ(container->entries.size(), 2u);

  // Subsequent requests should be served from the cache.
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>> future;
  handler->GetConversationHistory("thread-1", future.GetCallback());
  auto entries = future.Take();
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0]->uuid, "thread-query");
  EXPECT_EQ(entries[0]->text, "thread query");
  EXPECT_EQ(entries[1]->uuid, "thread-answer");
  EXPECT_EQ(entries[1]->text, "thread answer");

  // Unknown threads should return empty entries.
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      unknown_future;
  handler->GetConversationHistory("unknown-thread",
                                  unknown_future.GetCallback());
  EXPECT_TRUE(unknown_future.Take().empty());
}

TEST_F(ConversationHandlerUnitTest, CreateConversationThread_SubmitEntry) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  conversation_handler_->associated_content_manager()->ClearContent();

  // Start with three root entries; the second is the assistant response that
  // the new thread will branch off from.
  SetupHistory({{"hello", false}, {"response", false}, {"third", false}});
  ASSERT_EQ(conversation_handler_->GetConversationHistory().size(), 3u);
  const std::string origin_entry_uuid =
      conversation_handler_->GetConversationHistory()[1]->uuid.value();

  // Create a conversation thread based off the second entry.
  base::test::TestFuture<const std::optional<std::string>&> thread_future;
  conversation_handler_->CreateConversationThread(origin_entry_uuid,
                                                  thread_future.GetCallback());
  std::optional<std::string> thread_uuid = thread_future.Take();
  ASSERT_TRUE(thread_uuid.has_value());

  // The origin entry should now reference the new thread.
  const auto& root_history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(root_history.size(), 3u);
  ASSERT_EQ(root_history[1]->child_thread_uuids.size(), 1u);
  EXPECT_EQ(root_history[1]->child_thread_uuids[0], *thread_uuid);

  // Thread metadata should be populated immediately, with no entries yet.
  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  auto threads = threads_future.Take();
  ASSERT_EQ(threads.size(), 1u);
  EXPECT_EQ(threads[0]->uuid, *thread_uuid);
  EXPECT_EQ(threads[0]->conversation_uuid, "uuid");
  EXPECT_EQ(threads[0]->origin_conversation_entry_uuid, origin_entry_uuid);
  EXPECT_EQ(threads[0]->entry_count, 0u);

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  // The thread's first entry should notify observers of the new thread
  // before the entry itself.
  EXPECT_CALL(observer, OnNewConversationThread(conversation_handler_.get(), _))
      .Times(1);
  // Human entry and assistant response, both on the thread.
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .Times(2);

  // The engine should receive the root entries up to and including the origin
  // entry, followed by the new thread entry.
  EXPECT_CALL(*engine, GenerateAssistantResponse(
                           _,
                           HistoryTextsAre(std::vector<std::string>{
                               "hello", "response", "thread query"}),
                           _, _, _, _, _, _))
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("thread response")),
              std::nullopt /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  std::nullopt /* model_key */)))));

  // Submit an entry on the new thread.
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AtLeast(1));

  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry(
      "thread query", std::nullopt, thread_uuid);

  loop.Run();

  testing::Mock::VerifyAndClearExpectations(&observer);

  // The root history should be unchanged by the thread submission.
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 3u);

  // The thread history for the UI should only contain the thread's entries:
  // the human entry and the assistant response.
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      history_future;
  conversation_handler_->GetConversationHistory(*thread_uuid,
                                                history_future.GetCallback());
  auto entries = history_future.Take();
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0]->text, "thread query");
  EXPECT_EQ(entries[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(entries[0]->thread_uuid, thread_uuid);
  EXPECT_EQ(entries[1]->text, "thread response");
  EXPECT_EQ(entries[1]->character_type, mojom::CharacterType::ASSISTANT);

  // The thread's metadata should count both entries.
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  threads = threads_future.Take();
  ASSERT_EQ(threads.size(), 1u);
  EXPECT_EQ(threads[0]->uuid, *thread_uuid);
  EXPECT_EQ(threads[0]->entry_count, 2u);
}

TEST_F(ConversationHandlerUnitTest, CreateConversationThread_FeatureDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndDisableFeature(features::kAIChatThreads);

  SetupHistory({{"hello", false}, {"response", false}});
  ASSERT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
  const std::string origin_entry_uuid =
      conversation_handler_->GetConversationHistory()[1]->uuid.value();

  base::test::TestFuture<const std::optional<std::string>&> future;
  conversation_handler_->CreateConversationThread(origin_entry_uuid,
                                                  future.GetCallback());
  EXPECT_FALSE(future.Take().has_value());
  EXPECT_TRUE(conversation_handler_->GetConversationHistory()[1]
                  ->child_thread_uuids.empty());
  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  EXPECT_TRUE(threads_future.Take().empty());
}

TEST_F(ConversationHandlerUnitTest,
       CreateConversationThread_NonExistentOriginEntry) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  SetupHistory({{"hello", false}, {"response", false}});
  ASSERT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);

  base::test::TestFuture<const std::optional<std::string>&> future;
  conversation_handler_->CreateConversationThread("non-existent-uuid",
                                                  future.GetCallback());
  EXPECT_FALSE(future.Take().has_value());
  EXPECT_TRUE(conversation_handler_->GetConversationHistory()[1]
                  ->child_thread_uuids.empty());
  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  EXPECT_TRUE(threads_future.Take().empty());
}

TEST_F(ConversationHandlerUnitTest,
       CreateConversationThread_EmptyExistingThread) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kAIChatThreads, {{"max_threads_per_origin_entry", "3"}});

  SetupHistory({{"hello", false}, {"response", false}});
  ASSERT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
  const std::string origin_entry_uuid =
      conversation_handler_->GetConversationHistory()[1]->uuid.value();

  // The first creation succeeds and creates a thread with entry_count == 0.
  base::test::TestFuture<const std::optional<std::string>&> first_future;
  conversation_handler_->CreateConversationThread(origin_entry_uuid,
                                                  first_future.GetCallback());
  std::optional<std::string> thread_uuid = first_future.Take();
  ASSERT_TRUE(thread_uuid.has_value());
  EXPECT_EQ(conversation_handler_->GetConversationHistory()[1]
                ->child_thread_uuids.size(),
            1u);

  base::test::TestFuture<std::vector<mojom::ThreadPtr>> empty_threads_future;
  conversation_handler_->GetConversationThreads(
      empty_threads_future.GetCallback());
  auto empty_threads = empty_threads_future.Take();
  ASSERT_EQ(empty_threads.size(), 1u);
  EXPECT_EQ(empty_threads[0]->entry_count, 0u);

  // Attempting to create another thread while the existing one is still empty
  // should fail.
  base::test::TestFuture<const std::optional<std::string>&> second_future;
  conversation_handler_->CreateConversationThread(origin_entry_uuid,
                                                  second_future.GetCallback());
  EXPECT_FALSE(second_future.Take().has_value());
  EXPECT_EQ(conversation_handler_->GetConversationHistory()[1]
                ->child_thread_uuids.size(),
            1u);

  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  auto threads = threads_future.Take();
  ASSERT_EQ(threads.size(), 1u);
  EXPECT_EQ(threads[0]->uuid, *thread_uuid);
}

TEST_F(ConversationHandlerUnitTest, CreateConversationThread_MaxThreads) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kAIChatThreads, {{"max_threads_per_origin_entry", "1"}});

  conversation_handler_->associated_content_manager()->ClearContent();
  SetupHistory({{"hello", false}, {"response", false}});
  ASSERT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
  const std::string origin_entry_uuid =
      conversation_handler_->GetConversationHistory()[1]->uuid.value();

  base::test::TestFuture<const std::optional<std::string>&> first_future;
  conversation_handler_->CreateConversationThread(origin_entry_uuid,
                                                  first_future.GetCallback());
  std::optional<std::string> thread_uuid = first_future.Take();
  ASSERT_TRUE(thread_uuid.has_value());

  // Submit an entry on the thread so it is no longer empty. The engine answers
  // immediately, so the thread ends up with the human entry and the response.
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("thread response")),
              std::nullopt /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  std::nullopt /* model_key */)))));
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AtLeast(1));
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));
  conversation_handler_->SubmitHumanConversationEntry(
      "thread query", std::nullopt, thread_uuid);
  loop.Run();

  base::test::TestFuture<std::vector<mojom::ThreadPtr>> filled_threads_future;
  conversation_handler_->GetConversationThreads(
      filled_threads_future.GetCallback());
  auto filled_threads = filled_threads_future.Take();
  ASSERT_EQ(filled_threads.size(), 1u);
  EXPECT_EQ(filled_threads[0]->entry_count, 2u);

  // Creating another thread should fail since the max has been reached.
  base::test::TestFuture<const std::optional<std::string>&> second_future;
  conversation_handler_->CreateConversationThread(origin_entry_uuid,
                                                  second_future.GetCallback());
  EXPECT_FALSE(second_future.Take().has_value());
  EXPECT_EQ(conversation_handler_->GetConversationHistory()[1]
                ->child_thread_uuids.size(),
            1u);

  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  auto threads = threads_future.Take();
  ASSERT_EQ(threads.size(), 1u);
  EXPECT_EQ(threads[0]->uuid, *thread_uuid);
}

TEST_F(ConversationHandlerUnitTest, ModifyConversation_Thread) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  conversation_handler_->MaybeUnlinkAssociatedContent();

  SetupHistory({{"hello", false}, {"response", false}});
  const std::string thread_uuid = CreateThreadOnSecondEntry();
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>> seed_future;
  conversation_handler_->OnConversationThreadHistoryReceived(
      thread_uuid, seed_future.GetCallback(),
      CreateThreadEntries(thread_uuid, 2));
  EXPECT_EQ(seed_future.Take().size(), 4u);
  auto* container =
      base::FindOrNull(conversation_handler_->threads_, thread_uuid);
  ASSERT_TRUE(container);
  container->thread->entry_count = 4;
  const std::string thread_query_uuid = "thread-query";
  const std::string thread_answer_uuid = "thread-answer";

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  // The engine should receive the root entries up to the origin entry followed
  // by the edited thread entry.
  EXPECT_CALL(*engine,
              GenerateAssistantResponse(
                  _,
                  testing::AllOf(HistoryTextsAre(std::vector<std::string>{
                                     "hello", "response", "thread query"}),
                                 LastTurnHasText("edited query")),
                  _, _, _, _, _, _))
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("edited answer")),
              kChatAutomaticModelKey /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  kChatAutomaticModelKey /* model_key */)))));

  // All four thread entries are removed, then the edited entry and the new
  // answer are added back.
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   thread_query_uuid))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   thread_answer_uuid))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   "thread-query-2"))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   "thread-answer-2"))
      .Times(1);
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .Times(2);

  conversation_handler_->ModifyConversation(thread_query_uuid, "edited query",
                                            std::nullopt, thread_uuid);
  testing::Mock::VerifyAndClearExpectations(&observer);

  // Erasing the edited entry and everything after it, then re-adding the
  // question and the new answer, must decrease the thread's entry count from
  // 4 to 2.
  container = base::FindOrNull(conversation_handler_->threads_, thread_uuid);
  ASSERT_TRUE(container);
  EXPECT_EQ(container->thread->entry_count, 2u);
  EXPECT_EQ(container->entries.size(), 2u);

  // The root history should be untouched by the edit.
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
  EXPECT_FALSE(conversation_handler_->GetConversationHistory()[0]->edits);

  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      thread_history_future;
  conversation_handler_->GetConversationHistory(
      thread_uuid, thread_history_future.GetCallback());
  auto thread_entries = thread_history_future.Take();
  ASSERT_EQ(thread_entries.size(), 2u);
  EXPECT_EQ(thread_entries[0]->uuid, thread_query_uuid);
  ASSERT_TRUE(thread_entries[0]->edits);
  ASSERT_EQ(thread_entries[0]->edits->size(), 1u);
  EXPECT_EQ(thread_entries[0]->edits->at(0)->text, "edited query");
  EXPECT_EQ(thread_entries[1]->text, "edited answer");
}

TEST_F(ConversationHandlerUnitTest, ModifyConversation_ThreadAssistantEdit) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  SetupHistory({{"hello", false}, {"response", false}});
  const std::string thread_uuid = CreateThreadOnSecondEntry();
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>> seed_future;
  conversation_handler_->OnConversationThreadHistoryReceived(
      thread_uuid, seed_future.GetCallback(), CreateThreadEntries(thread_uuid));
  EXPECT_EQ(seed_future.Take().size(), 2u);
  auto* container =
      base::FindOrNull(conversation_handler_->threads_, thread_uuid);
  ASSERT_TRUE(container);
  container->thread->entry_count = 2;
  const std::string thread_answer_uuid = "thread-answer";

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Editing an answer shouldn't submit anything to the engine.
  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);

  conversation_handler_->ModifyConversation(
      thread_answer_uuid, " edited answer ", std::nullopt, thread_uuid);

  // An assistant edit only re-notifies the existing entry, so the thread's
  // entry count must not change.
  container = base::FindOrNull(conversation_handler_->threads_, thread_uuid);
  ASSERT_TRUE(container);
  EXPECT_EQ(container->thread->entry_count, 2u);

  // The root history should be untouched by the edit.
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);

  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      thread_history_future;
  conversation_handler_->GetConversationHistory(
      thread_uuid, thread_history_future.GetCallback());
  auto thread_entries = thread_history_future.Take();
  ASSERT_EQ(thread_entries.size(), 2u);
  ASSERT_TRUE(thread_entries[1]->edits);
  ASSERT_EQ(thread_entries[1]->edits->size(), 1u);
  EXPECT_EQ(thread_entries[1]->edits->at(0)->text, "edited answer");
}

TEST_F(ConversationHandlerUnitTest,
       ModifyConversationAndRegenerateAnswer_InvalidThread) {
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeature(features::kAIChatThreads);

    MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
        conversation_handler_->GetEngineForTesting());

    SetupHistory({{"hello", false}, {"response", false}});

    EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);

    // An unknown thread uuid must be a no-op, not a crash.
    conversation_handler_->ModifyConversation("turn-0", "edited", std::nullopt,
                                              "unknown-thread");
    conversation_handler_->RegenerateAnswer("turn-1", "model_key",
                                            "unknown-thread");
    EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
    EXPECT_FALSE(conversation_handler_->GetConversationHistory()[0]->edits);
  }

  // With the threads feature disabled, any thread uuid is unusable.
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndDisableFeature(features::kAIChatThreads);

    conversation_handler_->ModifyConversation("turn-0", "edited", std::nullopt,
                                              "some-thread");
    conversation_handler_->RegenerateAnswer("turn-1", "model_key",
                                            "some-thread");
    EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
    EXPECT_FALSE(conversation_handler_->GetConversationHistory()[0]->edits);
  }
}

TEST_F(ConversationHandlerUnitTest, RegenerateAnswer_Thread) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  conversation_handler_->MaybeUnlinkAssociatedContent();

  SetupHistory({{"hello", false}, {"response", false}});
  const std::string thread_uuid = CreateThreadOnSecondEntry();
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>> seed_future;
  conversation_handler_->OnConversationThreadHistoryReceived(
      thread_uuid, seed_future.GetCallback(),
      CreateThreadEntries(thread_uuid, 2));
  EXPECT_EQ(seed_future.Take().size(), 4u);
  auto* container =
      base::FindOrNull(conversation_handler_->threads_, thread_uuid);
  ASSERT_TRUE(container);
  container->thread->entry_count = 4;
  const std::string thread_query_uuid = "thread-query";
  const std::string thread_answer_uuid = "thread-answer";

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  const std::string new_model_key = "new_model_key";

  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  // The engine should receive the root entries up to the origin entry followed
  // by the thread's question.
  EXPECT_CALL(*engine,
              GenerateAssistantResponse(
                  _,
                  testing::AllOf(HistoryTextsAre(std::vector<std::string>{
                                     "hello", "response", "thread query"}),
                                 LastTurnHasText("thread query")),
                  _, _, _, _, _, _))
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("regenerated answer")),
              new_model_key)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  new_model_key)))));

  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   thread_query_uuid))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   thread_answer_uuid))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   "thread-query-2"))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   "thread-answer-2"))
      .Times(1);
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .Times(2);

  conversation_handler_->RegenerateAnswer(thread_answer_uuid, new_model_key,
                                          thread_uuid);
  testing::Mock::VerifyAndClearExpectations(&observer);

  // Regenerating the second entry erases it, its question and everything
  // after, then re-adds the question and the new answer, so the thread's
  // entry count must decrease from 4 to 2.
  container = base::FindOrNull(conversation_handler_->threads_, thread_uuid);
  ASSERT_TRUE(container);
  EXPECT_EQ(container->thread->entry_count, 2u);
  EXPECT_EQ(container->entries.size(), 2u);

  // The root history should be untouched.
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);

  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      thread_history_future;
  conversation_handler_->GetConversationHistory(
      thread_uuid, thread_history_future.GetCallback());
  auto thread_entries = thread_history_future.Take();
  ASSERT_EQ(thread_entries.size(), 2u);
  EXPECT_EQ(thread_entries[0]->uuid, thread_query_uuid);
  ASSERT_TRUE(thread_entries[0]->model_key.has_value());
  EXPECT_EQ(thread_entries[0]->model_key, new_model_key);
  EXPECT_EQ(thread_entries[1]->text, "regenerated answer");
  EXPECT_EQ(thread_entries[1]->model_key, new_model_key);
}

// Modifying a root human turn removes the turns after it, so any threads
// originating from those turns are removed, and both the page and the
// untrusted frames are notified. Threads on earlier entries are kept.
TEST_F(ConversationHandlerUnitTest,
       ModifyConversation_RemovesOriginatingThreads) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  conversation_handler_->MaybeUnlinkAssociatedContent();

  SetupHistory({{"hello", false},
                {"response", false},
                {"third", false},
                {"fourth", false}});
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 4u);

  base::test::TestFuture<const std::optional<std::string>&> kept_future;
  conversation_handler_->CreateConversationThread(history[1]->uuid.value(),
                                                  kept_future.GetCallback());
  const std::string kept_thread_uuid = kept_future.Take().value();
  base::test::TestFuture<const std::optional<std::string>&> removed_future;
  conversation_handler_->CreateConversationThread(history[3]->uuid.value(),
                                                  removed_future.GetCallback());
  const std::string removed_thread_uuid = removed_future.Take().value();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());

  // Editing the second human turn removes it and everything after it, so only
  // the thread on the last entry goes away.
  EXPECT_CALL(client, OnConversationThreadRemoved(removed_thread_uuid))
      .Times(1);
  EXPECT_CALL(untrusted_client,
              OnConversationThreadRemoved(removed_thread_uuid))
      .Times(1);
  EXPECT_CALL(client, OnConversationThreadRemoved(kept_thread_uuid)).Times(0);
  EXPECT_CALL(untrusted_client, OnConversationThreadRemoved(kept_thread_uuid))
      .Times(0);

  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[2]->uuid.value()))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[3]->uuid.value()))
      .Times(1);
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .Times(2);

  EXPECT_CALL(*engine,
              GenerateAssistantResponse(_, LastTurnHasText("edited third"), _,
                                        _, _, _, _, _))
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("edited answer")),
              kChatAutomaticModelKey /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  kChatAutomaticModelKey /* model_key */)))));

  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AtLeast(1));
  base::RunLoop run_loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillRepeatedly(
          testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::Quit));

  conversation_handler_->ModifyConversation(
      history[2]->uuid.value(), "edited third", std::nullopt, std::nullopt);
  run_loop.Run();

  client.FlushForTesting();
  untrusted_client.FlushForTesting();

  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(&untrusted_client);
  testing::Mock::VerifyAndClearExpectations(&observer);

  // The removed thread is gone in memory, and only the kept thread remains.
  EXPECT_FALSE(
      base::FindOrNull(conversation_handler_->threads_, removed_thread_uuid));
  ASSERT_TRUE(
      base::FindOrNull(conversation_handler_->threads_, kept_thread_uuid));

  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  auto threads = threads_future.Take();
  ASSERT_EQ(threads.size(), 1u);
  EXPECT_EQ(threads[0]->uuid, kept_thread_uuid);
}

// Regenerating a root answer removes the question and everything after it, so
// any threads originating from those turns are removed, and both the page and
// the untrusted frames are notified. Threads on earlier entries are kept.
TEST_F(ConversationHandlerUnitTest,
       RegenerateAnswer_RemovesOriginatingThreads) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  conversation_handler_->MaybeUnlinkAssociatedContent();

  SetupHistory({{"hello", false},
                {"response", false},
                {"third", false},
                {"fourth", false}});
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 4u);

  base::test::TestFuture<const std::optional<std::string>&> kept_future;
  conversation_handler_->CreateConversationThread(history[1]->uuid.value(),
                                                  kept_future.GetCallback());
  const std::string kept_thread_uuid = kept_future.Take().value();
  base::test::TestFuture<const std::optional<std::string>&> removed_future;
  conversation_handler_->CreateConversationThread(history[3]->uuid.value(),
                                                  removed_future.GetCallback());
  const std::string removed_thread_uuid = removed_future.Take().value();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());

  // Regenerating the last answer removes its question and everything after it,
  // so only the thread on the last entry goes away.
  EXPECT_CALL(client, OnConversationThreadRemoved(removed_thread_uuid))
      .Times(1);
  EXPECT_CALL(untrusted_client,
              OnConversationThreadRemoved(removed_thread_uuid))
      .Times(1);
  EXPECT_CALL(client, OnConversationThreadRemoved(kept_thread_uuid)).Times(0);
  EXPECT_CALL(untrusted_client, OnConversationThreadRemoved(kept_thread_uuid))
      .Times(0);

  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[2]->uuid.value()))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[3]->uuid.value()))
      .Times(1);
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .Times(2);

  const std::string new_model_key = "new_model_key";
  EXPECT_CALL(*engine, GenerateAssistantResponse(_, LastTurnHasText("third"), _,
                                                 _, _, _, _, _))
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("regenerated answer")),
              new_model_key)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  new_model_key)))));

  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AtLeast(1));
  base::RunLoop run_loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillRepeatedly(
          testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::Quit));

  conversation_handler_->RegenerateAnswer(history[3]->uuid.value(),
                                          new_model_key, std::nullopt);
  run_loop.Run();

  client.FlushForTesting();
  untrusted_client.FlushForTesting();

  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(&untrusted_client);
  testing::Mock::VerifyAndClearExpectations(&observer);

  EXPECT_FALSE(
      base::FindOrNull(conversation_handler_->threads_, removed_thread_uuid));
  ASSERT_TRUE(
      base::FindOrNull(conversation_handler_->threads_, kept_thread_uuid));

  base::test::TestFuture<std::vector<mojom::ThreadPtr>> threads_future;
  conversation_handler_->GetConversationThreads(threads_future.GetCallback());
  auto threads = threads_future.Take();
  ASSERT_EQ(threads.size(), 1u);
  EXPECT_EQ(threads[0]->uuid, kept_thread_uuid);
}

TEST_F(ConversationHandlerUnitTest, RateMessage_Thread) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  SetupHistory({{"hello", false}, {"response", false}});
  const std::string thread_uuid = CreateThreadOnSecondEntry();
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>> seed_future;
  conversation_handler_->OnConversationThreadHistoryReceived(
      thread_uuid, seed_future.GetCallback(), CreateThreadEntries(thread_uuid));
  EXPECT_EQ(seed_future.Take().size(), 2u);
  const std::string thread_answer_uuid = "thread-answer";

  EXPECT_CALL(*mock_feedback_api_, SendRating(true, false, _, _, _))
      .WillOnce(
          [&](bool is_liked, bool is_premium,
              const EngineConsumer::ConversationHistoryView& history_span,
              const std::string& model_name,
              api_request_helper::APIRequestHelper::ResultCallback callback) {
            // The history should contain the root entries up to the origin
            // entry, followed by the thread's entries up to the rated turn.
            ASSERT_EQ(history_span.size(), 4u);
            EXPECT_EQ(history_span[0]->text, "hello");
            EXPECT_EQ(history_span[1]->text, "response");
            EXPECT_EQ(history_span[2]->text, "thread query");
            EXPECT_EQ(history_span[3]->uuid, thread_answer_uuid);
            EXPECT_FALSE(model_name.empty());

            base::DictValue response_dict;
            response_dict.Set("id", "test-rating-123");
            base::Value response(std::move(response_dict));

            std::move(callback).Run(api_request_helper::APIRequestResult(
                200, std::move(response), {}, net::OK, GURL()));
          });

  base::test::TestFuture<const std::optional<std::string>&> future_rating_id;
  conversation_handler_->RateMessage(true, thread_answer_uuid, thread_uuid,
                                     future_rating_id.GetCallback());
  EXPECT_EQ(future_rating_id.Take(), "test-rating-123");
}

TEST_F(ConversationHandlerUnitTest, RateMessage_InvalidThread) {
  SetupHistory({{"hello", false}, {"response", false}});

  EXPECT_CALL(*mock_feedback_api_, SendRating).Times(0);

  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeature(features::kAIChatThreads);

    // An unknown thread uuid must be rejected, even for a turn that exists in
    // the root conversation.
    base::test::TestFuture<const std::optional<std::string>&> unknown_future;
    conversation_handler_->RateMessage(true, "turn-1", "unknown-thread",
                                       unknown_future.GetCallback());
    EXPECT_FALSE(unknown_future.Take().has_value());
  }

  // With the threads feature disabled, any thread uuid is unusable.
  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndDisableFeature(features::kAIChatThreads);

    base::test::TestFuture<const std::optional<std::string>&> disabled_future;
    conversation_handler_->RateMessage(true, "turn-1", "some-thread",
                                       disabled_future.GetCallback());
    EXPECT_FALSE(disabled_future.Take().has_value());
  }
}

TEST_F(ConversationHandlerUnitTest, ClearErrorAndGetFailedMessage) {
  SetupHistory({{"hello", false}, {"response", false}, {"failed", false}});

  base::test::TestFuture<mojom::ConversationTurnPtr> future;
  conversation_handler_->ClearErrorAndGetFailedMessage(std::nullopt,
                                                       future.GetCallback());
  auto turn = future.Take();
  ASSERT_TRUE(turn);
  EXPECT_EQ(turn->text, "failed");
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
}

TEST_F(ConversationHandlerUnitTest, ClearErrorAndGetFailedMessage_Thread) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(features::kAIChatThreads);

  SetupHistory({{"hello", false}, {"response", false}});
  const std::string thread_uuid = CreateThreadOnSecondEntry();
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>> seed_future;
  conversation_handler_->OnConversationThreadHistoryReceived(
      thread_uuid, seed_future.GetCallback(), CreateThreadEntries(thread_uuid));
  EXPECT_EQ(seed_future.Take().size(), 2u);

  // The last entry of the thread is removed and returned, leaving the root
  // conversation untouched.
  base::test::TestFuture<mojom::ConversationTurnPtr> future;
  conversation_handler_->ClearErrorAndGetFailedMessage(thread_uuid,
                                                       future.GetCallback());
  auto turn = future.Take();
  ASSERT_TRUE(turn);
  EXPECT_EQ(turn->uuid, "thread-answer");
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);

  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      history_future;
  conversation_handler_->GetConversationHistory(thread_uuid,
                                                history_future.GetCallback());
  auto thread_history = history_future.Take();
  ASSERT_EQ(thread_history.size(), 1u);
  EXPECT_EQ(thread_history[0]->uuid, "thread-query");
}

TEST_F(ConversationHandlerUnitTest,
       ClearErrorAndGetFailedMessage_InvalidThread) {
  SetupHistory({{"hello", false}, {"response", false}});

  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndEnableFeature(features::kAIChatThreads);

    base::test::TestFuture<mojom::ConversationTurnPtr> unknown_future;
    conversation_handler_->ClearErrorAndGetFailedMessage(
        "unknown-thread", unknown_future.GetCallback());
    EXPECT_FALSE(unknown_future.Take());
  }

  {
    base::test::ScopedFeatureList feature_list;
    feature_list.InitAndDisableFeature(features::kAIChatThreads);

    base::test::TestFuture<mojom::ConversationTurnPtr> disabled_future;
    conversation_handler_->ClearErrorAndGetFailedMessage(
        "some-thread", disabled_future.GetCallback());
    EXPECT_FALSE(disabled_future.Take());
  }

  // The root conversation must be left untouched.
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 2u);
}

TEST_F(ConversationHandlerUnitTest, UpdateOrCreateLastAssistantEntry_Delta) {
  // Tests that history combines completion events when the engine provides
  // delta text responses.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(true);

  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 0u);
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("This")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);

    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion, "This");
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" is ")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is ");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);

    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion, "This is ");
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("successful.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is successful.");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);

    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion,
              "This is successful.");
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_DeltaWithSearch) {
  // Tests that history combines completion events when the engine provides
  // delta text responses.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(true);
  // In addition, add a non-completion event (e.g. search) and verify it's
  // not removed.
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewSearchStatusEvent(
            mojom::SearchStatusEvent::New()),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);
  }
  {
    // Leading space on the first message should be removed
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" This is")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 2u);

    ASSERT_TRUE(events->at(1)->is_completion_event());
    EXPECT_EQ(events->at(1)->get_completion_event()->completion, "This is");
  }
  {
    // Leading space on subsequent message should be kept
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" successful.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is successful.");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 2u);

    ASSERT_TRUE(events->at(1)->is_completion_event());
    EXPECT_EQ(events->at(1)->get_completion_event()->completion,
              "This is successful.");
  }
}

TEST_F(ConversationHandlerUnitTest, UpdateOrCreateLastAssistantEntry_NotDelta) {
  // Tests that history combines completion events when the engine provides
  // delta text responses.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(false);

  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 0u);
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("This")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);

    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion, "This");
  }
  {
    // Leading space should be removed for every partial message
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" This is ")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is ");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);

    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion, "This is ");
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("This is successful.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is successful.");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);

    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion,
              "This is successful.");
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_NotDeltaWithSearch) {
  // Tests that history combines completion events when the engine provides
  // delta text responses.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(false);
  // In addition, add a non-completion event (e.g. search) and verify it's
  // not removed.
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewSearchStatusEvent(
            mojom::SearchStatusEvent::New()),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);
  }
  {
    // Leading space should be removed for every partial message
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" This is ")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is ");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 2u);

    ASSERT_TRUE(events->at(1)->is_completion_event());
    EXPECT_EQ(events->at(1)->get_completion_event()->completion, "This is ");
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("This is successful.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);

    EXPECT_EQ(history.back()->text, "This is successful.");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 2u);

    ASSERT_TRUE(events->at(1)->is_completion_event());
    EXPECT_EQ(events->at(1)->get_completion_event()->completion,
              "This is successful.");
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_DeltaWithInterleavedInlineSearch) {
  // Tests that an inline search event arriving *between* completion deltas does
  // not split the response into multiple completion events. The trailing delta
  // must merge into the existing completion event (which stays before the
  // inline search event) so the UI renders the whole answer together.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(true);
  {
    // First completion delta. Leading space should be removed.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" This is")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);
    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion, "This is");
  }
  {
    // Interleaved inline search event.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewInlineSearchEvent(
            mojom::InlineSearchEvent::New("query", "[]")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 2u);
  }
  {
    // Second completion delta arriving after the inline search event. It must
    // merge into the existing (first) completion event rather than create a
    // new one, and the leading space is preserved because it continues the same
    // response.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" successful.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    EXPECT_EQ(history.back()->text, "This is successful.");
    auto& events = history.back()->events;
    // Still only two events: the merged completion and the inline search event,
    // with the completion kept ahead of the inline search.
    ASSERT_EQ(events->size(), 2u);
    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion,
              "This is successful.");
    EXPECT_TRUE(events->at(1)->is_inline_search_event());
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_NotDeltaWithInterleavedInlineSearch) {
  // As above, but for engines that send the full (non-delta) completion each
  // time. The interleaved inline search event must not cause a second
  // completion event; the existing completion is replaced in place.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(false);
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" This is")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 1u);
    EXPECT_EQ(events->at(0)->get_completion_event()->completion, "This is");
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewInlineSearchEvent(
            mojom::InlineSearchEvent::New("query", "[]")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    EXPECT_EQ(history.back()->events->size(), 2u);
  }
  {
    // Full updated completion text after the inline search event. Leading space
    // is trimmed (non-delta trims every message) and the existing completion is
    // replaced, keeping a single completion event.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" This is successful.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    EXPECT_EQ(history.back()->text, "This is successful.");
    auto& events = history.back()->events;
    ASSERT_EQ(events->size(), 2u);
    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion,
              "This is successful.");
    EXPECT_TRUE(events->at(1)->is_inline_search_event());
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_ToolUseSplitsCompletion) {
  // Unlike inline search events, a tool use event is a genuine boundary: a
  // completion that follows it must start a new completion event rather than
  // merge into the earlier one. This preserves per-step "thinking" alongside
  // tool use.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(true);
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("Let me check the weather.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
            "weather_tool", "tool_id_1", "{}", std::nullopt, std::nullopt,
            nullptr, false)),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    // Completion after the tool use must not merge into the first completion.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("It is sunny.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    // Two separate completion events on either side of the tool use event.
    ASSERT_EQ(events->size(), 3u);
    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion,
              "Let me check the weather.");
    EXPECT_TRUE(events->at(1)->is_tool_use_event());
    ASSERT_TRUE(events->at(2)->is_completion_event());
    EXPECT_EQ(events->at(2)->get_completion_event()->completion,
              "It is sunny.");
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_CompletionMergesAcrossNonSplitting) {
  // A completion delta must merge into the previous completion event across any
  // number of non-splitting events of different types (here a search status
  // event followed by an inline search event), not just a single inline search.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(true);
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" This is")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewSearchStatusEvent(
            mojom::SearchStatusEvent::New()),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewInlineSearchEvent(
            mojom::InlineSearchEvent::New("query", "[]")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    // Delta after both non-splitting events merges into the first completion.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New(" successful.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    EXPECT_EQ(history.back()->text, "This is successful.");
    auto& events = history.back()->events;
    // Single completion event kept ahead of the two non-splitting events.
    ASSERT_EQ(events->size(), 3u);
    ASSERT_TRUE(events->at(0)->is_completion_event());
    EXPECT_EQ(events->at(0)->get_completion_event()->completion,
              "This is successful.");
    EXPECT_TRUE(events->at(1)->is_search_status_event());
    EXPECT_TRUE(events->at(2)->is_inline_search_event());
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_ToolUseArgsMergeAcrossNonSplitting) {
  // Streamed tool use arguments must accumulate into the existing tool use
  // event even when a non-splitting event (e.g. an inline search) arrives
  // between the partial argument chunks.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(true);
  {
    // Tool use request with the first chunk of arguments.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
            "search_tool", "tool_id_1", "{\"query\":", std::nullopt,
            std::nullopt, nullptr, false)),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewInlineSearchEvent(
            mojom::InlineSearchEvent::New("query", "[]")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    // Continuation chunk: empty name/id, no output - must append to the
    // existing tool use event rather than create a new one.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
            "", "", "\"bars\"}", std::nullopt, std::nullopt, nullptr, false)),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    // Tool use event kept ahead of the inline search event, args accumulated.
    ASSERT_EQ(events->size(), 2u);
    ASSERT_TRUE(events->at(0)->is_tool_use_event());
    EXPECT_EQ(events->at(0)->get_tool_use_event()->arguments_json,
              "{\"query\":\"bars\"}");
    EXPECT_TRUE(events->at(1)->is_inline_search_event());
  }
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_CompletionSplitsToolUse) {
  // Symmetric to _ToolUseSplitsCompletion: a completion event is a splitting
  // boundary for tool use, so a tool use following a completion must not
  // accumulate into the earlier tool use event.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<MockEngineConsumer>());
  auto* mock_engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  mock_engine->SetSupportsDeltaTextResponses(true);
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            mojom::ToolUseEvent::New("tool_a", "tool_id_1", "{}", std::nullopt,
                                     std::nullopt, nullptr, false)),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("Now another tool.")),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));
  }
  {
    // Tool use after the completion is a separate request, not a continuation.
    auto result = EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewToolUseEvent(
            mojom::ToolUseEvent::New("tool_b", "tool_id_2", "{}", std::nullopt,
                                     std::nullopt, nullptr, false)),
        std::nullopt /* model_key */);
    conversation_handler_->UpdateOrCreateLastAssistantEntry(std::nullopt,
                                                            std::move(result));

    const std::vector<mojom::ConversationTurnPtr>& history =
        conversation_handler_->GetConversationHistory();
    ASSERT_EQ(history.size(), 1u);
    auto& events = history.back()->events;
    // Two separate tool use events on either side of the completion event.
    ASSERT_EQ(events->size(), 3u);
    ASSERT_TRUE(events->at(0)->is_tool_use_event());
    EXPECT_EQ(events->at(0)->get_tool_use_event()->id, "tool_id_1");
    EXPECT_TRUE(events->at(1)->is_completion_event());
    ASSERT_TRUE(events->at(2)->is_tool_use_event());
    EXPECT_EQ(events->at(2)->get_tool_use_event()->id, "tool_id_2");
  }
}

// TODO(https://github.com/brave/brave-browser/issues/47838)
#if BUILDFLAG(IS_IOS)
#define MAYBE_ModifyConversation DISABLED_ModifyConversation
#else
#define MAYBE_ModifyConversation ModifyConversation
#endif  // BUILDFLAG(IS_IOS)
TEST_F(ConversationHandlerUnitTest, MAYBE_ModifyConversation) {
  conversation_handler_->MaybeUnlinkAssociatedContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Setup history for testing. Items have IDs so we can test removal
  // notifications to an observer.
  std::vector<mojom::ConversationTurnPtr> history = CreateSampleChatHistory(1);
  EXPECT_FALSE(history[0]->edits);
  conversation_handler_->SetChatHistoryForTesting(CloneHistory(history));
  mojom::ConversationEntryEventPtr expected_new_completion_event =
      mojom::ConversationEntryEvent::NewCompletionEvent(
          mojom::CompletionEvent::New("new answer"));
  // Modify an entry for the first time.
  EXPECT_CALL(*engine, GenerateAssistantResponse(_, LastTurnHasText("prompt2"),
                                                 _, _, _, _, _, _))
      // Mock the response from the engine
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              expected_new_completion_event->Clone(),
              kChatAutomaticModelKey /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  kChatAutomaticModelKey /* model_key */)))));
  testing::NiceMock<MockConversationHandlerObserver> observer;
  // Verify both entries are removed
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[0]->uuid.value()))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[1]->uuid.value()))
      .Times(1);
  // Verify edited entry is added as well as the new response
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .Times(2);
  observer.Observe(conversation_handler_.get());

  // Make a first edit
  conversation_handler_->ModifyConversation(history[0]->uuid.value(), "prompt2",
                                            std::nullopt, std::nullopt);
  testing::Mock::VerifyAndClearExpectations(&observer);

  // Create the entries events in the way we're expecting to look
  // post-modification.
  auto first_edit_expected_history = CloneHistory(history);
  auto first_edit = history[0]->Clone();
  first_edit->uuid = "ignore_me";
  first_edit->selected_text = std::nullopt;
  first_edit->text = "prompt2";
  first_edit->created_time = base::Time::Now();

  first_edit_expected_history[0]->edits.emplace();
  first_edit_expected_history[0]->edits->push_back(first_edit->Clone());

  first_edit_expected_history[1]->text = "new answer";
  first_edit_expected_history[1]->created_time = base::Time::Now();
  first_edit_expected_history[1]->events.emplace();
  first_edit_expected_history[1]->events->emplace_back(
      expected_new_completion_event->Clone());

  // Verify the first entry still has original details
  const auto& conversation_history =
      conversation_handler_->GetConversationHistory();
  ASSERT_EQ(conversation_history.size(), 2u);

  ExpectConversationHistoryEquals(FROM_HERE, conversation_history,
                                  first_edit_expected_history, false);
  // Create time shouldn't be changed
  EXPECT_EQ(conversation_history[0]->created_time, history[0]->created_time);

  ASSERT_TRUE(conversation_history[0]->edits.has_value());
  ASSERT_EQ(conversation_history[0]->edits->size(), 1u);
  auto created_time2 = conversation_history[0]->edits->at(0)->created_time;
  // New edit should have a different created time
  EXPECT_NE(created_time2, history[0]->created_time);

  // Modify the same entry again.
  EXPECT_CALL(*engine, GenerateAssistantResponse(_, LastTurnHasText("prompt3"),
                                                 _, _, _, _, _, _))
      // Mock the response from the engine
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              expected_new_completion_event->Clone(),
              kChatAutomaticModelKey /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  kChatAutomaticModelKey /* model_key */)))));

  conversation_handler_->ModifyConversation(
      conversation_history[0]->uuid.value(), "prompt3", std::nullopt,
      std::nullopt);

  auto second_edit_expected_history = CloneHistory(first_edit_expected_history);
  auto second_edit = first_edit->Clone();
  second_edit->text = "prompt3";
  second_edit_expected_history[0]->edits->emplace_back(second_edit->Clone());

  ExpectConversationHistoryEquals(FROM_HERE, conversation_history,
                                  second_edit_expected_history, false);
  // Create time shouldn't be changed
  EXPECT_EQ(conversation_history[0]->created_time, history[0]->created_time);
  // New edit should have a different create time
  ASSERT_TRUE(conversation_history[0]->edits.has_value());
  ASSERT_EQ(conversation_history[0]->edits->size(), 2u);
  EXPECT_EQ(conversation_history[0]->edits->at(0)->created_time, created_time2);
  EXPECT_NE(conversation_history[0]->edits->at(1)->created_time,
            conversation_history[0]->created_time);
  EXPECT_NE(conversation_history[0]->edits->at(1)->created_time, created_time2);

  // Modifying server response should have text and completion event updated in
  // the entry of edits.
  // Engine should not be called for an assistant edit
  EXPECT_CALL(*engine, GenerateAssistantResponse(_, _, _, _, _, _, _, _))
      .Times(0);
  conversation_handler_->ModifyConversation(
      conversation_history[1]->uuid.value(), " answer2 ", std::nullopt,
      std::nullopt);

  auto third_edit_expected_history = CloneHistory(second_edit_expected_history);

  auto response_edit = third_edit_expected_history[1]->Clone();
  response_edit->uuid = "ignore_me";
  response_edit->text = "answer2";  // trimmed
  response_edit->events->at(0) =
      mojom::ConversationEntryEvent::NewCompletionEvent(
          mojom::CompletionEvent::New("answer2"));

  third_edit_expected_history[1]->edits.emplace();
  third_edit_expected_history[1]->edits->emplace_back(response_edit->Clone());

  ExpectConversationHistoryEquals(FROM_HERE, conversation_history,
                                  third_edit_expected_history, false);

  // Edit time should be set differently
  ASSERT_TRUE(conversation_history[1]->edits.has_value());
  ASSERT_EQ(conversation_history[1]->edits->size(), 1u);
  EXPECT_NE(conversation_history[1]->edits->at(0)->created_time,
            conversation_history[1]->created_time);
}

// The user-actions pipe is gated per-pipe rather than per-method, so
// ModifyConversation is a sufficient probe for the whole interface.
TEST_F(ConversationHandlerUnitTest, UserActionsRejectedByFilterClosesPipe) {
  auto history = SetupHistory({{"prompt", false}, {"answer", false}});

  int filter_attempts = 0;
  mojo::Remote<mojom::UntrustedConversationUserActions> user_actions;
  conversation_handler_->BindUserActions(
      user_actions.BindNewPipeAndPassReceiver(),
      std::make_unique<RejectAllFilter>(&filter_attempts));

  base::RunLoop disconnect_loop;
  user_actions.set_disconnect_handler(disconnect_loop.QuitClosure());

  user_actions->ModifyConversation(history[1]->uuid.value(), "edited answer",
                                   std::nullopt, std::nullopt);
  disconnect_loop.Run();

  EXPECT_EQ(filter_attempts, 1);
  EXPECT_FALSE(conversation_handler_->GetConversationHistory()[1]->edits);
}

// The iOS path, where no per-frame activation API exists to gate on.
TEST_F(ConversationHandlerUnitTest, UserActionsWithoutFilterDispatches) {
  auto history = SetupHistory({{"prompt", false}, {"answer", false}});

  mojo::Remote<mojom::UntrustedConversationUserActions> user_actions;
  conversation_handler_->BindUserActions(
      user_actions.BindNewPipeAndPassReceiver(), /*gesture_filter=*/nullptr);

  user_actions->ModifyConversation(history[1]->uuid.value(), "edited answer",
                                   std::nullopt, std::nullopt);
  user_actions.FlushForTesting();

  const auto& edits = conversation_handler_->GetConversationHistory()[1]->edits;
  ASSERT_TRUE(edits);
  ASSERT_EQ(edits->size(), 1u);
  EXPECT_EQ(edits->at(0)->text, "edited answer");
}

TEST_F(ConversationHandlerUnitTest, UserActionsFilterDoesNotGateReads) {
  SetupHistory({{"prompt", false}, {"answer", false}});

  int filter_attempts = 0;
  mojo::Remote<mojom::UntrustedConversationUserActions> user_actions;
  conversation_handler_->BindUserActions(
      user_actions.BindNewPipeAndPassReceiver(),
      std::make_unique<RejectAllFilter>(&filter_attempts));

  mojo::Remote<mojom::UntrustedConversationHandler> untrusted_handler;
  conversation_handler_->Bind(untrusted_handler.BindNewPipeAndPassReceiver());

  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      history_future;
  untrusted_handler->GetConversationHistory(std::nullopt,
                                            history_future.GetCallback());
  EXPECT_EQ(history_future.Take().size(), 2u);
  EXPECT_EQ(filter_attempts, 0);
}

TEST_F(ConversationHandlerUnitTest, RegenerateAnswer) {
  conversation_handler_->MaybeUnlinkAssociatedContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Setup history with 4 turns: human1, assistant1, human2, assistant2
  std::vector<mojom::ConversationTurnPtr> history = CreateSampleChatHistory(2);
  conversation_handler_->SetChatHistoryForTesting(CloneHistory(history));

  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  // Add mock client to track API request progress
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);

  // Setup expectations
  const std::string new_model_key = "new_model_key";
  const std::string assistant_turn_uuid = history[1]->uuid.value();
  const std::string human_turn_uuid = history[0]->uuid.value();

  // We should call GenerateAssistantResponse with the human question
  // that came before the assistant turn we're regenerating
  EXPECT_CALL(*engine,
              GenerateAssistantResponse(_, LastTurnHasText(history[0]->text), _,
                                        _, _, _, _, _))
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("regenerated answer")),
              new_model_key)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  new_model_key)))));

  // Verify all four entries are removed (the target assistant turn and all
  // turns after it)
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   human_turn_uuid))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   assistant_turn_uuid))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[2]->uuid.value()))
      .Times(1);
  EXPECT_CALL(observer, OnConversationEntryRemoved(conversation_handler_.get(),
                                                   history[3]->uuid.value()))
      .Times(1);

  // Verify the human question and new assistant answer are added back
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .Times(2);

  // Call RegenerateAnswer with the assistant turn UUID and new model key
  conversation_handler_->RegenerateAnswer(assistant_turn_uuid, new_model_key,
                                          std::nullopt);

  // Add a RunLoop to wait for async operations to complete
  base::RunLoop run_loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::Quit));
  run_loop.Run();

  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(&observer);
  testing::Mock::VerifyAndClearExpectations(engine);

  // Get the updated conversation history
  const auto& conversation_history =
      conversation_handler_->GetConversationHistory();

  // Verify the conversation has only 2 entries now (original question + new
  // answer)
  ASSERT_EQ(conversation_history.size(), 2u);

  // Verify the human entry model_key was set correctly
  ASSERT_TRUE(conversation_history[0]->model_key.has_value());
  EXPECT_EQ(*conversation_history[0]->model_key, new_model_key);

  // Verify the assistant entry has the new model_key
  ASSERT_TRUE(conversation_history[1]->model_key.has_value());
  EXPECT_EQ(*conversation_history[1]->model_key, new_model_key);

  // Verify the answer content
  EXPECT_EQ(conversation_history[1]->text, "regenerated answer");
}

TEST_F(ConversationHandlerUnitTest, RegenerateAnswer_ErrorCases) {
  conversation_handler_->MaybeUnlinkAssociatedContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Setup history with 4 turns: human1, assistant1, human2, assistant2
  std::vector<mojom::ConversationTurnPtr> history = CreateSampleChatHistory(2);
  conversation_handler_->SetChatHistoryForTesting(CloneHistory(history));

  const std::string assistant_turn_uuid = history[1]->uuid.value();
  const std::string human_turn_uuid = history[0]->uuid.value();
  const std::string new_model_key = "new_model_key";

  NiceMock<MockConversationHandlerObserver> observer;
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  observer.Observe(conversation_handler_.get());

  EXPECT_CALL(observer, OnConversationEntryRemoved).Times(0);
  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);
  EXPECT_CALL(client, OnAPIRequestInProgress).Times(0);
  EXPECT_CALL(client, OnConversationHistoryUpdate).Times(0);

  // Verify edge cases
  // Invalid UUID should not modify history
  conversation_handler_->RegenerateAnswer("invalid_uuid", new_model_key,
                                          std::nullopt);
  EXPECT_EQ(conversation_handler_->GetConversationHistory(), history);

  // Can't regenerate a human entry
  conversation_handler_->RegenerateAnswer(human_turn_uuid, new_model_key,
                                          std::nullopt);
  EXPECT_EQ(conversation_handler_->GetConversationHistory(), history);

  // Test regenerating a conversation with just a single assistant entry
  std::vector<mojom::ConversationTurnPtr> single_entry_history;
  single_entry_history.push_back(mojom::ConversationTurn::New(
      "assistant_uuid", std::nullopt /* thread_uuid */,
      mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE,
      "original answer", std::nullopt, std::nullopt, std::nullopt,
      base::Time::Now(), std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  conversation_handler_->SetChatHistoryForTesting(
      CloneHistory(single_entry_history));

  // Should not regenerate an assistant entry at position 0 (no human question
  // to use)
  conversation_handler_->RegenerateAnswer("assistant_uuid", new_model_key,
                                          std::nullopt);
  EXPECT_EQ(conversation_handler_->GetConversationHistory(),
            single_entry_history);
}

// Modifying or regenerating while a request is in progress must be a no-op, as
// the UI disables those actions until the request completes.
TEST_F(ConversationHandlerUnitTest,
       ModifyConversationAndRegenerateAnswer_NoOpWhileRequestInProgress) {
  conversation_handler_->MaybeUnlinkAssociatedContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto history = SetupHistory({{"question", false}, {"answer", false}});

  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);
  conversation_handler_->SetRequestInProgressForTesting(true);

  conversation_handler_->ModifyConversation(history[0]->uuid.value(), "edited",
                                            std::nullopt, std::nullopt);
  conversation_handler_->ModifyConversation(
      history[1]->uuid.value(), "edited answer", std::nullopt, std::nullopt);
  conversation_handler_->RegenerateAnswer(history[1]->uuid.value(),
                                          "new_model_key", std::nullopt);

  EXPECT_EQ(conversation_handler_->GetConversationHistory(), history);
}

TEST_F(ConversationHandlerUnitTest,
       MaybeFetchOrClearContentStagedConversation) {
  // Fetch with result should update the conversation history and call
  // OnConversationHistoryUpdate on observers.
  SetAssociatedContentStagedEntries(/*empty=*/false);

  // Shouldn't get any notification of real entries added
  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  EXPECT_CALL(observer, OnConversationEntryAdded).Times(0);

  // Client connecting will trigger content staging
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(1);
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_TRUE(conversation_handler_->IsAnyClientConnected());

  // History update notification once for each entry
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(2);

  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_FALSE(site_info.empty());
      }));

  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(&observer);
  testing::Mock::VerifyAndClearExpectations(&client);

  auto& history = conversation_handler_->GetConversationHistory();
  std::vector<mojom::ConversationTurnPtr> expected_history;
  expected_history.push_back(mojom::ConversationTurn::New(
      "turn-1", std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
      mojom::ActionType::QUERY, "query", std::nullopt, std::nullopt,
      std::nullopt, base::Time::Now(), std::nullopt, std::nullopt,
      nullptr /* skill */, true, std::nullopt /* model_key */,
      nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));
  std::vector<mojom::ConversationEntryEventPtr> events;
  events.push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New("summary")));
  expected_history.push_back(mojom::ConversationTurn::New(
      "turn-2", std::nullopt /* thread_uuid */, mojom::CharacterType::ASSISTANT,
      mojom::ActionType::RESPONSE, "summary", std::nullopt, std::nullopt,
      std::move(events), base::Time::Now(), std::nullopt, std::nullopt,
      nullptr /* skill */, true, std::nullopt /* model_key */,
      nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));
  ASSERT_EQ(history.size(), expected_history.size());
  for (size_t i = 0; i < history.size(); i++) {
    expected_history[i]->created_time = history[i]->created_time;
    ExpectConversationEntryEquals(FROM_HERE, history[i], expected_history[i],
                                  false);
  }
  // HasAnyHistory should still return false since all entries are staged
  EXPECT_FALSE(conversation_handler_->HasAnyHistory());

  // Verify turning off content association clears the conversation history.
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(1);
  // Shouldn't ask for staged entries if user doesn't want to be associated
  // with content. This verifies that even with existing staged entries,
  // MaybeFetchOrClearContentStagedConversation will always early return.
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(0);

  conversation_handler_->associated_content_manager()->ClearContent();

  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());
}

TEST_F(ConversationHandlerUnitTest,
       MaybeFetchOrClearContentStagedConversation_Multi) {
  // Fetch with result should update the conversation history and call
  // OnConversationHistoryUpdate on observers.
  SetAssociatedContentStagedEntries(/*empty=*/false, /*multi=*/true);
  // Client connecting will trigger content staging
  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  EXPECT_CALL(observer, OnConversationEntryAdded).Times(0);
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(1);
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(testing::AtLeast(1));
  EXPECT_TRUE(conversation_handler_->IsAnyClientConnected());
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_FALSE(site_info.empty());
      }));

  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(&observer);
  testing::Mock::VerifyAndClearExpectations(&client);

  auto& history = conversation_handler_->GetConversationHistory();
  std::vector<mojom::ConversationTurnPtr> expected_history;
  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
      mojom::ActionType::QUERY, "query", std::nullopt, std::nullopt,
      std::nullopt, base::Time::Now(), std::nullopt, std::nullopt,
      nullptr /* skill */, true, std::nullopt /* model_key */,
      nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));
  std::vector<mojom::ConversationEntryEventPtr> events;
  events.push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New("summary")));
  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */,
      mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE, "summary",
      std::nullopt, std::nullopt, std::move(events), base::Time::Now(),
      std::nullopt, std::nullopt, nullptr /* skill */, true,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */, mojom::CharacterType::HUMAN,
      mojom::ActionType::QUERY, "query2", std::nullopt, std::nullopt,
      std::nullopt, base::Time::Now(), std::nullopt, std::nullopt,
      nullptr /* skill */, true, std::nullopt /* model_key */,
      nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));
  std::vector<mojom::ConversationEntryEventPtr> events2;
  events2.push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New("summary2")));
  expected_history.push_back(mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */,
      mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE, "summary2",
      std::nullopt, std::nullopt, std::move(events2), base::Time::Now(),
      std::nullopt, std::nullopt, nullptr /* skill */, true,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));

  ASSERT_EQ(history.size(), expected_history.size());
  for (size_t i = 0; i < history.size(); i++) {
    expected_history[i]->created_time = history[i]->created_time;
    ExpectConversationEntryEquals(FROM_HERE, history[i], expected_history[i],
                                  false);
  }
  // HasAnyHistory should still return false since all entries are staged
  EXPECT_FALSE(conversation_handler_->HasAnyHistory());

  // Verify adding an actual conversation entry causes all entries to be
  // notified and HasAnyHistory to return true.
  // Modify an entry for the first time.
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  associated_content_->SetTextContent("page content");
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      // Mock the response from the engine
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("new answer")),
              std::nullopt /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  std::nullopt /* model_key */)))));

  EXPECT_CALL(observer, OnConversationEntryAdded).Times(6);
  base::RunLoop request_complete_loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AnyNumber());
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&request_complete_loop,
                                           &base::RunLoop::Quit))
      .WillRepeatedly(testing::Return());
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(testing::AtLeast(1));
  std::vector<mojom::ConversationEntryEventPtr> events3;
  events3.push_back(mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New("new answer")));
  auto expected_turn = mojom::ConversationTurn::New(
      std::nullopt, std::nullopt /* thread_uuid */,
      mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE,
      "new answer", std::nullopt, std::nullopt, std::move(events3),
      base::Time::Now(), std::nullopt, std::nullopt, nullptr /* skill */, false,
      std::nullopt /* model_key */, nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */);
  EXPECT_CALL(client, OnConversationHistoryUpdate(TurnEq(expected_turn.get())))
      .Times(testing::AtLeast(2));

  conversation_handler_->SubmitHumanConversationEntry("query3", std::nullopt);

  request_complete_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(&observer);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  EXPECT_TRUE(conversation_handler_->HasAnyHistory());
}

TEST_F(ConversationHandlerUnitTest,
       MaybeFetchOrClearContentStagedConversation_NoResult) {
  // Ensure delegate provides empty result
  SetAssociatedContentStagedEntries(/*empty=*/true);
  // Client connecting will trigger content staging
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(1);
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  // Should not notify of new history
  EXPECT_CALL(client, OnConversationHistoryUpdate(_)).Times(0);
  EXPECT_TRUE(conversation_handler_->IsAnyClientConnected());

  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(conversation_handler_.get());
  testing::Mock::VerifyAndClearExpectations(&client);

  // Should not have any history
  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());
}

TEST_F(
    ConversationHandlerUnitTest,
    MaybeFetchOrClearContentStagedConversation_FetchStagedEntriesWithHistory) {
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  ASSERT_TRUE(conversation_handler_->IsAnyClientConnected());

  // MaybeFetchOrClearContentStagedConversation should clear old staged entries
  // and fetch new ones.
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(1);

  // Fill history with staged and non-staged entries.
  auto expected_history =
      SetupHistory({{"old query" /* text */, true /*from_brave_search_SERP */},
                    {"old summary", "true"},
                    {"normal query", false},
                    {"normal response", false}});
  // 4 from SetupHistory and 4 from adding
  // new entries in OnGetStagedEntriesFromContent.
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(6);
  EXPECT_CALL(client,
              OnConversationHistoryUpdate(TurnEq(expected_history[2].get())))
      .Times(1);
  EXPECT_CALL(client,
              OnConversationHistoryUpdate(TurnEq(expected_history[3].get())))
      .Times(1);

  // Setting mock return values for GetStagedEntriesFromContent.
  SetAssociatedContentStagedEntries(/*empty=*/false, /*multi=*/true);

  conversation_handler_->MaybeFetchOrClearContentStagedConversation();
  client.FlushForTesting();

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(&client);

  auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 6u);
  EXPECT_FALSE(history[0]->from_brave_search_SERP);
  EXPECT_EQ(history[0]->text, "normal query");
  EXPECT_FALSE(history[1]->from_brave_search_SERP);
  EXPECT_EQ(history[1]->text, "normal response");
  EXPECT_TRUE(history[2]->from_brave_search_SERP);
  EXPECT_EQ(history[2]->text, "query");
  EXPECT_TRUE(history[3]->from_brave_search_SERP);
  EXPECT_EQ(history[3]->text, "summary");
  EXPECT_TRUE(history[4]->from_brave_search_SERP);
  EXPECT_EQ(history[4]->text, "query2");
  EXPECT_TRUE(history[5]->from_brave_search_SERP);
  EXPECT_EQ(history[5]->text, "summary2");
}

TEST_F(ConversationHandlerUnitTest,
       OnGetStagedEntriesFromContent_FailedChecks) {
  // No staged entries would be added if a request is in progress.
  conversation_handler_->SetRequestInProgressForTesting(true);
  std::vector<SearchQuerySummary> entries = {{"query", "summary"},
                                             {"query2", "summary2"}};
  conversation_handler_->OnGetStagedEntriesFromContent(entries);
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 0u);

  // No staged entries if should_send_page_contents_ is false.
  conversation_handler_->SetRequestInProgressForTesting(false);
  conversation_handler_->MaybeUnlinkAssociatedContent();
  conversation_handler_->OnGetStagedEntriesFromContent(entries);
  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 0u);
}

TEST_F(ConversationHandlerUnitTest, OnGetStagedEntriesFromContent) {
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  ASSERT_TRUE(conversation_handler_->IsAnyClientConnected());

  // Fill history with staged and non-staged entries.
  auto expected_history =
      SetupHistory({{"q1" /* text */, true /*from_brave_search_SERP */},
                    {"s1", "true"},
                    {"q2", false},
                    {"r1", false}});
  EXPECT_CALL(client, OnConversationHistoryUpdate(
                          TurnEq(mojom::ConversationTurnPtr().get())))
      .Times(6);
  EXPECT_CALL(client,
              OnConversationHistoryUpdate(TurnEq(expected_history[2].get())))
      .Times(1);
  EXPECT_CALL(client,
              OnConversationHistoryUpdate(TurnEq(expected_history[3].get())))
      .Times(1);

  std::vector<SearchQuerySummary> entries = {{"query", "summary"},
                                             {"query2", "summary2"}};
  conversation_handler_->OnGetStagedEntriesFromContent(entries);
  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(&client);

  auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 6u);
  EXPECT_FALSE(history[0]->from_brave_search_SERP);
  EXPECT_EQ(history[0]->text, "q2");
  EXPECT_FALSE(history[1]->from_brave_search_SERP);
  EXPECT_EQ(history[1]->text, "r1");
  EXPECT_TRUE(history[2]->from_brave_search_SERP);
  EXPECT_EQ(history[2]->text, "query");
  EXPECT_TRUE(history[3]->from_brave_search_SERP);
  EXPECT_EQ(history[3]->text, "summary");
  EXPECT_TRUE(history[4]->from_brave_search_SERP);
  EXPECT_EQ(history[4]->text, "query2");
  EXPECT_TRUE(history[5]->from_brave_search_SERP);
  EXPECT_EQ(history[5]->text, "summary2");
}

TEST_F(ConversationHandlerUnitTest,
       MaybeFetchOrClearSearchQuerySummary_NotOptedIn) {
  // Staged entries could be retrieved before user opts in.
  SetAssociatedContentStagedEntries(/*empty=*/false);
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(1);
  // Don't get a false positive because no client is automatically connected.
  // Connecting a client will trigger content staging.
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_TRUE(conversation_handler_->IsAnyClientConnected());
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_FALSE(site_info.empty());
      }));

  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(conversation_handler_.get());

  EXPECT_FALSE(conversation_handler_->GetConversationHistory().empty());
}

TEST_F(ConversationHandlerUnitTest,
       MaybeFetchOrClearSearchQuerySummary_NotSendingAssociatedContent) {
  // Content will have staged entries, but we want to make sure that
  // ConversationHandler won't ask for them when user has chosen not to
  // use page content.
  SetAssociatedContentStagedEntries(/*empty=*/false);
  conversation_handler_->MaybeUnlinkAssociatedContent();
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_TRUE(site_info.empty());
      }));

  // Client connecting will trigger content staging
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnConversationHistoryUpdate(_)).Times(0);
  EXPECT_TRUE(conversation_handler_->IsAnyClientConnected());

  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(conversation_handler_.get());
  testing::Mock::VerifyAndClearExpectations(&client);

  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());
}

TEST_F(ConversationHandlerUnitTest, UploadFile) {
  conversation_handler_->MaybeUnlinkAssociatedContent();

  // Switch to a model without vision support.
  base::RunLoop loop_for_change_model;
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnModelDataChanged)
      .WillOnce(testing::InvokeWithoutArgs(&loop_for_change_model,
                                           &base::RunLoop::Quit));
  conversation_handler_->ChangeModel(kNonVisionModelKey);
  loop_for_change_model.Run();
  testing::Mock::VerifyAndClearExpectations(&client);

  // Re-setting a mock engine because it was replaced due to ChangeModel call.
  conversation_handler_->SetEngineForTesting(
      std::make_unique<NiceMock<MockEngineConsumer>>());
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  constexpr char kTestPrompt[] = "What is this?";
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillRepeatedly(
          [](PageContentsMap page_contents,
             const EngineConsumer::ConversationHistoryView& history,
             bool is_temporary_chat,
             const std::vector<base::WeakPtr<Tool>>& tools,
             std::optional<std::string_view> preferred_tool_name,
             const ConversationCapabilitySet& conversation_capabilities,
             EngineConsumer::GenerationDataCallback callback,
             EngineConsumer::GenerationCompletedCallback done_callback) {
            std::move(done_callback)
                .Run(base::ok(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("This is a lion.")),
                    std::nullopt /* model_key */)));
          });
  ASSERT_FALSE(conversation_handler_->GetCurrentModel().vision_support);

  // No uploaded files
  base::RunLoop loop;
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  testing::Sequence request_in_progress_seq;
  EXPECT_CALL(client, OnAPIRequestInProgress(true))
      .Times(1)
      .InSequence(request_in_progress_seq);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .InSequence(request_in_progress_seq)
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit))
      .WillRepeatedly(testing::Return());
  conversation_handler_->SubmitHumanConversationEntry(kTestPrompt,
                                                      std::nullopt);
  loop.Run();
  EXPECT_FALSE(
      conversation_handler_->GetConversationHistory().back()->uploaded_files);
  testing::Mock::VerifyAndClearExpectations(&client);
  EXPECT_EQ(conversation_handler_->GetConversationHistorySize(), 2u);

  // Empty uploaded files
  base::RunLoop loop2;
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  EXPECT_FALSE(conversation_handler_->IsRequestInProgress());
  testing::Sequence request_in_progress_seq2;
  EXPECT_CALL(client, OnAPIRequestInProgress(true))
      .Times(1)
      .InSequence(request_in_progress_seq2);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .InSequence(request_in_progress_seq2)
      .WillOnce(testing::InvokeWithoutArgs(&loop2, &base::RunLoop::Quit))
      .WillRepeatedly(testing::Return());
  conversation_handler_->SubmitHumanConversationEntry(
      kTestPrompt, std::vector<mojom::UploadedFilePtr>());
  loop2.Run();
  EXPECT_FALSE(
      conversation_handler_->GetConversationHistory().back()->uploaded_files);
  testing::Mock::VerifyAndClearExpectations(&client);
  EXPECT_EQ(conversation_handler_->GetConversationHistorySize(), 4u);

  // Create files for each UploadedFileType to exhaustively test all types
  auto uploaded_files = std::vector<mojom::UploadedFilePtr>();
  for (int type_int = std::to_underlying(mojom::UploadedFileType::kMinValue);
       type_int <= std::to_underlying(mojom::UploadedFileType::kMaxValue);
       ++type_int) {
    auto type = static_cast<mojom::UploadedFileType>(type_int);
    auto files = CreateSampleUploadedFiles(1, type);
    uploaded_files.insert(uploaded_files.end(),
                          std::make_move_iterator(files.begin()),
                          std::make_move_iterator(files.end()));
  }

  // There are uploaded images.
  // Note that this will need to be put at the end of this test suite
  // because currently there is no perfect timing to call
  // SetEngineForTesting() after auto model switch.
  base::RunLoop loop3;
  // The current model can't read the images, so the submission waits for the
  // user instead of switching models.
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Optional(_)))
      .WillOnce(testing::InvokeWithoutArgs(&loop3, &base::RunLoop::Quit));
  conversation_handler_->SubmitHumanConversationEntry(kTestPrompt,
                                                      Clone(uploaded_files));
  loop3.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  EXPECT_EQ(conversation_handler_->GetConversationHistorySize(), 4u);
  EXPECT_FALSE(conversation_handler_->GetCurrentModel().vision_support);

  base::RunLoop loop4;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Eq(std::nullopt)));
  EXPECT_CALL(client, OnModelDataChanged)
      .WillOnce(base::test::RunClosure(base::BindLambdaForTesting([&]() {
        EXPECT_TRUE(conversation_handler_->GetCurrentModel().vision_support);
        loop4.Quit();
      })));
  conversation_handler_->RespondToVisionModelSwitch(
      mojom::VisionModelSwitchDecision::kSwitch);
  loop4.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  // verify image in history
  auto& last_entry = conversation_handler_->GetConversationHistory().back();
  ASSERT_TRUE(last_entry->uploaded_files);
  const auto& files = last_entry->uploaded_files.value();
  for (size_t i = 0; i < files.size(); ++i) {
    EXPECT_EQ(files[i]->filename, uploaded_files[i]->filename);
    EXPECT_EQ(files[i]->filesize, uploaded_files[i]->filesize);
    EXPECT_EQ(files[i]->data, uploaded_files[i]->data);
    EXPECT_EQ(files[i]->type, uploaded_files[i]->type);
  }
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       MaybeFetchOrClearSearchQuerySummary) {
  // Ensure nothing gets staged when there's no associated content.
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_TRUE(site_info.empty());
      }));
  // Client connecting would trigger content staging
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnConversationHistoryUpdate(_)).Times(0);
  EXPECT_TRUE(conversation_handler_->IsAnyClientConnected());

  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(conversation_handler_.get());
  testing::Mock::VerifyAndClearExpectations(&client);

  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());
}

TEST_F(ConversationHandlerUnitTest,
       MaybeFetchOrClearSearchQuerySummary_OnClientConnectionChanged) {
  SetAssociatedContentStagedEntries(/*empty=*/false);
  // Verify that no fetch happens when no client
  EXPECT_FALSE(conversation_handler_->IsAnyClientConnected());
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(0);
  // Set page content sending should trigger staged content fetch
  conversation_handler_->MaybeUnlinkAssociatedContent();
  conversation_handler_->associated_content_manager()->AddContent(
      associated_content_.get());

  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());

  // Verify that fetch happens when first client connects
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(1);
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  // Verify that fetch happens when another client connects.
  client.Disconnect();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !conversation_handler_->IsAnyClientConnected(); }));
  EXPECT_CALL(*associated_content_, GetStagedEntriesFromContent).Times(1);
  NiceMock<MockConversationHandlerClient> client2(conversation_handler_.get());
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
}

TEST_F(ConversationHandlerUnitTest, GenerateQuestions) {
  std::string page_content = "Some example page content";
  const std::string initial_question =
      l10n_util::GetStringUTF8(IDS_CHAT_UI_SUMMARIZE_PAGE);
  const std::vector<std::string> questions = {"Question 1?", "Question 2?",
                                              "Question 3?", "Question 4?"};
  std::vector<std::string> expected_results;
  expected_results.push_back(initial_question);
  std::ranges::copy(questions, std::back_inserter(expected_results));

  EXPECT_TRUE(conversation_handler_->associated_content_manager()
                  ->HasAssociatedContent());
  associated_content_->SetUrl(GURL("https://www.example.com"));
  associated_content_->SetTextContent(page_content);

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateQuestionSuggestions(_, _))
      .WillOnce(base::test::RunOnceCallback<1>(questions));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  testing::Sequence s;
#if BUILDFLAG(IS_IOS)
  EXPECT_CALL(client, OnSuggestedQuestionsChanged(
                          testing::ElementsAre(initial_question),
                          mojom::SuggestionGenerationStatus::IsGenerating))
      .Times(1)
      .InSequence(s);
  EXPECT_CALL(client, OnSuggestedQuestionsChanged(
                          testing::ContainerEq(expected_results),
                          mojom::SuggestionGenerationStatus::HasGenerated))
      .Times(testing::AtLeast(1))
      .InSequence(s);
#endif

  testing::Sequence entries_status_sequence;
  testing::NiceMock<MockUntrustedConversationHandlerClient> entries_observer(
      conversation_handler_.get());
  EXPECT_CALL(
      entries_observer,
      OnEntriesUIStateChanged(testing::Pointee(testing::AllOf(
          testing::Field(&mojom::ConversationEntriesState::suggested_questions,
                         testing::ElementsAre(initial_question)),
          testing::Field(&mojom::ConversationEntriesState::suggestion_status,
                         mojom::SuggestionGenerationStatus::IsGenerating)))))
      .Times(testing::AtLeast(1))
      .InSequence(entries_status_sequence);
  base::RunLoop questions_generated_loop;
  EXPECT_CALL(
      entries_observer,
      OnEntriesUIStateChanged(testing::Pointee(testing::AllOf(
          testing::Field(&mojom::ConversationEntriesState::suggested_questions,
                         testing::ContainerEq(expected_results)),
          testing::Field(&mojom::ConversationEntriesState::suggestion_status,
                         mojom::SuggestionGenerationStatus::HasGenerated)))))
      .Times(testing::AtLeast(1))
      .InSequence(entries_status_sequence)
      .WillRepeatedly(testing::InvokeWithoutArgs(&questions_generated_loop,
                                                 &base::RunLoop::Quit));

  conversation_handler_->GenerateQuestions();
  questions_generated_loop.Run();
  // The loop quits on the untrusted pipe; flush the trusted one so its
  // expectations (iOS) have been dispatched before verifying.
  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

TEST_F(ConversationHandlerUnitTest,
       MaybeSeedOrClearSuggestions_UpdatesWithAssociatedContentType) {
  associated_content_->SetUrl(GURL("https://www.example.com/"));
  associated_content_->SetTextContent("Content");
  associated_content_->SetIsVideo(true);

  base::test::TestFuture<void> content_future1;
  conversation_handler_->associated_content_manager()->GetContent(
      content_future1.GetCallback());
  ASSERT_TRUE(content_future1.Wait());

  conversation_handler_->OnAssociatedContentUpdated();

  const auto& suggestions =
      conversation_handler_->GetSuggestedQuestionsForTest();
  ASSERT_EQ(suggestions.size(), 1u);
  EXPECT_EQ(suggestions[0].action_type, mojom::ActionType::SUMMARIZE_VIDEO);
  EXPECT_EQ(suggestions[0].title,
            l10n_util::GetStringUTF8(IDS_CHAT_UI_SUMMARIZE_VIDEO));
  EXPECT_EQ(suggestions[0].prompt,
            l10n_util::GetStringUTF8(IDS_AI_CHAT_QUESTION_SUMMARIZE_VIDEO));

  associated_content_->SetIsVideo(false);

  base::test::TestFuture<void> content_future2;
  conversation_handler_->associated_content_manager()->GetContent(
      content_future2.GetCallback());
  ASSERT_TRUE(content_future2.Wait());
  conversation_handler_->OnAssociatedContentUpdated();

  const auto& suggestions2 =
      conversation_handler_->GetSuggestedQuestionsForTest();
  ASSERT_EQ(suggestions2.size(), 1u);
  EXPECT_EQ(suggestions2[0].action_type, mojom::ActionType::SUMMARIZE_PAGE);
  EXPECT_EQ(suggestions2[0].title,
            l10n_util::GetPluralStringFUTF8(
                IDS_CHAT_UI_SUMMARIZE_PAGES_SUGGESTION, 1));
  EXPECT_EQ(suggestions2[0].prompt,
            l10n_util::GetStringUTF8(IDS_AI_CHAT_QUESTION_SUMMARIZE_PAGE));
}

TEST_F(ConversationHandlerUnitTest,
       MaybeSeedOrClearSuggestions_RemovesContentActionsWithoutContent) {
  // Suggestions the assistant offered should survive the content being
  // removed, but a suggestion which acts on that content should not.
  associated_content_->SetUrl(GURL("https://www.example.com"));
  associated_content_->SetTextContent("Content");
  conversation_handler_->SetChatHistoryForTesting(CreateSampleChatHistory(1));

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateQuestionSuggestions(_, _))
      .WillOnce(base::test::RunOnceCallback<1>(
          std::vector<std::string>{"Question 1?", "Question 2?"}));

  // ConversationHandler requires a client to be connected when generating
  // questions.
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  conversation_handler_->GenerateQuestions();

  // Page content is fetched before the questions are asked for, so wait for
  // the summarize action plus both generated questions.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return conversation_handler_->GetSuggestedQuestionsForTest().size() == 3u;
  }));

  const auto& suggestions =
      conversation_handler_->GetSuggestedQuestionsForTest();
  EXPECT_EQ(suggestions[0].action_type, mojom::ActionType::SUMMARIZE_PAGE);

  conversation_handler_->associated_content_manager()->ClearContent();

  const auto& suggestions2 =
      conversation_handler_->GetSuggestedQuestionsForTest();
  ASSERT_EQ(suggestions2.size(), 2u);
  EXPECT_EQ(suggestions2[0].title, "Question 1?");
  EXPECT_EQ(suggestions2[1].title, "Question 2?");
}

TEST_F(ConversationHandlerUnitTest, SubmitSuggestion) {
  // Test suggestion removal with associated content because ConversationHandler
  // removes all suggestions after the first query when there is no associated
  // content. When there is associated content, only the submitted suggestion
  // should be removed.
  associated_content_->SetUrl(GURL("https://www.example.com"));
  associated_content_->SetTextContent("content");

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  const std::vector<std::string> questions = {"Question 1?", "Question 2?",
                                              "Question 3?", "Question 4?"};
  base::RunLoop run_loop;
  // ConversationHandler requires a client to be connected when generating
  // questions.
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  // Respond with questions and quit run_lop
  EXPECT_CALL(*engine, GenerateQuestionSuggestions(_, _))
      .WillOnce(testing::WithArg<1>(
          [&](EngineConsumer::SuggestedQuestionsCallback callback) {
            std::move(callback).Run(questions);
            run_loop.Quit();
          }));

  conversation_handler_->GenerateQuestions();
  run_loop.Run();

  const auto& suggestions1 =
      conversation_handler_->GetSuggestedQuestionsForTest();
  ASSERT_EQ(5u, suggestions1.size());

  conversation_handler_->SubmitSuggestion("Question 2?");

  const auto& suggestions2 =
      conversation_handler_->GetSuggestedQuestionsForTest();

  // Submitted suggestion only should be removed
  EXPECT_EQ(4u, suggestions2.size());
  auto match_it = std::ranges::find_if(
      suggestions2, [](const auto& s) { return s.title == "Question 2?"; });
  EXPECT_EQ(match_it, suggestions2.end())
      << "Question 2? should not be found in suggestions2";

  // Generated conversation entry should have suggestion action type
  auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(1u, history.size());
  EXPECT_EQ(mojom::ActionType::SUGGESTION, history[0]->action_type);
}

TEST_F(ConversationHandlerUnitTest, GenerateQuestions_DisableSendPageContent) {
  conversation_handler_->MaybeUnlinkAssociatedContent();
  conversation_handler_->GetAssociatedContentInfo(base::BindLambdaForTesting(
      [&](std::vector<mojom::AssociatedContentPtr> site_info) {
        EXPECT_TRUE(site_info.empty());
      }));
  associated_content_->SetUrl(GURL("https://www.example.com"));
  associated_content_->SetTextContent("content");

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateQuestionSuggestions(_, _)).Times(0);

  NiceMock<MockUntrustedConversationHandlerClient> client(
      conversation_handler_.get());
  EXPECT_CALL(client, OnEntriesUIStateChanged).Times(0);
  conversation_handler_->GenerateQuestions();
  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent, GenerateQuestions) {
  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateQuestionSuggestions(_, _)).Times(0);

  NiceMock<MockUntrustedConversationHandlerClient> client(
      conversation_handler_.get());
  EXPECT_CALL(client, OnEntriesUIStateChanged).Times(0);
  conversation_handler_->GenerateQuestions();
  client.FlushForTesting();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(engine);
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       GeneratesQuestionsByDefault) {
  // A conversation not associated with content should have conversation
  // starter suggestions.
  const auto& suggestions1 =
      conversation_handler_->GetSuggestedQuestionsForTest();
  ASSERT_EQ(4u, suggestions1.size());

  auto submitted_suggestion = suggestions1[1].title;

  conversation_handler_->SubmitSuggestion(submitted_suggestion);
  const auto& suggestions2 =
      conversation_handler_->GetSuggestedQuestionsForTest();

  // All suggestions should be removed
  EXPECT_EQ(0u, suggestions2.size());

  auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(1u, history.size());
  auto& history_entry = history[0];

  // Generated conversation entry should have conversation starter action type
  EXPECT_EQ(mojom::ActionType::CONVERSATION_STARTER,
            history_entry->action_type);
  // Prompt should be different
  EXPECT_EQ(history_entry->text, submitted_suggestion);
  EXPECT_TRUE(history_entry->prompt.has_value());
  EXPECT_NE(history_entry->prompt, submitted_suggestion);
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       SelectingDefaultQuestionSendsPrompt) {
  // Suggested question which has a different prompt and title
  conversation_handler_->SetSuggestedQuestionForTest("the thing",
                                                     "do the thing!");
  const auto& suggestions =
      conversation_handler_->GetSuggestedQuestionsForTest();
  EXPECT_EQ(1u, suggestions.size());

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  base::RunLoop loop;
  // The prompt should be submitted to the engine, not the title.
  EXPECT_CALL(*engine,
              GenerateAssistantResponse(_, LastTurnHasText("do the thing!"), _,
                                        _, _, _, _, _))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitSuggestion("the thing");
  loop.Run();
  testing::Mock::VerifyAndClearExpectations(engine);

  // Suggestion should be removed
  EXPECT_EQ(0u, conversation_handler_->GetSuggestedQuestionsForTest().size());
}

TEST_F(ConversationHandlerUnitTest_NoAssociatedContent, ContentReceipt) {
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  auto delegate = std::make_unique<AssociatedArchiveContent>(
      GURL("https://example.com"), "This is the way - page contents",
      u"The way",
      /*is_video=*/false, "my-uuid");
  conversation_handler_->associated_content_manager()->AddContent(
      delegate.get(), /*notify_updated=*/true,
      /*detach_existing_content=*/true);

  std::string expected_input = "What is the way?";
  uint64_t expected_total_tokens = 1000;
  uint64_t expected_trimmed_tokens = 200;

  EXPECT_CALL(*engine,
              GenerateAssistantResponse(_, LastTurnHasText(expected_input), _,
                                        _, _, _, _, _))
      .Times(1)
      .WillOnce(::testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New(
                      "That may be your way, but it's not mine.")),
              std::nullopt /* model_key */)),
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewContentReceiptEvent(
                  mojom::ContentReceiptEvent::New(expected_total_tokens,
                                                  expected_trimmed_tokens)),
              std::nullopt /* model_key */)),
          base::test::RunOnceCallback<7>(
              base::ok(EngineConsumer::GenerationResultData(
                  mojom::ConversationEntryEvent::NewCompletionEvent(
                      mojom::CompletionEvent::New("")),
                  std::nullopt /* model_key */)))));

  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AtLeast(1));

  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  // OnConversationTokenInfoChanged should be called
  EXPECT_CALL(observer, OnConversationTokenInfoChanged(
                            conversation_handler_->metadata_->uuid,
                            std::optional<std::string_view>{},
                            expected_total_tokens, expected_trimmed_tokens))
      .Times(1);

  conversation_handler_->SubmitHumanConversationEntry(expected_input,
                                                      std::nullopt);

  loop.Run();

  // ContentReceipt events should not be added to the conversation events
  // history
  const auto& conversation_history =
      conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(conversation_history.empty());
  bool has_content_receipt_event =
      std::ranges::any_of(conversation_history, [](const auto& entry) {
        return entry->events.has_value() &&
               std::ranges::any_of(*entry->events, [](const auto& event) {
                 return event->is_content_receipt_event();
               });
      });
  EXPECT_FALSE(has_content_receipt_event)
      << "There is an is_content_receipt_event present.";

  testing::Mock::VerifyAndClearExpectations(engine);

  // Remove content so we don't get a dangling pointer when we try and access
  // ArchiveContent during destruction.
  conversation_handler_->associated_content_manager()->ClearContent();
}

TEST_F(ConversationHandlerUnitTest, StopGenerationAndMaybeGetHumanEntry) {
  std::vector<mojom::ConversationTurnPtr> history = CreateSampleChatHistory(1);
  conversation_handler_->SetChatHistoryForTesting(CloneHistory(history));

  // When the last entry isn't human generated the callback should be nullptr
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(
      base::BindLambdaForTesting(
          [](mojom::ConversationTurnPtr entry) { EXPECT_FALSE(entry); }));

  // Modify the conversation so the last entry is human, pass it to the callback
  history.pop_back();
  conversation_handler_->SetChatHistoryForTesting(CloneHistory(history));
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(
      base::BindLambdaForTesting([](mojom::ConversationTurnPtr entry) {
        EXPECT_EQ(entry->character_type, mojom::CharacterType::HUMAN);
      }));
}

TEST_F(ConversationHandlerUnitTest, RateMessage) {
  // Create a sample chat history with 2 turns (human, assistant)
  std::vector<mojom::ConversationTurnPtr> history = CreateSampleChatHistory(1);
  ASSERT_EQ(history.size(), 2u);

  // Store UUIDs for easy access
  const std::string human_turn_uuid = history[0]->uuid.value();
  const std::string assistant_turn_uuid = history[1]->uuid.value();

  // Initialize the conversation handler with test history
  conversation_handler_->SetChatHistoryForTesting(CloneHistory(history));

  // Test when model_key is null (should use current model)
  {
    // Clear the model_key on the assistant turn
    conversation_handler_->GetConversationHistory().back()->model_key =
        std::nullopt;

    const std::string current_model_key =
        conversation_handler_->GetCurrentModel().key;
    auto model_name = model_service_->GetLeoModelNameByKey(current_model_key);
    ASSERT_TRUE(model_name);
    // Should use the current model from GetCurrentModel()
    EXPECT_CALL(*mock_feedback_api_, SendRating(true, false, _, *model_name, _))
        .WillOnce(
            [&](bool is_liked, bool is_premium,
                const EngineConsumer::ConversationHistoryView& history_span,
                const std::string& model_name,
                api_request_helper::APIRequestHelper::ResultCallback callback) {
              // Verify the history being sent contains the human and assistant
              // turns
              EXPECT_EQ(history_span.size(), 2u);

              // Create a mock response with an ID
              base::DictValue response_dict;
              response_dict.Set("id", "test-rating-current-model");
              base::Value response(std::move(response_dict));

              // Return the response via callback
              std::move(callback).Run(api_request_helper::APIRequestResult(
                  200,                  // response_code
                  std::move(response),  // value_body
                  {},                   // empty headers
                  net::OK,              // error_code
                  GURL()));             // empty final_url
            });

    // Call RateMessage
    base::test::TestFuture<const std::optional<std::string>&> future_rating_id;
    conversation_handler_->RateMessage(true, assistant_turn_uuid, std::nullopt,
                                       future_rating_id.GetCallback());
    testing::Mock::VerifyAndClearExpectations(mock_feedback_api_.get());

    // Verify the rating ID was returned
    EXPECT_EQ(future_rating_id.Take(), "test-rating-current-model");
  }

  // Test with an invalid model_key that returns nullptr
  {
    // Set an invalid model_key on the assistant turn
    conversation_handler_->GetConversationHistory().back()->model_key =
        "non-existent-model";

    // Set expectations for the mock - SendRating should not be called
    EXPECT_CALL(*mock_feedback_api_, SendRating).Times(0);

    // Call RateMessage
    base::test::TestFuture<const std::optional<std::string>&> future_rating_id;
    conversation_handler_->RateMessage(true, assistant_turn_uuid, std::nullopt,
                                       future_rating_id.GetCallback());
    testing::Mock::VerifyAndClearExpectations(mock_feedback_api_.get());

    // Verify no rating ID was returned for an invalid model
    EXPECT_FALSE(future_rating_id.Take().has_value());
  }

  // Test regular case with model_key present in turn
  {
    // Set the model_key for the assistant turn to be a "chat-automatic" model
    conversation_handler_->GetConversationHistory().back()->model_key =
        kChatAutomaticModelKey;
    auto model_name =
        model_service_->GetLeoModelNameByKey(kChatAutomaticModelKey);
    ASSERT_TRUE(model_name);
    EXPECT_CALL(*mock_feedback_api_, SendRating(true, false, _, *model_name, _))
        .WillOnce(
            [&](bool is_liked, bool is_premium,
                const EngineConsumer::ConversationHistoryView& history_span,
                const std::string& model_name,
                api_request_helper::APIRequestHelper::ResultCallback callback) {
              // Verify the history being sent contains the human and assistant
              // turns
              EXPECT_EQ(history_span.size(), 2u);

              // Create a mock response with an ID
              base::DictValue response_dict;
              response_dict.Set("id", "test-rating-123");
              base::Value response(std::move(response_dict));

              // Return the response via callback
              std::move(callback).Run(api_request_helper::APIRequestResult(
                  200,                  // response_code
                  std::move(response),  // value_body
                  {},                   // empty headers
                  net::OK,              // error_code
                  GURL()));             // empty final_url
            });

    // Call RateMessage with a like
    base::test::TestFuture<const std::optional<std::string>&> future_rating_id;
    conversation_handler_->RateMessage(true, assistant_turn_uuid, std::nullopt,
                                       future_rating_id.GetCallback());
    testing::Mock::VerifyAndClearExpectations(mock_feedback_api_.get());

    // Verify the rating ID was returned
    EXPECT_EQ(future_rating_id.Take(), "test-rating-123");
  }

  // Test with an error response
  {
    EXPECT_CALL(*mock_feedback_api_, SendRating)
        .WillOnce(
            [&](bool is_liked, bool is_premium,
                const EngineConsumer::ConversationHistoryView& history_span,
                const std::string& model_name,
                api_request_helper::APIRequestHelper::ResultCallback callback) {
              // Return an error
              std::move(callback).Run(api_request_helper::APIRequestResult(
                  500,              // response_code
                  base::Value(),    // empty value_body
                  {},               // empty headers
                  net::ERR_FAILED,  // error_code
                  GURL()));         // empty final_url
            });

    // Call RateMessage
    base::test::TestFuture<const std::optional<std::string>&> future_rating_id;
    conversation_handler_->RateMessage(true, assistant_turn_uuid, std::nullopt,
                                       future_rating_id.GetCallback());
    testing::Mock::VerifyAndClearExpectations(mock_feedback_api_.get());

    // Verify no rating ID was returned
    EXPECT_FALSE(future_rating_id.Take().has_value());
  }
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_NoNewEntrySubmitHuman) {
  conversation_handler_->associated_content_manager()->ClearContent();
  // Tests what happens when the engine returns a success but there was no new
  // entry. We should avoid re-adding the most recent entry but we instead add
  // an empty entry.

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  // We should only add a new entry for the human entry
  EXPECT_CALL(observer,
              OnConversationEntryAdded(_, TurnHasText("Test question"), _))
      .Times(1);

  // Mock engine to return no new entry
  base::RunLoop run_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(  // Complete the request
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.QuitWhenIdle();
              }));

  // Submit a human entry to trigger the mocked response
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify the conversation history doens't have an extra entry
  const auto& current_history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(current_history.size(), 2u);
  EXPECT_EQ(current_history[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(current_history[1]->character_type,
            mojom::CharacterType::ASSISTANT);
  EXPECT_EQ(current_history[0]->text, "Test question");
  EXPECT_EQ(current_history[1]->text, "");
  ASSERT_TRUE(current_history[1]->events.has_value());
  EXPECT_EQ(current_history[1]->events.value().size(), 0u);

  EXPECT_EQ(conversation_handler_->current_error(),
            mojom::APIError::ConnectionIssue);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_NoNewEntryToolUse) {
  conversation_handler_->associated_content_manager()->ClearContent();
  // Tests what happens when the engine returns a success but there was no new
  // entry after a tool use response. The purpose is to verify we don't enter
  // an infinite loop of submitting tool results.
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  auto tool1 =
      std::make_unique<NiceMock<MockTool>>("weather_tool", "Get weather");
  tool1->set_requires_user_interaction_before_handling(false);
  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  bool tool_response_generation_started = false;

  // We should only add the initial human entry and the first assistant response
  // but no further human or assistant entries.
  // Verify it's never called after the tool response generation has started.
  EXPECT_CALL(observer, OnConversationEntryAdded)
      .Times(2)
      .WillRepeatedly(
          [&]() { EXPECT_FALSE(tool_response_generation_started); });

  base::RunLoop run_loop;
  testing::Sequence seq;

  // First call to engine mocks the use tool request
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Ok, going to check...")),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("weather_tool", "tool_id_1",
                                                 "{\"location\":\"New York\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  EXPECT_CALL(*tool1, UseTool(StrEq("{\"location\":\"New York\"}"), _))
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Weather in New York: 72°F")));
        std::move(callback).Run(std::move(result), {});
      }));

  // Mock engine to return no new entry after the tool is used
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(
          // Complete the request
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                tool_response_generation_started = true;
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.Quit();
              }));

  // Submit a human entry to trigger the mocked response
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify the conversation history has 3 entries and an error state:
  // 1. Human entry
  // 2. Assistant response with tool use event
  // 3. Assistant response with no new entry
  const auto& current_history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(current_history.size(), 3u);
  EXPECT_EQ(current_history[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(current_history[1]->character_type,
            mojom::CharacterType::ASSISTANT);
  EXPECT_EQ(current_history[0]->text, "Test question");
  ASSERT_TRUE(current_history[1]->events.has_value());
  auto& response_events = current_history[1]->events.value();
  ASSERT_EQ(response_events.size(), 2u);
  EXPECT_EQ(response_events[0]->get_completion_event()->completion,
            "Ok, going to check...");
  EXPECT_EQ(response_events[1]->get_tool_use_event()->tool_name,
            "weather_tool");
  EXPECT_EQ(response_events[1]->get_tool_use_event()->arguments_json,
            "{\"location\":\"New York\"}");
  EXPECT_EQ(current_history[2]->character_type,
            mojom::CharacterType::ASSISTANT);
  EXPECT_EQ(current_history[2]->text, "");
  EXPECT_EQ(current_history[2]->events.value().size(), 0u);

  EXPECT_EQ(conversation_handler_->current_error(),
            mojom::APIError::ConnectionIssue);
}

TEST_F(ConversationHandlerUnitTest, GetTools_FiltersUnsupportedTools) {
  conversation_handler_->associated_content_manager()->ClearContent();
  ASSERT_FALSE(conversation_handler_->associated_content_manager()
                   ->HasAssociatedContent());

  auto tool1 =
      std::make_unique<NiceMock<MockTool>>("not_supported_by_model", "");
  auto tool2 = std::make_unique<NiceMock<MockTool>>("supported", "");
  auto tool3 =
      std::make_unique<NiceMock<MockTool>>("not_supports_conversation", "");

  tool1->set_is_supported_by_model(false);
  tool3->set_supports_conversation(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    tools.push_back(tool3->GetWeakPtr());
    return tools;
  });

  auto tools = conversation_handler_->GetToolsForTesting();
  ASSERT_EQ(tools.size(), 1u);
  EXPECT_EQ(tools[0]->Name(), "supported");
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_PartialEventsGetCombined) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Set up test tools that match the tool names used in the test
  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  auto tool2 =
      std::make_unique<NiceMock<MockTool>>("test_tool2", "Test tool 2");
  tool1->set_requires_user_interaction_before_handling(false);
  tool2->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Mock engine to return partial tool use events
  base::RunLoop run_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          // First send a tool use event with a name
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("test_tool", "tool_id_1",
                                                 "{\"param\":", std::nullopt,
                                                 std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          // Then send a partial tool use event with no name
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("", "", "\"value\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          // Then send another tool use event with a name
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool2", "id2", "{\"other\":true}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          // Complete the request
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.Quit();
              })));

  // Submit a human entry to trigger the mocked response
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify the conversation history
  const std::vector<mojom::ConversationTurnPtr>& history =
      conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);

  auto& assistant_entry = history.back();
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  ASSERT_EQ(events.size(), 2u);  // combined event + separate event

  // First event should have combined arguments
  ASSERT_TRUE(events[0]->is_tool_use_event());
  EXPECT_EQ(events[0]->get_tool_use_event()->tool_name, "test_tool");
  EXPECT_EQ(events[0]->get_tool_use_event()->arguments_json,
            "{\"param\":\"value\"}");

  // Second event should be separate
  ASSERT_TRUE(events[1]->is_tool_use_event());
  EXPECT_EQ(events[1]->get_tool_use_event()->tool_name, "test_tool2");
  EXPECT_EQ(events[1]->get_tool_use_event()->arguments_json,
            "{\"other\":true}");
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_CorrectToolCalled) {
  conversation_handler_->associated_content_manager()->ClearContent();
  // Setup multiple tools with only 1 being called
  auto tool1 =
      std::make_unique<NiceMock<MockTool>>("weather_tool", "Get weather");
  auto tool2 = std::make_unique<NiceMock<MockTool>>("calculator", "Do math");

  tool1->set_requires_user_interaction_before_handling(false);
  tool2->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());
  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  base::RunLoop run_loop;
  testing::Sequence seq;
  bool second_generation_started = false;

  // First call to engine mocks the use tool requests
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Ok, going to check...")),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("weather_tool", "tool_id_1",
                                                 "{\"location\":\"New York\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // We will still be "in progress" whilst any automatic tools are being called
  EXPECT_CALL(untrusted_client, OnEntriesUIStateChanged(
                                    ConversationEntriesStateIsGenerating(true)))
      .Times(testing::AtLeast(1));

  // Client and observer should be given the tool use event output when it's
  // available.
  auto expected_tool_use_event = mojom::ToolUseEvent::New(
      "weather_tool", "tool_id_1", "{\"location\":\"New York\"}",
      CreateContentBlocksForText("Weather in New York: 72°F"),
      std::vector<mojom::ToolArtifactPtr>(), nullptr, false);

  EXPECT_CALL(untrusted_client, OnToolUseEventOutput)
      .WillOnce(testing::WithArg<1>([&](mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_MOJOM_EQ(*tool_use_event, *expected_tool_use_event);
      }));

  EXPECT_CALL(observer, OnToolUseEventOutput(_, _, 1, _))
      .WillOnce(testing::WithArg<3>([&](mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_MOJOM_EQ(*tool_use_event, *expected_tool_use_event);
      }));

  // Only the weather_tool UseTool should be called
  EXPECT_CALL(*tool1, UseTool(StrEq("{\"location\":\"New York\"}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Weather in New York: 72°F")));
        std::move(callback).Run(std::move(result), {});
      }));

  // Second call to engine receives the tool output and provides the next
  // assistant response iteration.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          [&]() { second_generation_started = true; },
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New(
                            "Based on the weather data, it's 72F")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                // Wait for async mojom events to be completed
                run_loop.QuitWhenIdle();
              })));

  // We should see the final "generation in progress" change to false
  EXPECT_CALL(
      untrusted_client,
      OnEntriesUIStateChanged(ConversationEntriesStateIsGenerating(false)))
      .WillRepeatedly([&]() {
        // This should only be called after the second generation has started
        EXPECT_TRUE(second_generation_started);
      });

  EXPECT_CALL(*tool2, UseTool).Times(0);

  // Submit a human entry to trigger the tool use
  conversation_handler_->SubmitHumanConversationEntry(
      "What's the weather in New York?", std::nullopt);

  run_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  // human entry + assistant entry with tool + assistant entry with response
  ASSERT_EQ(history.size(), 3u);
  auto& assistant_entry = history[1];
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  ASSERT_EQ(events.size(), 2u);
  ASSERT_TRUE(events[1]->is_tool_use_event());
  auto& tool_event = events[1]->get_tool_use_event();
  ASSERT_TRUE(tool_event->output.has_value());
  ASSERT_EQ(tool_event->output->size(), 1u);
  EXPECT_MOJOM_EQ(
      tool_event->output->at(0),
      mojom::ContentBlock::NewTextContentBlock(
          mojom::TextContentBlock::New("Weather in New York: 72°F")));
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_ArtifactStoredInHistory) {
  // Verify that artifacts returned by a tool are stored in the tool event
  // in the conversation history.
  static constexpr char kOutputText[] = "Tool output text";
  static constexpr char kArtifactId[] = "test-artifact-id";
  static constexpr char kArtifactType[] = "code";
  static constexpr char kArtifactContentJson[] = "{\"lang\":\"js\"}";

  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 =
      std::make_unique<NiceMock<MockTool>>("artifact_tool", "Artifact tool");
  tool1->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  base::RunLoop run_loop;
  testing::Sequence seq;

  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("artifact_tool", "tool_id_1",
                                                 "{}", std::nullopt,
                                                 std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  EXPECT_CALL(*tool1, UseTool(StrEq("{}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> content;
        content.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New(kOutputText)));
        std::vector<mojom::ToolArtifactPtr> artifacts;
        artifacts.push_back(mojom::ToolArtifact::New(kArtifactId, kArtifactType,
                                                     kArtifactContentJson));
        std::move(callback).Run(std::move(content), std::move(artifacts));
      }));

  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Done")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Use the artifact tool",
                                                      std::nullopt);
  run_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 3u);

  auto& assistant_entry = history[1];
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  ASSERT_EQ(events.size(), 1u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  auto& tool_event = events[0]->get_tool_use_event();

  // Output content blocks should be set
  ASSERT_TRUE(tool_event->output.has_value());
  ASSERT_EQ(tool_event->output->size(), 1u);
  EXPECT_MOJOM_EQ(tool_event->output->at(0),
                  mojom::ContentBlock::NewTextContentBlock(
                      mojom::TextContentBlock::New(kOutputText)));

  // Artifacts should be stored in the tool event
  ASSERT_TRUE(tool_event->artifacts.has_value());
  ASSERT_EQ(tool_event->artifacts->size(), 1u);
  EXPECT_EQ(tool_event->artifacts->at(0)->id, kArtifactId);
  EXPECT_EQ(tool_event->artifacts->at(0)->type, kArtifactType);
  EXPECT_EQ(tool_event->artifacts->at(0)->content_json, kArtifactContentJson);
}

// Content a tool adds (e.g. a workspace) is associated with the assistant entry
// whose tool use added it, so it's persisted with that answer rather than with
// the user's next message, and is removed when that answer is regenerated,
// letting the regenerated answer add it again.
TEST_F(ConversationHandlerUnitTest,
       ToolUseEvents_ContentAddedByToolIsAssociatedWithAssistantEntry) {
  AssociatedContentManager* manager =
      conversation_handler_->associated_content_manager();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  // Sent with the human entry, so content is next persisted only once it has
  // changed. Non-empty, so no screenshots are taken in place of its text.
  associated_content_->SetTextContent("page content");

  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  auto tool1 =
      std::make_unique<NiceMock<MockTool>>("content_tool", "Adds content");
  tool1->set_requires_user_interaction_before_handling(false);
  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  auto respond_with_tool_use =
      [](EngineConsumer::GenerationDataCallback callback) {
        callback.Run(EngineConsumer::GenerationResultData(
            mojom::ConversationEntryEvent::NewToolUseEvent(
                mojom::ToolUseEvent::New("content_tool", "tool_id_1", "{}",
                                         std::nullopt, std::nullopt, nullptr,
                                         false)),
            std::nullopt));
      };
  auto complete = [](EngineConsumer::GenerationCompletedCallback callback) {
    std::move(callback).Run(base::ok(EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("")),
        std::nullopt)));
  };
  auto respond_with_text = [](EngineConsumer::GenerationDataCallback callback) {
    callback.Run(EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("Done")),
        std::nullopt));
  };

  std::string content_uuid;
  base::RunLoop run_loop;
  testing::Sequence seq;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(testing::WithArg<6>(respond_with_tool_use),
                               testing::WithArg<7>(complete)));
  EXPECT_CALL(*tool1, UseTool(StrEq("{}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        auto content = std::make_unique<NiceMock<MockAssociatedContent>>();
        content->SetTextContent("tool content");
        content_uuid = content->uuid();
        manager->AddOwnedContent(std::move(content));
        conversation_handler_->AssociateContentWithToolUseEntry(content_uuid);
        std::move(callback).Run(CreateContentBlocksForText("Added"), {});
      }));
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(respond_with_text),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                complete(std::move(callback));
                run_loop.QuitWhenIdle();
              })));

  // The number of contents each entry is persisted with, by entry uuid.
  std::map<std::string, size_t> persisted_content_counts;
  EXPECT_CALL(observer,
              OnConversationEntryAdded(conversation_handler_.get(), _, _))
      .WillRepeatedly([&](ConversationHandler*,
                          mojom::ConversationTurnPtr& entry,
                          std::optional<PageContents> contents) {
        persisted_content_counts[entry->uuid.value()] =
            contents ? contents->size() : 0;
      });

  conversation_handler_->SubmitHumanConversationEntry("Add content",
                                                      std::nullopt);
  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&observer);
  testing::Mock::VerifyAndClearExpectations(engine);

  // Human entry, the assistant entry with the tool use, then its answer.
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 3u);
  EXPECT_EQ(history[1]->character_type, mojom::CharacterType::ASSISTANT);
  const std::string tool_use_entry_uuid = history[1]->uuid.value();

  auto associated_content = manager->GetAssociatedContent();
  ASSERT_EQ(associated_content.size(), 2u);
  EXPECT_EQ(associated_content[0]->conversation_turn_uuid, history[0]->uuid);
  EXPECT_EQ(associated_content[1]->uuid, content_uuid);
  EXPECT_EQ(associated_content[1]->conversation_turn_uuid, tool_use_entry_uuid);

  // The tool use entry was persisted (with the page content) before the tool
  // ran, so the tool's content is persisted with the answer that follows it.
  EXPECT_EQ(persisted_content_counts[tool_use_entry_uuid], 1u);
  EXPECT_EQ(persisted_content_counts[history[2]->uuid.value()], 2u);

  // Regenerating the answer removes the tool's content along with the entry,
  // keeping the content sent with the human entry, which is resubmitted.
  base::RunLoop regenerate_run_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(respond_with_text),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                complete(std::move(callback));
                regenerate_run_loop.QuitWhenIdle();
              })));
  conversation_handler_->RegenerateAnswer(tool_use_entry_uuid, "",
                                          std::nullopt);
  regenerate_run_loop.Run();

  associated_content = manager->GetAssociatedContent();
  ASSERT_EQ(associated_content.size(), 1u);
  EXPECT_EQ(associated_content[0]->uuid, associated_content_->uuid());
}

// Content added outside of a tool use isn't associated with an assistant entry,
// so it stays staged for the user's next message.
TEST_F(ConversationHandlerUnitTest,
       AssociateContentWithToolUseEntry_NoToolUseInProgress) {
  AssociatedContentManager* manager =
      conversation_handler_->associated_content_manager();
  manager->ClearContent();
  SetupHistory({{"question", false}, {"answer", false}});

  auto content = std::make_unique<NiceMock<MockAssociatedContent>>();
  const std::string content_uuid = content->uuid();
  manager->AddOwnedContent(std::move(content));
  conversation_handler_->AssociateContentWithToolUseEntry(content_uuid);

  auto associated_content = manager->GetAssociatedContent();
  ASSERT_EQ(associated_content.size(), 1u);
  EXPECT_FALSE(associated_content[0]->conversation_turn_uuid.has_value());
}

// Content associated with a human entry is kept when an answer is regenerated,
// as the human entry is resubmitted.
TEST_F(ConversationHandlerUnitTest,
       RegenerateAnswer_KeepsContentAssociatedWithHumanEntry) {
  AssociatedContentManager* manager =
      conversation_handler_->associated_content_manager();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  associated_content_->SetTextContent("content");

  // Associates the fixture's content with the human entry.
  auto history = SetupHistory({{"question", false}, {"answer", false}});
  auto associated_content = manager->GetAssociatedContent();
  ASSERT_EQ(associated_content.size(), 1u);
  ASSERT_EQ(associated_content[0]->conversation_turn_uuid, history[0]->uuid);

  base::RunLoop run_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          base::test::RunOnceCallback<6>(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("regenerated answer")),
              std::nullopt)),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.QuitWhenIdle();
              })));
  conversation_handler_->RegenerateAnswer(history[1]->uuid.value(), "",
                                          std::nullopt);
  run_loop.Run();

  associated_content = manager->GetAssociatedContent();
  ASSERT_EQ(associated_content.size(), 1u);
  EXPECT_EQ(associated_content[0]->conversation_turn_uuid, history[0]->uuid);
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_HandleErrorResponse) {
  conversation_handler_->associated_content_manager()->ClearContent();
  // Setup multiple tools with only 1 being called
  auto tool1 =
      std::make_unique<NiceMock<MockTool>>("weather_tool", "Get weather");
  auto tool2 = std::make_unique<NiceMock<MockTool>>("calculator", "Do math");

  tool1->set_requires_user_interaction_before_handling(false);
  tool2->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());
  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  base::RunLoop run_loop;
  testing::Sequence seq;
  bool second_generation_started = false;

  // First call to engine mocks the use tool requests
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Ok, going to check...")),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("weather_tool", "tool_id_1",
                                                 "{\"location\":\"New York\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // We will still be "in progress" whilst any automatic tools are being called
  EXPECT_CALL(untrusted_client, OnEntriesUIStateChanged(
                                    ConversationEntriesStateIsGenerating(true)))
      .Times(testing::AtLeast(1));

  // Client and observer should be given the tool use event output when it's
  // available.
  auto expected_tool_use_event = mojom::ToolUseEvent::New(
      "weather_tool", "tool_id_1", "{\"location\":\"New York\"}",
      CreateContentBlocksForText("Weather in New York: 72°F"),
      std::vector<mojom::ToolArtifactPtr>(), nullptr, false);

  EXPECT_CALL(untrusted_client, OnToolUseEventOutput)
      .WillOnce(testing::WithArg<1>([&](mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_MOJOM_EQ(*tool_use_event, *expected_tool_use_event);
      }));

  EXPECT_CALL(observer, OnToolUseEventOutput(_, _, 1, _))
      .WillOnce(testing::WithArg<3>([&](mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_MOJOM_EQ(*tool_use_event, *expected_tool_use_event);
      }));

  // Only the weather_tool UseTool should be called
  EXPECT_CALL(*tool1, UseTool(StrEq("{\"location\":\"New York\"}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Weather in New York: 72°F")));
        std::move(callback).Run(std::move(result), {});
      }));

  // Second call to engine (sending the tool output)returns an error
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          [&]() { second_generation_started = true; },

          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::unexpected(mojom::APIError::InternalError));
                run_loop.QuitWhenIdle();
              })));

  // We should see the final "generation in progress" change to false
  EXPECT_CALL(
      untrusted_client,
      OnEntriesUIStateChanged(ConversationEntriesStateIsGenerating(false)))
      .WillRepeatedly([&]() {
        // This should only be called after the second generation has started
        EXPECT_TRUE(second_generation_started);
      });

  // Submit a human entry to trigger the tool use
  conversation_handler_->SubmitHumanConversationEntry(
      "What's the weather in New York?", std::nullopt);

  run_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  // human entry + assistant entry with tool
  // This test is mainly verifying that we don't enter the tool loop again after
  // an error response. That is worth testing because the conversation's last
  // message still has tool output that is pending, but we shouldn't attempt
  // to send it again in an infinite loop. This is verified with the
  // EXPECT_CALL.WILLONCE above.
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(conversation_handler_->current_error(),
            mojom::APIError::InternalError);
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_MultipleToolsCalled) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Setup multiple tools with both being called
  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  auto tool2 =
      std::make_unique<NiceMock<MockTool>>("test_tool2", "Test tool 2");

  tool1->set_requires_user_interaction_before_handling(false);
  tool2->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Expect two calls to GenerateAssistantResponse:
  // 1. First call returns tool use event
  // 2. Second call (after tool completes) returns final response

  base::RunLoop run_loop;

  testing::Sequence seq;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool", "tool_id_1", "{\"location\":\"NYC\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool2", "tool_id_2", "{\"input1\":\"val1\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // Setup tool use results
  EXPECT_CALL(*tool1, UseTool(StrEq("{\"location\":\"NYC\"}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Result from tool1")));
        std::move(callback).Run(std::move(result), {});
      }));

  EXPECT_CALL(*tool2, UseTool(StrEq("{\"input1\":\"val1\"}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Result from tool2")));
        std::move(callback).Run(std::move(result), {});
      }));

  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New(
                            "Based on the weather data, it's 72F")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.Quit();
              })));

  // Submit human entry to start the flow
  conversation_handler_->SubmitHumanConversationEntry("What's the weather?",
                                                      std::nullopt);

  run_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  // human entry + assistant entry with tool + assistant entry with response
  ASSERT_EQ(history.size(), 3u);

  // Check the final response
  EXPECT_EQ(history.back()->text, "Based on the weather data, it's 72F");

  // Check that all tool use events have the correct input and output
  auto& assistant_entry = history[1];
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  ASSERT_EQ(events.size(), 2u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  auto& tool_event = events[0]->get_tool_use_event();
  ASSERT_TRUE(events[1]->is_tool_use_event());
  auto& tool_event2 = events[1]->get_tool_use_event();
  ASSERT_TRUE(tool_event->output.has_value());
  EXPECT_EQ(tool_event->tool_name, "test_tool");
  EXPECT_EQ(tool_event->id, "tool_id_1");
  EXPECT_EQ(tool_event->arguments_json, "{\"location\":\"NYC\"}");
  ASSERT_EQ(tool_event->output->size(), 1u);
  EXPECT_MOJOM_EQ(tool_event->output->at(0),
                  mojom::ContentBlock::NewTextContentBlock(
                      mojom::TextContentBlock::New("Result from tool1")));
  ASSERT_TRUE(tool_event2->output.has_value());
  EXPECT_EQ(tool_event2->tool_name, "test_tool2");
  EXPECT_EQ(tool_event2->id, "tool_id_2");
  EXPECT_EQ(tool_event2->arguments_json, "{\"input1\":\"val1\"}");
  ASSERT_EQ(tool_event2->output->size(), 1u);
  EXPECT_MOJOM_EQ(tool_event2->output->at(0),
                  mojom::ContentBlock::NewTextContentBlock(
                      mojom::TextContentBlock::New("Result from tool2")));
}

// Neither observers nor the UI see the conversation idle between the response
// and its first tool, between tools, or before the post-tool generation.
TEST_F(ConversationHandlerUnitTest, ToolUseEvents_NotIdleBetweenToolLoopSteps) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  auto tool2 =
      std::make_unique<NiceMock<MockTool>>("test_tool2", "Test tool 2");
  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });
  auto respond = [](Tool::UseToolCallback callback) {
    std::vector<mojom::ContentBlockPtr> result;
    result.push_back(mojom::ContentBlock::NewTextContentBlock(
        mojom::TextContentBlock::New("Result")));
    std::move(callback).Run(std::move(result), {});
  };
  EXPECT_CALL(*tool1, UseTool).WillOnce(testing::WithArg<1>(respond));
  EXPECT_CALL(*tool2, UseTool).WillOnce(testing::WithArg<1>(respond));

  auto complete = [](EngineConsumer::GenerationCompletedCallback callback) {
    std::move(callback).Run(base::ok(EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("")),
        std::nullopt)));
  };
  base::RunLoop run_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // Each tool's name doubles as its tool use ID.
                for (const char* name : {"test_tool", "test_tool2"}) {
                  callback.Run(EngineConsumer::GenerationResultData(
                      mojom::ConversationEntryEvent::NewToolUseEvent(
                          mojom::ToolUseEvent::New(name, name, "{}",
                                                   std::nullopt, std::nullopt,
                                                   nullptr, false)),
                      std::nullopt));
                }
              }),
          testing::WithArg<7>(complete)))
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Done")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                complete(std::move(callback));
                run_loop.Quit();
              })));

  // Whether each notification showed the conversation generating or running a
  // tool, with repeats collapsed.
  std::vector<bool> observer_busy;
  std::vector<bool> ui_busy;
  auto record = [](std::vector<bool>& busy, bool is_busy) {
    if (busy.empty() || busy.back() != is_busy) {
      busy.push_back(is_busy);
    }
  };
  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  ON_CALL(observer, OnRequestInProgressChanged)
      .WillByDefault([&](ConversationHandler* handler, bool in_progress) {
        record(observer_busy, in_progress || handler->IsToolUseInProgress());
      });
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());
  ON_CALL(untrusted_client, OnEntriesUIStateChanged)
      .WillByDefault([&](mojom::ConversationEntriesStatePtr state) {
        record(ui_busy, state->is_generating || state->is_tool_executing);
      });
  // The trusted page has no tool flag, so it counts an active task as busy.
  std::vector<bool> page_busy;
  bool page_request_in_progress = false;
  mojom::TaskState page_task_state = mojom::TaskState::kNone;
  auto record_page = [&] {
    record(page_busy, page_request_in_progress ||
                          (page_task_state != mojom::TaskState::kNone &&
                           page_task_state != mojom::TaskState::kStopped));
  };
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  ON_CALL(client, OnAPIRequestInProgress).WillByDefault([&](bool in_progress) {
    page_request_in_progress = in_progress;
    record_page();
  });
  ON_CALL(client, OnTaskStateChanged)
      .WillByDefault([&](mojom::TaskState task_state) {
        page_task_state = task_state;
        record_page();
      });

  conversation_handler_->SubmitHumanConversationEntry("Use both tools",
                                                      std::nullopt);
  run_loop.Run();
  // The UIs get their updates over mojo, so deliver what was already sent.
  untrusted_client.FlushForTesting();
  client.FlushForTesting();

  EXPECT_EQ(conversation_handler_->GetConversationHistory().size(), 3u);
  EXPECT_THAT(observer_busy, testing::ElementsAre(true, false));
  EXPECT_THAT(ui_busy, testing::ElementsAre(true, false));
  EXPECT_THAT(page_busy, testing::ElementsAre(true, false));
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_DuplicateToolIds) {
  // Regression test for https://github.com/brave/brave-browser/issues/55438:
  // an assistant response that contained two tool_use events
  // sharing the same `id` could cause infinite synchronous recursion through
  // MaybeRespondToNextToolUseRequest -> RespondToToolUseRequest. The lookup
  // helper FindLatestToolUseEvent returned the first event matching
  // the id, so both completions resolved to the same event, the second
  // event's output was never assigned, and the next iteration kept
  // re-dispatching the same pending tool.
  //
  // The fix drops duplicate-id tool_use events at insertion time.
  conversation_handler_->associated_content_manager()->ClearContent();
  auto* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool = std::make_unique<NiceMock<MockTool>>("shared_tool", "Shared");
  tool->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool->GetWeakPtr());
    return tools;
  });

  int use_tool_call_count = 0;
  ON_CALL(*tool, UseTool(_, _))
      .WillByDefault(
          [&](const std::string& input_json, Tool::UseToolCallback callback) {
            ++use_tool_call_count;
            std::vector<mojom::ContentBlockPtr> result;
            result.push_back(mojom::ContentBlock::NewTextContentBlock(
                mojom::TextContentBlock::New("Result for " + input_json)));
            std::move(callback).Run(std::move(result), {});
          });

  testing::Sequence seq;
  // First engine response: emit two tool_use events that share the same id.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("shared_tool", "duplicate_id",
                                                 "{\"call\":\"first\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("shared_tool", "duplicate_id",
                                                 "{\"call\":\"second\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // After the surviving tool completes, post-tool generation runs.
  base::RunLoop run_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Final response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("call the tool",
                                                      std::nullopt);
  run_loop.Run();

  // Tool should be invoked exactly once: for the surviving (first) event.
  // Higher counts indicate that duplicate ids re-dispatched the same pending
  // event.
  EXPECT_EQ(use_tool_call_count, 1);

  const auto& history = conversation_handler_->GetConversationHistory();
  // human + assistant with the surviving tool_use + assistant with final
  // response.
  ASSERT_EQ(history.size(), 3u);
  auto& assistant_entry = history[1];
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  // The duplicate-id event is dropped at insertion time.
  ASSERT_EQ(events.size(), 1u);

  ASSERT_TRUE(events[0]->is_tool_use_event());
  auto& tool_use = events[0]->get_tool_use_event();
  EXPECT_EQ(tool_use->id, "duplicate_id");
  EXPECT_EQ(tool_use->arguments_json, "{\"call\":\"first\"}");
  ASSERT_TRUE(tool_use->output.has_value());
  ASSERT_EQ(tool_use->output->size(), 1u);
  EXPECT_EQ(tool_use->output->at(0)->get_text_content_block()->text,
            "Result for {\"call\":\"first\"}");

  EXPECT_EQ(history.back()->text, "Final response");
}

TEST_F(ConversationHandlerUnitTest,
       ToolUseEvents_RequiresUserInteractionBeforeHandling) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Setup a tool that requires user interaction before handling
  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  tool1->set_requires_user_interaction_before_handling(true);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Expect first GenerateAssistantResponse to return tool use event
  base::RunLoop first_generation_loop;
  testing::Sequence seq;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool", "tool_id_1", "{\"param\":\"value\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                first_generation_loop.Quit();
              })));

  // When the user instead decides to send a new human entry, before the tool
  // use request is handled, the tool use request should be discarded.
  base::RunLoop second_generation_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Here's a new response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                second_generation_loop.Quit();
              })));

  // Submit first human entry to get tool use event
  conversation_handler_->SubmitHumanConversationEntry("First question",
                                                      std::nullopt);
  first_generation_loop.Run();

  // Tool should not be called since there is no explicit call via user
  // interaction.
  EXPECT_CALL(*tool1, UseTool).Times(0);

  // The loop is in flight even though this tool is waiting on the user, so
  // that UI which mustn't change mid-loop can tell.
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kRunning);

  // Verify the tool use event exists and has no output
  const auto& history_before = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history_before.size(), 2u);  // human + assistant with tool
  auto& assistant_before = history_before.back();
  ASSERT_TRUE(assistant_before->events.has_value());
  auto& events_before = assistant_before->events.value();
  ASSERT_EQ(events_before.size(), 1u);
  ASSERT_TRUE(events_before[0]->is_tool_use_event());
  EXPECT_FALSE(events_before[0]->get_tool_use_event()->output.has_value());

  // Submit a new human entry which should cancel the pending tool use event
  conversation_handler_->SubmitHumanConversationEntry("New question",
                                                      std::nullopt);
  second_generation_loop.Run();

  // Verify the pending tool use event was removed
  const auto& history_after = conversation_handler_->GetConversationHistory();
  // original human + assistant (with tools removed) + new human + new assistant
  ASSERT_EQ(history_after.size(), 4u);

  // Check that the first assistant entry no longer has the pending tool use
  // event
  auto& assistant_after = history_after[1];
  ASSERT_TRUE(assistant_after->events.has_value());
  auto& events_after = assistant_after->events.value();
  EXPECT_TRUE(events_after.empty());  // Tool use event should be removed
}

TEST_F(ConversationHandlerUnitTest,
       ToolUseEvents_UserProvidedOutputContinuesLoop) {
  // A tool which asks the user to provide its output (e.g. a preference choice)
  // isn't executed - the user's answer becomes the tool's result and the loop
  // continues with it.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  tool1->set_requires_user_interaction_before_handling(true);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop first_generation_loop;
  testing::Sequence seq;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool", "tool_id_1", "{\"param\":\"value\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                first_generation_loop.Quit();
              })));

  // The user's answer is sent to the engine as the tool's result.
  base::RunLoop second_generation_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Answer to the choice")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                second_generation_loop.Quit();
              })));

  // The user provides the output, the tool is never executed.
  EXPECT_CALL(*tool1, UseTool).Times(0);

  conversation_handler_->SubmitHumanConversationEntry("First question",
                                                      std::nullopt);
  first_generation_loop.Run();

  // The loop is waiting on the user, not on a request.
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kRunning);
  EXPECT_FALSE(conversation_handler_->IsRequestInProgress());

  // User chooses, which provides the tool's output.
  std::vector<mojom::ContentBlockPtr> output;
  output.push_back(mojom::ContentBlock::NewTextContentBlock(
      mojom::TextContentBlock::New("first choice")));
  conversation_handler_->RespondToToolUseRequest(
      conversation_handler_->GetConversationHistory().back()->uuid.value(),
      "tool_id_1", std::move(output), {});
  second_generation_loop.Run();

  // The answer completed the loop, so the task is over.
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kNone);
  EXPECT_FALSE(conversation_handler_->IsRequestInProgress());

  const auto& history = conversation_handler_->GetConversationHistory();
  // human + assistant with the tool use + assistant with the answer.
  ASSERT_EQ(history.size(), 3u);
  auto& events = history[1]->events.value();
  ASSERT_EQ(events.size(), 1u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  auto& tool_use = events[0]->get_tool_use_event();
  ASSERT_TRUE(tool_use->output.has_value());
  ASSERT_EQ(tool_use->output->size(), 1u);
  EXPECT_EQ(tool_use->output->at(0)->get_text_content_block()->text,
            "first choice");
  EXPECT_EQ(history.back()->text, "Answer to the choice");
}

TEST_F(ConversationHandlerUnitTest,
       ToolUseEvents_FollowUpChoicesBecomeSuggestions) {
  // Follow-up choices end the assistant's turn, so they should be moved to the
  // conversation's suggestions instead of leaving a tool use request pending.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // The tool loop is complete, so tool providers should be told so.
  EXPECT_CALL(*mock_tool_provider_, OnGenerationCompleteWithNoToolsToHandle)
      .Times(1);

  // A single generation - there is no tool result to send back.
  base::RunLoop generation_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(1)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Here's the answer")),
                    std::nullopt));
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            mojom::kUserChoiceToolName, "tool_id_1",
                            R"({"choice_type":"follow_up",)"
                            R"("choices":["Ask A","Ask B"]})",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                generation_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("First question",
                                                      std::nullopt);
  generation_loop.Run();

  // The tool use request is taken out of the response, leaving the answer.
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  auto& events = history.back()->events.value();
  ASSERT_EQ(events.size(), 1u);
  EXPECT_TRUE(events[0]->is_completion_event());
  EXPECT_EQ(history.back()->text, "Here's the answer");

  // The choices are offered as suggestions instead.
  const auto& suggestions =
      conversation_handler_->GetSuggestedQuestionsForTest();
  ASSERT_EQ(suggestions.size(), 2u);
  EXPECT_EQ(suggestions[0].title, "Ask A");
  EXPECT_EQ(suggestions[1].title, "Ask B");

  // Nothing is waiting on the user, so there is no task and no request.
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kNone);
  EXPECT_FALSE(conversation_handler_->IsRequestInProgress());
}

TEST_F(ConversationHandlerUnitTest,
       ToolUseEvents_PreferenceChoicesAreNotSuggestions) {
  // A preference choice is an answer the assistant needs before it can
  // continue, so it stays in the response for the user to answer.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>(mojom::kUserChoiceToolName,
                                                    "User choice");
  tool1->set_requires_user_interaction_before_handling(true);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop generation_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(1)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            mojom::kUserChoiceToolName, "tool_id_1",
                            R"({"choice_type":"preference",)"
                            R"("choices":["1pm","2:30pm"]})",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                generation_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Book me a table",
                                                      std::nullopt);
  generation_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  auto& events = history.back()->events.value();
  ASSERT_EQ(events.size(), 1u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  EXPECT_FALSE(events[0]->get_tool_use_event()->output.has_value());
  EXPECT_TRUE(conversation_handler_->GetSuggestedQuestionsForTest().empty());
}

TEST_F(ConversationHandlerUnitTest,
       ToolUseEvents_FollowUpChoicesWithNothingUsable) {
  // The assistant said it was offering follow-ups but provided nothing
  // displayable. The request must still be taken out of the response, otherwise
  // the loop would wait for an answer the UI can't ask for.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  EXPECT_CALL(*mock_tool_provider_, OnGenerationCompleteWithNoToolsToHandle)
      .Times(1);

  base::RunLoop generation_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(1)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Here's the answer")),
                    std::nullopt));
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            mojom::kUserChoiceToolName, "tool_id_1",
                            R"({"choice_type":"follow_up","choices":[]})",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                generation_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("First question",
                                                      std::nullopt);
  generation_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  auto& events = history.back()->events.value();
  ASSERT_EQ(events.size(), 1u);
  EXPECT_TRUE(events[0]->is_completion_event());

  EXPECT_TRUE(conversation_handler_->GetSuggestedQuestionsForTest().empty());
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kNone);
  EXPECT_FALSE(conversation_handler_->IsRequestInProgress());
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_MultipleToolIterations) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Setup multiple tools
  auto tool1 = std::make_unique<NiceMock<MockTool>>("tool1", "First tool");
  auto tool2 = std::make_unique<NiceMock<MockTool>>("tool2", "Second tool");

  tool1->set_requires_user_interaction_before_handling(false);
  tool2->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Expect three calls to GenerateAssistantResponse:
  // 1. First call returns first tool use event
  // 2. Second call returns second tool use event response
  // 3. Third call returns final response
  base::RunLoop run_loop;

  testing::Sequence seq;

  // Expect our tool provider will be informed of the new generation loop
  // starting when the initial message is submitted.
  EXPECT_CALL(*mock_tool_provider_, UpdateToolsForNewGenerationLoop)
      .Times(1)
      .InSequence(seq)
      .WillOnce([](base::OnceClosure cb) { std::move(cb).Run(); });

  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "tool1", "tool_id_1", "{\"param1\":\"value1\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  EXPECT_CALL(*tool1, UseTool(StrEq("{\"param1\":\"value1\"}"), _))
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Result from tool1")));
        std::move(callback).Run(std::move(result), {});
      }));

  EXPECT_CALL(*tool2, UseTool(StrEq("{\"param2\":\"value2\"}"), _))
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Result from tool2")));
        std::move(callback).Run(std::move(result), {});
      }));

  // Second assistant response should ask for the second tool to be run
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "tool2", "tool_id_2", "{\"param2\":\"value2\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // Third assistant response should return the final response
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New(
                            "Final response after tools")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.Quit();
              })));

  // `OnGenerationCompleteWithNoToolsToHandle` should only be called once and
  // only at the end of the tool loop.
  EXPECT_CALL(*mock_tool_provider_, OnGenerationCompleteWithNoToolsToHandle)
      .Times(1)
      .InSequence(seq);

  // Submit human entry to start the flow
  conversation_handler_->SubmitHumanConversationEntry("Use multiple tools",
                                                      std::nullopt);

  // Wait for the final response to complete
  run_loop.Run();

  // Verify both tools have output and we have a final response
  const auto& history = conversation_handler_->GetConversationHistory();
  // human + assistant with tool1 + assistant with tool2 + assistant with final
  // response
  ASSERT_EQ(history.size(), 4u);

  auto& assistant_with_tool1 = history[1];
  ASSERT_TRUE(assistant_with_tool1->events.has_value());
  auto& events = assistant_with_tool1->events.value();
  ASSERT_EQ(events.size(), 1u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  ASSERT_TRUE(events[0]->get_tool_use_event()->output.has_value());
  EXPECT_EQ(events[0]->get_tool_use_event()->tool_name, "tool1");
  EXPECT_EQ(events[0]->get_tool_use_event()->id, "tool_id_1");
  EXPECT_EQ(events[0]->get_tool_use_event()->arguments_json,
            "{\"param1\":\"value1\"}");
  EXPECT_EQ(events[0]->get_tool_use_event()->output->size(), 1u);
  EXPECT_MOJOM_EQ(events[0]->get_tool_use_event()->output->at(0),
                  mojom::ContentBlock::NewTextContentBlock(
                      mojom::TextContentBlock::New("Result from tool1")));

  auto& assistant_with_tool2 = history[2];
  ASSERT_TRUE(assistant_with_tool2->events.has_value());
  auto& events2 = assistant_with_tool2->events.value();
  ASSERT_EQ(events2.size(), 1u);
  ASSERT_TRUE(events2[0]->is_tool_use_event());
  ASSERT_TRUE(events2[0]->get_tool_use_event()->output.has_value());
  EXPECT_EQ(events2[0]->get_tool_use_event()->tool_name, "tool2");
  EXPECT_EQ(events2[0]->get_tool_use_event()->id, "tool_id_2");
  EXPECT_EQ(events2[0]->get_tool_use_event()->arguments_json,
            "{\"param2\":\"value2\"}");
  EXPECT_EQ(events2[0]->get_tool_use_event()->output->size(), 1u);
  EXPECT_MOJOM_EQ(events2[0]->get_tool_use_event()->output->at(0),
                  mojom::ContentBlock::NewTextContentBlock(
                      mojom::TextContentBlock::New("Result from tool2")));

  // Final response should be present
  EXPECT_EQ(history.back()->text, "Final response after tools");
}

// Verifies that generation is deferred until UpdateToolsForNewGenerationLoop
// invokes its callback. This tests the async contract added so that providers
// can do async work (e.g. fetching available tools) before generation starts.
TEST_F(ConversationHandlerUnitTest,
       UpdateToolsForNewGenerationLoop_DeferredGeneration) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Simulate async provider work by posting the callback as a task, so it is
  // not invoked synchronously.
  EXPECT_CALL(*mock_tool_provider_, UpdateToolsForNewGenerationLoop)
      .WillOnce([](base::OnceClosure cb) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                                 std::move(cb));
      });

  bool generation_started = false;
  base::RunLoop run_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(1)
      .WillOnce(testing::DoAll(
          [&] { generation_started = true; },
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("response")),
                        std::nullopt)));
                run_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("hello", std::nullopt);

  // The callback should not have been invoked yet, so generation should not
  // have started.
  EXPECT_FALSE(generation_started);

  // Pumping the run loop delivers the posted task, fires the callback, and
  // generation proceeds and completes.
  run_loop.Run();
  EXPECT_TRUE(generation_started);
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_ToolNotFound) {
  // Test that requesting a non-existent tool returns proper error message
  conversation_handler_->associated_content_manager()->ClearContent();
  auto* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  MockUntrustedConversationHandlerClient untrusted_client(
      conversation_handler_.get());

  base::RunLoop run_loop;

  // Set up engine to return a response with a tool use request for non-existent
  // tool, then expect a second call after tool error is handled
  testing::Sequence seq;

  // First call: returns tool use event for non-existent tool
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          // Send completion event first (like working test)
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback data_callback) {
                data_callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Let me help you...")),
                    std::nullopt));
              }),
          // Then send tool use event via data callback
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback data_callback) {
                data_callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "nonexistent_tool", "test_tool_id", "{}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          // Complete with empty completion event (like working test)
          testing::WithArg<7>([](EngineConsumer::GenerationCompletedCallback
                                     completion_callback) {
            std::move(completion_callback)
                .Run(base::ok(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("")),
                    std::nullopt)));
          })));

  // Second call: after tool error is handled, should continue generation
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback data_callback) {
                data_callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New(
                            "Final response after handling tool error")),
                    std::nullopt));
              }),
          testing::WithArg<7>([&](EngineConsumer::GenerationCompletedCallback
                                      completion_callback) {
            std::move(completion_callback)
                .Run(base::ok(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("")),
                    std::nullopt)));
            run_loop.QuitWhenIdle();
          })));

  // Expect the error message when tool is not found
  EXPECT_CALL(untrusted_client, OnToolUseEventOutput)
      .WillOnce(testing::WithArg<1>([&](mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_EQ(tool_use_event->tool_name, "nonexistent_tool");
        EXPECT_EQ(tool_use_event->id, "test_tool_id");

        ASSERT_TRUE(tool_use_event->output.has_value());
        const std::string& error_text =
            tool_use_event->output->at(0)->get_text_content_block()->text;
        EXPECT_EQ(error_text, "The nonexistent_tool tool is not available.");
      }));

  // Trigger generation which will cause tool lookup
  conversation_handler_->SubmitHumanConversationEntry("Help me with something",
                                                      std::nullopt);
  run_loop.Run();
}

TEST_F(ConversationHandlerUnitTest, ToolUseEvents_OnContentTaskStarted) {
  conversation_handler_->associated_content_manager()->ClearContent();

  int32_t test_tab_id = 1;

  EXPECT_EQ(0u, conversation_handler_->get_task_tab_ids().size());

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // This test verifies that the conversation client is informed of the start
  // of a content task from a ToolProvider.
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());
  EXPECT_CALL(untrusted_client, ContentTaskStarted(test_tab_id));

  base::RunLoop run_loop;
  // Call to engine mocks the use tool request when the tool is first used.
  // We do not need to complete the request as this test is verifying that
  // the observation is made by the conversation client whilst the request
  // is still in progress so that the UI may follow the progress of the action.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArg<6>(
          [&](EngineConsumer::GenerationDataCallback callback) {
            mock_tool_provider_->StartContentTask(test_tab_id);
            run_loop.QuitWhenIdle();  // QuitWhenIdle due to mojo connection
          }));

  // Submit a human entry to trigger the tool use
  conversation_handler_->SubmitHumanConversationEntry(".", std::nullopt);
  run_loop.Run();

  ASSERT_EQ(1u, conversation_handler_->get_task_tab_ids().size());
  EXPECT_EQ(test_tab_id, *conversation_handler_->get_task_tab_ids().begin());
}

TEST_F(ConversationHandlerUnitTest, AssociatingContentTriggersGetContent) {
  MockAssociatedContent content;
  content.SetTextContent("content");

  // We shouldn't have any content yet (because we haven't called |GetContent|).
  EXPECT_EQ(content.cached_page_content().content, "");
  conversation_handler_->associated_content_manager()->AddContent(&content);
  EXPECT_EQ(content.cached_page_content().content, "content");
}

struct EmptyContentTestData {
  std::string name;
  std::string content;
};

class ConversationHandlerUnitTest_AutoScreenshot
    : public ConversationHandlerUnitTest,
      public testing::WithParamInterface<EmptyContentTestData> {
 public:
  static std::vector<EmptyContentTestData> GetTestCases() {
    return {
        {"EmptyString", ""},
        {"StandardWhitespace", "   \t\n\r  "},
        {"MixedWhitespace", "\n\t \r\n  \t\r  "},
    };
  }
};

// Test that screenshots are automatically taken when page content is
// empty/whitespace-only
TEST_P(ConversationHandlerUnitTest_AutoScreenshot,
       AutoScreenshotOnEmptyContent) {
  const EmptyContentTestData& test_data = GetParam();

  // Mock associated content to return the test content
  associated_content_->SetTextContent(test_data.content);

  // Mock GetScreenshots to return sample screenshots
  std::vector<mojom::UploadedFilePtr> mock_screenshots =
      CreateSampleUploadedFiles(2, mojom::UploadedFileType::kScreenshot);
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(Clone(mock_screenshots)));

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response with screenshots")),
              std::nullopt /* model_key */))));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Submit a conversation entry
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  loop.Run();

  // Verify that screenshots were attached to the conversation turn
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);        // Human turn + assistant turn
  const auto& human_turn = history[0];  // Human turn (index 0)
  ASSERT_TRUE(human_turn->uploaded_files.has_value());
  ASSERT_EQ(human_turn->uploaded_files->size(), 2u);

  // Verify that the files are screenshots
  for (const auto& file : *human_turn->uploaded_files) {
    EXPECT_EQ(file->type, mojom::UploadedFileType::kScreenshot);
  }

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

INSTANTIATE_TEST_SUITE_P(
    EmptyContentVariations,
    ConversationHandlerUnitTest_AutoScreenshot,
    testing::ValuesIn(
        ConversationHandlerUnitTest_AutoScreenshot::GetTestCases()),
    [](const testing::TestParamInfo<EmptyContentTestData>& info) {
      return info.param.name;
    });

// Test that screenshots are NOT taken when page content exists
TEST_F(ConversationHandlerUnitTest, NoScreenshotWhenContentExists) {
  // Mock associated content to return non-empty text content
  associated_content_->SetTextContent("Some page content");

  // GetScreenshots should NOT be called
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response without screenshots")),
              std::nullopt /* model_key */))));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Submit a conversation entry
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  loop.Run();

  // Verify that no screenshots were attached
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(history.empty());
  const auto& last_turn = history.back();
  EXPECT_FALSE(last_turn->uploaded_files.has_value());

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that screenshots are NOT taken when screenshots already exist in
// conversation
TEST_F(ConversationHandlerUnitTest, NoScreenshotWhenScreenshotsAlreadyExist) {
  // Mock associated content to return empty text content
  associated_content_->SetTextContent("");

  // Add existing screenshots to conversation history
  std::vector<mojom::ConversationTurnPtr> history;
  auto turn_with_screenshots = mojom::ConversationTurn::New(
      "turn-screenshots", std::nullopt /* thread_uuid */,
      mojom::CharacterType::HUMAN, mojom::ActionType::QUERY,
      "Previous question", std::nullopt, std::nullopt, std::nullopt,
      base::Time::Now(), std::nullopt,
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot),
      nullptr /* skill */, false, std::nullopt /* model_key */,
      nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */);
  history.push_back(std::move(turn_with_screenshots));
  conversation_handler_->SetChatHistoryForTesting(std::move(history));

  // GetScreenshots should NOT be called because screenshots already exist
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New(
                      "Response without new screenshots")),
              std::nullopt /* model_key */))));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Submit a conversation entry
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  loop.Run();

  // Verify that no new screenshots were attached
  const auto& new_history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(new_history.size(),
            3u);  // Previous turn + human turn + assistant turn
  const auto& new_turn = new_history.back();
  EXPECT_FALSE(new_turn->uploaded_files.has_value());

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that screenshots are taken of content attached after an earlier turn
// already has screenshots of other content.
TEST_F(ConversationHandlerUnitTest, ScreenshotsForContentSentAfterScreenshots) {
  associated_content_->SetTextContent("");

  // The earlier turn has screenshots of the original content.
  std::vector<mojom::ConversationTurnPtr> history;
  history.push_back(mojom::ConversationTurn::New(
      "turn-screenshots", std::nullopt /* thread_uuid */,
      mojom::CharacterType::HUMAN, mojom::ActionType::QUERY,
      "Previous question", std::nullopt, std::nullopt, std::nullopt,
      base::Time::Now(), std::nullopt,
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot),
      nullptr /* skill */, false, std::nullopt /* model_key */,
      nullptr /* near_verification_status */,
      std::vector<std::string>{} /* child_thread_uuids */));
  conversation_handler_->SetChatHistoryForTesting(std::move(history));

  // Replace it with other content that has no text either, which is sent
  // with the new turn.
  NiceMock<MockAssociatedContent> other_content;
  other_content.SetContentId(2);
  other_content.SetUrl(GURL("https://example.com/other.png"));
  other_content.SetTextContent("");
  conversation_handler_->associated_content_manager()->AddContent(
      &other_content, /*notify_updated=*/true,
      /*detach_existing_content=*/true);

  EXPECT_CALL(other_content, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(
          CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot)));

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response with screenshots")),
              std::nullopt /* model_key */))));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  loop.Run();

  const auto& new_history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(new_history.size(), 3u);
  const auto& human_turn = new_history[1];
  ASSERT_TRUE(human_turn->uploaded_files);
  ASSERT_EQ(human_turn->uploaded_files->size(), 1u);
  EXPECT_EQ(human_turn->uploaded_files->at(0)->type,
            mojom::UploadedFileType::kScreenshot);

  testing::Mock::VerifyAndClearExpectations(&other_content);
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that only the content without text is screenshotted.
TEST_F(ConversationHandlerUnitTest, ScreenshotsOnlyOfContentWithoutText) {
  associated_content_->SetTextContent("Some text");

  NiceMock<MockAssociatedContent> other_content;
  other_content.SetContentId(2);
  other_content.SetUrl(GURL("https://example.com/other.png"));
  other_content.SetTextContent("");
  conversation_handler_->associated_content_manager()->AddContent(
      &other_content);

  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);
  EXPECT_CALL(other_content, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(
          CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot)));

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response")),
              std::nullopt /* model_key */))));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AnyNumber());
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  ASSERT_TRUE(history[0]->uploaded_files);
  ASSERT_EQ(history[0]->uploaded_files->size(), 1u);

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(&other_content);
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that the answer is still generated, without screenshots, when the
// content drops the screenshot request, e.g. because its tab is closed.
TEST_F(ConversationHandlerUnitTest, AnswersWhenScreenshotRequestIsDropped) {
  associated_content_->SetTextContent("");
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce([](mojom::ConversationHandler::GetScreenshotsCallback) {});

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response")),
              std::nullopt /* model_key */))));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return conversation_handler_->GetConversationHistorySize() == 2u &&
           !conversation_handler_->IsRequestInProgress();
  }));

  const auto& history = conversation_handler_->GetConversationHistory();
  EXPECT_FALSE(history[0]->uploaded_files);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that content losing its text after it was first sent is screenshotted
// onto the entry it was first sent with, and isn't screenshotted again.
TEST_F(ConversationHandlerUnitTest, NoScreenshotsAgainOfScreenshottedContent) {
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillRepeatedly(testing::WithArg<7>(
          [](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewCompletionEvent(
                    mojom::CompletionEvent::New("Response")),
                std::nullopt /* model_key */));
          }));
  auto submit = [&](const std::string& text) {
    const size_t expected_size =
        conversation_handler_->GetConversationHistorySize() + 2;
    conversation_handler_->SubmitHumanConversationEntry(text, std::nullopt);
    EXPECT_TRUE(base::test::RunUntil([&]() {
      return conversation_handler_->GetConversationHistorySize() ==
                 expected_size &&
             !conversation_handler_->IsRequestInProgress();
    }));
  };

  // The content is first sent while it has text, so it isn't screenshotted.
  associated_content_->SetTextContent("Some text");
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);
  submit("First question");
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  // Once it has no text, it is screenshotted, like its text, onto that entry.
  associated_content_->SetTextContent("");
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(
          CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot)));
  submit("Second question");
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  // Later entries reuse those screenshots.
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);
  submit("Third question");

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 6u);
  ASSERT_TRUE(history[0]->uploaded_files);
  ASSERT_EQ(history[0]->uploaded_files->size(), 1u);
  EXPECT_FALSE(history[2]->uploaded_files);
  EXPECT_FALSE(history[4]->uploaded_files);

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that each content's screenshots join the entry it was first sent with.
TEST_F(ConversationHandlerUnitTest, ScreenshotsJoinEachContentsEntry) {
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillRepeatedly(testing::WithArg<7>(
          [](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewCompletionEvent(
                    mojom::CompletionEvent::New("Response")),
                std::nullopt /* model_key */));
          }));
  auto submit = [&](const std::string& text) {
    const size_t expected_size =
        conversation_handler_->GetConversationHistorySize() + 2;
    conversation_handler_->SubmitHumanConversationEntry(text, std::nullopt);
    EXPECT_TRUE(base::test::RunUntil([&]() {
      return conversation_handler_->GetConversationHistorySize() ==
                 expected_size &&
             !conversation_handler_->IsRequestInProgress();
    }));
  };

  associated_content_->SetTextContent("");
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(
          CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot)));
  submit("First question");
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  // Content added later is sent, and screenshotted, with a later entry. The
  // first content isn't screenshotted again.
  NiceMock<MockAssociatedContent> other_content;
  other_content.SetContentId(2);
  other_content.SetUrl(GURL("https://example.com/other.png"));
  other_content.SetTextContent("");
  conversation_handler_->associated_content_manager()->AddContent(
      &other_content);
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);
  EXPECT_CALL(other_content, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(
          CreateSampleUploadedFiles(2, mojom::UploadedFileType::kScreenshot)));
  submit("Second question");

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 4u);
  ASSERT_TRUE(history[0]->uploaded_files);
  ASSERT_EQ(history[0]->uploaded_files->size(), 1u);
  ASSERT_TRUE(history[2]->uploaded_files);
  EXPECT_EQ(history[2]->uploaded_files->size(), 2u);

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(&other_content);
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that the screenshot button gets screenshots of every page, including
// those with text.
TEST_F(ConversationHandlerUnitTest, GetScreenshotsOfEveryContent) {
  associated_content_->SetTextContent("Some text");
  NiceMock<MockAssociatedContent> other_content;
  other_content.SetContentId(2);
  other_content.SetUrl(GURL("https://example.com/other.png"));
  other_content.SetTextContent("");
  conversation_handler_->associated_content_manager()->AddContent(
      &other_content);

  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(
          CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot)));
  EXPECT_CALL(other_content, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(
          CreateSampleUploadedFiles(2, mojom::UploadedFileType::kScreenshot)));
  base::test::TestFuture<std::optional<std::vector<mojom::UploadedFilePtr>>>
      future;
  conversation_handler_->GetScreenshots(future.GetCallback());
  auto screenshots = future.Take();
  ASSERT_TRUE(screenshots);
  EXPECT_EQ(screenshots->size(), 3u);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(&other_content);

  // No screenshots from any page gives none.
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(std::nullopt));
  EXPECT_CALL(other_content, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(std::nullopt));
  base::test::TestFuture<std::optional<std::vector<mojom::UploadedFilePtr>>>
      none_future;
  conversation_handler_->GetScreenshots(none_future.GetCallback());
  EXPECT_FALSE(none_future.Take());
}

// Test that screenshots are appended to existing uploaded files
TEST_F(ConversationHandlerUnitTest, ScreenshotsAppendToExistingFiles) {
  // Mock associated content to return empty text content
  associated_content_->SetTextContent("");

  // Mock GetScreenshots to return sample screenshots
  std::vector<mojom::UploadedFilePtr> mock_screenshots =
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot);
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(Clone(mock_screenshots)));

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response with mixed content")),
              std::nullopt /* model_key */))));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Submit a conversation entry with existing images
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  auto existing_images =
      CreateSampleUploadedFiles(2, mojom::UploadedFileType::kImage);
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      Clone(existing_images));
  loop.Run();

  // Verify that screenshots were appended to existing files
  const auto& new_history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(new_history.size(), 2u);        // Human turn + assistant turn
  const auto& human_turn = new_history[0];  // Human turn (index 0)
  ASSERT_TRUE(human_turn->uploaded_files.has_value());
  ASSERT_EQ(human_turn->uploaded_files->size(), 3u);  // 2 images + 1 screenshot

  // Verify that the first two files are images and the last is a screenshot
  EXPECT_EQ((*human_turn->uploaded_files)[0]->type,
            mojom::UploadedFileType::kImage);
  EXPECT_EQ((*human_turn->uploaded_files)[1]->type,
            mojom::UploadedFileType::kImage);
  EXPECT_EQ((*human_turn->uploaded_files)[2]->type,
            mojom::UploadedFileType::kScreenshot);

  testing::Mock::VerifyAndClearExpectations(associated_content_.get());
  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that taking screenshots for a model that can't read them waits for the
// user to switch to a vision model.
TEST_F(ConversationHandlerUnitTest, VisionModelSwitchOnScreenshots) {
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  MockEngineConsumer* engine =
      ChangeModelAndMockEngine(client, kNonVisionModelKey);
  EXPECT_FALSE(conversation_handler_->GetCurrentModel().vision_support);

  // Mock associated content to return empty text content
  associated_content_->SetTextContent("");

  // Nothing is captured before the user decides.
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);

  base::RunLoop prompt_loop;
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Optional(_)))
      .WillOnce(testing::InvokeWithoutArgs(&prompt_loop, &base::RunLoop::Quit));
  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  prompt_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(engine);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  ASSERT_EQ(conversation_handler_->GetConversationHistorySize(), 1u);
  EXPECT_FALSE(
      conversation_handler_->GetConversationHistory()[0]->uploaded_files);
  EXPECT_TRUE(conversation_handler_->IsRequestInProgress());
  EXPECT_TRUE(GetState()->vision_model_switch_key);

  // Mock GetScreenshots to return sample screenshots
  std::vector<mojom::UploadedFilePtr> mock_screenshots =
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kScreenshot);
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(Clone(mock_screenshots)));

  base::RunLoop switch_loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Eq(std::nullopt)));
  EXPECT_CALL(client, OnModelDataChanged)
      .WillOnce(testing::InvokeWithoutArgs(&switch_loop, &base::RunLoop::Quit));
  conversation_handler_->RespondToVisionModelSwitch(
      mojom::VisionModelSwitchDecision::kSwitch);
  switch_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);

  // Verify that screenshots were attached and model has vision support
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 1u);        // Only human turn (assistant turn won't
                                        // complete due to model switch)
  const auto& human_turn = history[0];  // Human turn (index 0)
  ASSERT_TRUE(human_turn->uploaded_files.has_value());
  ASSERT_EQ(human_turn->uploaded_files->size(), 1u);
  EXPECT_EQ((*human_turn->uploaded_files)[0]->type,
            mojom::UploadedFileType::kScreenshot);
  EXPECT_TRUE(conversation_handler_->GetCurrentModel().vision_support);
  EXPECT_FALSE(GetState()->vision_model_switch_key);
}

TEST_F(ConversationHandlerUnitTest,
       VisionModelSwitchOnScreenshots_SendWithoutImages) {
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  MockEngineConsumer* engine =
      ChangeModelAndMockEngine(client, kNonVisionModelKey);

  associated_content_->SetTextContent("");
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);

  base::RunLoop prompt_loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Optional(_)))
      .WillOnce(testing::InvokeWithoutArgs(&prompt_loop, &base::RunLoop::Quit));
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  prompt_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);

  base::RunLoop done_loop;
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArgs<1, 7>(
          [](const EngineConsumer::ConversationHistoryView& history,
             EngineConsumer::GenerationCompletedCallback done_callback) {
            ASSERT_EQ(history.size(), 1u);
            EXPECT_FALSE(history[0]->uploaded_files);
            std::move(done_callback)
                .Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("No screenshots")),
                    std::nullopt));
          }));
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&done_loop, &base::RunLoop::Quit));
  conversation_handler_->RespondToVisionModelSwitch(
      mojom::VisionModelSwitchDecision::kSendWithoutImages);
  done_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(engine);
  testing::Mock::VerifyAndClearExpectations(associated_content_.get());

  EXPECT_EQ(conversation_handler_->GetCurrentModel().key, kNonVisionModelKey);
  EXPECT_EQ(conversation_handler_->GetConversationHistorySize(), 2u);

  // Later entries go without screenshots, and without asking again.
  EXPECT_CALL(*associated_content_, GetScreenshots).Times(0);
  EXPECT_CALL(client, OnVisionModelSwitchChanged).Times(0);
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArgs<1, 7>(
          [](const EngineConsumer::ConversationHistoryView& history,
             EngineConsumer::GenerationCompletedCallback done_callback) {
            ASSERT_EQ(history.size(), 3u);
            EXPECT_FALSE(history[2]->uploaded_files);
            std::move(done_callback)
                .Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Still none")),
                    std::nullopt));
          }));
  conversation_handler_->SubmitHumanConversationEntry("Another question",
                                                      std::nullopt);
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return conversation_handler_->GetConversationHistorySize() == 4u;
  }));
}

TEST_F(ConversationHandlerUnitTest, VisionModelSwitch_SendWithoutImages) {
  conversation_handler_->associated_content_manager()->ClearContent();
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  MockEngineConsumer* engine =
      ChangeModelAndMockEngine(client, kNonVisionModelKey);

  auto uploaded_files =
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kImage);
  uploaded_files.push_back(std::move(
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kPdf)[0]));

  base::RunLoop prompt_loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Optional(_)))
      .WillOnce(testing::InvokeWithoutArgs(&prompt_loop, &base::RunLoop::Quit));
  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);
  conversation_handler_->SubmitHumanConversationEntry(
      "What is this?", std::move(uploaded_files));
  prompt_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  testing::Mock::VerifyAndClearExpectations(engine);

  // The submission is held back from history, but shown to the UI.
  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());
  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      history_future;
  conversation_handler_->GetConversationHistory(history_future.GetCallback());
  ASSERT_EQ(history_future.Get().size(), 1u);
  EXPECT_EQ(history_future.Get()[0]->text, "What is this?");
  EXPECT_TRUE(history_future.Get()[0]->uuid);

  base::RunLoop done_loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Eq(std::nullopt)));
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArgs<1, 7>(
          [](const EngineConsumer::ConversationHistoryView& history,
             EngineConsumer::GenerationCompletedCallback done_callback) {
            ASSERT_EQ(history.size(), 1u);
            ASSERT_TRUE(history[0]->uploaded_files);
            ASSERT_EQ(history[0]->uploaded_files->size(), 1u);
            EXPECT_EQ(history[0]->uploaded_files->at(0)->type,
                      mojom::UploadedFileType::kPdf);
            std::move(done_callback)
                .Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("A document")),
                    std::nullopt));
          }));
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&done_loop, &base::RunLoop::Quit));
  conversation_handler_->RespondToVisionModelSwitch(
      mojom::VisionModelSwitchDecision::kSendWithoutImages);
  done_loop.Run();

  EXPECT_EQ(conversation_handler_->GetCurrentModel().key, kNonVisionModelKey);
  ASSERT_EQ(conversation_handler_->GetConversationHistorySize(), 2u);
  EXPECT_EQ(conversation_handler_->GetConversationHistory()[0]->uuid,
            history_future.Get()[0]->uuid);
}

// A submission made while another waits for the vision model decision is
// shown after the waiting one.
TEST_F(ConversationHandlerUnitTest, VisionModelSwitch_HistoryOrder) {
  conversation_handler_->associated_content_manager()->ClearContent();
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  ChangeModelAndMockEngine(client, kNonVisionModelKey);

  base::RunLoop prompt_loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Optional(_)))
      .WillOnce(testing::InvokeWithoutArgs(&prompt_loop, &base::RunLoop::Quit));
  conversation_handler_->SubmitHumanConversationEntry(
      "What is this?",
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kImage));
  prompt_loop.Run();

  // E.g. from the location bar, while the first submission waits.
  conversation_handler_->SubmitHumanConversationEntry(
      mojom::ConversationTurn::New(
          std::nullopt, std::nullopt, mojom::CharacterType::HUMAN,
          mojom::ActionType::QUERY, "And this?", std::nullopt, std::nullopt,
          std::nullopt, base::Time::Now(), std::nullopt, std::nullopt, nullptr,
          false, std::nullopt, nullptr, std::vector<std::string>{}));

  base::test::TestFuture<std::vector<mojom::ConversationTurnPtr>>
      history_future;
  conversation_handler_->GetConversationHistory(history_future.GetCallback());
  const auto& history = history_future.Get();
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(history[0]->text, "What is this?");
  EXPECT_EQ(history[1]->text, "And this?");
}

class ConversationHandlerUnitTest_NoVisionDefaultModel
    : public ConversationHandlerUnitTest {
 public:
  ConversationHandlerUnitTest_NoVisionDefaultModel() {
    scoped_feature_list_.InitAndEnableFeatureWithParameters(
        features::kAIChat,
        {{features::kAIModelsVisionDefaultKey.name, "missing-model"},
         {features::kAIModelsPremiumVisionDefaultKey.name, "missing-model"}});
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// Without a vision model to offer, the UI has no dialog to show, so the
// submission goes without its images instead of waiting.
TEST_F(ConversationHandlerUnitTest_NoVisionDefaultModel, SendsWithoutImages) {
  conversation_handler_->associated_content_manager()->ClearContent();
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  MockEngineConsumer* engine =
      ChangeModelAndMockEngine(client, kNonVisionModelKey);

  base::RunLoop loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged).Times(0);
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArgs<1, 7>(
          [](const EngineConsumer::ConversationHistoryView& history,
             EngineConsumer::GenerationCompletedCallback done_callback) {
            ASSERT_EQ(history.size(), 1u);
            EXPECT_FALSE(history[0]->uploaded_files);
            std::move(done_callback)
                .Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("No image")),
                    std::nullopt));
          }));
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(testing::AnyNumber());
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));
  conversation_handler_->SubmitHumanConversationEntry(
      "What is this?",
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kImage));
  loop.Run();

  EXPECT_EQ(conversation_handler_->GetCurrentModel().key, kNonVisionModelKey);
  EXPECT_EQ(conversation_handler_->GetConversationHistorySize(), 2u);
  EXPECT_FALSE(GetState()->vision_model_switch_key);
}

TEST_F(ConversationHandlerUnitTest, VisionModelSwitch_Cancel) {
  conversation_handler_->associated_content_manager()->ClearContent();
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  MockEngineConsumer* engine =
      ChangeModelAndMockEngine(client, kNonVisionModelKey);

  base::RunLoop prompt_loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Optional(_)))
      .WillOnce(testing::InvokeWithoutArgs(&prompt_loop, &base::RunLoop::Quit));
  EXPECT_CALL(client, OnModelDataChanged).Times(0);
  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);
  conversation_handler_->SubmitHumanConversationEntry(
      "What is this?",
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kImage));
  prompt_loop.Run();
  EXPECT_TRUE(conversation_handler_->IsRequestInProgress());

  base::RunLoop cancel_loop;
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Eq(std::nullopt)));
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&cancel_loop, &base::RunLoop::Quit));
  base::test::TestFuture<mojom::ConversationTurnPtr> entry_future;
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(
      entry_future.GetCallback());
  mojom::ConversationTurnPtr entry = entry_future.Take();
  cancel_loop.Run();

  // The submission comes back to the caller and nothing was sent.
  ASSERT_TRUE(entry);
  EXPECT_EQ(entry->text, "What is this?");
  ASSERT_TRUE(entry->uploaded_files);
  EXPECT_EQ(entry->uploaded_files->size(), 1u);
  EXPECT_FALSE(conversation_handler_->IsRequestInProgress());
  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());
  EXPECT_FALSE(GetState()->vision_model_switch_key);
  EXPECT_EQ(conversation_handler_->GetCurrentModel().key, kNonVisionModelKey);

  // Responding after cancelling does nothing.
  conversation_handler_->RespondToVisionModelSwitch(
      mojom::VisionModelSwitchDecision::kSwitch);
  EXPECT_EQ(conversation_handler_->GetCurrentModel().key, kNonVisionModelKey);
  EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());
}

// Test that screenshots are NOT taken when there's no associated content
TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       NoScreenshotWhenNoAssociatedContent) {
  // Note: We can't mock associated_content_ here because it's null in this test
  // class

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response without screenshots")),
              std::nullopt /* model_key */))));

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Submit a conversation entry
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  loop.Run();

  // Verify that no screenshots were attached
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(history.empty());
  const auto& last_turn = history.back();
  EXPECT_FALSE(last_turn->uploaded_files.has_value());

  testing::Mock::VerifyAndClearExpectations(engine);
}

// Test that auto-screenshots apply MAX_IMAGES limit and trigger UI state change
TEST_F(ConversationHandlerUnitTest,
       OnAutoScreenshotsTaken_AppliesMaxImagesLimit) {
  // Mock associated content to return empty text content to trigger
  // auto-screenshots
  associated_content_->SetTextContent("");

  // Create a large number of screenshots to exceed MAX_IMAGES
  const size_t total_screenshots = mojom::MAX_IMAGES + 10;
  std::vector<mojom::UploadedFilePtr> mock_screenshots;
  for (size_t i = 0; i < total_screenshots; ++i) {
    mock_screenshots.push_back(mojom::UploadedFile::New(
        absl::StrFormat("screenshot_%zu.png", i), 1024,
        std::vector<uint8_t>(1024, 0), mojom::UploadedFileType::kScreenshot,
        std::nullopt));
  }

  // Mock GetScreenshots to return screenshots that exceed MAX_IMAGES
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(Clone(mock_screenshots)));

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response with screenshots")),
              std::nullopt /* model_key */))));

  // Create mock clients to verify API request progress and UI state changes
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());

  // Expected visual content percentage: (20 * 100) / 30 = 66.67 -> 66
  const uint32_t expected_percentage = static_cast<uint32_t>(
      static_cast<float>(mojom::MAX_IMAGES) * 100.0f / total_screenshots);
  EXPECT_EQ(expected_percentage, 66u);

  // Allow any number of calls that don't match our specific expectation
  EXPECT_CALL(untrusted_client, OnEntriesUIStateChanged(testing::_))
      .Times(testing::AnyNumber());

  // Verify that OnEntriesUIStateChanged is called with the expected visual
  // content percentage
  EXPECT_CALL(untrusted_client,
              OnEntriesUIStateChanged(
                  ConversationEntriesStateHasVisualContentPercentage(
                      expected_percentage)))
      .Times(testing::AtLeast(1));

  // Submit empty string to trigger auto-screenshots
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry("", std::nullopt);
  loop.Run();

  // Verify that the conversation history has screenshots limited to MAX_IMAGES
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);        // Human turn + assistant turn
  const auto& human_turn = history[0];  // Human turn (index 0)
  ASSERT_TRUE(human_turn->uploaded_files.has_value());
  ASSERT_EQ(human_turn->uploaded_files->size(), mojom::MAX_IMAGES);

  // Verify all uploaded files are screenshots and in correct order
  for (size_t i = 0; i < human_turn->uploaded_files->size(); ++i) {
    const auto& file = (*human_turn->uploaded_files)[i];
    EXPECT_EQ(file->type, mojom::UploadedFileType::kScreenshot);
    EXPECT_EQ(file->filename, absl::StrFormat("screenshot_%zu.png", i));
  }

  // Verify that visual_content_used_percentage was set correctly
  auto entries_state = conversation_handler_->GetStateForConversationEntries();
  ASSERT_TRUE(entries_state->visual_content_used_percentage.has_value());
  EXPECT_EQ(entries_state->visual_content_used_percentage.value(),
            expected_percentage);
}

// Test that auto-screenshots don't trigger UI state change when under
// MAX_IMAGES
TEST_F(ConversationHandlerUnitTest,
       OnAutoScreenshotsTaken_NoLimitWhenUnderMax) {
  // Mock associated content to return empty text content to trigger
  // auto-screenshots
  associated_content_->SetTextContent("");

  // Create fewer screenshots than MAX_IMAGES
  const size_t total_screenshots = mojom::MAX_IMAGES - 5;
  std::vector<mojom::UploadedFilePtr> mock_screenshots;
  for (size_t i = 0; i < total_screenshots; ++i) {
    mock_screenshots.push_back(mojom::UploadedFile::New(
        absl::StrFormat("screenshot_%zu.png", i), 1024,
        std::vector<uint8_t>(1024, 0), mojom::UploadedFileType::kScreenshot,
        std::nullopt));
  }

  // Mock GetScreenshots to return screenshots under MAX_IMAGES
  EXPECT_CALL(*associated_content_, GetScreenshots)
      .WillOnce(base::test::RunOnceCallback<0>(Clone(mock_screenshots)));

  // Mock engine response
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(base::test::RunOnceCallback<7>(
          base::ok(EngineConsumer::GenerationResultData(
              mojom::ConversationEntryEvent::NewCompletionEvent(
                  mojom::CompletionEvent::New("Response with screenshots")),
              std::nullopt /* model_key */))));

  // Create mock clients to verify API request progress and UI state changes
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());

  // Allow normal OnEntriesUIStateChanged calls during API flow
  EXPECT_CALL(untrusted_client, OnEntriesUIStateChanged(testing::_))
      .Times(testing::AnyNumber());

  // Verify that OnEntriesUIStateChanged is NEVER called with any visual content
  // percentage when screenshots are under the limit (since no truncation occurs
  // and percentage stays nullopt)
  EXPECT_CALL(untrusted_client,
              OnEntriesUIStateChanged(
                  ConversationEntriesStateHasAnyVisualContentPercentage()))
      .Times(0);

  // Submit empty string to trigger auto-screenshots
  base::RunLoop loop;
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry("", std::nullopt);
  loop.Run();

  // Verify that the conversation history has all screenshots preserved
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);        // Human turn + assistant turn
  const auto& human_turn = history[0];  // Human turn (index 0)
  ASSERT_TRUE(human_turn->uploaded_files.has_value());
  ASSERT_EQ(human_turn->uploaded_files->size(), total_screenshots);

  // Verify all uploaded files are screenshots and in correct order
  for (size_t i = 0; i < human_turn->uploaded_files->size(); ++i) {
    const auto& file = (*human_turn->uploaded_files)[i];
    EXPECT_EQ(file->type, mojom::UploadedFileType::kScreenshot);
    EXPECT_EQ(file->filename, absl::StrFormat("screenshot_%zu.png", i));
  }

  // Verify that visual_content_used_percentage is not set (since we're under
  // limit)
  auto entries_state = conversation_handler_->GetStateForConversationEntries();
  EXPECT_FALSE(entries_state->visual_content_used_percentage.has_value());
}

// Test that OnEntriesUIStateChanged is not called when visual content
// percentage doesn't change (optimization test)
TEST_F(ConversationHandlerUnitTest,
       OnAutoScreenshotsTaken_SamePercentageNoUIUpdate) {
  // Simulate that we already have a visual content percentage set to 66
  // This mimics the state after a previous auto-screenshot operation
  // Currently autoscreenshots won't be triggered twice if there are already
  // screenshots in the context.
  conversation_handler_->visual_content_used_percentage_ = 66;

  // Create a callback that calculates the same percentage (66%)
  // to test that no UI update is triggered when value doesn't change
  const size_t total_screenshots = mojom::MAX_IMAGES + 10;
  const uint32_t expected_same_percentage = 66;

  // Verify the calculation would result in the same percentage
  uint32_t calculated_percentage = static_cast<uint32_t>(
      static_cast<float>(mojom::MAX_IMAGES) * 100.0f / total_screenshots);
  EXPECT_EQ(calculated_percentage, expected_same_percentage);

  // Directly call OnAutoScreenshotsTaken with screenshots that would
  // result in the same percentage
  std::vector<mojom::UploadedFilePtr> screenshots;
  for (size_t i = 0; i < total_screenshots; ++i) {
    screenshots.push_back(mojom::UploadedFile::New(
        absl::StrFormat("screenshot_%zu.png", i), 1024,
        std::vector<uint8_t>(1024, 0), mojom::UploadedFileType::kScreenshot,
        std::nullopt));
  }

  // Create mock clients
  NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());

  // Expect that OnEntriesUIStateChanged is NOT called since the percentage
  // doesn't change (optimization test)
  EXPECT_CALL(untrusted_client, OnEntriesUIStateChanged(testing::_)).Times(0);

  // Call the callback directly with a no-op callback
  AssociatedContentManager::ContentScreenshots content_screenshots;
  content_screenshots.emplace_back(associated_content_->uuid(),
                                   std::move(screenshots));
  conversation_handler_->OnAutoScreenshotsTaken(base::DoNothing(),
                                                std::move(content_screenshots));

  // Verify the percentage is still the same and no UI update was triggered
  auto entries_state = conversation_handler_->GetStateForConversationEntries();
  ASSERT_TRUE(entries_state->visual_content_used_percentage.has_value());
  EXPECT_EQ(entries_state->visual_content_used_percentage.value(), 66u);
}

TEST_F(ConversationHandlerUnitTest,
       AutomaticallyAssociateContentUponConversationEntryAdded) {
  // This test verifies that human turns are automatically associated when added
  // to conversation history. Initially content should not be associated.
  auto initial_content = conversation_handler_->associated_content_manager()
                             ->GetAssociatedContent();
  ASSERT_EQ(1u, initial_content.size());
  EXPECT_FALSE(initial_content[0]->conversation_turn_uuid.has_value());

  // Submit a human turn - this should automatically associate content
  conversation_handler_->SubmitHumanConversationEntry("Test message",
                                                      std::nullopt);

  // Verify content is now associated with a turn
  auto associated_content = conversation_handler_->associated_content_manager()
                                ->GetAssociatedContent();
  ASSERT_EQ(1u, associated_content.size());
  EXPECT_TRUE(associated_content[0]->conversation_turn_uuid.has_value());
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_TriggersConversationTitle) {
  // Test the title generation would be triggered for engines requiring
  // title generation when submitting the first human turn. Title generation
  // happens in the background and doesn't block request completion.
  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  // Engine requires title generation
  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(true));

  // Set up expectations with key sequence: assistant response → title
  // generation
  base::RunLoop run_loop;
  testing::Sequence assistant_title_seq;

  // Store title callback to execute after request completes
  EngineConsumer::GenerationCompletedCallback stored_title_callback;

  // API request progress callbacks
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::Quit));

  // Assistant response is generated first
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(assistant_title_seq)
      .WillOnce(testing::DoAll(
          // Mock successful assistant response
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                std::move(callback).Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Assistant response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // Then title generation is triggered (store callback for later execution)
  EXPECT_CALL(*engine, GenerateConversationTitle)
      .InSequence(assistant_title_seq)
      .WillOnce(testing::WithArg<2>(
          [this, &stored_title_callback](
              EngineConsumer::GenerationCompletedCallback callback) {
            // At this point, request is already complete (no longer in
            // progress)
            EXPECT_FALSE(conversation_handler_->IsRequestInProgress());
            // Store callback, don't execute yet - simulates async network
            // request
            stored_title_callback = std::move(callback);
          }));

  // Title change notification (happens after we manually call callback)
  EXPECT_CALL(observer, OnConversationTitleChanged(_, StrEq("Generated Title")))
      .Times(1);

  // Submit human entry to trigger the flow
  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Execute title callback after OnAPIRequestInProgress(false) is called. This
  // simulates the async network response arriving later, verifying title
  // generation doesn't block request completion.
  std::move(stored_title_callback)
      .Run(base::ok(EngineConsumer::GenerationResultData(
          mojom::ConversationEntryEvent::NewConversationTitleEvent(
              mojom::ConversationTitleEvent::New("Generated Title")),
          std::nullopt)));

  // Verify conversation has 2 turns (human + assistant)
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(history[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(history[1]->character_type, mojom::CharacterType::ASSISTANT);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_NoTitleGenerationAfterFirstTurn) {
  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Engine requires title generation
  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(true));

  // First, set up a complete conversation with 2 turns (human + assistant)
  base::RunLoop first_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                std::move(callback).Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("First response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // Title generation should be called for first conversation (2 turns)
  EXPECT_CALL(*engine, GenerateConversationTitle)
      .WillOnce(testing::WithArg<2>(
          [&first_loop](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(
                base::ok(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewConversationTitleEvent(
                        mojom::ConversationTitleEvent::New("First Title")),
                    std::nullopt)));
            first_loop.QuitWhenIdle();
          }));

  conversation_handler_->SubmitHumanConversationEntry("First question",
                                                      std::nullopt);
  first_loop.Run();
  testing::Mock::VerifyAndClearExpectations(engine);

  // Now submit second human entry - this should NOT trigger title generation
  base::RunLoop second_loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                std::move(callback).Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Second response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&second_loop](
                  EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                second_loop.QuitWhenIdle();
              })));

  // Title generation should NOT be called after the first turn (only on 2nd
  // turn)
  EXPECT_CALL(*engine, GenerateConversationTitle).Times(0);
  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(true));

  conversation_handler_->SubmitHumanConversationEntry("Second question",
                                                      std::nullopt);
  second_loop.Run();

  // Verify conversation has 4 turns
  const auto& history = conversation_handler_->GetConversationHistory();
  EXPECT_EQ(history.size(), 4u);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_NoTitleWhenEngineDoesntRequire) {
  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Engine does NOT require title generation
  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(false));

  base::RunLoop run_loop;

  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                std::move(callback).Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Assistant response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&run_loop](
                  EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  // Title generation should NOT be called
  EXPECT_CALL(*engine, GenerateConversationTitle).Times(0);

  testing::Sequence request_in_progress_seq;
  EXPECT_CALL(client, OnAPIRequestInProgress(true))
      .Times(testing::AtLeast(1))
      .InSequence(request_in_progress_seq);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .Times(testing::AtLeast(1))
      .InSequence(request_in_progress_seq);

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify conversation has 2 turns but no title generation occurred
  const auto& history = conversation_handler_->GetConversationHistory();
  EXPECT_EQ(history.size(), 2u);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_TitleGenerationFailure) {
  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  testing::NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());

  // Engine requires title generation
  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(true));

  base::RunLoop run_loop;

  // Store title callback to execute after request completes
  EngineConsumer::GenerationCompletedCallback stored_title_callback;

  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                std::move(callback).Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Assistant response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  EXPECT_CALL(*engine, GenerateConversationTitle)
      .WillOnce(testing::WithArg<2>(
          [this, &stored_title_callback](
              EngineConsumer::GenerationCompletedCallback callback) {
            // At this point, request is already complete (no longer in
            // progress)
            EXPECT_FALSE(conversation_handler_->IsRequestInProgress());
            // Store callback, don't execute yet - simulates async network
            // request
            stored_title_callback = std::move(callback);
          }));

  // Title failure should be handled silently - no error should be set
  testing::Sequence request_in_progress_seq;
  EXPECT_CALL(client, OnAPIRequestInProgress(true))
      .Times(testing::AtLeast(1))
      .InSequence(request_in_progress_seq);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .InSequence(request_in_progress_seq)
      .WillOnce(testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::Quit));
  EXPECT_CALL(observer, OnConversationTitleChanged).Times(0);

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Execute title callback after OnAPIRequestInProgress(false) is called. Even
  // though title generation fails, it doesn't affect the main request which
  // already completed successfully.
  std::move(stored_title_callback)
      .Run(base::unexpected(mojom::APIError::ConnectionIssue));

  // Verify conversation still completes successfully despite title failure
  const auto& history = conversation_handler_->GetConversationHistory();
  EXPECT_EQ(history.size(), 2u);
  EXPECT_EQ(conversation_handler_->current_error(), mojom::APIError::None);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_AssistantResponseFailure) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kAIChat, {{"max_connection_issue_retries", "0"}});

  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Engine requires title generation
  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(true));

  base::RunLoop run_loop;

  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArg<7>(
          [&run_loop](EngineConsumer::GenerationCompletedCallback callback) {
            // Mock assistant response failure
            std::move(callback).Run(
                base::unexpected(mojom::APIError::ConnectionIssue));
            run_loop.QuitWhenIdle();
          }));

  // Title generation should NOT be called when assistant response fails
  EXPECT_CALL(*engine, GenerateConversationTitle).Times(0);

  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(1);
  EXPECT_CALL(client, OnAPIRequestInProgress(false)).Times(1);

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify error is set and conversation has only human entry
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 1u);
  EXPECT_EQ(history[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(conversation_handler_->current_error(),
            mojom::APIError::ConnectionIssue);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_ConnectionIssueRetrySucceeds) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kAIChat, {{"max_connection_issue_retries", "1"}});

  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(false));

  base::RunLoop run_loop;

  // The first attempt fails with a connection issue and is automatically
  // retried, and the retry succeeds.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArg<7>(
          [](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(
                base::unexpected(mojom::APIError::ConnectionIssue));
          }))
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                std::move(callback).Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Assistant response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  EXPECT_CALL(client, OnAPIResponseError).Times(testing::AnyNumber());
  EXPECT_CALL(client,
              OnAPIResponseError(mojom::APIError::ConnectionIssue, testing::_))
      .Times(0);

  // The retry continues the same request, so it is only reported complete
  // once, after the retry succeeds.
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(2);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::Quit));
  std::vector<bool> observed;
  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  ON_CALL(observer, OnRequestInProgressChanged)
      .WillByDefault([&](ConversationHandler*, bool in_progress) {
        if (observed.empty() || observed.back() != in_progress) {
          observed.push_back(in_progress);
        }
      });

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  EXPECT_THAT(observed, testing::ElementsAre(true, false));
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(history[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(history[1]->character_type, mojom::CharacterType::ASSISTANT);
  EXPECT_EQ(conversation_handler_->current_error(), mojom::APIError::None);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntry_ConnectionIssueRetryFailsAgain) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kAIChat, {{"max_connection_issue_retries", "1"}});

  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(false));

  base::RunLoop run_loop;

  // Both the first attempt and the single automatic retry fail, so the error
  // is surfaced.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(2)
      .WillRepeatedly(testing::WithArg<7>(
          [](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(
                base::unexpected(mojom::APIError::ConnectionIssue));
          }));

  EXPECT_CALL(client, OnAPIResponseError).Times(testing::AnyNumber());
  EXPECT_CALL(client,
              OnAPIResponseError(mojom::APIError::ConnectionIssue, testing::_))
      .Times(1);

  // Reported complete once, when the retry fails too.
  EXPECT_CALL(client, OnAPIRequestInProgress(true)).Times(2);
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .WillOnce(testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::Quit));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 1u);
  EXPECT_EQ(history[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(conversation_handler_->current_error(),
            mojom::APIError::ConnectionIssue);
}

TEST_F(ConversationHandlerUnitTest,
       ConnectionIssueRetry_DoesNotRerunResolvedToolCalls) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeatureWithParameters(
      features::kAIChat, {{"max_connection_issue_retries", "1"}});

  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, RequiresClientSideTitleGeneration())
      .WillRepeatedly(testing::Return(false));

  auto tool =
      std::make_unique<NiceMock<MockTool>>("weather_tool", "Get weather");
  tool->set_requires_user_interaction_before_handling(false);
  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool->GetWeakPtr());
    return tools;
  });

  EXPECT_CALL(*tool, UseTool(StrEq("{\"location\":\"New York\"}"), _))
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Weather in New York: 72°F")));
        std::move(callback).Run(std::move(result), {});
      }));

  base::RunLoop run_loop;
  testing::Sequence seq;

  // The first generation requests the tool.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("weather_tool", "tool_id_1",
                                                 "{\"location\":\"New York\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  // The post-tool generation partially streams and then fails.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Partial")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::unexpected(mojom::APIError::ConnectionIssue));
              })));

  // The automatic retry resumes from the resolved tool call rather than
  // resubmitting the human turn.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<1>(
              [](const EngineConsumer::ConversationHistoryView& history) {
                ASSERT_EQ(history.size(), 2u);
                EXPECT_EQ(history[0]->character_type,
                          mojom::CharacterType::HUMAN);
                EXPECT_EQ(history[1]->character_type,
                          mojom::CharacterType::ASSISTANT);
                ASSERT_TRUE(history[1]->events.has_value());
                ASSERT_EQ(history[1]->events->size(), 1u);
                EXPECT_TRUE(history[1]
                                ->events->at(0)
                                ->get_tool_use_event()
                                ->output.has_value());
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("It is 72°F")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 3u);
  EXPECT_EQ(history[0]->character_type, mojom::CharacterType::HUMAN);
  EXPECT_EQ(history[1]->character_type, mojom::CharacterType::ASSISTANT);
  EXPECT_EQ(history[2]->character_type, mojom::CharacterType::ASSISTANT);
  ASSERT_TRUE(history[2]->events.has_value());
  ASSERT_EQ(history[2]->events->size(), 1u);
  EXPECT_EQ(history[2]->events->at(0)->get_completion_event()->completion,
            "It is 72°F");
  EXPECT_EQ(conversation_handler_->current_error(), mojom::APIError::None);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntryWithSkill_ValidSkill) {
  conversation_handler_->associated_content_manager()->ClearContent();

  // Add a skill to prefs
  prefs::AddSkillToPrefs("playlist", "Create a playlist of 10 songs",
                         std::nullopt /* model */, prefs_);
  auto skills = prefs::GetSkillsFromPrefs(prefs_);
  ASSERT_EQ(skills.size(), 1u);
  std::string skill_id = skills[0]->id;

  // Get initial timestamps
  base::Time created_time = skills[0]->created_time;
  base::Time initial_last_used = skills[0]->last_used;

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop run_loop;

  // Mock successful response
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArg<7>(
          [&run_loop](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewCompletionEvent(
                    mojom::CompletionEvent::New("Test response")),
                std::nullopt));
            run_loop.QuitWhenIdle();
          }));

  conversation_handler_->SubmitHumanConversationEntryWithSkill(
      "/playlist 2000", skill_id, std::nullopt);

  run_loop.Run();

  // Verify conversation history contains skill data
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(history[0]->text, "/playlist 2000");
  ASSERT_TRUE(history[0]->skill);
  EXPECT_EQ(history[0]->skill->shortcut, "playlist");
  EXPECT_EQ(history[0]->skill->prompt, "Create a playlist of 10 songs");

  // Verify last_used time was updated
  auto updated_mode = prefs::GetSkillFromPrefs(prefs_, skill_id);
  ASSERT_TRUE(updated_mode);
  EXPECT_NE(updated_mode->last_used, created_time);
  EXPECT_GT(updated_mode->last_used, initial_last_used);
  EXPECT_EQ(updated_mode->created_time, created_time);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntryWithSkill_InvalidSkill) {
  // Test invalid skill will just be ignored and submit the input text
  // as plain text without skill message.
  conversation_handler_->associated_content_manager()->ClearContent();

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop run_loop;

  // Engine should still be called (invalid skill is silently ignored)
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArg<7>(
          [&run_loop](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewCompletionEvent(
                    mojom::CompletionEvent::New("Test response")),
                std::nullopt));
            run_loop.QuitWhenIdle();
          }));

  conversation_handler_->SubmitHumanConversationEntryWithSkill(
      "Test input", "invalid-mode-id", std::nullopt);

  run_loop.Run();

  // Verify conversation history created but without skill data
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);

  // Human entry should NOT have skill data (invalid ID was ignored)
  EXPECT_FALSE(history[0]->skill);
  EXPECT_EQ(history[0]->text, "Test input");

  // Assistant response should be normal
  EXPECT_EQ(history[1]->character_type, mojom::CharacterType::ASSISTANT);
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntryWithSkill_ModelSwitching) {
  conversation_handler_->associated_content_manager()->ClearContent();

  // Add a skill with different model
  std::string different_model = "chat-qwen";
  prefs::AddSkillToPrefs("translate", "Please translate the content",
                         different_model, prefs_);
  auto skills = prefs::GetSkillsFromPrefs(prefs_);
  ASSERT_EQ(skills.size(), 1u);
  std::string skill_id = skills[0]->id;

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  base::RunLoop run_loop;

  // Wait for model change notification and verify model switched
  EXPECT_CALL(client, OnModelDataChanged)
      .WillOnce(base::test::RunClosure(base::BindLambdaForTesting([&]() {
        // Verify model was switched
        EXPECT_EQ(conversation_handler_->GetCurrentModel().key,
                  different_model);
        run_loop.Quit();
      })));

  conversation_handler_->SubmitHumanConversationEntryWithSkill(
      "Test input", skill_id, std::nullopt);

  run_loop.Run();
}

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntryWithSkill_NoModelSwitchingSameModel) {
  conversation_handler_->associated_content_manager()->ClearContent();

  // Get current model key
  std::string current_model = conversation_handler_->GetCurrentModel().key;

  // Add a skill with same model as current
  prefs::AddSkillToPrefs("rewrite", "Please rewrite the content", current_model,
                         prefs_);
  auto skills = prefs::GetSkillsFromPrefs(prefs_);
  ASSERT_EQ(skills.size(), 1u);
  std::string skill_id = skills[0]->id;

  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop run_loop;

  // Model change notification should NOT be called
  EXPECT_CALL(client, OnModelDataChanged).Times(0);

  // Mock successful response
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArg<7>(
          [&run_loop](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewCompletionEvent(
                    mojom::CompletionEvent::New("Test response")),
                std::nullopt));
            run_loop.QuitWhenIdle();
          }));

  conversation_handler_->SubmitHumanConversationEntryWithSkill(
      "Test input", skill_id, std::nullopt);

  run_loop.Run();

  // Verify model remained the same
  EXPECT_EQ(conversation_handler_->GetCurrentModel().key, current_model);
}

struct SkillImageUploadScenario {
  const char* test_name;
  const char* starting_model;
  std::optional<const char*> skill_pinned_model;
  const char* expected_final_model_key;
  bool expects_model_change_during_submit;
  bool expects_vision_model_switch_request;
};

class ConversationHandlerSkillImageUploadTest
    : public ConversationHandlerUnitTest,
      public testing::WithParamInterface<SkillImageUploadScenario> {
 public:
  ConversationHandlerSkillImageUploadTest() {
    scoped_feature_list_.InitAndEnableFeatureWithParameters(
        features::kAIChat,
        {{features::kAIModelsVisionDefaultKey.name, kChatAutomaticModelKey}});
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// Covers model resolution and file plumbing when a skill submission carries
// an image attachment. Each case starts on a specific model and may have a
// pinned skill model; the test asserts the final model key and whether a
// ChangeModel call fired during submit.
TEST_P(ConversationHandlerSkillImageUploadTest, ResolvesModelAndPlumbsImage) {
  const auto& test_params = GetParam();
  conversation_handler_->associated_content_manager()->ClearContent();

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  // Force a deterministic starting model.
  base::RunLoop setup_loop;
  EXPECT_CALL(client, OnModelDataChanged)
      .WillOnce(testing::InvokeWithoutArgs(&setup_loop, &base::RunLoop::Quit));
  conversation_handler_->ChangeModel(test_params.starting_model);
  setup_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  conversation_handler_->SetEngineForTesting(
      std::make_unique<NiceMock<MockEngineConsumer>>());
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Add a skill to prefs
  std::optional<std::string> pinned;
  if (test_params.skill_pinned_model) {
    pinned = std::string(*test_params.skill_pinned_model);
  }
  prefs::AddSkillToPrefs("describe", "Describe what you see in this image",
                         pinned, prefs_);
  auto skills = prefs::GetSkillsFromPrefs(prefs_);
  ASSERT_EQ(skills.size(), 1u);
  std::string skill_id = skills[0]->id;

  base::RunLoop run_loop;

  // Model change notification expectations during submit.
  EXPECT_CALL(client, OnModelDataChanged)
      .Times(test_params.expects_model_change_during_submit ? 1 : 0);
  EXPECT_CALL(client, OnVisionModelSwitchChanged(testing::Optional(
                          std::string(kChatAutomaticModelKey))))
      .Times(test_params.expects_vision_model_switch_request ? 1 : 0);

  // Mock successful response. AtMost(1) because a ChangeModel inside submit
  // replaces the mock engine, in which case the original mock never fires
  // (see VisionModelSwitchOnScreenshots for the same pattern).
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(testing::AtMost(1))
      .WillRepeatedly(testing::WithArg<7>(
          [](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewCompletionEvent(
                    mojom::CompletionEvent::New("I see a photo")),
                std::nullopt));
          }));

  // Quit once submission has reached the engine-call stage: by then the
  // human turn is in history and any expected model changes have fired.
  // Engine-independent so it works whether or not ChangeModel replaced the
  // engine mid-flight.
  EXPECT_CALL(client, OnAPIRequestInProgress(true))
      .WillOnce(
          testing::InvokeWithoutArgs(&run_loop, &base::RunLoop::QuitWhenIdle));
  EXPECT_CALL(client, OnAPIRequestInProgress(false))
      .Times(testing::AnyNumber());

  // Create uploaded files with an image
  auto uploaded_files = std::make_optional(
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kImage));

  conversation_handler_->SubmitHumanConversationEntryWithSkill(
      "/describe photo", skill_id, std::move(uploaded_files));

  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(&client);

  if (test_params.expects_vision_model_switch_request) {
    // Nothing is sent until the user accepts the switch to the vision model.
    EXPECT_FALSE(conversation_handler_->GetCurrentModel().vision_support);
    EXPECT_TRUE(conversation_handler_->GetConversationHistory().empty());

    base::RunLoop switch_loop;
    EXPECT_CALL(client, OnModelDataChanged)
        .WillOnce(
            testing::InvokeWithoutArgs(&switch_loop, &base::RunLoop::Quit));
    conversation_handler_->RespondToVisionModelSwitch(
        mojom::VisionModelSwitchDecision::kSwitch);
    switch_loop.Run();
  }

  // Verify final model resolution and that vision support is guaranteed.
  EXPECT_EQ(conversation_handler_->GetCurrentModel().key,
            test_params.expected_final_model_key);
  EXPECT_TRUE(conversation_handler_->GetCurrentModel().vision_support);

  // Verify conversation history contains both skill data and uploaded files.
  // When ChangeModel replaces the engine mid-submit, the assistant turn
  // never completes, so only the human turn is present in those cases.
  const auto& history = conversation_handler_->GetConversationHistory();
  const size_t expected_size =
      test_params.expects_model_change_during_submit ||
              test_params.expects_vision_model_switch_request
          ? 1u
          : 2u;
  ASSERT_EQ(history.size(), expected_size);
  EXPECT_EQ(history[0]->text, "/describe photo");
  ASSERT_TRUE(history[0]->skill);
  EXPECT_EQ(history[0]->skill->shortcut, "describe");
  EXPECT_EQ(history[0]->skill->prompt, "Describe what you see in this image");
  ASSERT_TRUE(history[0]->uploaded_files);
  ASSERT_EQ(history[0]->uploaded_files->size(), 1u);
  EXPECT_EQ(history[0]->uploaded_files->at(0)->type,
            mojom::UploadedFileType::kImage);
}

INSTANTIATE_TEST_SUITE_P(
    All,
    ConversationHandlerSkillImageUploadTest,
    testing::Values(
        // Unmodeled skill + image, starting non-vision: ask to switch.
        SkillImageUploadScenario{"UnmodeledFromNonVision", kNonVisionModelKey,
                                 std::nullopt, kChatAutomaticModelKey, false,
                                 true},
        // Unmodeled skill + image, already on vision: no switch.
        SkillImageUploadScenario{"UnmodeledFromVision", kChatAutomaticModelKey,
                                 std::nullopt, kChatAutomaticModelKey, false,
                                 false},
        // Pinned non-vision + image, on vision: switch to the pin, then ask
        // to switch.
        SkillImageUploadScenario{"PinnedNonVisionFromVision",
                                 kChatAutomaticModelKey, kNonVisionModelKey,
                                 kChatAutomaticModelKey, true, true},
        // Pinned non-vision + image, on non-vision: ask to switch.
        SkillImageUploadScenario{"PinnedNonVisionFromNonVision",
                                 kNonVisionModelKey, kNonVisionModelKey,
                                 kChatAutomaticModelKey, false, true},
        // Pinned vision equals current + image: no switch.
        SkillImageUploadScenario{"PinnedVisionEqualsCurrent",
                                 kChatAutomaticModelKey, kChatAutomaticModelKey,
                                 kChatAutomaticModelKey, false, false},
        // Pinned vision different from current + image: switch to pin once.
        SkillImageUploadScenario{"PinnedVisionDifferentFromCurrent",
                                 kNonVisionModelKey, kChatAutomaticModelKey,
                                 kChatAutomaticModelKey, true, false}),
    [](const testing::TestParamInfo<SkillImageUploadScenario>& info) {
      return std::string(info.param.test_name);
    });

TEST_F(ConversationHandlerUnitTest,
       SubmitHumanConversationEntryWithSkill_PdfFileNoVisionSwitch) {
  // Non-image uploads (e.g. PDFs) should be plumbed through to the turn but
  // must not trigger a vision auto-switch even when starting on a non-vision
  // model.
  conversation_handler_->associated_content_manager()->ClearContent();

  base::RunLoop loop_for_change_model;
  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnModelDataChanged)
      .WillOnce(testing::InvokeWithoutArgs(&loop_for_change_model,
                                           &base::RunLoop::Quit));
  conversation_handler_->ChangeModel(kNonVisionModelKey);
  loop_for_change_model.Run();
  testing::Mock::VerifyAndClearExpectations(&client);
  conversation_handler_->SetEngineForTesting(
      std::make_unique<NiceMock<MockEngineConsumer>>());
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  ASSERT_FALSE(conversation_handler_->GetCurrentModel().vision_support);

  // Add a skill to prefs
  prefs::AddSkillToPrefs("summarize", "Summarize the attached document",
                         std::nullopt /* model */, prefs_);
  auto skills = prefs::GetSkillsFromPrefs(prefs_);
  ASSERT_EQ(skills.size(), 1u);
  std::string skill_id = skills[0]->id;

  base::RunLoop run_loop;

  // Model must not change for a non-image upload.
  EXPECT_CALL(client, OnModelDataChanged).Times(0);

  // Mock successful response
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::WithArg<7>(
          [&run_loop](EngineConsumer::GenerationCompletedCallback callback) {
            std::move(callback).Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewCompletionEvent(
                    mojom::CompletionEvent::New("Summary")),
                std::nullopt));
            run_loop.QuitWhenIdle();
          }));

  // Create uploaded files with a PDF
  auto uploaded_files = std::make_optional(
      CreateSampleUploadedFiles(1, mojom::UploadedFileType::kPdf));

  conversation_handler_->SubmitHumanConversationEntryWithSkill(
      "/summarize report", skill_id, std::move(uploaded_files));

  run_loop.Run();

  // Model stayed put — no vision switch for non-image uploads.
  EXPECT_EQ(conversation_handler_->GetCurrentModel().key, kNonVisionModelKey);
  EXPECT_FALSE(conversation_handler_->GetCurrentModel().vision_support);

  // Verify conversation history contains both skill data and uploaded files
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(history[0]->text, "/summarize report");
  ASSERT_TRUE(history[0]->skill);
  EXPECT_EQ(history[0]->skill->shortcut, "summarize");
  EXPECT_EQ(history[0]->skill->prompt, "Summarize the attached document");
  ASSERT_TRUE(history[0]->uploaded_files);
  ASSERT_EQ(history[0]->uploaded_files->size(), 1u);
  EXPECT_EQ(history[0]->uploaded_files->at(0)->type,
            mojom::UploadedFileType::kPdf);
}

TEST_F(ConversationHandlerUnitTest, PermissionChallenge) {
  // Test that if a ToolUseEvent already has a permission_challenge that hasn't
  // been granted, tool execution is halted at that tool.
  // Afterwards, test that execution continues when permission is granted.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  auto tool2 =
      std::make_unique<NiceMock<MockTool>>("test_tool2", "Test tool 2");

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop run_loop;
  // Engine returns tool use event with permission challenge already set
  // (simulating server alignment check blocking the tool)
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                auto tool_use = mojom::ToolUseEvent::New(
                    "test_tool", "tool_id_1", "{\"input\":\"test1\"}",
                    std::nullopt, std::nullopt,
                    mojom::PermissionChallenge::New(
                        "Server determined this tool use "
                        "is off-topic",  // assessment
                        std::nullopt,    // plan
                        std::nullopt,    // title
                        std::nullopt,    // description
                        std::nullopt, /*supports_allow_session=*/false),
                    false);
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        std::move(tool_use)),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                auto tool_use = mojom::ToolUseEvent::New(
                    "test_tool2", "tool_id_2", "{\"input\":\"test2\"}",
                    std::nullopt, std::nullopt, nullptr, false);
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        std::move(tool_use)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  // Tool should NOT be called since permission challenge is blocking
  EXPECT_CALL(*tool1, UseTool).Times(0);
  EXPECT_CALL(*tool2, UseTool).Times(0);

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify the tool use event exists with permission challenge
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  auto& assistant_entry = history.back();
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  ASSERT_EQ(events.size(), 2u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  auto& tool_event = events[0]->get_tool_use_event();
  EXPECT_FALSE(tool_event->output.has_value());  // No output yet
  ASSERT_TRUE(tool_event->permission_challenge);
  EXPECT_EQ(tool_event->permission_challenge->assessment,
            "Server determined this tool use is off-topic");

  // Setup tool responses
  base::RunLoop second_loop;

  testing::Sequence seq;
  // Tool1 should be called after permission is granted
  EXPECT_CALL(*tool1, UseTool(StrEq("{\"input\":\"test1\"}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::move(callback).Run(
            CreateContentBlocksForText("Weather in New York: 72°F"), {});
      }));

  // Tool2 should be called automatically after tool1 completes
  EXPECT_CALL(*tool2, UseTool(StrEq("{\"input\":\"test2\"}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::move(callback).Run(CreateContentBlocksForText("Result from tool2"),
                                {});
      }));

  // Expect final generation to be triggered after both tools complete
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce([&second_loop]() { second_loop.Quit(); });

  // The tool is told which challenge the user answered, so it can tell the
  // server's alignment check from one of its own.
  EXPECT_CALL(*tool1,
              UserPermissionGranted(
                  StrEq("tool_id_1"),
                  testing::Field(
                      &mojom::PermissionChallenge::assessment,
                      testing::Optional(StrEq("Server determined this tool use "
                                              "is off-topic")))));

  // User approves permission
  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowOnce);
  second_loop.Run();

  // Verify both tools were executed and have outputs
  const auto& history_after = conversation_handler_->GetConversationHistory();
  ASSERT_GE(history_after.size(), 2u);
  auto& assistant_entry_after = history_after[1];
  ASSERT_TRUE(assistant_entry_after->events.has_value());
  auto& events_after = assistant_entry_after->events.value();
  ASSERT_EQ(events_after.size(), 2u);

  // First tool should have output
  ASSERT_TRUE(events_after[0]->get_tool_use_event()->output.has_value());
  EXPECT_MOJOM_EQ(events_after[0]->get_tool_use_event()->output.value(),
                  CreateContentBlocksForText("Weather in New York: 72°F"));

  // Second tool should have output
  EXPECT_MOJOM_EQ(events_after[1]->get_tool_use_event()->output.value(),
                  CreateContentBlocksForText("Result from tool2"));

  // Permission challenge should be cleared after being granted
  EXPECT_FALSE(events_after[0]->get_tool_use_event()->permission_challenge);
}

TEST_F(ConversationHandlerUnitTest, PermissionChallenge_ToolReturnsChallenge) {
  // Test that when a tool's RequiresUserInteractionBeforeHandling returns
  // a permission challenge, tool execution is halted.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  // Create a tool that returns a permission challenge
  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");

  // Mock RequiresUserInteractionBeforeHandling to return a challenge
  ON_CALL(*tool1, RequiresUserInteractionBeforeHandling)
      .WillByDefault([](const mojom::ToolUseEvent& tool_use) {
        return std::variant<bool, mojom::PermissionChallengePtr>(
            mojom::PermissionChallenge::New(
                std::nullopt,                           // assessment
                "This tool needs to manage your tabs",  // plan
                std::nullopt,                           // title
                std::nullopt,                           // description
                std::nullopt, /*supports_allow_session=*/false));
      });

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop run_loop;

  // Engine returns tool use event without permission challenge
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool", "tool_id_1", "{\"param\":\"value\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  // Tool should NOT be called since permission challenge is in initial response
  EXPECT_CALL(*tool1, UseTool).Times(0);

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify the tool use event now has permission challenge
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  auto& assistant_entry = history.back();
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  ASSERT_EQ(events.size(), 1u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  auto& tool_event = events[0]->get_tool_use_event();
  EXPECT_FALSE(tool_event->output.has_value());  // No output yet
  ASSERT_TRUE(tool_event->permission_challenge);
  EXPECT_EQ(tool_event->permission_challenge->plan,
            "This tool needs to manage your tabs");
}

// Stages an assistant turn halted on |challenge|, as the tool loop would leave
// it while waiting for the user's answer.
void StageHaltedToolUse(ConversationHandler* conversation_handler,
                        const std::string& tool_name,
                        mojom::PermissionChallengePtr challenge) {
  std::vector<mojom::ConversationEntryEventPtr> events;
  events.push_back(mojom::ConversationEntryEvent::NewToolUseEvent(
      mojom::ToolUseEvent::New(tool_name, "tool_id_1", "{}", std::nullopt,
                               std::nullopt, std::move(challenge), false)));
  std::vector<mojom::ConversationTurnPtr> history;
  history.push_back(mojom::ConversationTurn::New(
      "assistant-turn", std::nullopt, mojom::CharacterType::ASSISTANT,
      mojom::ActionType::RESPONSE, "", std::nullopt, std::nullopt,
      std::move(events), base::Time::Now(), std::nullopt, std::nullopt, nullptr,
      false, std::nullopt, nullptr, std::vector<std::string>{}));
  conversation_handler->SetChatHistoryForTesting(std::move(history));
}

TEST_F(ConversationHandlerUnitTest,
       PermissionChallenge_ApprovedAfterToolIsGoneTellsTheModel) {
  // E.g. the tool was an older workspace's, and the new one is still loading.
  conversation_handler_->associated_content_manager()->ClearContent();
  StageHaltedToolUse(conversation_handler_.get(), "missing_tool",
                     mojom::PermissionChallenge::New(
                         std::nullopt, std::nullopt, /*title=*/std::nullopt,
                         std::nullopt, std::nullopt,
                         /*supports_allow_session=*/true));

  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowOnce);

  const auto& tool_use = conversation_handler_->GetConversationHistory()
                             .front()
                             ->events->front()
                             ->get_tool_use_event();
  ASSERT_TRUE(tool_use->output);
  EXPECT_MOJOM_EQ(
      *tool_use->output,
      CreateContentBlocksForText("The missing_tool tool is not available."));
}

class ConversationHandlerNewerWorkspaceUnitTest
    : public ConversationHandlerUnitTest,
      public testing::WithParamInterface<bool> {};

INSTANTIATE_TEST_SUITE_P(,
                         ConversationHandlerNewerWorkspaceUnitTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return info.param ? "ServerChallenge"
                                             : "ToolChallenge";
                         });

// The user was only asked about the workspace Leo was using at the time.
TEST_P(ConversationHandlerNewerWorkspaceUnitTest,
       PermissionChallenge_AsksAgainForANewerWorkspace) {
  const bool is_server_challenge = GetParam();
  std::vector<std::string> granted;
  std::vector<std::string> used;
  NiceMock<MockAssociatedContent> older;
  older.SetOrigin(url::Origin::Create(GURL("https://older.example")));
  NiceMock<MockAssociatedContent> newer;
  newer.SetOrigin(url::Origin::Create(GURL("https://newer.example")));
  for (auto* workspace : {&older, &newer}) {
    workspace->SetContentType(mojom::ContentType::Workspace);
    const std::string origin = workspace->GetOrigin().Serialize();
    ON_CALL(*workspace, GetContentTools)
        .WillByDefault(
            [&granted, &used,
             origin](AssociatedContentDelegate::GetContentToolsCallback cb) {
              auto tool = std::make_unique<NiceMock<MockTool>>("edit");
              ON_CALL(*tool, GetPermissionChallengeDescription)
                  .WillByDefault(testing::Return(origin));
              ON_CALL(*tool, RequiresUserInteractionBeforeHandling)
                  .WillByDefault(
                      [&granted, origin](const mojom::ToolUseEvent&)
                          -> std::variant<bool, mojom::PermissionChallengePtr> {
                        if (std::ranges::contains(granted, origin)) {
                          return false;
                        }
                        auto challenge = mojom::PermissionChallenge::New();
                        challenge->description = origin;
                        challenge->supports_allow_session = true;
                        return challenge;
                      });
              ON_CALL(*tool, UserPermissionGranted)
                  .WillByDefault(
                      [&granted, origin] { granted.push_back(origin); });
              ON_CALL(*tool, UseTool).WillByDefault([&used, origin] {
                used.push_back(origin);
              });
              std::vector<std::unique_ptr<Tool>> tools;
              tools.push_back(std::move(tool));
              std::move(cb).Run(std::move(tools));
            });
  }

  auto* manager = conversation_handler_->associated_content_manager();
  manager->ClearContent();
  manager->AddContent(&older);
  EXPECT_CALL(*static_cast<MockEngineConsumer*>(
                  conversation_handler_->GetEngineForTesting()),
              GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [&](EngineConsumer::GenerationDataCallback callback) {
                auto tool_use = mojom::ToolUseEvent::New(
                    "edit", "tool_id_1", "{}", std::nullopt, std::nullopt,
                    nullptr, false);
                if (is_server_challenge) {
                  tool_use->permission_challenge =
                      mojom::PermissionChallenge::New();
                  tool_use->permission_challenge->assessment = "Off-topic";
                }
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        std::move(tool_use)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));
  conversation_handler_->SubmitHumanConversationEntry("Edit it", std::nullopt);

  auto challenge = [&]() -> const mojom::PermissionChallenge* {
    const auto& history = conversation_handler_->GetConversationHistory();
    if (history.size() < 2u) {
      return nullptr;
    }
    return history[1]
        ->events->front()
        ->get_tool_use_event()
        ->permission_challenge.get();
  };
  ASSERT_TRUE(base::test::RunUntil([&] {
    return challenge() && challenge()->description == "https://older.example";
  }));

  // The prompt can still be answered while the task is paused.
  conversation_handler_->PauseTask();
  manager->AddContent(&newer);
  auto replaced_challenge = challenge()->Clone();
  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowSession);
  EXPECT_NE(*replaced_challenge, *challenge());
  // E.g. the second click of a double click.
  conversation_handler_->ProcessPermissionChallenge(
      "tool_id_1", std::move(replaced_challenge),
      mojom::PermissionChallengeDecision::kAllowSession);
  EXPECT_THAT(granted, testing::IsEmpty());
  EXPECT_THAT(used, testing::IsEmpty());
  ASSERT_TRUE(challenge());
  EXPECT_EQ(challenge()->description, "https://newer.example");
  EXPECT_EQ(challenge()->assessment.has_value(), is_server_challenge);
  base::test::TestFuture<std::vector<mojom::ToolInfoPtr>> infos;
  manager->GetToolInfos(newer.uuid(), infos.GetCallback());
  ASSERT_EQ(1u, infos.Get().size());
  EXPECT_NE(mojom::ToolPermission::kAllowSession, infos.Get()[0]->permission);

  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowOnce);
  EXPECT_THAT(granted, testing::ElementsAre("https://newer.example"));
  conversation_handler_->ResumeTask();
  EXPECT_THAT(used, testing::ElementsAre("https://newer.example"));
}

TEST_F(ConversationHandlerUnitTest, PermissionChallenge_UserAllowsForSession) {
  NiceMock<MockAssociatedContent> content;
  content.SetUrl(GURL("https://example.com/cart"));
  ON_CALL(content, GetContentTools)
      .WillByDefault([](AssociatedContentDelegate::GetContentToolsCallback cb) {
        std::vector<std::unique_ptr<Tool>> tools;
        tools.push_back(std::make_unique<NiceMock<MockTool>>("cancel_cart"));
        std::move(cb).Run(std::move(tools));
      });
  auto* manager = conversation_handler_->associated_content_manager();
  manager->AddContent(&content);
  base::test::TestFuture<void> loaded;
  manager->UpdateToolsForNewGenerationLoop(loaded.GetCallback());
  ASSERT_TRUE(loaded.Wait());

  StageHaltedToolUse(conversation_handler_.get(), "cancel_cart",
                     mojom::PermissionChallenge::New(
                         std::nullopt, std::nullopt, /*title=*/std::nullopt,
                         std::nullopt, std::nullopt,
                         /*supports_allow_session=*/true));

  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowSession);

  base::test::TestFuture<std::vector<mojom::ToolInfoPtr>> infos;
  manager->GetToolInfos(content.uuid(), infos.GetCallback());
  ASSERT_EQ(1u, infos.Get().size());
  EXPECT_EQ(mojom::ToolPermission::kAllowSession, infos.Get()[0]->permission);
}

TEST_F(ConversationHandlerUnitTest,
       PermissionChallenge_DenyCannotBeReansweredWithAllowSession) {
  // A denial leaves permission_challenge in place so the UI can keep showing
  // what was refused, so a second decision for the same tool use must be
  // rejected on the output instead. Otherwise the untrusted frame can follow
  // the user's Deny with kAllowSession and win a standing session permission
  // for the tool just refused. The gated pipe is no defence here: the denying
  // click is itself the transient user activation the filter requires.
  NiceMock<MockAssociatedContent> content;
  content.SetUrl(GURL("https://example.com/cart"));
  ON_CALL(content, GetContentTools)
      .WillByDefault([](AssociatedContentDelegate::GetContentToolsCallback cb) {
        std::vector<std::unique_ptr<Tool>> tools;
        tools.push_back(std::make_unique<NiceMock<MockTool>>("cancel_cart"));
        std::move(cb).Run(std::move(tools));
      });
  auto* manager = conversation_handler_->associated_content_manager();
  manager->AddContent(&content);
  base::test::TestFuture<void> loaded;
  manager->UpdateToolsForNewGenerationLoop(loaded.GetCallback());
  ASSERT_TRUE(loaded.Wait());

  StageHaltedToolUse(conversation_handler_.get(), "cancel_cart",
                     mojom::PermissionChallenge::New(
                         std::nullopt, std::nullopt, /*title=*/std::nullopt,
                         std::nullopt, std::nullopt,
                         /*supports_allow_session=*/true));

  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kDeny);

  // The denial is recorded as output, and the challenge is kept for the UI.
  const auto& denied_history = conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(denied_history.empty());
  ASSERT_TRUE(denied_history.back()->events.has_value());
  ASSERT_FALSE(denied_history.back()->events->empty());
  auto* denied_tool_event =
      denied_history.back()->events.value()[0]->get_tool_use_event().get();
  ASSERT_TRUE(denied_tool_event->output.has_value());
  EXPECT_TRUE(denied_tool_event->permission_challenge);

  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowSession);

  base::test::TestFuture<std::vector<mojom::ToolInfoPtr>> infos;
  manager->GetToolInfos(content.uuid(), infos.GetCallback());
  ASSERT_EQ(1u, infos.Get().size());
  EXPECT_EQ(mojom::ToolPermission::kAsk, infos.Get()[0]->permission);
}

TEST_F(ConversationHandlerUnitTest,
       PermissionChallenge_AllowSessionNeedsTheChallengeToOfferIt) {
  // The server's alignment check is shown however the user answered before, so
  // a client asking to stop being asked records nothing.
  NiceMock<MockAssociatedContent> content;
  content.SetUrl(GURL("https://example.com/cart"));
  ON_CALL(content, GetContentTools)
      .WillByDefault([](AssociatedContentDelegate::GetContentToolsCallback cb) {
        std::vector<std::unique_ptr<Tool>> tools;
        tools.push_back(std::make_unique<NiceMock<MockTool>>("cancel_cart"));
        std::move(cb).Run(std::move(tools));
      });
  auto* manager = conversation_handler_->associated_content_manager();
  manager->AddContent(&content);
  base::test::TestFuture<void> loaded;
  manager->UpdateToolsForNewGenerationLoop(loaded.GetCallback());
  ASSERT_TRUE(loaded.Wait());

  StageHaltedToolUse(conversation_handler_.get(), "cancel_cart",
                     mojom::PermissionChallenge::New(
                         "Off-topic", std::nullopt, /*title=*/std::nullopt,
                         std::nullopt, std::nullopt,
                         /*supports_allow_session=*/false));

  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowSession);

  base::test::TestFuture<std::vector<mojom::ToolInfoPtr>> infos;
  manager->GetToolInfos(content.uuid(), infos.GetCallback());
  ASSERT_EQ(1u, infos.Get().size());
  EXPECT_EQ(mojom::ToolPermission::kAsk, infos.Get()[0]->permission);
}

// The same holds for an answer the user gives through the UI: it names the
// response it was given for, and is dropped if that is no longer the latest.
TEST_F(ConversationHandlerUnitTest,
       ToolUse_UserAnswerForSupersededResponseIsDropped) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  // The tool waits for the user to provide its output.
  ON_CALL(*tool, RequiresUserInteractionBeforeHandling)
      .WillByDefault([](const mojom::ToolUseEvent&) {
        return std::variant<bool, mojom::PermissionChallengePtr>(true);
      });
  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool->GetWeakPtr());
    return tools;
  });

  // Each response asks for the same tool use, with the same ID.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(2)
      .WillRepeatedly(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("test_tool", "tool_id_1", "{}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
              })));

  conversation_handler_->SubmitHumanConversationEntry("First", std::nullopt);
  ASSERT_TRUE(base::test::RunUntil([&] {
    const auto& history = conversation_handler_->GetConversationHistory();
    return history.size() == 2u && history.back()->events.has_value() &&
           !history.back()->events->empty();
  }));
  const std::string first_response_uuid =
      conversation_handler_->GetConversationHistory().back()->uuid.value();

  // The user stops the first response and sends another message.
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(base::DoNothing());
  conversation_handler_->SubmitHumanConversationEntry("Second", std::nullopt);
  ASSERT_TRUE(base::test::RunUntil([&] {
    const auto& history = conversation_handler_->GetConversationHistory();
    return history.size() >= 3u &&
           history.back()->uuid != first_response_uuid &&
           history.back()->events.has_value() &&
           !history.back()->events->empty();
  }));

  // An answer given for the first response arrives late.
  std::vector<mojom::ContentBlockPtr> stale;
  stale.push_back(mojom::ContentBlock::NewTextContentBlock(
      mojom::TextContentBlock::New("stale")));
  conversation_handler_->RespondToToolUseRequest(
      first_response_uuid, "tool_id_1", std::move(stale), {});

  const auto& events =
      conversation_handler_->GetConversationHistory().back()->events.value();
  ASSERT_EQ(events.size(), 1u);
  EXPECT_FALSE(events[0]->get_tool_use_event()->output.has_value());
}

// A tool's output arriving after the user stopped its response and sent
// another message belongs to the old response. A later response reusing the
// same tool use ID must not receive it.
TEST_F(ConversationHandlerUnitTest,
       ToolUse_OutputAfterResponseSupersededIsDropped) {
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool->GetWeakPtr());
    return tools;
  });

  // Each response asks for the same tool use, with the same ID.
  auto respond_with_tool_use =
      [](EngineConsumer::GenerationDataCallback callback) {
        callback.Run(EngineConsumer::GenerationResultData(
            mojom::ConversationEntryEvent::NewToolUseEvent(
                mojom::ToolUseEvent::New("test_tool", "tool_id_1", "{}",
                                         std::nullopt, std::nullopt, nullptr,
                                         false)),
            std::nullopt));
      };
  auto complete = [](EngineConsumer::GenerationCompletedCallback callback) {
    std::move(callback).Run(base::ok(EngineConsumer::GenerationResultData(
        mojom::ConversationEntryEvent::NewCompletionEvent(
            mojom::CompletionEvent::New("")),
        std::nullopt)));
  };
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(2)
      .WillRepeatedly(testing::DoAll(testing::WithArg<6>(respond_with_tool_use),
                                     testing::WithArg<7>(complete)));

  // The tool holds on to each callback rather than answering.
  std::vector<Tool::UseToolCallback> callbacks;
  EXPECT_CALL(*tool, UseTool)
      .Times(2)
      .WillRepeatedly(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        callbacks.push_back(std::move(callback));
      }));

  conversation_handler_->SubmitHumanConversationEntry("First", std::nullopt);
  ASSERT_TRUE(base::test::RunUntil([&] { return callbacks.size() == 1u; }));

  // The user stops the first response and sends another message.
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(base::DoNothing());
  conversation_handler_->SubmitHumanConversationEntry("Second", std::nullopt);
  ASSERT_TRUE(base::test::RunUntil([&] { return callbacks.size() == 2u; }));

  // The first response's output arrives late.
  std::move(callbacks[0]).Run(CreateContentBlocksForText("stale"), {});

  const auto& history = conversation_handler_->GetConversationHistory();
  const auto& events = history.back()->events.value();
  ASSERT_EQ(events.size(), 1u);
  EXPECT_FALSE(events[0]->get_tool_use_event()->output.has_value());
}

TEST_F(ConversationHandlerUnitTest, PermissionChallenge_UserDeniesPermission) {
  // Test that when user denies permission, a denial response is sent to the
  // engine and pending tool requests are not processed.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("tool1", "Tool 1");
  auto tool2 = std::make_unique<NiceMock<MockTool>>("tool2", "Tool 2");

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  // Tool1 requires permission
  EXPECT_CALL(*tool1, RequiresUserInteractionBeforeHandling).Times(0);

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop first_loop;
  testing::Sequence seq;

  // Engine returns two tool use events
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // First tool use
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "tool1", "tool_id_1", "{}", std::nullopt,
                            std::nullopt,
                            mojom::PermissionChallenge::New(
                                "Server determined this tool use "
                                "is off-topic",  // assessment
                                std::nullopt,    // plan
                                std::nullopt,    // title
                                std::nullopt,    // description
                                std::nullopt, /*supports_allow_session=*/false),
                            false)),
                    std::nullopt));
                // Second tool use
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("tool2", "tool_id_2", "{}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                first_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Test", std::nullopt);
  first_loop.Run();

  // Verify first tool has permission challenge, second tool has no output yet
  const auto& history_before = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history_before.size(), 2u);
  auto& assistant_before = history_before.back();
  ASSERT_TRUE(assistant_before->events.has_value());
  auto& events_before = assistant_before->events.value();
  ASSERT_EQ(events_before.size(), 2u);
  EXPECT_TRUE(events_before[0]->get_tool_use_event()->permission_challenge);
  EXPECT_FALSE(events_before[0]->get_tool_use_event()->output.has_value());
  EXPECT_FALSE(events_before[1]->get_tool_use_event()->permission_challenge);
  EXPECT_FALSE(events_before[1]->get_tool_use_event()->output.has_value());

  base::RunLoop second_loop;
  // Engine should be called with the denial response
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce([&second_loop]() { second_loop.Quit(); });

  // Neither tool should be called
  EXPECT_CALL(*tool1, UseTool).Times(0);
  EXPECT_CALL(*tool2, UseTool).Times(0);

  // User denies permission
  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kDeny);
  second_loop.Run();

  // Verify first tool has denial output, second tool was not processed
  const auto& history_after = conversation_handler_->GetConversationHistory();
  ASSERT_GE(history_after.size(), 2u);
  auto& assistant_after = history_after[1];
  ASSERT_TRUE(assistant_after->events.has_value());
  auto& events_after = assistant_after->events.value();
  ASSERT_EQ(events_after.size(), 2u);
  // First tool should have denial output
  ASSERT_TRUE(events_after[0]->get_tool_use_event()->output.has_value());
  auto& output = events_after[0]->get_tool_use_event()->output.value();
  EXPECT_MOJOM_EQ(output, CreateContentBlocksForText(
                              "Permission to use this tool with these "
                              "arguments was denied by the user."));
  EXPECT_FALSE(events_after[1]->get_tool_use_event()->output.has_value());
}

TEST_F(ConversationHandlerUnitTest,
       PermissionChallenge_ServerThenClientChallenge) {
  // Test that a tool can provide a client-side challenge after a server-side
  // challenge has been granted. This verifies the two-gate system:
  // Gate 1: Check existing permission_challenge from server
  // Gate 2: Check if tool requires interaction (after Gate 1 is cleared)
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");

  // Tool will return a client-side permission challenge when called
  ON_CALL(*tool1, RequiresUserInteractionBeforeHandling)
      .WillByDefault([](const mojom::ToolUseEvent& tool_use) {
        return std::variant<bool, mojom::PermissionChallengePtr>(
            mojom::PermissionChallenge::New(
                std::nullopt,  // assessment
                "Client-side: This tool needs to access your tabs",  // plan
                std::nullopt,                                        // title
                std::nullopt,  // description
                std::nullopt, /*supports_allow_session=*/false));
      });

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop first_loop;
  testing::Sequence seq;

  // Engine returns tool use event with server-side permission challenge
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                auto tool_use = mojom::ToolUseEvent::New(
                    "test_tool", "tool_id_1", "{\"param\":\"value\"}",
                    std::nullopt, std::nullopt,
                    mojom::PermissionChallenge::New(
                        "Server-side: This tool use needs alignment check",
                        std::nullopt, /*title=*/std::nullopt, std::nullopt,
                        std::nullopt,
                        /*supports_allow_session=*/false),
                    false);
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        std::move(tool_use)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                first_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Test", std::nullopt);
  first_loop.Run();

  // Verify Gate 1: Server permission challenge is present
  const auto& history_after_gate1 =
      conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(history_after_gate1.empty());
  ASSERT_TRUE(history_after_gate1.back()->events.has_value());
  ASSERT_FALSE(history_after_gate1.back()->events->empty());
  auto* tool_event_gate1 =
      history_after_gate1.back()->events.value()[0]->get_tool_use_event().get();
  ASSERT_TRUE(tool_event_gate1->permission_challenge);
  EXPECT_EQ(tool_event_gate1->permission_challenge->assessment,
            "Server-side: This tool use needs alignment check");

  // User approves server-side challenge
  // This should triggerRequiresUserInteractionBeforeHandling and get a new
  // client-side challenge.
  base::RunLoop second_loop;
  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowOnce);

  // Verify Gate 2: Client permission challenge is now present
  const auto& history_after_gate2 =
      conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(history_after_gate2.empty());
  ASSERT_TRUE(history_after_gate2.back()->events.has_value());
  ASSERT_FALSE(history_after_gate2.back()->events->empty());
  auto* tool_event_gate2 =
      history_after_gate2.back()->events.value()[0]->get_tool_use_event().get();
  ASSERT_TRUE(tool_event_gate2->permission_challenge);
  EXPECT_EQ(tool_event_gate2->permission_challenge->plan,
            "Client-side: This tool needs to access your tabs");
  EXPECT_FALSE(tool_event_gate2->output.has_value());

  // Setup tool to return result when called
  EXPECT_CALL(*tool1, UseTool)
      .WillOnce(
          [](const std::string& input_json, Tool::UseToolCallback callback) {
            std::move(callback).Run(
                CreateContentBlocksForText("Tool executed successfully"), {});
          });

  ON_CALL(*tool1, RequiresUserInteractionBeforeHandling)
      .WillByDefault([](const mojom::ToolUseEvent& tool_use) { return false; });

  // Final generation after tool completes
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce([&second_loop]() { second_loop.Quit(); });

  // User approves client-side challenge - tool should now execute
  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowOnce);
  second_loop.Run();

  // Verify tool executed and both permission challenges are cleared
  const auto& final_history = conversation_handler_->GetConversationHistory();
  ASSERT_GE(final_history.size(), 2u);
  auto& final_assistant = final_history[1];
  ASSERT_TRUE(final_assistant->events.has_value());
  auto& final_events = final_assistant->events.value();
  ASSERT_EQ(final_events.size(), 1u);
  auto* final_tool_event = final_events[0]->get_tool_use_event().get();

  // Permission challenge should be cleared
  EXPECT_FALSE(final_tool_event->permission_challenge);

  // Tool should have executed successfully
  ASSERT_TRUE(final_tool_event->output.has_value());
  EXPECT_MOJOM_EQ(final_tool_event->output.value(),
                  CreateContentBlocksForText("Tool executed successfully"));
}

TEST_F(ConversationHandlerUnitTest,
       PermissionChallenge_ServerChallengeDecoratedWithToolDescription) {
  // A PermissionChallenge raised by the server's alignment check only knows
  // the raw tool name, so it can't provide a human-readable `description`
  // (e.g. naming a WebMCP tool and its origin instead of a mangled,
  // model-facing name). Verify that ConversationHandler asks the matching
  // Tool to fill in a description for such a challenge before showing it,
  // without ever calling RequiresUserInteractionBeforeHandling (Gate 2) or
  // UserPermissionGranted for it.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  ON_CALL(*tool1, GetPermissionChallengeDescription)
      .WillByDefault([](const mojom::ToolUseEvent& tool_use) {
        return "Brave AI would like to execute **thing** on "
               "**https://example.com**";
      });

  EXPECT_CALL(*tool1, RequiresUserInteractionBeforeHandling).Times(0);
  EXPECT_CALL(*tool1, UserPermissionGranted).Times(0);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop loop;
  // Engine returns tool use event with only a server-side permission
  // challenge (assessment only, no description - this is all oai_parsing.cc
  // ever sets).
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                auto tool_use = mojom::ToolUseEvent::New(
                    "test_tool", "tool_id_1", "{}", std::nullopt, std::nullopt,
                    mojom::PermissionChallenge::New(
                        "Server determined this tool use is off-topic",
                        std::nullopt, /*title=*/std::nullopt, std::nullopt,
                        std::nullopt,
                        /*supports_allow_session=*/false),
                    false);
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        std::move(tool_use)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Test", std::nullopt);
  loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(history.empty());
  ASSERT_TRUE(history.back()->events.has_value());
  ASSERT_FALSE(history.back()->events->empty());
  auto* tool_event =
      history.back()->events.value()[0]->get_tool_use_event().get();
  ASSERT_TRUE(tool_event->permission_challenge);
  // The server's assessment is preserved...
  EXPECT_EQ(tool_event->permission_challenge->assessment,
            "Server determined this tool use is off-topic");
  // ...and the Tool's description has been added to the same challenge.
  EXPECT_EQ(
      tool_event->permission_challenge->description,
      "Brave AI would like to execute **thing** on **https://example.com**");
}

TEST_F(ConversationHandlerUnitTest,
       PermissionChallenge_ServerChallengeDecoratedWithToolImplications) {
  // Granting a challenge the server's alignment check raised also grants
  // whatever the Tool's implications disclose. Verify that ConversationHandler
  // shows the Tool's implications on that challenge, and that the Tool is
  // told the user answered it with them.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  constexpr char kImplications[] = "Allowing this will send **page text**";
  ON_CALL(*tool1, GetPermissionChallengeImplications)
      .WillByDefault(
          [&](const mojom::ToolUseEvent& tool_use) { return kImplications; });
  EXPECT_CALL(*tool1, RequiresUserInteractionBeforeHandling).Times(0);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop loop;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                auto tool_use = mojom::ToolUseEvent::New(
                    "test_tool", "tool_id_1", "{}", std::nullopt, std::nullopt,
                    mojom::PermissionChallenge::New(
                        "Server determined this tool use is off-topic",
                        std::nullopt, /*title=*/std::nullopt, std::nullopt,
                        std::nullopt,
                        /*supports_allow_session=*/false),
                    false);
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        std::move(tool_use)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        mojom::ConversationEntryEvent::NewCompletionEvent(
                            mojom::CompletionEvent::New("")),
                        std::nullopt)));
                loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Test", std::nullopt);
  loop.Run();

  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_FALSE(history.empty());
  ASSERT_TRUE(history.back()->events.has_value());
  ASSERT_FALSE(history.back()->events->empty());
  auto* tool_event =
      history.back()->events.value()[0]->get_tool_use_event().get();
  ASSERT_TRUE(tool_event->permission_challenge);
  EXPECT_EQ(tool_event->permission_challenge->assessment,
            "Server determined this tool use is off-topic");
  EXPECT_EQ(tool_event->permission_challenge->implications, kImplications);

  testing::Mock::VerifyAndClearExpectations(tool1.get());
  EXPECT_CALL(*tool1, UserPermissionGranted(
                          "tool_id_1",
                          testing::Field(
                              &mojom::PermissionChallenge::implications,
                              testing::Optional(std::string(kImplications)))));
  AnswerPermissionChallenge(conversation_handler_.get(),
                            mojom::PermissionChallengeDecision::kAllowOnce);
  testing::Mock::VerifyAndClearExpectations(tool1.get());
}

TEST_F(ConversationHandlerUnitTest, OnTaskStateChanged_Paused) {
  // Test that when a ToolProvider is paused by the user, tools are not
  // executed and the tool loop waits for resumption.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  tool1->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop run_loop;

  // Engine returns tool use event
  // Also verify it's only called once and that no canned tool output is sent
  // when tool execution is paused.
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [&](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool", "tool_id_1", "{\"param\":\"value\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
                // Pause after receiving the tool use event
                mock_tool_provider_->SetIsPausedByUser(true);
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.Quit();
              })));

  // Tool should NOT be called since provider is paused
  EXPECT_CALL(*tool1, UseTool).Times(0);

  // Before generation, the task state represents no active task
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kNone);

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Since pause was called during generation, that should be the state
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kPaused);

  // Verify response with tool requests was added even though tool execution was
  // paused.
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  auto& assistant_entry = history.back();
  ASSERT_TRUE(assistant_entry->events.has_value());
  auto& events = assistant_entry->events.value();
  ASSERT_EQ(events.size(), 1u);
  ASSERT_TRUE(events[0]->is_tool_use_event());
  auto& tool_event = events[0]->get_tool_use_event();
  EXPECT_FALSE(tool_event->output.has_value());
}

TEST_F(ConversationHandlerUnitTest, OnTaskStateChanged_Resumed) {
  // Test that when unpaused, the tool loop resumes: tools execute and results
  // are sent to the engine
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  tool1->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop first_loop;
  base::RunLoop second_loop;
  testing::Sequence seq;

  // First generation returns tool use event
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [&](EngineConsumer::GenerationDataCallback callback) {
                // Pause after submitting
                mock_tool_provider_->SetIsPausedByUser(true);

                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool", "tool_id_1", "{\"param\":\"value\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                first_loop.QuitWhenIdle();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  first_loop.Run();

  // Since pause was called during generation, that should be the state
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kPaused);

  // Verify tool was not called yet
  const auto& history_paused = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history_paused.size(), 2u);
  ASSERT_TRUE(history_paused.back()->events.has_value());
  ASSERT_FALSE(history_paused.back()->events->empty());
  EXPECT_FALSE(history_paused.back()
                   ->events.value()[0]
                   ->get_tool_use_event()
                   ->output.has_value());

  // Setup tool to be called when resumed
  EXPECT_CALL(*tool1, UseTool(StrEq("{\"param\":\"value\"}"), _))
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Tool result")));
        std::move(callback).Run(std::move(result), {});
      }));

  // Second generation should be called after tool executes
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [&](EngineConsumer::GenerationDataCallback callback) {
                EXPECT_EQ(GetState()->tool_use_task_state,
                          mojom::TaskState::kRunning);

                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Final response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                second_loop.QuitWhenIdle();
              })));

  // Unpause and notify state changed (multiple times to verify only 1
  // resumption).
  mock_tool_provider_->SetIsPausedByUser(false);
  mock_tool_provider_->SetIsPausedByUser(false);
  mock_tool_provider_->SetIsPausedByUser(false);
  mock_tool_provider_->SetIsPausedByUser(false);
  second_loop.Run();

  // The task ended naturally, so the task state should represent no active task
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kNone);

  // Verify tool was executed and final response was generated
  const auto& history_final = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history_final.size(), 3u);
  EXPECT_EQ(history_final.back()->text, "Final response");

  // Verify tool output exists
  auto& tool_entry = history_final[1];
  ASSERT_TRUE(tool_entry->events.has_value());
  ASSERT_FALSE(tool_entry->events->empty());
  ASSERT_TRUE(
      tool_entry->events.value()[0]->get_tool_use_event()->output.has_value());
}

TEST_F(ConversationHandlerUnitTest,
       OnTaskStateChanged_ResumedDuringActiveResponse) {
  // Test that unpausing while the conversation handler has already started
  // sending the response doesn't cause duplicate responses or tool executions
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("tool1", "Tool 1");
  auto tool2 = std::make_unique<NiceMock<MockTool>>("tool2", "Tool 2");
  tool1->set_requires_user_interaction_before_handling(false);
  tool2->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    tools.push_back(tool2->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop first_loop;
  base::RunLoop second_loop;
  testing::Sequence seq;

  // First generation returns two tool use events
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [&](EngineConsumer::GenerationDataCallback callback) {
                // Pause during request
                mock_tool_provider_->SetIsPausedByUser(true);
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("tool1", "tool_id_1", "{}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("tool2", "tool_id_2", "{}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                first_loop.Quit();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  first_loop.Run();

  // Setup first tool to complete and unpause during its execution
  EXPECT_CALL(*tool1, UseTool(StrEq("{}"), _))
      .Times(1)
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([&](Tool::UseToolCallback callback) {
        // Pause and unpause before tool is completed to verify we don't
        // duplicate executing tools and responses.
        mock_tool_provider_->SetIsPausedByUser(true);
        mock_tool_provider_->SetIsPausedByUser(false);
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Tool 1 result")));
        std::move(callback).Run(std::move(result), {});
      }));

  // Setup second tool to execute (should happen exactly once)
  EXPECT_CALL(*tool2, UseTool(StrEq("{}"), _))
      .Times(1)
      .InSequence(seq)
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Tool 2 result")));
        std::move(callback).Run(std::move(result), {});
      }));

  // Final generation should be called exactly once
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(1)
      .InSequence(seq)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [&](EngineConsumer::GenerationDataCallback callback) {
                // Pause and unpause before any reponse is handled to verify
                // we don't duplicate the request with the tool output.
                mock_tool_provider_->SetIsPausedByUser(true);
                mock_tool_provider_->SetIsPausedByUser(false);
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Final response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                second_loop.QuitWhenIdle();
              })));

  // Unpause and start the tool loop
  mock_tool_provider_->SetIsPausedByUser(false);
  second_loop.Run();

  // Verify both tools were executed exactly once and final response generated
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 3u);
  EXPECT_EQ(history.back()->text, "Final response");

  // Verify both tools have output
  auto& tool_entry = history[1];
  ASSERT_TRUE(tool_entry->events.has_value());
  ASSERT_EQ(tool_entry->events->size(), 2u);
  EXPECT_TRUE(
      tool_entry->events.value()[0]->get_tool_use_event()->output.has_value());
  EXPECT_TRUE(
      tool_entry->events.value()[1]->get_tool_use_event()->output.has_value());
}

TEST_F(ConversationHandlerUnitTest, StopTask) {
  // Test that when a task is stopped, it cannot be resumed and tools are not
  // executed even if unpause is called.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 = std::make_unique<NiceMock<MockTool>>("test_tool", "Test tool");
  tool1->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());

  base::RunLoop run_loop;

  // Engine returns tool use event
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [&](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "test_tool", "tool_id_1", "{\"param\":\"value\"}",
                            std::nullopt, std::nullopt, nullptr, false)),
                    std::nullopt));
                // Pause during generation
                mock_tool_provider_->SetIsPausedByUser(true);
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  // Tool should NOT be called since task will be stopped
  EXPECT_CALL(*tool1, UseTool).Times(0);

  conversation_handler_->SubmitHumanConversationEntry("Test question",
                                                      std::nullopt);
  run_loop.Run();

  // Verify task is paused
  const auto& history_paused = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history_paused.size(), 2u);
  auto& assistant_entry_paused = history_paused.back();
  ASSERT_TRUE(assistant_entry_paused->events.has_value());
  ASSERT_FALSE(assistant_entry_paused->events->empty());
  EXPECT_FALSE(assistant_entry_paused->events.value()[0]
                   ->get_tool_use_event()
                   ->output.has_value());

  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kPaused);

  // Stop the task
  conversation_handler_->StopTask();

  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kStopped);

  // Try to resume - this should not execute the tool because the task was
  // stopped
  mock_tool_provider_->SetIsPausedByUser(true);
  mock_tool_provider_->SetIsPausedByUser(false);
  conversation_handler_->PauseTask();
  conversation_handler_->ResumeTask();
  EXPECT_EQ(GetState()->tool_use_task_state, mojom::TaskState::kStopped);

  // Verify tool still has no output and was never executed
  const auto& history_stopped = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history_stopped.size(), 2u);
  auto& assistant_entry_stopped = history_stopped.back();
  ASSERT_TRUE(assistant_entry_stopped->events.has_value());
  ASSERT_FALSE(assistant_entry_stopped->events->empty());
  EXPECT_FALSE(assistant_entry_stopped->events.value()[0]
                   ->get_tool_use_event()
                   ->output.has_value());
}

TEST_F(ConversationHandlerUnitTest,
       UpdateOrCreateLastAssistantEntry_ServerToolResult) {
  // Test that server tool results (with output) update the existing tool event.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  testing::NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());

  base::RunLoop run_loop;

  // Engine returns tool use request followed by tool result from server
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // First: tool request (with tool_name)
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "brave_web_search", "tool_id_1",
                            "{\"query\":\"weather\"}", std::nullopt,
                            std::nullopt, nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // Second: tool result (has output)
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "", "tool_id_1", "",
                            CreateWebSourcesOutput(1, {"weather"}),
                            std::vector<mojom::ToolArtifactPtr>(), nullptr,
                            true)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&run_loop](
                  EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  auto expected_tool_event =
      mojom::ConversationEntryEvent::NewToolUseEvent(mojom::ToolUseEvent::New(
          "brave_web_search", "tool_id_1", "{\"query\":\"weather\"}",
          CreateWebSourcesOutput(1, {"weather"}),
          std::vector<mojom::ToolArtifactPtr>(), nullptr, true));

  // UI should be notified when tool output is set
  EXPECT_CALL(untrusted_client, OnToolUseEventOutput(_, _))
      .WillOnce([&expected_tool_event](const std::string& turn_uuid,
                                       mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_MOJOM_EQ(tool_use_event,
                        expected_tool_event->get_tool_use_event());
      });

  conversation_handler_->SubmitHumanConversationEntry("What's the weather?",
                                                      std::nullopt);
  run_loop.Run();

  // Verify the tool event has the output
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  auto& assistant_entry = history.back();
  ASSERT_TRUE(assistant_entry->events.has_value());
  ASSERT_EQ(assistant_entry->events->size(), 1u);
  EXPECT_MOJOM_EQ(assistant_entry->events->at(0), expected_tool_event);
}

TEST_F(ConversationHandlerUnitTest,
       MaybeRespondToNextToolUseRequest_ServerToolOnly) {
  // Test that server-only tools don't trigger
  // PerformPostToolAssistantGeneration
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  base::RunLoop run_loop;

  // Engine returns server-side search tool with result
  // Since it's server-side, no post-tool generation should happen
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(1)  // Only the initial request, no post-tool generation
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // Tool request
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "brave_web_search", "tool_id_1",
                            "{\"query\":\"test\"}", std::nullopt, std::nullopt,
                            nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // Tool result from server
                auto output = CreateWebSourcesOutput(1, {"test"});
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New(
                            "", "tool_id_1", "", std::move(output),
                            std::vector<mojom::ToolArtifactPtr>(), nullptr,
                            true)),
                    std::nullopt));
              }),
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // Final completion from server
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("Server response")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&run_loop](
                  EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  conversation_handler_->SubmitHumanConversationEntry("Search test",
                                                      std::nullopt);
  run_loop.Run();

  // Verify completion was received but no additional generation was triggered
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(history.back()->text, "Server response");
}

TEST_F(ConversationHandlerUnitTest,
       MaybeRespondToNextToolUseRequest_ClientToolCompleted) {
  // Test that client tools trigger PerformPostToolAssistantGeneration
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto tool1 =
      std::make_unique<NiceMock<MockTool>>("weather_tool", "Get weather info");
  tool1->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(tool1->GetWeakPtr());
    return tools;
  });

  EXPECT_CALL(*tool1, UseTool(StrEq("{\"location\":\"NYC\"}"), _))
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::move(callback).Run(CreateContentBlocksForText("72 degrees"), {});
      }));

  base::RunLoop run_loop;

  // Expect TWO calls: initial request + post-tool generation
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(2)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                // Tool request for client tool
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewToolUseEvent(
                        mojom::ToolUseEvent::New("weather_tool", "tool_id_1",
                                                 "{\"location\":\"NYC\"}",
                                                 std::nullopt, std::nullopt,
                                                 nullptr, false)),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
              })))
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New(
                            "The weather in NYC is 72 degrees")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&run_loop](
                  EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  conversation_handler_->SubmitHumanConversationEntry("What's the weather?",
                                                      std::nullopt);
  run_loop.Run();

  // Verify both generations happened
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_GE(history.size(), 2u);
  EXPECT_EQ(history.back()->text, "The weather in NYC is 72 degrees");
}

TEST_F(ConversationHandlerUnitTest,
       MaybeRespondToNextToolUseRequest_MixedTools) {
  // Test that having both server and client tool requests in the same turn
  // triggers post-tool generation because the client tool needs processing.
  // Server returns: server tool request, client tool request, then server tool
  // result (all in first generation). Then client tool is executed locally,
  // followed by post-tool generation.
  conversation_handler_->associated_content_manager()->ClearContent();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  auto client_tool =
      std::make_unique<NiceMock<MockTool>>("weather_tool", "Get weather");
  client_tool->set_requires_user_interaction_before_handling(false);

  ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([&]() {
    std::vector<base::WeakPtr<Tool>> tools;
    tools.push_back(client_tool->GetWeakPtr());
    return tools;
  });

  testing::NiceMock<MockUntrustedConversationHandlerClient> untrusted_client(
      conversation_handler_.get());

  EXPECT_CALL(*client_tool, UseTool(StrEq("{\"location\":\"NYC\"}"), _))
      .WillOnce(testing::WithArg<1>([](Tool::UseToolCallback callback) {
        std::move(callback).Run(CreateContentBlocksForText("72 degrees"), {});
      }));

  // Build expected tool use events for verification
  auto expected_server_tool = mojom::ToolUseEvent::New(
      "brave_web_search", "tool_id_1", "{\"query\":\"NYC\"}",
      CreateWebSourcesOutput(1, {"NYC weather"}),
      std::vector<mojom::ToolArtifactPtr>(), nullptr, true);

  auto expected_client_tool = mojom::ToolUseEvent::New(
      "weather_tool", "tool_id_2", "{\"location\":\"NYC\"}",
      CreateContentBlocksForText("72 degrees"),
      std::vector<mojom::ToolArtifactPtr>(), nullptr, false);

  // Server tool result should trigger OnToolUseEventOutput
  EXPECT_CALL(untrusted_client, OnToolUseEventOutput(_, _))
      .WillOnce([&](const std::string& turn_uuid,
                    mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_MOJOM_EQ(tool_use_event, expected_server_tool);
      })
      // Client tool result also triggers OnToolUseEventOutput
      .WillOnce([&](const std::string& turn_uuid,
                    mojom::ToolUseEventPtr tool_use_event) {
        EXPECT_MOJOM_EQ(tool_use_event, expected_client_tool);
      });

  base::RunLoop run_loop;

  // Expect TWO calls because client tool is involved
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .Times(2)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>([](EngineConsumer::GenerationDataCallback
                                     callback) {
            // Server search tool request
            callback.Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewToolUseEvent(
                    mojom::ToolUseEvent::New(
                        "brave_web_search", "tool_id_1", "{\"query\":\"NYC\"}",
                        std::nullopt, std::nullopt, nullptr, false)),
                std::nullopt));
            // Client tool request (both requests in same turn)
            callback.Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewToolUseEvent(
                    mojom::ToolUseEvent::New(
                        "weather_tool", "tool_id_2", "{\"location\":\"NYC\"}",
                        std::nullopt, std::nullopt, nullptr, false)),
                std::nullopt));
            // Server tool result (server processed its own tool)
            auto output = CreateWebSourcesOutput(1, {"NYC weather"});
            callback.Run(EngineConsumer::GenerationResultData(
                mojom::ConversationEntryEvent::NewToolUseEvent(
                    mojom::ToolUseEvent::New(
                        "", "tool_id_1", "", std::move(output),
                        std::vector<mojom::ToolArtifactPtr>(), nullptr, true)),
                std::nullopt));
          }),
          testing::WithArg<7>(
              [](EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
              })))
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    mojom::ConversationEntryEvent::NewCompletionEvent(
                        mojom::CompletionEvent::New("NYC weather is 72F")),
                    std::nullopt));
              }),
          testing::WithArg<7>(
              [&run_loop](
                  EngineConsumer::GenerationCompletedCallback callback) {
                std::move(callback).Run(
                    base::ok(EngineConsumer::GenerationResultData(
                        nullptr, std::nullopt)));
                run_loop.QuitWhenIdle();
              })));

  conversation_handler_->SubmitHumanConversationEntry("What's NYC weather?",
                                                      std::nullopt);
  run_loop.Run();

  // Verify history: user + assistant (tools) + assistant (completion)
  const auto& history = conversation_handler_->GetConversationHistory();
  ASSERT_EQ(history.size(), 3u);

  // Entry 1: Assistant entry with tool events from first generation
  auto& tool_entry = history[1];
  ASSERT_TRUE(tool_entry->events.has_value());
  auto& tool_events = *tool_entry->events;
  ASSERT_EQ(tool_events.size(), 2u);
  ASSERT_TRUE(tool_events[0]->is_tool_use_event());
  EXPECT_MOJOM_EQ(tool_events[0]->get_tool_use_event(), expected_server_tool);
  ASSERT_TRUE(tool_events[1]->is_tool_use_event());
  EXPECT_MOJOM_EQ(tool_events[1]->get_tool_use_event(), expected_client_tool);

  // Entry 2: Assistant entry with completion from post-tool generation
  auto& completion_entry = history[2];
  ASSERT_TRUE(completion_entry->events.has_value());
  auto& completion_events = *completion_entry->events;
  ASSERT_EQ(completion_events.size(), 1u);
  ASSERT_TRUE(completion_events[0]->is_completion_event());
  EXPECT_EQ(completion_events[0]->get_completion_event()->completion,
            "NYC weather is 72F");
}

TEST_F(ConversationHandlerUnitTest, ConversationCapabilities) {
  struct TestCase {
    std::string name;
    bool content_agent_tools_allowed;
    bool content_agent_user_selectable;
    bool content_agent_chosen;
    bool deep_research_enabled;
    bool math_rendering_enabled;
    ConversationCapabilitySet expected_capabilities;
  };

  const std::vector<TestCase> test_paramss = {
      {
          "Chat",
          /*content_agent_tools_allowed=*/false,
          /*content_agent_user_selectable=*/false,
          /*content_agent_chosen=*/false,
          /*deep_research_enabled=*/false,
          /*math_rendering_enabled=*/true,
          {mojom::ConversationCapability::MATH_ML},
      },
      {
          "ChatWithDeepResearch",
          /*content_agent_tools_allowed=*/false,
          /*content_agent_user_selectable=*/false,
          /*content_agent_chosen=*/false,
          /*deep_research_enabled=*/true,
          /*math_rendering_enabled=*/true,
          {mojom::ConversationCapability::DEEP_RESEARCH,
           mojom::ConversationCapability::MATH_ML},
      },
      {
          "ContentAgent",
          /*content_agent_tools_allowed=*/true,
          /*content_agent_user_selectable=*/false,
          /*content_agent_chosen=*/false,
          /*deep_research_enabled=*/false,
          /*math_rendering_enabled=*/true,
          {mojom::ConversationCapability::CONTENT_AGENT,
           mojom::ConversationCapability::MATH_ML},
      },
      {
          "ContentAgentWithDeepResearch",
          /*content_agent_tools_allowed=*/true,
          /*content_agent_user_selectable=*/false,
          /*content_agent_chosen=*/false,
          /*deep_research_enabled=*/true,
          /*math_rendering_enabled=*/true,
          {mojom::ConversationCapability::CONTENT_AGENT,
           mojom::ConversationCapability::DEEP_RESEARCH,
           mojom::ConversationCapability::MATH_ML},
      },
      // Don't tell the server we can render MathML when the kill switch is
      // off, or responses come back as raw LaTeX.
      {
          "MathRenderingDisabled",
          /*content_agent_tools_allowed=*/false,
          /*content_agent_user_selectable=*/false,
          /*content_agent_chosen=*/false,
          /*deep_research_enabled=*/false,
          /*math_rendering_enabled=*/false,
          {},
      },
      // Where the user chooses, not choosing withholds the capability even
      // though the tools are registered for the profile.
      {
          "ContentAgentUserSelectableNotChosen",
          /*content_agent_tools_allowed=*/true,
          /*content_agent_user_selectable=*/true,
          /*content_agent_chosen=*/false,
          /*deep_research_enabled=*/false,
          /*math_rendering_enabled=*/true,
          {mojom::ConversationCapability::MATH_ML},
      },
      {
          "ContentAgentUserSelectableChosen",
          /*content_agent_tools_allowed=*/true,
          /*content_agent_user_selectable=*/true,
          /*content_agent_chosen=*/true,
          /*deep_research_enabled=*/false,
          /*math_rendering_enabled=*/true,
          {mojom::ConversationCapability::CONTENT_AGENT,
           mojom::ConversationCapability::MATH_ML},
      },
      // The intended intermediate state while the main profile can offer the
      // choice but the tools are not registered there: the choice is recorded
      // and the model sees no difference.
      {
          "ContentAgentChosenWithoutTools",
          /*content_agent_tools_allowed=*/false,
          /*content_agent_user_selectable=*/true,
          /*content_agent_chosen=*/true,
          /*deep_research_enabled=*/false,
          /*math_rendering_enabled=*/true,
          {mojom::ConversationCapability::MATH_ML},
      },
  };

  for (const auto& test_params : test_paramss) {
    SCOPED_TRACE(test_params.name);

    base::test::ScopedFeatureList feature_list;
    feature_list.InitWithFeatureStates(
        {{features::kAIChatDeepResearch, test_params.deep_research_enabled},
         {features::kAIChatMathRendering, test_params.math_rendering_enabled}});

    ai_chat_service_->set_content_agent_tools_allowed(
        test_params.content_agent_tools_allowed);
    ai_chat_service_->set_content_agent_user_selectable(
        test_params.content_agent_user_selectable);

    mock_tool_provider_ = nullptr;
    std::vector<std::unique_ptr<ToolProvider>> tool_providers;
    tool_providers.push_back(std::make_unique<NiceMock<MockToolProvider>>());
    conversation_handler_ = std::make_unique<ConversationHandler>(
        conversation_.get(), ai_chat_service_.get(), model_service_.get(),
        ai_chat_service_->GetCredentialManagerForTesting(),
        mock_feedback_api_.get(), &prefs_, shared_url_loader_factory_,
        std::move(tool_providers));
    conversation_handler_->SetContentAgentChosen(
        test_params.content_agent_chosen);
    mock_tool_provider_ = static_cast<MockToolProvider*>(
        conversation_handler_->GetFirstToolProviderForTesting());
    ON_CALL(*mock_tool_provider_, GetTools()).WillByDefault([]() {
      return std::vector<base::WeakPtr<Tool>>();
    });
    ON_CALL(*mock_tool_provider_, UpdateToolsForNewGenerationLoop)
        .WillByDefault([](base::OnceClosure cb) { std::move(cb).Run(); });
    conversation_handler_->SetEngineForTesting(
        std::make_unique<NiceMock<MockEngineConsumer>>());
    EmulateUserOptedIn();

    MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
        conversation_handler_->GetEngineForTesting());

    base::RunLoop run_loop;
    EXPECT_CALL(*engine,
                GenerateAssistantResponse(
                    _, _, _, _, _,
                    testing::Eq(test_params.expected_capabilities), _, _))
        .WillOnce(testing::WithArg<7>(
            [&run_loop](EngineConsumer::GenerationCompletedCallback callback) {
              std::move(callback).Run(
                  base::ok(EngineConsumer::GenerationResultData(
                      mojom::ConversationEntryEvent::NewCompletionEvent(
                          mojom::CompletionEvent::New("")),
                      std::nullopt)));
              run_loop.Quit();
            }));

    conversation_handler_->SubmitHumanConversationEntry("Hello", std::nullopt);
    run_loop.Run();

    testing::Mock::VerifyAndClearExpectations(engine);
  }
}

TEST_F(ConversationHandlerUnitTest, ContentAgentChoiceIgnoredWhenNotOffered) {
  ai_chat_service_->set_content_agent_tools_allowed(true);
  ai_chat_service_->set_content_agent_user_selectable(false);
  RecreateConversationHandler();

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client, OnContentAgentChanged).Times(0);

  conversation_handler_->SetContentAgentChosen(true);
  client.FlushForTesting();

  // The profile decides, so the choice is neither recorded nor needed: the
  // content agent is already on.
  auto state = GetState();
  EXPECT_FALSE(state->is_content_agent_chosen);
  EXPECT_THAT(state->capabilities_enabled,
              testing::Contains(mojom::ConversationCapability::CONTENT_AGENT));
}

TEST_F(ConversationHandlerUnitTest, ContentAgentChoiceWithoutToolsIsInert) {
  // The main profile before tool registration is permitted there: the choice
  // round-trips but the model sees no difference.
  ai_chat_service_->set_content_agent_tools_allowed(false);
  ai_chat_service_->set_content_agent_user_selectable(true);
  RecreateConversationHandler();

  NiceMock<MockConversationHandlerClient> client(conversation_handler_.get());
  EXPECT_CALL(client,
              OnContentAgentChanged(
                  true, testing::Not(testing::Contains(
                            mojom::ConversationCapability::CONTENT_AGENT))));

  conversation_handler_->SetContentAgentChosen(true);
  client.FlushForTesting();

  auto state = GetState();
  EXPECT_TRUE(state->is_content_agent_chosen);
  EXPECT_THAT(state->capabilities_enabled,
              testing::Not(testing::Contains(
                  mojom::ConversationCapability::CONTENT_AGENT)));
}

TEST_F(ConversationHandlerUnitTest, ContentAgentChoiceIsNotPersisted) {
  ai_chat_service_->set_content_agent_tools_allowed(true);
  ai_chat_service_->set_content_agent_user_selectable(true);
  RecreateConversationHandler();

  conversation_handler_->SetContentAgentChosen(true);
  ASSERT_TRUE(GetState()->is_content_agent_chosen);

  // Deliberately in-memory only: reloading the same conversation starts with
  // the content agent off and the user chooses again. If this ever needs to
  // survive, that is a product decision, not a bug to quietly fix.
  RecreateConversationHandler();

  auto state = GetState();
  EXPECT_FALSE(state->is_content_agent_chosen);
  EXPECT_THAT(state->capabilities_enabled,
              testing::Not(testing::Contains(
                  mojom::ConversationCapability::CONTENT_AGENT)));
}

TEST_F(ConversationHandlerUnitTest, FallsBackWhenModelKeyNoLongerExists) {
  auto conversation = mojom::Conversation::New(
      "stale-model-uuid", "title", base::Time::Now(), false,
      "this-model-key-does-not-exist", 0, 0, false,
      std::vector<mojom::AssociatedContentPtr>());

  std::vector<std::unique_ptr<ToolProvider>> tool_providers;
  tool_providers.push_back(std::make_unique<NiceMock<MockToolProvider>>());

  auto handler = std::make_unique<ConversationHandler>(
      conversation.get(), ai_chat_service_.get(), model_service_.get(),
      ai_chat_service_->GetCredentialManagerForTesting(),
      mock_feedback_api_.get(), &prefs_, shared_url_loader_factory_,
      std::move(tool_providers));

  EXPECT_EQ(handler->GetCurrentModel().key, kChatAutomaticModelKey);
}

// Bypasses InitEngine()'s up-front resolution to exercise GetCurrentModel()'s
// own fallback.
TEST_F(ConversationHandlerUnitTest, GetCurrentModelFallsBackToAutomatic) {
  conversation_handler_->SetModelKeyForTesting("this-model-key-does-not-exist");

  EXPECT_EQ(conversation_handler_->GetCurrentModel().key,
            kChatAutomaticModelKey);
}

TEST_F(ConversationHandlerUnitTest,
       IsAwaitingUserInput_OnlyForPendingPermissionChallenge) {
  EXPECT_FALSE(conversation_handler_->IsAwaitingUserInput());

  auto set_last_tool_use = [&](mojom::PermissionChallengePtr challenge) {
    std::vector<mojom::ConversationEntryEventPtr> events;
    events.push_back(mojom::ConversationEntryEvent::NewToolUseEvent(
        mojom::ToolUseEvent::New("test_tool", "tool_id_1", "{}", std::nullopt,
                                 std::nullopt, std::move(challenge), false)));
    std::vector<mojom::ConversationTurnPtr> history;
    history.push_back(mojom::ConversationTurn::New(
        "turn-0", std::nullopt /* thread_uuid */,
        mojom::CharacterType::ASSISTANT, mojom::ActionType::RESPONSE, "",
        std::nullopt /* prompt */, std::nullopt /* selected_text */,
        std::move(events), base::Time::Now(), std::nullopt /* edits */,
        std::nullopt /* uploaded_images */, nullptr /* skill */,
        false /* from_brave_search_SERP */, std::nullopt /* model_key */,
        nullptr /* near_verification_status */,
        std::vector<std::string>{} /* child_thread_uuids */));
    conversation_handler_->SetChatHistoryForTesting(std::move(history));
  };

  // An unanswered tool use with nothing to approve, e.g. one reloaded from
  // storage, doesn't need the user.
  set_last_tool_use(nullptr);
  EXPECT_FALSE(conversation_handler_->IsAwaitingUserInput());

  set_last_tool_use(mojom::PermissionChallenge::New(
      std::nullopt, "plan", std::nullopt, std::nullopt, std::nullopt,
      /*supports_allow_session=*/false));
  EXPECT_TRUE(conversation_handler_->IsAwaitingUserInput());
}

TEST_F(ConversationHandlerUnitTest,
       ClientVisibility_NotifiesOnlyWhenFirstShownOrLastHidden) {
  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  ConversationHandler* handler = conversation_handler_.get();

  // With no visible client, a new one counts as hidden until it reports.
  NiceMock<MockConversationHandlerClient> side_panel(handler);
  NiceMock<MockConversationHandlerClient> full_page(handler);
  EXPECT_TRUE(handler->IsAnyClientConnected());
  EXPECT_FALSE(handler->IsAnyClientVisible());

  // Observers hear only when the first client shows or the last one hides.
  EXPECT_CALL(observer, OnClientVisibilityChanged(handler)).Times(1);
  side_panel.SetVisible(true);
  full_page.SetVisible(true);
  side_panel.SetVisible(false);
  testing::Mock::VerifyAndClearExpectations(&observer);
  EXPECT_TRUE(handler->IsAnyClientVisible());

  EXPECT_CALL(observer, OnClientVisibilityChanged(handler)).Times(1);
  full_page.SetVisible(false);
  testing::Mock::VerifyAndClearExpectations(&observer);
  EXPECT_FALSE(handler->IsAnyClientVisible());
  EXPECT_TRUE(handler->IsAnyClientConnected());

  // Disconnecting the last visible client hides the conversation too.
  full_page.SetVisible(true);
  EXPECT_CALL(observer, OnClientVisibilityChanged(handler)).Times(1);
  full_page.Disconnect();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !handler->IsAnyClientVisible(); }));
  testing::Mock::VerifyAndClearExpectations(&observer);

  // A hidden client leaving changes nothing.
  EXPECT_CALL(observer, OnClientVisibilityChanged).Times(0);
  side_panel.Disconnect();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !handler->IsAnyClientConnected(); }));
  testing::Mock::VerifyAndClearExpectations(&observer);
}

TEST_F(ConversationHandlerUnitTest, ClientVisibility_RebindStaysVisible) {
  NiceMock<MockConversationHandlerObserver> observer;
  observer.Observe(conversation_handler_.get());
  ConversationHandler* handler = conversation_handler_.get();
  auto old_binding =
      std::make_unique<NiceMock<MockConversationHandlerClient>>(handler);
  old_binding->SetVisible(true);

  // A UI that rebinds closes its old binding, possibly before the new one's
  // report arrives. The new one counts as visible until then.
  EXPECT_CALL(observer, OnClientVisibilityChanged).Times(0);
  NiceMock<MockConversationHandlerClient> new_binding(handler);
  int connection_changes = 0;
  ON_CALL(observer, OnClientConnectionChanged)
      .WillByDefault([&](ConversationHandler*) { ++connection_changes; });
  old_binding.reset();
  // Both of the old binding's pipes have disconnected.
  ASSERT_TRUE(base::test::RunUntil([&] { return connection_changes == 2; }));
  EXPECT_TRUE(handler->IsAnyClientVisible());
  testing::Mock::VerifyAndClearExpectations(&observer);

  // Its own report still decides.
  EXPECT_CALL(observer, OnClientVisibilityChanged(handler)).Times(1);
  new_binding.SetVisible(false);
  EXPECT_FALSE(handler->IsAnyClientVisible());
}

// A loop stopped while the tools are updated for it doesn't generate.
TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       StopWhileUpdatingToolsDoesNotGenerate) {
  // Something to answer, even once the stopped submission is withdrawn.
  conversation_handler_->SetChatHistoryForTesting(CreateSampleChatHistory(1));
  base::OnceClosure tools_updated;
  EXPECT_CALL(*mock_tool_provider_, UpdateToolsForNewGenerationLoop)
      .WillOnce([&](base::OnceClosure cb) { tools_updated = std::move(cb); });
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);

  conversation_handler_->SubmitHumanConversationEntry("Question", std::nullopt);
  ASSERT_TRUE(tools_updated);
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(base::DoNothing());
  std::move(tools_updated).Run();
}

// A loop replaced while the tools are updated for it doesn't generate, but
// the one replacing it does.
TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       ResubmitWhileUpdatingToolsGeneratesOnce) {
  conversation_handler_->SetChatHistoryForTesting(CreateSampleChatHistory(1));
  std::vector<base::OnceClosure> tools_updated;
  EXPECT_CALL(*mock_tool_provider_, UpdateToolsForNewGenerationLoop)
      .Times(2)
      .WillRepeatedly([&](base::OnceClosure cb) {
        tools_updated.push_back(std::move(cb));
      });
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());

  conversation_handler_->SubmitHumanConversationEntry("Question", std::nullopt);
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(base::DoNothing());
  conversation_handler_->SubmitHumanConversationEntry("Again", std::nullopt);
  ASSERT_EQ(tools_updated.size(), 2u);

  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);
  std::move(tools_updated[0]).Run();
  testing::Mock::VerifyAndClearExpectations(engine);
  EXPECT_CALL(*engine, GenerateAssistantResponse);
  std::move(tools_updated[1]).Run();
}

namespace {

// Page content that's only fetched when the test says.
class HeldPageContent : public MockAssociatedContent {
 public:
  void GetContent(GetPageContentCallback callback) override {
    callbacks_.push_back(std::move(callback));
  }

  void Release() {
    for (GetPageContentCallback& callback : std::exchange(callbacks_, {})) {
      MockAssociatedContent::GetContent(std::move(callback));
    }
  }

 private:
  std::vector<GetPageContentCallback> callbacks_;
};

}  // namespace

// A loop stopped while its page content is fetched doesn't generate.
TEST_F(ConversationHandlerUnitTest_NoAssociatedContent,
       StopWhileFetchingPageContentDoesNotGenerate) {
  conversation_handler_->SetChatHistoryForTesting(CreateSampleChatHistory(1));
  HeldPageContent page;
  page.SetTextContent("Page text");
  conversation_handler_->associated_content_manager()->AddContent(&page);
  page.Release();
  MockEngineConsumer* engine = static_cast<MockEngineConsumer*>(
      conversation_handler_->GetEngineForTesting());
  EXPECT_CALL(*engine, GenerateAssistantResponse).Times(0);

  conversation_handler_->SubmitHumanConversationEntry("Question", std::nullopt);
  conversation_handler_->StopGenerationAndMaybeGetHumanEntry(base::DoNothing());
  page.Release();
  // The fetch's answer is posted, so wait for what's posted after it.
  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, run_loop.QuitClosure());
  run_loop.Run();
  testing::Mock::VerifyAndClearExpectations(engine);
  conversation_handler_->associated_content_manager()->RemoveContent(&page);
}

}  // namespace ai_chat
