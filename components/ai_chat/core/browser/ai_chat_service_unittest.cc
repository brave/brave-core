/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ai_chat/core/browser/ai_chat_service.h"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "base/callback_list.h"
#include "base/check.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/containers/map_util.h"
#include "base/containers/to_vector.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/test/bind.h"
#include "base/test/gmock_callback_support.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/types/expected.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/associated_content_manager.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/engine/mock_engine_consumer.h"
#include "brave/components/ai_chat/core/browser/mock_conversation_handler_observer.h"
#include "brave/components/ai_chat/core/browser/model_service.h"
#include "brave/components/ai_chat/core/browser/tab_tracker_service.h"
#include "brave/components/ai_chat/core/browser/test/mock_associated_content.h"
#include "brave/components/ai_chat/core/browser/test_utils.h"
#include "brave/components/ai_chat/core/browser/tools/mock_tool.h"
#include "brave/components/ai_chat/core/browser/tools/mock_tool_provider.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/browser/types.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/browser/workspace_data_deleter.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/ai_chat/core/common/prefs.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/browser/test_utils.h"
#include "components/sync/model/data_type_controller_delegate.h"
#include "components/sync/model/type_entities_count.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "mojo/public/cpp/bindings/clone_traits.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "services/network/public/cpp/network_context_getter.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "url/gurl.h"
#include "url/origin.h"

using ::testing::_;
using ::testing::Eq;
using ::testing::NiceMock;

namespace ai_chat {

namespace {

using GenerationStates =
    base::flat_map<std::string, mojom::ConversationGenerationState>;

class MockAIChatCredentialManager : public AIChatCredentialManager {
 public:
  using AIChatCredentialManager::AIChatCredentialManager;
  MOCK_METHOD(void,
              GetPremiumStatus,
              (mojom::Service::GetPremiumStatusCallback callback),
              (override));
  MOCK_METHOD(void, PutCredentialInCache, (CredentialCacheEntry), (override));
};

class MockNotificationDelegate : public AIChatService::NotificationDelegate {
 public:
  MOCK_METHOD(void,
              ShowCompletionNotification,
              (const std::string& conversation_uuid,
               const std::u16string& conversation_title,
               bool needs_approval),
              (override));
  MOCK_METHOD(void,
              CloseCompletionNotification,
              (const std::string& conversation_uuid),
              (override));
};

MockNotificationDelegate* SetMockNotificationDelegate(AIChatService& service) {
  auto delegate = std::make_unique<MockNotificationDelegate>();
  MockNotificationDelegate* raw = delegate.get();
  service.SetNotificationDelegate(std::move(delegate));
  return raw;
}

class MockServiceClient : public mojom::ServiceObserver {
 public:
  explicit MockServiceClient(AIChatService* service) {
    service->BindObserver(service_observer_receiver_.BindNewPipeAndPassRemote(),
                          base::DoNothing());
    service->Bind(service_remote_.BindNewPipeAndPassReceiver());
  }

  ~MockServiceClient() override = default;

  void Disconnect() {
    service_observer_receiver_.reset();
    service_remote_.reset();
  }

  mojo::Remote<mojom::Service>& service_remote() { return service_remote_; }

  MOCK_METHOD(void,
              OnConversationListChanged,
              (std::vector<mojom::ConversationPtr>),
              (override));

  MOCK_METHOD(void, OnStateChanged, (mojom::ServiceStatePtr), (override));

  MOCK_METHOD(void,
              OnSkillsChanged,
              (std::vector<mojom::SkillPtr>),
              (override));

  MOCK_METHOD(void,
              OnConversationGenerationStateChanged,
              (const GenerationStates&),
              (override));

 private:
  mojo::Receiver<mojom::ServiceObserver> service_observer_receiver_{this};
  mojo::Remote<mojom::Service> service_remote_;
};

class MockConversationHandlerClient : public mojom::ConversationUI {
 public:
  explicit MockConversationHandlerClient(ConversationHandler* driver)
      : driver_(driver->GetWeakPtr()) {
    driver->Bind(conversation_handler_remote_.BindNewPipeAndPassReceiver(),
                 conversation_ui_receiver_.BindNewPipeAndPassRemote());
  }

  ~MockConversationHandlerClient() override = default;

  // The handler this client is connected to. Null once the handler is gone.
  base::WeakPtr<ConversationHandler> driver() const { return driver_; }

  void Disconnect() {
    conversation_handler_remote_.reset();
    conversation_ui_receiver_.reset();
  }

  // Reports visibility as the WebUI does, waiting until it's handled.
  void SetVisible(bool visible) {
    conversation_handler_remote_->ReportConversationIsVisible(visible);
    conversation_handler_remote_.FlushForTesting();
  }

  MOCK_METHOD(void,
              OnConversationHistoryUpdate,
              (mojom::ConversationTurnPtr),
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
  base::WeakPtr<ConversationHandler> driver_;
  mojo::Receiver<mojom::ConversationUI> conversation_ui_receiver_{this};
  mojo::Remote<mojom::ConversationHandler> conversation_handler_remote_;
};

class MockAIChatDatabase : public AIChatDatabase {
 public:
  MockAIChatDatabase()
      : AIChatDatabase(base::FilePath(),
                       os_crypt_async::GetTestEncryptorForTesting()) {}
  ~MockAIChatDatabase() override = default;

  MOCK_METHOD(bool,
              AddConversation,
              (mojom::ConversationPtr,
               std::vector<std::string>,
               mojom::ConversationTurnPtr),
              (override));

  MOCK_METHOD(bool,
              AddConversationEntry,
              (std::string_view,
               mojom::ConversationTurnPtr,
               std::optional<std::string>),
              (override));

  MOCK_METHOD(bool,
              AddOrUpdateAssociatedContent,
              (std::string_view,
               std::vector<mojom::AssociatedContentPtr>,
               std::vector<std::string>),
              (override));

  MOCK_METHOD(bool,
              UpdateConversationTitle,
              (std::string_view, std::string_view),
              (override));

  MOCK_METHOD(bool,
              UpdateConversationModelKey,
              (std::string_view, std::optional<std::string>),
              (override));

  MOCK_METHOD(bool,
              UpdateConversationTokenInfo,
              (std::string_view, uint64_t, uint64_t),
              (override));

  MOCK_METHOD(bool,
              UpdateThreadTokenInfo,
              (std::string_view, uint64_t, uint64_t),
              (override));

  MOCK_METHOD(bool,
              UpdateUploadedFiles,
              (std::string_view, std::vector<mojom::UploadedFilePtr>),
              (override));

  MOCK_METHOD(bool, DeleteConversationEntry, (std::string_view), (override));
  MOCK_METHOD(bool, DeleteConversation, (std::string_view), (override));
  MOCK_METHOD(bool, DeleteAllData, (), (override));
  MOCK_METHOD((std::optional<base::flat_set<GURL>>),
              GetWorkspaceUrls,
              (),
              (override));
  MOCK_METHOD((std::optional<std::vector<ClearedAssociatedContentEntry>>),
              DeleteAssociatedWebContent,
              (std::optional<base::Time>, std::optional<base::Time>),
              (override));

  MOCK_METHOD(std::vector<mojom::ConversationPtr>,
              GetAllConversations,
              (),
              (override));

  MOCK_METHOD(mojom::ConversationArchivePtr,
              GetConversationData,
              (std::string_view),
              (override));

  MOCK_METHOD(std::vector<mojom::ConversationTurnPtr>,
              GetConversationThreadEntries,
              (std::string_view),
              (override));
};

// Records the workspaces whose data WorkspaceDataDeleter deletes.
class FakeWorkspaceDataDeleterDelegate : public WorkspaceDataDeleter::Delegate {
 public:
  // Reports |stored_workspaces| as having stored data, and records in
  // |deleted_workspaces| those whose data is deleted, which then have none.
  explicit FakeWorkspaceDataDeleterDelegate(
      std::vector<GURL>& deleted_workspaces,
      base::flat_set<GURL> stored_workspaces = {})
      : deleted_workspaces_(deleted_workspaces),
        stored_workspaces_(std::move(stored_workspaces)) {}

  // WorkspaceDataDeleter::Delegate:
  void DeleteWorkspaceData(const GURL& workspace_url) override {
    deleted_workspaces_->push_back(workspace_url);
    stored_workspaces_.erase(workspace_url);
  }

  // Replies asynchronously, as the real one does.
  void GetStoredWorkspaceUrls(
      base::OnceCallback<void(base::flat_set<GURL>)> callback) override {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(callback), stored_workspaces_));
  }

 private:
  const raw_ref<std::vector<GURL>> deleted_workspaces_;
  base::flat_set<GURL> stored_workspaces_;
};

// Matches generation states in which |uuid| is in |state|.
MATCHER_P2(HasGenerationState, uuid, state, "") {
  const auto* found = base::FindOrNull(arg, uuid);
  return found && *found == state;
}

// Matches generation states in which |uuid| is idle: idle conversations are
// left out.
MATCHER_P(HasNoGenerationState, uuid, "") {
  return !arg.contains(uuid);
}

// Runs |action|, then waits until |observer| is sent generation states that
// match |matcher|.
template <typename Matcher>
void ExpectGenerationStates(MockServiceClient& observer,
                            Matcher matcher,
                            base::OnceClosure action) {
  base::test::TestFuture<void> received;
  EXPECT_CALL(observer, OnConversationGenerationStateChanged(matcher))
      .WillOnce(base::test::RunOnceClosure(received.GetCallback()));
  std::move(action).Run();
  ASSERT_TRUE(received.Wait());
  testing::Mock::VerifyAndClearExpectations(&observer);
}

// Runs |action|, then waits until |observer| is told |uuid| is in |state|.
void ExpectGenerationState(MockServiceClient& observer,
                           const std::string& uuid,
                           mojom::ConversationGenerationState state,
                           base::OnceClosure action) {
  ExpectGenerationStates(observer, HasGenerationState(uuid, state),
                         std::move(action));
}

// Runs |action|, then waits until |observer| is told |uuid| is idle.
void ExpectGenerationIdle(MockServiceClient& observer,
                          const std::string& uuid,
                          base::OnceClosure action) {
  ExpectGenerationStates(observer, HasNoGenerationState(uuid),
                         std::move(action));
}

// Binds a new observer and returns the generation states BindObserver replies
// with.
GenerationStates GetGenerationStatesOnBind(AIChatService* service) {
  mojo::PendingRemote<mojom::ServiceObserver> observer;
  auto observer_receiver = observer.InitWithNewPipeAndPassReceiver();
  base::test::TestFuture<mojom::ServiceStatePtr, GenerationStates> future;
  service->BindObserver(
      std::move(observer),
      future.GetCallback<mojom::ServiceStatePtr, const GenerationStates&>());
  return future.Get<1>();
}

// Gives |handler| a mock engine, submits a turn and waits for it to start
// generating. Returns the callback that completes the response. If
// |data_event| is set, it is streamed into the response first.
EngineConsumer::GenerationCompletedCallback StartGeneration(
    ConversationHandler* handler,
    MockServiceClient& observer,
    mojom::ConversationEntryEventPtr data_event = nullptr) {
  handler->SetEngineForTesting(std::make_unique<MockEngineConsumer>());
  auto* engine =
      static_cast<MockEngineConsumer*>(handler->GetEngineForTesting());
  base::test::TestFuture<EngineConsumer::GenerationCompletedCallback> done;
  EXPECT_CALL(*engine, GenerateAssistantResponse(_, _, _, _, _, _, _, _))
      .WillOnce(
          [&done, &data_event](
              PageContentsMap&&, const EngineConsumer::ConversationHistoryView&,
              bool, const std::vector<base::WeakPtr<Tool>>&,
              std::optional<std::string_view>, const ConversationCapabilitySet&,
              EngineConsumer::GenerationDataCallback data_callback,
              EngineConsumer::GenerationCompletedCallback callback) {
            if (data_event) {
              data_callback.Run(EngineConsumer::GenerationResultData(
                  std::move(data_event), std::nullopt));
            }
            done.SetValue(std::move(callback));
          });
  ExpectGenerationState(
      observer, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting([&] {
        handler->SubmitHumanConversationEntry(mojom::ConversationTurn::New());
      }));
  return done.Take();
}

void CompleteGeneration(EngineConsumer::GenerationCompletedCallback resolve) {
  std::move(resolve).Run(base::ok(EngineConsumer::GenerationResultData(
      mojom::ConversationEntryEvent::NewCompletionEvent(
          mojom::CompletionEvent::New("")),
      std::nullopt)));
}

// Response text, so a generation completes successfully rather than as an
// empty response.
mojom::ConversationEntryEventPtr Answer() {
  return mojom::ConversationEntryEvent::NewCompletionEvent(
      mojom::CompletionEvent::New("Answer"));
}

// A tool use request for "test_tool" with nothing for the user to answer yet.
mojom::ConversationEntryEventPtr ToolUse() {
  return mojom::ConversationEntryEvent::NewToolUseEvent(
      mojom::ToolUseEvent::New("test_tool", "tool_id_1", "{}", std::nullopt,
                               std::nullopt, nullptr, false));
}

// A tool use request that already carries a permission challenge, as one
// from the server's alignment check does, so no Tool is needed to stop on it.
mojom::ConversationEntryEventPtr ToolUseNeedingPermission() {
  return mojom::ConversationEntryEvent::NewToolUseEvent(
      mojom::ToolUseEvent::New(
          "test_tool", "tool_id_1", "{}", std::nullopt, std::nullopt,
          mojom::PermissionChallenge::New(std::nullopt, "plan", std::nullopt,
                                          std::nullopt, std::nullopt,
                                          /*supports_allow_session=*/false),
          false));
}

}  // namespace

class AIChatServiceUnitTest : public testing::Test,
                              public ::testing::WithParamInterface<bool> {
 public:
  AIChatServiceUnitTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {
    scoped_feature_list_.InitWithFeatureStates(
        {{features::kAIChatHistory, GetParam()},
         {features::kPageContextEnabledInitially, true}});
  }

  void SetUp() override {
    CHECK(temp_directory_.CreateUniqueTempDir());
    DVLOG(0) << "Temp directory: " << temp_directory_.GetPath().value();
    prefs::RegisterProfilePrefs(prefs_.registry());
    prefs::RegisterLocalStatePrefs(local_state_.registry());
    ModelService::RegisterProfilePrefs(prefs_.registry());

#if BUILDFLAG(IS_IOS)
    // On iOS the default for this pref is based on WebUI being enabled, for the
    // purpose of this test suite, enable it by default regardless
    prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, true);
#endif

    os_crypt_ = os_crypt_async::GetTestOSCryptAsyncForTesting(
        /*is_sync_for_unittests=*/true);

    shared_url_loader_factory_ =
        base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
            &url_loader_factory_);

    model_service_ = std::make_unique<ModelService>(
        &prefs_, os_crypt_.get(), network::NetworkContextGetter(),
        /*url_loader_factory=*/nullptr, base::FilePath());
    tab_tracker_service_ = std::make_unique<TabTrackerService>();

    CreateService();

    if (is_opted_in_) {
      EmulateUserOptedIn();
    } else {
      EmulateUserOptedOut();
    }
  }

  void TearDown() override {
    // Handles on the db must be released, otherwise for very quick tests, we
    // get crashes on temp_directory_.Delete().
    DestroyService();
    CHECK(temp_directory_.Delete());
  }

  void CreateService() {
    std::unique_ptr<MockAIChatCredentialManager> credential_manager =
        std::make_unique<MockAIChatCredentialManager>(base::NullCallback(),
                                                      &local_state_);

    ON_CALL(*credential_manager, GetPremiumStatus(_))
        .WillByDefault([&](mojom::Service::GetPremiumStatusCallback callback) {
          mojom::PremiumInfoPtr premium_info = mojom::PremiumInfo::New();
          std::move(callback).Run(mojom::PremiumStatus::Active,
                                  std::move(premium_info));
        });

    ai_chat_service_ = std::make_unique<AIChatService>(
        model_service_.get(), tab_tracker_service_.get(),
        std::move(credential_manager), &prefs_, nullptr, os_crypt_.get(),
        shared_url_loader_factory_, "", temp_directory_.GetPath());

    client_ =
        std::make_unique<NiceMock<MockServiceClient>>(ai_chat_service_.get());
  }

  // Waits until everything already posted to `task_runner` has run.
  void FlushSequence(base::SequencedTaskRunner& task_runner) {
    base::test::TestFuture<void> future;
    task_runner.PostTaskAndReply(FROM_HERE, base::DoNothing(),
                                 future.GetCallback());
    EXPECT_TRUE(future.Wait());
  }

  // Waits for everything already posted to the database sequence to have run,
  // and for the replies to those tasks to have been handled.
  void FlushDatabase() {
    if (auto db_task_runner =
            ai_chat_service_->GetDatabaseTaskRunnerForTesting()) {
      FlushSequence(*db_task_runner);
    }
  }

  // Destroys the service, then waits for the database (which is destroyed on
  // its own sequence) to have been released.
  void DestroyService() {
    scoped_refptr<base::SequencedTaskRunner> db_task_runner =
        ai_chat_service_->GetDatabaseTaskRunnerForTesting();
    ai_chat_service_.reset();
    if (db_task_runner) {
      FlushSequence(*db_task_runner);
    }
    // Databases replaced by tests may live on the main thread.
    FlushSequence(*task_environment_.GetMainThreadTaskRunner());
  }

  void ResetService() {
    DestroyService();
    CreateService();
  }

  // Gives the service a WorkspaceDataDeleter which records, in
  // |deleted_workspaces|, the workspaces whose data it deletes, and reports
  // |stored_workspaces| as having stored data.
  void UseWorkspaceDataDeleter(std::vector<GURL>& deleted_workspaces,
                               base::flat_set<GURL> stored_workspaces = {}) {
    ai_chat_service_->SetWorkspaceDataDeleter(
        std::make_unique<WorkspaceDataDeleter>(
            *ai_chat_service_,
            std::make_unique<FakeWorkspaceDataDeleterDelegate>(
                deleted_workspaces, std::move(stored_workspaces))));
  }

  // Shuts the service down and creates it again, as restarting the browser
  // does.
  void RestartService() {
    ai_chat_service_->Shutdown();
    ResetService();
  }

  // Creates a conversation which owns a workspace at |workspace_url|, as it
  // does in production, and has some history, so it is listed. The workspace
  // is attached before the history so it's in the conversation's metadata
  // (and, unless |temporary| or storage is off, persisted with it).
  ConversationHandler* CreateConversationWithWorkspace(
      const GURL& workspace_url,
      bool temporary) {
    ConversationHandler* handler = CreateConversation();
    if (temporary) {
      handler->SetTemporary(true);
    }
    auto workspace = std::make_unique<NiceMock<MockAssociatedContent>>();
    workspace->SetContentType(mojom::ContentType::Workspace);
    workspace->SetUrl(workspace_url);
    ai_chat_service_->AssociateOwnedContent(std::move(workspace),
                                            handler->get_conversation_uuid());
    handler->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
    return handler;
  }

  // Turns chat history storage off, as the user can in settings, and waits for
  // the stored data to have been deleted.
  void DisableStorage() {
    prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
    ASSERT_FALSE(ai_chat_service_->IsAIChatHistoryEnabled());
    // The database is dropped once its data has been deleted.
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !ai_chat_service_->HasDatabaseForTesting(); }));
  }

  // Waits for the deletion of the stored data of the workspaces nothing
  // references, which giving the service a WorkspaceDataDeleter sets off once
  // the persisted conversations can be read, to have been started. The fake
  // delegate deletes synchronously, so the deletions are done by then.
  void WaitForStartupWorkspaceCleanup() {
    base::test::TestFuture<void> started;
    ai_chat_service_
        ->unreferenced_stored_workspaces_deletion_started_for_testing()
        .Post(FROM_HERE, started.GetCallback());
    ASSERT_TRUE(started.Wait());
  }

  // Deletes conversations which aren't persisted (as they're |temporary|, or
  // storage is off) one at a time, by time range and all at once, checking
  // each deletes the data of the workspaces no conversation references any
  // more. The conversations are kept open, so none of them is unloaded (which
  // would delete their workspaces too) in the meantime.
  void TestDeletingUnpersistedConversationsDeletesWorkspaceData(
      bool temporary) {
    std::vector<GURL> deleted_workspaces;
    UseWorkspaceDataDeleter(deleted_workspaces);

    const GURL shared_url("workspace://11111111-1111-4111-8111-111111111111");
    const GURL single_url("workspace://22222222-2222-4222-8222-222222222222");
    const GURL range_url("workspace://33333333-3333-4333-8333-333333333333");
    const GURL all_url("workspace://44444444-4444-4444-8444-444444444444");
    std::vector<std::unique_ptr<MockConversationHandlerClient>> clients;
    auto create = [&](const GURL& url) {
      ConversationHandler* handler =
          CreateConversationWithWorkspace(url, temporary);
      clients.push_back(CreateConversationClient(handler));
      return handler->get_conversation_uuid();
    };
    const std::string shared1 = create(shared_url);
    create(shared_url);
    const std::string single = create(single_url);
    create(range_url);
    ExpectConversationsSize(FROM_HERE, 4u);

    // The shared workspace is still referenced by the other conversation.
    ai_chat_service_->DeleteConversation(shared1);
    WaitForWorkspaceDeletions();
    EXPECT_THAT(deleted_workspaces, testing::IsEmpty());

    ai_chat_service_->DeleteConversation(single);
    WaitForWorkspaceDeletions();
    EXPECT_THAT(deleted_workspaces, testing::ElementsAre(single_url));

    // Deletes both conversations left.
    ai_chat_service_->DeleteConversations(base::Time::Now() - base::Hours(1),
                                          std::nullopt);
    WaitForWorkspaceDeletions();
    EXPECT_THAT(deleted_workspaces, testing::UnorderedElementsAre(
                                        single_url, shared_url, range_url));
    EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);

    create(all_url);
    ai_chat_service_->DeleteConversations();
    WaitForWorkspaceDeletions();
    EXPECT_THAT(deleted_workspaces,
                testing::UnorderedElementsAre(single_url, shared_url, range_url,
                                              all_url));
    EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);
  }

  // Waits until the WorkspaceDataDeleter has acted on every workspace
  // disassociated so far. It decides in the reply to a read of the referenced
  // workspaces, and reads run in order on the database sequence, so a read
  // posted after it replies after it. The reply to deleting everything starts
  // the deleter's read itself, hence the two reads. Workspaces removed from a
  // conversation are only handed to the deleter in a posted task, so that is
  // run first. Doesn't wait for anything else without a database, as nothing
  // is asynchronous then.
  void WaitForWorkspaceDeletions() {
    FlushSequence(*task_environment_.GetMainThreadTaskRunner());
    for (int i = 0; i < 2; ++i) {
      base::test::TestFuture<std::optional<base::flat_set<GURL>>>
          referenced_workspace_urls;
      ai_chat_service_->GetReferencedWorkspaceUrls(
          referenced_workspace_urls.GetCallback());
      ASSERT_TRUE(referenced_workspace_urls.Wait());
    }
  }

  // Has |mock_db| report |saved_workspace_urls| as referenced until
  // DeleteAllData() is called, which then succeeds or fails as given.
  static void SetSavedWorkspaces(NiceMock<MockAIChatDatabase>& mock_db,
                                 base::flat_set<GURL> saved_workspace_urls,
                                 bool delete_all_succeeds = true) {
    auto saved =
        std::make_shared<base::flat_set<GURL>>(std::move(saved_workspace_urls));
    ON_CALL(mock_db, GetWorkspaceUrls()).WillByDefault([saved] {
      return std::make_optional(*saved);
    });
    ON_CALL(mock_db, DeleteAllData())
        .WillByDefault([saved, delete_all_succeeds] {
          if (delete_all_succeeds) {
            saved->clear();
          }
          return delete_all_succeeds;
        });
  }

  // Replaces the service's database with a mock living on the main thread,
  // and returns it for setting expectations on.
  NiceMock<MockAIChatDatabase>* UseMockDatabase() {
    auto mock_db = base::SequenceBound<NiceMock<MockAIChatDatabase>>(
        task_environment_.GetMainThreadTaskRunner());
    NiceMock<MockAIChatDatabase>* mock_db_ptr = nullptr;
    mock_db.PostTaskWithThisObject(base::BindLambdaForTesting(
        [&](NiceMock<MockAIChatDatabase>* db) { mock_db_ptr = db; }));
    CHECK(base::test::RunUntil([&] { return mock_db_ptr != nullptr; }));
    // References no workspace, rather than failing to read them.
    ON_CALL(*mock_db_ptr, GetWorkspaceUrls())
        .WillByDefault(
            testing::Return(std::make_optional(base::flat_set<GURL>())));
    ai_chat_service_->SetDatabaseForTesting(std::move(mock_db));
    return mock_db_ptr;
  }

  void ExpectConversationsSize(base::Location location, size_t size) {
    SCOPED_TRACE(testing::Message() << location.ToString());
    base::test::TestFuture<std::vector<mojom::ConversationPtr>> future;
    client_->service_remote()->GetConversations(future.GetCallback());
    EXPECT_EQ(future.Take().size(), size);
  }

  ConversationHandler* CreateConversation() {
    ConversationHandler* conversation_handler =
        ai_chat_service_->CreateConversation();
    CHECK(conversation_handler);
    return conversation_handler;
  }

  std::unique_ptr<MockConversationHandlerClient> CreateConversationClient(
      ConversationHandler* conversation_handler) {
    base::test::TestFuture<void> connected_future;
    MockConversationHandlerObserver observer{};
    observer.Observe(conversation_handler);
    EXPECT_CALL(observer, OnClientConnectionChanged(Eq(conversation_handler)))
        .WillOnce([&connected_future](ConversationHandler* handler) {
          connected_future.SetValue();
        });
    std::unique_ptr<NiceMock<MockConversationHandlerClient>> client =
        std::make_unique<NiceMock<MockConversationHandlerClient>>(
            conversation_handler);
    EXPECT_TRUE(connected_future.Wait());
    return client;
  }

  // A client whose UI is on screen, so it views the conversation. Clients from
  // CreateConversationClient() haven't reported visibility, so count as hidden.
  std::unique_ptr<MockConversationHandlerClient>
  CreateVisibleConversationClient(ConversationHandler* conversation_handler) {
    auto client = CreateConversationClient(conversation_handler);
    client->SetVisible(true);
    return client;
  }

  void DisconnectConversationClient(MockConversationHandlerClient* client) {
    // Wait for the handler to observe the disconnect. This must be an event
    // wait rather than base::test::RunUntil(): under MOCK_TIME an idle
    // RunUntil lets the 5s unload delay elapse, which the tests that call this
    // expect not to have happened yet.
    base::WeakPtr<ConversationHandler> handler = client->driver();
    ASSERT_TRUE(handler);
    base::test::TestFuture<void> disconnected;
    MockConversationHandlerObserver observer{};
    observer.Observe(handler.get());
    EXPECT_CALL(observer, OnClientConnectionChanged(Eq(handler.get())))
        .WillOnce([&disconnected](ConversationHandler* changed) {
          disconnected.SetValue();
        });
    client->Disconnect();
    EXPECT_TRUE(disconnected.Wait());
  }

  // Conversations are unloaded after a delay, so we fast forward by that delay
  // to run the deletion handlers.
  void WaitForConversationUnload() {
    task_environment_.FastForwardBy(base::Seconds(5));
  }

  // Waits for asynchronous storage initialization to create the database, then
  // flushes the database sequence so the sync bridge (re)install that
  // OnOsCryptAsyncReady() posts behind it has run. Waits for that specific
  // work rather than for the whole system to go idle.
  void WaitForSyncBridgeReady() {
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return ai_chat_service_->HasDatabaseForTesting(); }));
    FlushDatabase();
  }

  // Drives what the sync bridge would call after applying a remote batch.
  void ApplyRemoteSyncData(
      std::vector<std::string> conversation_uuids,
      std::vector<std::string> deleted_conversation_uuids = {}) {
    ai_chat_service_->OnRemoteSyncDataAppliedForTesting(
        std::move(conversation_uuids), std::move(deleted_conversation_uuids));
  }

  // Deletes a conversation from the database without telling the service, as
  // the sync bridge does when it applies a deletion from another device.
  void DeleteConversationFromDatabase(const std::string& conversation_uuid) {
    base::test::TestFuture<bool> deleted;
    ai_chat_service_->GetDatabaseForTesting()
        .AsyncCall(&AIChatDatabase::DeleteConversation)
        .WithArgs(conversation_uuid)
        .Then(deleted.GetCallback());
    ASSERT_TRUE(deleted.Get());
  }

  // Saves a turn with associated content to a conversation in the database
  // without telling the service, as the sync bridge does when it applies a turn
  // from another device.
  void AddEntryWithContentToDatabase(const std::string& conversation_uuid,
                                     const std::string& content_uuid) {
    mojom::ConversationTurnPtr entry =
        std::move(CreateSampleChatHistory(1u).front());
    std::vector<mojom::AssociatedContentPtr> content;
    content.push_back(mojom::AssociatedContent::New(
        content_uuid, mojom::ContentType::PageContent, "Page", 1,
        GURL("https://example.com/from-another-device"), 100,
        entry->uuid.value(), false));
    base::test::TestFuture<bool> entry_added;
    ai_chat_service_->GetDatabaseForTesting()
        .AsyncCall(&AIChatDatabase::AddConversationEntry)
        .WithArgs(conversation_uuid, std::move(entry),
                  std::optional<std::string>())
        .Then(entry_added.GetCallback());
    ASSERT_TRUE(entry_added.Get());
    base::test::TestFuture<bool> content_added;
    ai_chat_service_->GetDatabaseForTesting()
        .AsyncCall(&AIChatDatabase::AddOrUpdateAssociatedContent)
        .WithArgs(conversation_uuid, std::move(content),
                  std::vector<std::string>{"Page text"})
        .Then(content_added.GetCallback());
    ASSERT_TRUE(content_added.Get());
  }

  mojom::ConversationArchivePtr ReadConversationFromDatabase(
      const std::string& conversation_uuid) {
    base::test::TestFuture<mojom::ConversationArchivePtr> archive;
    ai_chat_service_->GetDatabaseForTesting()
        .AsyncCall(&AIChatDatabase::GetConversationData)
        .WithArgs(conversation_uuid)
        .Then(archive.GetCallback());
    return archive.Take();
  }

  // Runs the database tasks posted so far, and the replies they post back.
  void FlushDatabaseTasks() {
    ai_chat_service_->GetDatabaseForTesting().FlushPostedTasksForTesting();
  }

  bool IsAIChatHistoryEnabled() { return GetParam(); }

  void EmulateUserOptedIn() { ::ai_chat::SetUserOptedIn(&prefs_, true); }

  void EmulateUserOptedOut() { ::ai_chat::SetUserOptedIn(&prefs_, false); }

  void TestGetSuggestedTopics(
      base::expected<std::vector<std::string>, mojom::APIError> expected_result,
      const std::vector<Tab>& tabs = {{"id", "title", url::Origin()}},
      const base::Location& location = FROM_HERE) {
    SCOPED_TRACE(location.ToString());
    base::test::TestFuture<
        base::expected<std::vector<std::string>, mojom::APIError>>
        future;
    ai_chat_service_->GetSuggestedTopics(tabs, future.GetCallback());
    EXPECT_EQ(future.Take(), expected_result);
  }

 protected:
  base::test::TaskEnvironment task_environment_;
  std::unique_ptr<AIChatService> ai_chat_service_;
  std::unique_ptr<ModelService> model_service_;
  std::unique_ptr<TabTrackerService> tab_tracker_service_;
  std::unique_ptr<NiceMock<MockServiceClient>> client_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  network::TestURLLoaderFactory url_loader_factory_;
  scoped_refptr<network::SharedURLLoaderFactory> shared_url_loader_factory_;
  bool is_opted_in_ = true;

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
  base::ScopedTempDir temp_directory_;
};

INSTANTIATE_TEST_SUITE_P(
    ,
    AIChatServiceUnitTest,
    ::testing::Bool(),
    [](const testing::TestParamInfo<AIChatServiceUnitTest::ParamType>& info) {
      return absl::StrFormat("History%s", info.param ? "Enabled" : "Disabled");
    });

TEST_P(AIChatServiceUnitTest, ConversationLifecycle_NoMessages) {
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(1))).Times(2);
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(2))).Times(2);
  // 1 extra calls in OnLoadConversationsLazyData if history is enabled.
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(3)))
      .Times(IsAIChatHistoryEnabled() ? 2 : 1);
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(0))).Times(1);

  ConversationHandler* conversation_handler1 = CreateConversation();

  ConversationHandler* conversation_handler2 = CreateConversation();

  ConversationHandler* temporary_conversation = CreateConversation();
  temporary_conversation->SetTemporary(true);

  ExpectConversationsSize(FROM_HERE, 3);

  // Before connecting any clients to the conversations, none should be deleted
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 3u);

  // Connect a client then disconnect
  auto client1 = CreateConversationClient(conversation_handler1);
  DisconnectConversationClient(client1.get());
  WaitForConversationUnload();
  // Only 1 should be deleted
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 2u);

  // Connect a client then disconnect
  auto client2 = CreateConversationClient(conversation_handler2);
  DisconnectConversationClient(client2.get());
  WaitForConversationUnload();
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);

  // Connect a client then disconnect for temporary conversation
  auto temp_client = CreateConversationClient(temporary_conversation);
  DisconnectConversationClient(temp_client.get());
  WaitForConversationUnload();
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);

  testing::Mock::VerifyAndClearExpectations(client_.get());
}

TEST_P(AIChatServiceUnitTest,
       ConversationLifecycle_ShouldNotUnloadInProgressConversations) {
  ConversationHandler* conversation = CreateConversation();

  // Store a weak pointer to the conversation, so we can check if its been
  // destroyed.
  auto weak_ptr = conversation->GetWeakPtr();

  // Set up the engine so we can submit a turn.
  conversation->SetEngineForTesting(std::make_unique<MockEngineConsumer>());
  auto* engine =
      static_cast<MockEngineConsumer*>(conversation->GetEngineForTesting());

  // Function to call to finish generating the response.
  base::OnceClosure resolve;
  EXPECT_CALL(*engine, GenerateAssistantResponse)
      .WillOnce([&resolve](
                    PageContentsMap page_contents,
                    const EngineConsumer::ConversationHistoryView& history,
                    bool is_temporary_chat,
                    const std::vector<base::WeakPtr<Tool>>& tools,
                    std::optional<std::string_view> preferred_tool_name,
                    const ConversationCapabilitySet& conversation_capabilities,
                    base::RepeatingCallback<void(
                        EngineConsumer::GenerationResultData)> callback,
                    base::OnceCallback<void(
                        base::expected<EngineConsumer::GenerationResultData,
                                       EngineConsumer::Error>)> done_callback) {
        resolve = base::BindOnce(
            [](base::OnceCallback<void(
                   base::expected<EngineConsumer::GenerationResultData,
                                  EngineConsumer::Error>)> done_callback) {
              std::move(done_callback)
                  .Run(base::ok(EngineConsumer::GenerationResultData(
                      mojom::ConversationEntryEvent::NewCompletionEvent(
                          mojom::CompletionEvent::New("")),
                      std::nullopt /* model_key */)));
            },
            std::move(done_callback));
      });

  // Conversation should exist in memory.
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);

  conversation->SubmitHumanConversationEntry(
      ai_chat::mojom::ConversationTurn::New());
  EXPECT_TRUE(conversation->IsRequestInProgress());

  // Check nothing has a pending unload.
  WaitForConversationUnload();

  // Conversation should not be unloaded
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);

  // Weak pointer should still be valid
  EXPECT_TRUE(weak_ptr);

  // Let the engine complete the request
  std::move(resolve).Run();

  WaitForConversationUnload();

  // Conversation should be unloaded
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);

  // Weak pointer should be invalid
  EXPECT_FALSE(weak_ptr);
}

TEST_P(AIChatServiceUnitTest, ConversationLifecycle_WithMessages) {
  // Should have these combinations at some point
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(1)))
      .Times(testing::AtLeast(1));
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(2)))
      .Times(testing::AtLeast(1));
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(3)))
      .Times(testing::AtLeast(1));
  // 0 times if history is enabled because there are entries persisted.
  EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(0)))
      .Times(IsAIChatHistoryEnabled() ? 0 : 1);

  // Connect a client to each conversation as soon as it is created. A
  // conversation with no connected client may be scheduled for unload as a side
  // effect of other operations (e.g. listing conversations via
  // GetConversations), so we keep a client connected to keep the handler alive
  // rather than holding a raw ConversationHandler pointer across an unload
  // wait.
  ConversationHandler* conversation_handler1 = CreateConversation();
  conversation_handler1->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  auto client1 = CreateConversationClient(conversation_handler1);

  ConversationHandler* conversation_handler2 = CreateConversation();
  conversation_handler2->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  auto client2 = CreateConversationClient(conversation_handler2);

  ConversationHandler* temporary_conversation = CreateConversation();
  temporary_conversation->SetTemporary(true);
  temporary_conversation->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  auto temp_client = CreateConversationClient(temporary_conversation);

  ExpectConversationsSize(FROM_HERE, 3u);

  // All conversations have a connected client, so none should be unloaded.
  WaitForConversationUnload();
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 3u);

  // Disconnect one client at a time and verify only that conversation unloads.
  DisconnectConversationClient(client1.get());
  WaitForConversationUnload();

  // Only 1 should be deleted, whether we preserve history or not (is preserved
  // in the database).
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 2u);

  ExpectConversationsSize(FROM_HERE, IsAIChatHistoryEnabled() ? 3u : 2u);

  DisconnectConversationClient(client2.get());
  WaitForConversationUnload();
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);

  ExpectConversationsSize(FROM_HERE, IsAIChatHistoryEnabled() ? 3u : 1u);

  // Disconnect temporary conversation client
  DisconnectConversationClient(temp_client.get());
  WaitForConversationUnload();
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);

  ExpectConversationsSize(FROM_HERE, IsAIChatHistoryEnabled() ? 2u : 0u);

  testing::Mock::VerifyAndClearExpectations(client_.get());
}

TEST_P(AIChatServiceUnitTest, ConversationLifecycle_WithContent) {
  NiceMock<MockAssociatedContent> associated_content{};
  associated_content.SetUrl(GURL("https://example.com"));
  associated_content.SetContentId(1);
  ConversationHandler* conversation_with_content_no_messages =
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation_with_content_no_messages);
  // Asking again for same content ID gets same conversation
  EXPECT_EQ(
      conversation_with_content_no_messages,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));
  ExpectConversationsSize(FROM_HERE, 1u);
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);
  // Disconnecting the client should unload the handler and delete the
  // conversation.
  auto client1 =
      CreateConversationClient(conversation_with_content_no_messages);
  DisconnectConversationClient(client1.get());
  WaitForConversationUnload();
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);
  ExpectConversationsSize(FROM_HERE, 0u);

  // Create a new conversation for same content, with messages this time
  ConversationHandler* conversation_with_content =
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation_with_content);
  conversation_with_content->SetChatHistoryForTesting(
      CreateSampleChatHistory(1u));
  ExpectConversationsSize(FROM_HERE, 1u);
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);
  auto client2 = CreateConversationClient(conversation_with_content);
  DisconnectConversationClient(client2.get());
  WaitForConversationUnload();
  // Disconnecting all clients should keep the handler in memory until
  // the content is destroyed.
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);
  ExpectConversationsSize(FROM_HERE, 1u);

  // Create a temporary conversation with content
  NiceMock<MockAssociatedContent> associated_content2{};
  associated_content2.SetUrl(GURL("https://example2.com"));
  associated_content2.SetContentId(2);
  ConversationHandler* temporary_conversation_with_content =
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content2.content_id(), associated_content2.GetWeakPtr());
  ASSERT_TRUE(temporary_conversation_with_content);
  temporary_conversation_with_content->SetTemporary(true);
  temporary_conversation_with_content->SetChatHistoryForTesting(
      CreateSampleChatHistory(1u));
  ExpectConversationsSize(FROM_HERE, 2u);
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 2u);
  auto temp_client =
      CreateConversationClient(temporary_conversation_with_content);
  DisconnectConversationClient(temp_client.get());
  WaitForConversationUnload();
  // Handler would still be in memory until the content is destroyed unless
  // it is a temporary chat.
  // Conversation would be unloaded when there are no live associated content.
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);
  ExpectConversationsSize(FROM_HERE, 1u);

  // Reset the content to be empty.
  conversation_with_content->associated_content_manager()->ClearContent();

  WaitForConversationUnload();

  if (IsAIChatHistoryEnabled()) {
    EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);
    ExpectConversationsSize(FROM_HERE, 1u);
  } else {
    EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);
    ExpectConversationsSize(FROM_HERE, 0u);
  }
}

TEST_P(AIChatServiceUnitTest, ConversationLifecycle_IsNotDeletedImmediately) {
  ConversationHandler* conversation = CreateConversation();
  auto client = CreateConversationClient(conversation);
  DisconnectConversationClient(client.get());

  // Should not have been deleted yet
  ExpectConversationsSize(FROM_HERE, 1u);

  WaitForConversationUnload();

  // Should have been deleted after the delay.
  ExpectConversationsSize(FROM_HERE, 0u);
}

TEST_P(AIChatServiceUnitTest, ConversationLifecycle_DeleteCanBeCancelled) {
  ConversationHandler* conversation = CreateConversation();
  auto client = CreateConversationClient(conversation);
  DisconnectConversationClient(client.get());

  // Should not have been deleted yet
  ExpectConversationsSize(FROM_HERE, 1u);

  // Reconnect a client.
  client = CreateConversationClient(conversation);

  WaitForConversationUnload();

  // Should not have been deleted after the delay as a client connected.
  ExpectConversationsSize(FROM_HERE, 1u);
}

TEST_P(AIChatServiceUnitTest, GetOrCreateConversationHandlerForContent) {
  ConversationHandler* conversation_without_content = CreateConversation();

  NiceMock<MockAssociatedContent> associated_content{};
  // Allowed scheme to be associated with a conversation
  associated_content.SetUrl(GURL("https://example.com"));
  associated_content.SetContentId(1);
  ConversationHandler* conversation_with_content =
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation_with_content);
  EXPECT_NE(conversation_without_content, conversation_with_content);
  EXPECT_NE(conversation_without_content->get_conversation_uuid(),
            conversation_with_content->get_conversation_uuid());
  {
    base::test::TestFuture<std::vector<mojom::AssociatedContentPtr>> future;
    conversation_with_content->GetAssociatedContentInfo(future.GetCallback());
    std::vector<mojom::AssociatedContentPtr> content_info = future.Take();
    ASSERT_EQ(content_info.size(), 1u);
    EXPECT_EQ(content_info[0]->url, GURL("https://example.com"));
  }

  // Shouldn't create a conversation again when given the same content id
  EXPECT_EQ(
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()),
      conversation_with_content);

  // Creating a second conversation with the same associated content should
  // make the second conversation the default for that content, but leave
  // the first still associated with the content.
  ConversationHandler* conversation2 =
      ai_chat_service_->CreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation2);
  EXPECT_NE(conversation_with_content, conversation2);
  EXPECT_NE(conversation_with_content->get_conversation_uuid(),
            conversation2->get_conversation_uuid());

  std::vector<AssociatedContentDelegate*> delegates =
      conversation2->associated_content_manager()
          ->GetContentDelegatesForTesting();
  ASSERT_EQ(delegates.size(), 1u);
  EXPECT_EQ(delegates[0], &associated_content);
  ExpectAssociatedContentEquals(
      FROM_HERE,
      conversation2->associated_content_manager()->GetAssociatedContent(),
      conversation_with_content->associated_content_manager()
          ->GetAssociatedContent());

  // Check the second conversation is the default for that content ID
  EXPECT_EQ(
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()),
      conversation2);
  // Let the conversation be deleted
  std::string conversation2_uuid = conversation2->get_conversation_uuid();
  auto client1 = CreateConversationClient(conversation2);
  DisconnectConversationClient(client1.get());
  WaitForConversationUnload();

  ConversationHandler* conversation_with_content3 =
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation_with_content3);
  EXPECT_NE(conversation_with_content3->get_conversation_uuid(),
            conversation2_uuid);
}

TEST_P(AIChatServiceUnitTest,
       GetOrCreateConversationHandlerForContent_DisallowedScheme) {
  NiceMock<MockAssociatedContent> associated_content{};
  // Disallowed scheme to be associated with a conversation
  associated_content.SetUrl(GURL("chrome://example"));
  ConversationHandler* conversation_with_content =
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation_with_content);
  // Conversation will still be retrievable via associated content, but won't
  // be provided with the associated content.
  EXPECT_EQ(
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()),
      conversation_with_content);
  base::test::TestFuture<std::vector<mojom::AssociatedContentPtr>> future;
  conversation_with_content->GetAssociatedContentInfo(future.GetCallback());
  EXPECT_TRUE(future.Take().empty());
}

TEST_P(AIChatServiceUnitTest, GetConversation_AfterRestart) {
  auto history = CreateSampleChatHistory(1u);
  std::string uuid;
  {
    ConversationHandler* conversation_handler = CreateConversation();
    uuid = conversation_handler->get_conversation_uuid();
    auto client = CreateConversationClient(conversation_handler);
    conversation_handler->SetChatHistoryForTesting(CloneHistory(history));
    ExpectConversationsSize(FROM_HERE, 1);
    DisconnectConversationClient(client.get());
    WaitForConversationUnload();
  }
  ExpectConversationsSize(FROM_HERE, IsAIChatHistoryEnabled() ? 1 : 0);

  // Allow entries to finish being persisted before restarting service
  FlushDatabase();
  DVLOG(0) << "Restarting service";
  ResetService();

  if (IsAIChatHistoryEnabled()) {
    EXPECT_CALL(*client_, OnConversationListChanged(testing::SizeIs(1)))
        .Times(testing::AtLeast(1));
  } else {
    EXPECT_CALL(*client_, OnConversationListChanged).Times(0);
  }
  // Can get conversation data
  if (IsAIChatHistoryEnabled()) {
    base::test::TestFuture<ConversationHandler*> future;
    ai_chat_service_->GetConversation(uuid, future.GetCallback());
    ConversationHandler* conversation_handler = future.Get();
    ASSERT_TRUE(conversation_handler);
    ExpectConversationHistoryEquals(
        FROM_HERE, conversation_handler->GetConversationHistory(), history);
  }
}

// Screenshots added to an entry once it was persisted, e.g. automatic ones,
// are persisted with it.
TEST_P(AIChatServiceUnitTest, ScreenshotsAddedAfterEntryArePersisted) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetTextContent("");
  auto history = CreateSampleChatHistory(1u);
  std::string uuid;
  {
    ConversationHandler* conversation_handler = CreateConversation();
    uuid = conversation_handler->get_conversation_uuid();
    conversation_handler->associated_content_manager()->AddContent(
        &associated_content);
    auto client = CreateConversationClient(conversation_handler);
    conversation_handler->SetChatHistoryForTesting(CloneHistory(history));
    FlushDatabase();

    history[0]->uploaded_files.emplace();
    for (uint8_t i = 0; i < 2; ++i) {
      history[0]->uploaded_files->push_back(mojom::UploadedFile::New(
          "screenshot.png", 1, std::vector<uint8_t>{i},
          mojom::UploadedFileType::kScreenshot, std::nullopt));
    }
    AssociatedContentManager::ContentScreenshots content_screenshots;
    content_screenshots.emplace_back(associated_content.uuid(),
                                     mojo::Clone(*history[0]->uploaded_files));
    conversation_handler->OnAutoScreenshotsTakenForTesting(
        std::move(content_screenshots));
    ASSERT_TRUE(
        conversation_handler->GetConversationHistory()[0]->uploaded_files);

    conversation_handler->associated_content_manager()->ClearContent();
    DisconnectConversationClient(client.get());
    WaitForConversationUnload();
  }

  FlushDatabase();
  ResetService();

  base::test::TestFuture<ConversationHandler*> future;
  ai_chat_service_->GetConversation(uuid, future.GetCallback());
  ConversationHandler* conversation_handler = future.Get();
  ASSERT_TRUE(conversation_handler);
  const auto& restored = conversation_handler->GetConversationHistory();
  ASSERT_FALSE(restored.empty());
  ASSERT_TRUE(restored[0]->uploaded_files);
  ASSERT_EQ(restored[0]->uploaded_files->size(), 2u);
  EXPECT_EQ(restored[0]->uploaded_files->at(0)->type,
            mojom::UploadedFileType::kScreenshot);
}

TEST_P(AIChatServiceUnitTest, MaybeInitStorage_DisableStoragePref) {
  // This test is only relevant when history feature is enabled initially
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  // Create history, verify it's persisted, then disable storage and verify
  // no history is returned, even in-memory (unless a client is connected).
  ConversationHandler* conversation_handler1 = CreateConversation();
  auto client1 = CreateConversationClient(conversation_handler1);
  conversation_handler1->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  ConversationHandler* conversation_handler2 = CreateConversation();
  auto client2 = CreateConversationClient(conversation_handler2);
  conversation_handler2->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  ConversationHandler* conversation_handler3 = CreateConversation();
  auto client3 = CreateConversationClient(conversation_handler3);
  conversation_handler3->SetTemporary(true);
  conversation_handler3->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  DisconnectConversationClient(client2.get());
  ExpectConversationsSize(FROM_HERE, 3);

  // Disable storage
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);

  WaitForConversationUnload();

  // Conversation with no client was erased from memory
  ExpectConversationsSize(FROM_HERE, 2);

  // Disconnecting conversations should erase them fom memory
  DisconnectConversationClient(client1.get());
  DisconnectConversationClient(client3.get());

  WaitForConversationUnload();

  ExpectConversationsSize(FROM_HERE, 0);

  // Restart service and verify still doesn't load from storage
  ResetService();
  ExpectConversationsSize(FROM_HERE, 0);

  // Re-enable storage preference
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, true);
  // Conversations are no longer in persistant storage
  ExpectConversationsSize(FROM_HERE, 0);
}

TEST_P(AIChatServiceUnitTest, GetConversations_AgainFromLoadCallback) {
  if (IsAIChatHistoryEnabled()) {
    WaitForSyncBridgeReady();
  }
  std::vector<std::string> calls;
  base::test::TestFuture<void> second_future;
  // The first request starts loading the conversations, and the second waits
  // for it.
  ai_chat_service_->GetConversations(
      base::BindLambdaForTesting([&](std::vector<mojom::ConversationPtr>) {
        calls.push_back("first");
        ai_chat_service_->GetConversations(base::BindLambdaForTesting(
            [&](std::vector<mojom::ConversationPtr>) {
              calls.push_back("again");
            }));
      }));
  ai_chat_service_->GetConversations(
      base::BindLambdaForTesting([&](std::vector<mojom::ConversationPtr>) {
        calls.push_back("second");
        second_future.SetValue();
      }));
  ASSERT_TRUE(second_future.Wait());
  EXPECT_THAT(calls, testing::ElementsAre("first", "again", "second"));
}

// With AI Chat sync enabled, toggling the storage pref off then on must keep
// the controller delegate the sync engine holds working, so the data type does
// not silently stop syncing after a toggle.
TEST_P(AIChatServiceUnitTest, SyncBackendSurvivesStorageToggle) {
  base::test::ScopedFeatureList sync_features;
  sync_features.InitWithFeatures(
      {features::kAIChatHistory, features::kBraveSyncAIChat}, {});
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, true);
  // Rebuild the service so it picks up the sync feature and installs a bridge
  // on the database sequence.
  ResetService();
  WaitForSyncBridgeReady();

  // The delegate handed to the sync engine resolves to the bridge: the proxy
  // drops the call if it does not, so the callback would never run.
  std::unique_ptr<syncer::DataTypeControllerDelegate> delegate =
      ai_chat_service_->CreateSyncControllerDelegate();
  ASSERT_TRUE(delegate);
  {
    base::test::TestFuture<void> future;
    delegate->GetTypeEntitiesCountForDebugging(
        base::IgnoreArgs<const syncer::TypeEntitiesCount&>(
            future.GetCallback()));
    ASSERT_TRUE(future.Wait());
  }

  // Toggle storage off then on.
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, true);
  WaitForSyncBridgeReady();

  // The sync engine retains the original delegate across storage toggles.
  base::test::TestFuture<void> future;
  delegate->GetTypeEntitiesCountForDebugging(
      base::IgnoreArgs<const syncer::TypeEntitiesCount&>(future.GetCallback()));
  ASSERT_TRUE(future.Wait());

  EXPECT_TRUE(ai_chat_service_->CreateConversation());
}

// AI Chat sync can start only once the database is attached to the sync
// bridge. Turning storage off detaches it, and turning storage on again
// attaches the new database and notifies RegisterSyncDatabaseReadyCallback()
// listeners, so sync checks again whether AI Chat sync can start.
TEST_P(AIChatServiceUnitTest, SyncDatabaseReadyCallbackFiresOnStorageReEnable) {
  base::test::ScopedFeatureList sync_features;
  sync_features.InitWithFeatures(
      {features::kAIChatHistory, features::kBraveSyncAIChat}, {});
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, true);
  ResetService();
  WaitForSyncBridgeReady();
  EXPECT_TRUE(ai_chat_service_->IsSyncDatabaseReady());

  int ready_count = 0;
  base::CallbackListSubscription subscription =
      ai_chat_service_->RegisterSyncDatabaseReadyCallback(
          base::BindLambdaForTesting([&] { ++ready_count; }));

  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
  EXPECT_FALSE(ai_chat_service_->IsSyncDatabaseReady());

  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, true);
  WaitForSyncBridgeReady();
  EXPECT_TRUE(ai_chat_service_->IsSyncDatabaseReady());
  EXPECT_EQ(ready_count, 1);
}

// A remote batch must refresh only the conversations it names. An open
// conversation sync did not write can hold history that is not in the database
// — a temporary conversation never persists, and CreateConversation() defers
// the first write until there is content — so reloading it would discard that
// history along with any in-flight response.
//
// Both conversations here are temporary, so neither has anything in the
// database and a refresh that reaches a handler is observable as its history
// emptying. Waiting for the named one to empty is what makes the assertion on
// the unnamed one meaningful: a single loop over every open handler would have
// emptied them in the same pass.
TEST_P(AIChatServiceUnitTest, RemoteSyncDataRefreshesOnlyNamedConversations) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* named = CreateConversation();
  named->SetTemporary(true);
  auto named_client = CreateConversationClient(named);
  named->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  ConversationHandler* unnamed = CreateConversation();
  unnamed->SetTemporary(true);
  auto unnamed_client = CreateConversationClient(unnamed);
  unnamed->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  ASSERT_EQ(named->GetConversationHistory().size(), 2u);
  ASSERT_EQ(unnamed->GetConversationHistory().size(), 2u);

  ApplyRemoteSyncData({named->get_conversation_uuid()});

  EXPECT_TRUE(base::test::RunUntil(
      [&] { return named->GetConversationHistory().empty(); }));
  EXPECT_EQ(unnamed->GetConversationHistory().size(), 2u);
}

// A conversation another device deleted must leave the list. Loading the list
// only adds and updates, so the load a remote batch starts erases the named
// conversations the database no longer lists. An open one stays listed while
// open, because its handler points at its metadata, and leaves once it closes
// with no history.
TEST_P(AIChatServiceUnitTest,
       RemoteSyncDataRemovesDeletedConversationsFromList) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* closed = CreateConversation();
  const std::string closed_uuid = closed->get_conversation_uuid();
  auto closed_client = CreateConversationClient(closed);
  closed->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  DisconnectConversationClient(closed_client.get());
  WaitForConversationUnload();
  ASSERT_FALSE(ai_chat_service_->GetConversation(closed_uuid));

  ConversationHandler* open = CreateConversation();
  const std::string open_uuid = open->get_conversation_uuid();
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  ExpectConversationsSize(FROM_HERE, 2u);

  ASSERT_NO_FATAL_FAILURE(DeleteConversationFromDatabase(closed_uuid));
  ASSERT_NO_FATAL_FAILURE(DeleteConversationFromDatabase(open_uuid));
  ApplyRemoteSyncData({closed_uuid, open_uuid}, {closed_uuid, open_uuid});

  // Answered once the reload the batch started has finished.
  base::test::TestFuture<std::vector<mojom::ConversationPtr>> listed;
  ai_chat_service_->GetConversations(listed.GetCallback());
  EXPECT_THAT(base::ToVector(listed.Take(), &mojom::Conversation::uuid),
              testing::ElementsAre(open_uuid));
  EXPECT_TRUE(open->GetConversationHistory().empty());

  DisconnectConversationClient(open_client.get());
  WaitForConversationUnload();
  ExpectConversationsSize(FROM_HERE, 0u);
}

// A remote batch must leave alone the content of an open conversation it
// didn't change. Content attached but not sent yet isn't in the database, so
// reloading the conversation's content from the database would drop it.
TEST_P(AIChatServiceUnitTest,
       RemoteSyncDataKeepsUnsentContentOfOtherConversations) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* open = CreateConversation();
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  auto content = std::make_unique<NiceMock<MockAssociatedContent>>();
  content->SetUrl(GURL("https://example.com/attached"));
  ai_chat_service_->AssociateOwnedContent(std::move(content),
                                          open->get_conversation_uuid());
  ASSERT_EQ(open->associated_content_manager()->GetAssociatedContent().size(),
            1u);

  ApplyRemoteSyncData({"conversation-from-another-device"});
  base::test::TestFuture<std::vector<mojom::ConversationPtr>> listed;
  ai_chat_service_->GetConversations(listed.GetCallback());
  ASSERT_TRUE(listed.Wait());
  FlushDatabaseTasks();

  EXPECT_EQ(open->associated_content_manager()->GetAssociatedContent().size(),
            1u);
}

// An open conversation another device deleted is saved again by its next
// turn. Otherwise the turn would be added to a conversation that's gone, so it
// would show but never be stored.
TEST_P(AIChatServiceUnitTest,
       RemoteSyncDeleteOfOpenConversationSavesItsNextTurns) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* open = CreateConversation();
  const std::string uuid = open->get_conversation_uuid();
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  ASSERT_NO_FATAL_FAILURE(DeleteConversationFromDatabase(uuid));

  // The turn comes straight after the batch, before any reload has finished.
  ApplyRemoteSyncData({uuid}, {uuid});
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  mojom::ConversationArchivePtr saved = ReadConversationFromDatabase(uuid);
  ASSERT_TRUE(saved);
  EXPECT_EQ(saved->entries.size(), 2u);
}

// A conversation opened while another device's deletion of it is applied gets
// its handler only after the batch has been reported, so the report can't mark
// it as not saved. The list reload that follows finds the conversation gone
// and marks it, so its next turn saves it again.
TEST_P(AIChatServiceUnitTest,
       RemoteSyncDeleteOfConversationOpenedDuringApplySavesItsNextTurns) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* closed = CreateConversation();
  const std::string uuid = closed->get_conversation_uuid();
  auto closed_client = CreateConversationClient(closed);
  closed->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  DisconnectConversationClient(closed_client.get());
  WaitForConversationUnload();
  ASSERT_FALSE(ai_chat_service_->GetConversation(uuid));
  ExpectConversationsSize(FROM_HERE, 1u);
  ASSERT_NO_FATAL_FAILURE(DeleteConversationFromDatabase(uuid));

  // Opening reads the conversation from the database, and the batch is
  // reported before that read returns.
  base::test::TestFuture<ConversationHandler*> opened;
  ai_chat_service_->GetConversation(uuid, opened.GetCallback());
  ApplyRemoteSyncData({uuid}, {uuid});
  ConversationHandler* open = opened.Get();
  ASSERT_TRUE(open);
  auto open_client = CreateConversationClient(open);
  // Answered once the reload the batch started has finished.
  base::test::TestFuture<std::vector<mojom::ConversationPtr>> listed;
  ai_chat_service_->GetConversations(listed.GetCallback());
  ASSERT_TRUE(listed.Wait());

  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  mojom::ConversationArchivePtr saved = ReadConversationFromDatabase(uuid);
  ASSERT_TRUE(saved);
  EXPECT_EQ(saved->entries.size(), 2u);
}

// Content another device added to an open conversation must show. The
// conversation's own reload reads its content before the list reload updates
// the metadata that says which content the conversation has, so the list
// reload reads the content again.
TEST_P(AIChatServiceUnitTest,
       RemoteSyncDataShowsContentAddedToOpenConversation) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* open = CreateConversation();
  const std::string uuid = open->get_conversation_uuid();
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  const std::string content_uuid = "content-from-another-device";
  ASSERT_NO_FATAL_FAILURE(AddEntryWithContentToDatabase(uuid, content_uuid));

  ApplyRemoteSyncData({uuid});
  base::test::TestFuture<std::vector<mojom::ConversationPtr>> listed;
  ai_chat_service_->GetConversations(listed.GetCallback());
  ASSERT_TRUE(listed.Wait());
  FlushDatabaseTasks();

  EXPECT_THAT(open->associated_content_manager()->GetAssociatedContent(),
              testing::ElementsAre(testing::Pointee(testing::Field(
                  &mojom::AssociatedContent::uuid, content_uuid))));
}

// A turn submitted while the reload a remote batch started is reading the
// database is saved after that read, so the read misses it. The reload reads
// again rather than drop the turn.
TEST_P(AIChatServiceUnitTest, RemoteSyncReloadKeepsTurnSubmittedDuringItsRead) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* open = CreateConversation();
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  open->SetEngineForTesting(std::make_unique<NiceMock<MockEngineConsumer>>());

  ApplyRemoteSyncData({open->get_conversation_uuid()});
  open->SubmitHumanConversationEntry(mojom::ConversationTurn::New());
  ASSERT_EQ(open->GetConversationHistory().size(), 3u);

  // The reload stops the reply to the turn, since the batch changed the
  // conversation, and reads again.
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !open->IsRequestInProgress(); }));
  FlushDatabaseTasks();
  EXPECT_EQ(open->GetConversationHistory().size(), 3u);
}

// The reply to a turn submitted while the reload a remote batch started was
// reading is stopped as soon as that read returns, not once the read that
// follows does. Otherwise the reply, based on history the batch replaced, could
// be added and saved while the second read runs.
TEST_P(AIChatServiceUnitTest, RemoteSyncReloadStopsReplyBeforeReadingAgain) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* open = CreateConversation();
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  open->SetEngineForTesting(std::make_unique<NiceMock<MockEngineConsumer>>());
  const uint64_t local_change_count = open->local_change_count();
  mojom::ConversationArchivePtr read =
      ReadConversationFromDatabase(open->get_conversation_uuid());
  ASSERT_TRUE(read);
  open->SubmitHumanConversationEntry(mojom::ConversationTurn::New());
  ASSERT_TRUE(open->IsRequestInProgress());

  // The reload's read returns without the turn.
  open->OnRemoteSyncDataApplied(local_change_count, std::move(read));

  EXPECT_FALSE(open->IsRequestInProgress());
  FlushDatabaseTasks();
  EXPECT_EQ(open->GetConversationHistory().size(), 3u);
}

// Screenshots added to a saved turn while the reload a remote batch started is
// reading are saved after that read, so the read misses them. The reload reads
// again rather than drop them.
TEST_P(AIChatServiceUnitTest,
       RemoteSyncReloadKeepsScreenshotsAddedDuringItsRead) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetTextContent("");
  ConversationHandler* open = CreateConversation();
  open->associated_content_manager()->AddContent(&associated_content);
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  FlushDatabaseTasks();
  const uint64_t local_change_count = open->local_change_count();
  mojom::ConversationArchivePtr read =
      ReadConversationFromDatabase(open->get_conversation_uuid());
  ASSERT_TRUE(read);

  std::vector<mojom::UploadedFilePtr> screenshots;
  screenshots.push_back(mojom::UploadedFile::New(
      "screenshot.png", 1, std::vector<uint8_t>{1},
      mojom::UploadedFileType::kScreenshot, std::nullopt));
  AssociatedContentManager::ContentScreenshots content_screenshots;
  content_screenshots.emplace_back(associated_content.uuid(),
                                   std::move(screenshots));
  open->OnAutoScreenshotsTakenForTesting(std::move(content_screenshots));
  ASSERT_TRUE(open->GetConversationHistory()[0]->uploaded_files);

  // The reload's read returns without the screenshots.
  open->OnRemoteSyncDataApplied(local_change_count, std::move(read));
  FlushDatabaseTasks();

  const auto& uploaded_files =
      open->GetConversationHistory()[0]->uploaded_files;
  ASSERT_TRUE(uploaded_files);
  EXPECT_EQ(uploaded_files->size(), 1u);
  open->associated_content_manager()->ClearContent();
}

// The list reload that follows a remote batch reads the content of each open
// conversation the batch changed again. A turn sent with content while that
// read runs is saved after it, so the read misses the content. The list reload
// reads again rather than drop the content.
TEST_P(AIChatServiceUnitTest,
       RemoteSyncListReloadKeepsContentSentDuringItsRead) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();

  ConversationHandler* open = CreateConversation();
  const std::string uuid = open->get_conversation_uuid();
  auto open_client = CreateConversationClient(open);
  open->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  open->SetEngineForTesting(std::make_unique<NiceMock<MockEngineConsumer>>());

  ApplyRemoteSyncData({uuid});
  // Answered once the list reload has started reading the content again.
  base::test::TestFuture<void> sent;
  ai_chat_service_->GetConversations(
      base::BindLambdaForTesting([&](std::vector<mojom::ConversationPtr>) {
        auto content = std::make_unique<NiceMock<MockAssociatedContent>>();
        content->SetUrl(GURL("https://example.com/attached"));
        // Fetched, so the turn saves its text.
        content->SetTextContent("Page text");
        content->GetContent(base::DoNothing());
        ai_chat_service_->AssociateOwnedContent(std::move(content), uuid);
        open->SubmitHumanConversationEntry(mojom::ConversationTurn::New());
        sent.SetValue();
      }));
  ASSERT_TRUE(sent.Wait());
  // Returns the list reload's read, which can start another, then that one.
  FlushDatabaseTasks();
  FlushDatabaseTasks();

  EXPECT_THAT(open->associated_content_manager()->GetAssociatedContent(),
              testing::ElementsAre(testing::Pointee(
                  testing::Field(&mojom::AssociatedContent::url,
                                 GURL("https://example.com/attached")))));
}

// With AI Chat sync, deleting every conversation goes through the sync
// backend, which first sends a deletion for each record sync tracks. Sync
// tracks none here, so the database is wiped, as without sync.
TEST_P(AIChatServiceUnitTest, DeleteAllConversationsWithSyncWipesTheDatabase) {
  base::test::ScopedFeatureList sync_features;
  sync_features.InitWithFeatures(
      {features::kAIChatHistory, features::kBraveSyncAIChat}, {});
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, true);
  ResetService();
  WaitForSyncBridgeReady();

  ConversationHandler* conversation = CreateConversation();
  const std::string uuid = conversation->get_conversation_uuid();
  conversation->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  mojom::ConversationArchivePtr saved = ReadConversationFromDatabase(uuid);
  ASSERT_TRUE(saved);
  ASSERT_EQ(saved->entries.size(), 2u);

  ai_chat_service_->DeleteConversations(std::nullopt, std::nullopt);

  saved = ReadConversationFromDatabase(uuid);
  ASSERT_TRUE(saved);
  EXPECT_THAT(saved->entries, testing::IsEmpty());
}

// AIChatDataTypeController is registered even with chat history storage off
// (see its class comment), so the delegate it forwards to must exist then too.
TEST_P(AIChatServiceUnitTest, SyncControllerDelegateExistsWithStorageOff) {
  base::test::ScopedFeatureList sync_features;
  sync_features.InitWithFeatures(
      {features::kAIChatHistory, features::kBraveSyncAIChat}, {});
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
  ResetService();

  EXPECT_TRUE(ai_chat_service_->CreateSyncControllerDelegate());
}

TEST_P(AIChatServiceUnitTest, GetConversations_StorageTurnedOffWhileLoading) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  WaitForSyncBridgeReady();
  ConversationHandler* conversation_handler = CreateConversation();
  auto client = CreateConversationClient(conversation_handler);
  conversation_handler->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  base::test::TestFuture<std::vector<mojom::ConversationPtr>> future;
  ai_chat_service_->GetConversations(future.GetCallback());
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
  // The conversation, still open, is listed from memory.
  EXPECT_EQ(future.Take().size(), 1u);
}

TEST_P(AIChatServiceUnitTest, OpenConversationWithStagedEntries_NoPermission) {
  NiceMock<MockAssociatedContent> associated_content{};
  ConversationHandler* conversation =
      ai_chat_service_->CreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation);
  auto conversation_client = CreateConversationClient(conversation);

  ON_CALL(associated_content, HasOpenAIChatPermission)
      .WillByDefault(testing::Return(false));
  EXPECT_CALL(associated_content, GetStagedEntriesFromContent).Times(0);

  bool opened = false;
  ai_chat_service_->OpenConversationWithStagedEntries(
      associated_content.GetWeakPtr(),
      base::BindLambdaForTesting([&]() { opened = true; }));
  EXPECT_FALSE(opened);
  testing::Mock::VerifyAndClearExpectations(&associated_content);
}

TEST_P(AIChatServiceUnitTest, OpenConversationWithStagedEntries) {
  NiceMock<MockAssociatedContent> associated_content{};
  ON_CALL(associated_content, GetStagedEntriesFromContent)
      .WillByDefault([](GetStagedEntriesCallback callback) {
        std::move(callback).Run(std::vector<SearchQuerySummary>{
            SearchQuerySummary("query", "summary")});
      });
  ON_CALL(associated_content, HasOpenAIChatPermission)
      .WillByDefault(testing::Return(true));

  // Allowed scheme to be associated with a conversation
  associated_content.SetUrl(GURL("https://example.com"));

  ConversationHandler* conversation =
      ai_chat_service_->CreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation);
  auto conversation_client = CreateConversationClient(conversation);

  EXPECT_CALL(associated_content, GetStagedEntriesFromContent)
      .Times(testing::AtLeast(1));

  bool opened = false;
  ai_chat_service_->OpenConversationWithStagedEntries(
      associated_content.GetWeakPtr(),
      base::BindLambdaForTesting([&]() { opened = true; }));

  ASSERT_TRUE(base::test::RunUntil([&] {
    return opened && conversation->GetConversationHistory().size() == 2u;
  }));
  auto& history = conversation->GetConversationHistory();
  ASSERT_EQ(history.size(), 2u);
  EXPECT_EQ(history[0]->text, "query");
  EXPECT_EQ(history[1]->text, "summary");
  EXPECT_TRUE(opened);
  testing::Mock::VerifyAndClearExpectations(&associated_content);
}

TEST_P(AIChatServiceUnitTest, DeleteConversations) {
  // Create conversations, call DeleteConversations and verify all
  // conversations are deleted, whether a client is connected or not.
  ConversationHandler* conversation_handler1 = CreateConversation();
  auto client1 = CreateConversationClient(conversation_handler1);
  conversation_handler1->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  ConversationHandler* conversation_handler2 = CreateConversation();
  auto client2 = CreateConversationClient(conversation_handler2);
  conversation_handler2->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  ConversationHandler* conversation_handler3 = CreateConversation();
  auto client3 = CreateConversationClient(conversation_handler3);
  conversation_handler3->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  // Create a temporary conversation
  ConversationHandler* temporary_conversation = CreateConversation();
  temporary_conversation->SetTemporary(true);
  auto temp_client = CreateConversationClient(temporary_conversation);
  temporary_conversation->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  ExpectConversationsSize(FROM_HERE, 4);

  ai_chat_service_->DeleteConversations();

  ExpectConversationsSize(FROM_HERE, 0);

  // Verify deleted from database
  ResetService();
  ExpectConversationsSize(FROM_HERE, 0);
}

TEST_P(AIChatServiceUnitTest, DeleteConversations_TimeRange) {
  // Create conversations, call DeleteConversations and verify all
  // conversations are deleted, whether a client is connected or not.
  ConversationHandler* conversation_handler1 = CreateConversation();
  auto client1 = CreateConversationClient(conversation_handler1);
  // This conversation 3 hours in the past
  conversation_handler1->SetChatHistoryForTesting(
      CreateSampleChatHistory(1u, -3));

  ConversationHandler* conversation_handler2 = CreateConversation();
  auto client2 = CreateConversationClient(conversation_handler2);
  // This conversation 2 hours in the past
  conversation_handler2->SetChatHistoryForTesting(
      CreateSampleChatHistory(1u, -2));

  ConversationHandler* conversation_handler3 = CreateConversation();
  auto client3 = CreateConversationClient(conversation_handler3);
  // This conversation 1 hour in the past
  conversation_handler3->SetChatHistoryForTesting(
      CreateSampleChatHistory(1u, -1));

  // Create a temporary conversation 3 hours in the past
  ConversationHandler* temporary_conversation = CreateConversation();
  temporary_conversation->SetTemporary(true);
  auto temp_client = CreateConversationClient(temporary_conversation);
  temporary_conversation->SetChatHistoryForTesting(
      CreateSampleChatHistory(1u, -3));

  ExpectConversationsSize(FROM_HERE, 4);

  ai_chat_service_->DeleteConversations(base::Time::Now() - base::Minutes(245),
                                        base::Time::Now() - base::Minutes(110));

  // Should only keep conversation_handler3 (1 hour ago)
  ExpectConversationsSize(FROM_HERE, 1);

  // Verify deleted from database
  ResetService();
  ExpectConversationsSize(FROM_HERE, IsAIChatHistoryEnabled() ? 1 : 0);
}

// "All time" (as browsing_data::CalculateBeginDeleteTime() and
// CalculateEndDeleteTime() give it) deletes every persisted conversation, even
// those not loaded into memory.
TEST_P(AIChatServiceUnitTest, DeleteConversations_AllTimeDeletesUnloaded) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  ConversationHandler* conversation_handler = CreateConversation();
  conversation_handler->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  // Restart, so the conversation is only in the database: conversations are
  // loaded lazily, and nothing has asked for them yet.
  ResetService();
  WaitForSyncBridgeReady();

  ai_chat_service_->DeleteConversations(base::Time(), base::Time::Max());
  ExpectConversationsSize(FROM_HERE, 0);

  // Verify deleted from database
  ResetService();
  ExpectConversationsSize(FROM_HERE, 0);
}

// "All time" also deletes the workspaces only the database referenced.
TEST_P(AIChatServiceUnitTest, DeleteConversations_AllTimeDeletesWorkspaces) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL saved_url("workspace://11111111-1111-4111-8111-111111111111");
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  SetSavedWorkspaces(*mock_db, {saved_url});

  ai_chat_service_->DeleteConversations(base::Time(), base::Time::Max());
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(saved_url));
}

TEST_P(AIChatServiceUnitTest,
       DeleteConversation_DeletesWorkspaceDataWhenNoLongerReferenced) {
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL shared_url("workspace://11111111-1111-4111-8111-111111111111");
  const GURL other_url("workspace://22222222-2222-4222-8222-222222222222");
  NiceMock<MockAssociatedContent> shared_workspace1;
  shared_workspace1.SetContentType(mojom::ContentType::Workspace);
  shared_workspace1.SetUrl(shared_url);
  NiceMock<MockAssociatedContent> shared_workspace2;
  shared_workspace2.SetContentType(mojom::ContentType::Workspace);
  shared_workspace2.SetUrl(shared_url);
  NiceMock<MockAssociatedContent> other_workspace;
  other_workspace.SetContentType(mojom::ContentType::Workspace);
  other_workspace.SetUrl(other_url);

  // Two conversations share a workspace, and a third has its own.
  ConversationHandler* handler1 = CreateConversation();
  auto client1 = CreateConversationClient(handler1);
  ai_chat_service_->MaybeAssociateContent(&shared_workspace1,
                                          handler1->get_conversation_uuid());
  ConversationHandler* handler2 = CreateConversation();
  auto client2 = CreateConversationClient(handler2);
  ai_chat_service_->MaybeAssociateContent(&shared_workspace2,
                                          handler2->get_conversation_uuid());
  ConversationHandler* handler3 = CreateConversation();
  auto client3 = CreateConversationClient(handler3);
  ai_chat_service_->MaybeAssociateContent(&other_workspace,
                                          handler3->get_conversation_uuid());
  const std::string uuid1 = handler1->get_conversation_uuid();
  const std::string uuid2 = handler2->get_conversation_uuid();
  const std::string uuid3 = handler3->get_conversation_uuid();

  // The shared workspace is still referenced by the second conversation.
  ai_chat_service_->DeleteConversation(uuid1);
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());

  ai_chat_service_->DeleteConversation(uuid3);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return deleted_workspaces.size() == 1u; }));
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(other_url));

  ai_chat_service_->DeleteConversation(uuid2);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return deleted_workspaces.size() == 2u; }));
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(other_url, shared_url));
}

TEST_P(AIChatServiceUnitTest, DeleteConversations_DeletesAllWorkspaceData) {
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  NiceMock<MockAssociatedContent> workspace;
  workspace.SetContentType(mojom::ContentType::Workspace);
  workspace.SetUrl(workspace_url);
  NiceMock<MockAssociatedContent> page;
  page.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler1 = CreateConversation();
  auto client1 = CreateConversationClient(handler1);
  ai_chat_service_->MaybeAssociateContent(&workspace,
                                          handler1->get_conversation_uuid());
  ConversationHandler* handler2 = CreateConversation();
  auto client2 = CreateConversationClient(handler2);
  ai_chat_service_->MaybeAssociateContent(&page,
                                          handler2->get_conversation_uuid());

  ai_chat_service_->DeleteConversations();
  WaitForWorkspaceDeletions();
  // Only workspaces are deleted, and only once.
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(workspace_url));
}

// A temporary conversation is gone for good once unloaded, so its workspaces
// are deleted then, unless another conversation still references them.
TEST_P(AIChatServiceUnitTest,
       UnloadTemporaryConversation_DeletesWorkspaceDataWhenNoLongerReferenced) {
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL shared_url("workspace://11111111-1111-4111-8111-111111111111");
  const GURL other_url("workspace://22222222-2222-4222-8222-222222222222");
  NiceMock<MockAssociatedContent> shared_workspace1;
  shared_workspace1.SetContentType(mojom::ContentType::Workspace);
  shared_workspace1.SetUrl(shared_url);
  NiceMock<MockAssociatedContent> shared_workspace2;
  shared_workspace2.SetContentType(mojom::ContentType::Workspace);
  shared_workspace2.SetUrl(shared_url);
  NiceMock<MockAssociatedContent> other_workspace;
  other_workspace.SetContentType(mojom::ContentType::Workspace);
  other_workspace.SetUrl(other_url);

  // A temporary conversation shares its workspace with a conversation that
  // stays open.
  ConversationHandler* temporary1 = CreateConversation();
  temporary1->SetTemporary(true);
  temporary1->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  auto temporary_client1 = CreateConversationClient(temporary1);
  ai_chat_service_->MaybeAssociateContent(&shared_workspace1,
                                          temporary1->get_conversation_uuid());
  ConversationHandler* open = CreateConversation();
  auto open_client = CreateConversationClient(open);
  ai_chat_service_->MaybeAssociateContent(&shared_workspace2,
                                          open->get_conversation_uuid());
  // Another temporary conversation has a workspace of its own.
  ConversationHandler* temporary2 = CreateConversation();
  temporary2->SetTemporary(true);
  temporary2->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  auto temporary_client2 = CreateConversationClient(temporary2);
  ai_chat_service_->MaybeAssociateContent(&other_workspace,
                                          temporary2->get_conversation_uuid());

  // The shared workspace is still referenced by the open conversation.
  const std::string temporary1_uuid = temporary1->get_conversation_uuid();
  DisconnectConversationClient(temporary_client1.get());
  WaitForConversationUnload();
  WaitForWorkspaceDeletions();
  EXPECT_FALSE(ai_chat_service_->GetConversation(temporary1_uuid));
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());

  const std::string temporary2_uuid = temporary2->get_conversation_uuid();
  DisconnectConversationClient(temporary_client2.get());
  WaitForConversationUnload();
  WaitForWorkspaceDeletions();
  EXPECT_FALSE(ai_chat_service_->GetConversation(temporary2_uuid));
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(other_url));
}

// Deleting every conversation (e.g. resetting Leo's data) also deletes the
// workspaces only the database referenced, as conversations that haven't been
// loaded do.
TEST_P(AIChatServiceUnitTest, DeleteConversations_DeletesPersistedWorkspaces) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL saved_url("workspace://11111111-1111-4111-8111-111111111111");
  const GURL live_url("workspace://22222222-2222-4222-8222-222222222222");
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  SetSavedWorkspaces(*mock_db, {saved_url});

  NiceMock<MockAssociatedContent> live_workspace;
  live_workspace.SetContentType(mojom::ContentType::Workspace);
  live_workspace.SetUrl(live_url);
  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  ai_chat_service_->MaybeAssociateContent(&live_workspace,
                                          handler->get_conversation_uuid());

  ai_chat_service_->DeleteConversations();
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(saved_url, live_url));
}

// If deleting every conversation fails, workspaces the database still
// references are kept.
TEST_P(AIChatServiceUnitTest,
       DeleteConversations_KeepsPersistedWorkspacesWhenDeletionFails) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL saved_url("workspace://11111111-1111-4111-8111-111111111111");
  const GURL live_url("workspace://22222222-2222-4222-8222-222222222222");
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  SetSavedWorkspaces(*mock_db, {saved_url},
                     /*delete_all_succeeds=*/false);

  // The live workspace was never saved, so nothing references it once its
  // conversation is gone.
  NiceMock<MockAssociatedContent> live_workspace;
  live_workspace.SetContentType(mojom::ContentType::Workspace);
  live_workspace.SetUrl(live_url);
  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  ai_chat_service_->MaybeAssociateContent(&live_workspace,
                                          handler->get_conversation_uuid());

  ai_chat_service_->DeleteConversations();
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(live_url));
}

// Disabling history deletes the saved conversations' workspaces, except those
// of conversations still open, which go once those conversations unload.
TEST_P(AIChatServiceUnitTest,
       DisableStoragePref_DeletesWorkspacesExceptForOpenConversations) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL saved_url("workspace://11111111-1111-4111-8111-111111111111");
  const GURL open_url("workspace://22222222-2222-4222-8222-222222222222");
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  SetSavedWorkspaces(*mock_db, {saved_url, open_url});

  // The conversation owns its workspace, as it does in production, so the
  // workspace doesn't keep the conversation loaded once it is closed.
  auto open_workspace = std::make_unique<NiceMock<MockAssociatedContent>>();
  open_workspace->SetContentType(mojom::ContentType::Workspace);
  open_workspace->SetUrl(open_url);
  ConversationHandler* handler = CreateConversation();
  handler->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  auto client = CreateConversationClient(handler);
  const std::string uuid = handler->get_conversation_uuid();
  ai_chat_service_->AssociateOwnedContent(std::move(open_workspace), uuid);

  // The database is detached straight away, so WaitForWorkspaceDeletions()
  // can't wait on it. Nothing else is deleted while the conversation is open.
  prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !deleted_workspaces.empty(); }));
  WaitForConversationUnload();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(saved_url));
  ASSERT_TRUE(ai_chat_service_->GetConversation(uuid));

  // The open conversation can't be persisted any more, so it is erased once
  // closed, along with its workspace. With no database, that happens straight
  // away.
  DisconnectConversationClient(client.get());
  WaitForConversationUnload();
  EXPECT_FALSE(ai_chat_service_->GetConversation(uuid));
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(saved_url, open_url));
}

// Removing a workspace from a conversation which stays loaded deletes the
// workspace's data, unless another conversation still references it.
TEST_P(AIChatServiceUnitTest,
       DisassociateContent_DeletesWorkspaceDataWhenNoLongerReferenced) {
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL shared_url("workspace://11111111-1111-4111-8111-111111111111");
  const GURL other_url("workspace://22222222-2222-4222-8222-222222222222");
  NiceMock<MockAssociatedContent> shared_workspace1;
  shared_workspace1.SetContentType(mojom::ContentType::Workspace);
  shared_workspace1.SetUrl(shared_url);
  NiceMock<MockAssociatedContent> shared_workspace2;
  shared_workspace2.SetContentType(mojom::ContentType::Workspace);
  shared_workspace2.SetUrl(shared_url);
  NiceMock<MockAssociatedContent> other_workspace;
  other_workspace.SetContentType(mojom::ContentType::Workspace);
  other_workspace.SetUrl(other_url);
  NiceMock<MockAssociatedContent> page;
  page.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler1 = CreateConversation();
  auto client1 = CreateConversationClient(handler1);
  const std::string uuid1 = handler1->get_conversation_uuid();
  ai_chat_service_->MaybeAssociateContent(&shared_workspace1, uuid1);
  ConversationHandler* handler2 = CreateConversation();
  auto client2 = CreateConversationClient(handler2);
  ai_chat_service_->MaybeAssociateContent(&shared_workspace2,
                                          handler2->get_conversation_uuid());
  ConversationHandler* handler3 = CreateConversation();
  auto client3 = CreateConversationClient(handler3);
  const std::string uuid3 = handler3->get_conversation_uuid();
  ai_chat_service_->MaybeAssociateContent(&other_workspace, uuid3);
  ai_chat_service_->MaybeAssociateContent(&page, uuid3);

  auto content_for = [](const MockAssociatedContent& content) {
    auto result = mojom::AssociatedContent::New();
    result->uuid = content.uuid();
    result->content_id = content.content_id();
    return result;
  };

  // The shared workspace is still referenced by the second conversation.
  ai_chat_service_->DisassociateContent(content_for(shared_workspace1), uuid1);
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());

  // Removing anything other than a workspace deletes nothing.
  ai_chat_service_->DisassociateContent(content_for(page), uuid3);
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());

  ai_chat_service_->DisassociateContent(content_for(other_workspace), uuid3);
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(other_url));
  EXPECT_TRUE(ai_chat_service_->GetConversation(uuid3));
}

// Clearing a conversation's content deletes the data of its workspaces.
TEST_P(AIChatServiceUnitTest, ClearContent_DeletesWorkspaceData) {
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  auto workspace = std::make_unique<NiceMock<MockAssociatedContent>>();
  workspace->SetContentType(mojom::ContentType::Workspace);
  workspace->SetUrl(workspace_url);
  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  ai_chat_service_->AssociateOwnedContent(std::move(workspace),
                                          handler->get_conversation_uuid());

  handler->associated_content_manager()->ClearContent();
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(workspace_url));
}

// Removing the entries a workspace was attached with (e.g. regenerating the
// answer whose tool attached it) deletes the workspace's data.
TEST_P(AIChatServiceUnitTest,
       RemoveContentAssociatedWithTurns_DeletesWorkspaceData) {
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  auto owned_workspace = std::make_unique<NiceMock<MockAssociatedContent>>();
  owned_workspace->SetContentType(mojom::ContentType::Workspace);
  owned_workspace->SetUrl(workspace_url);
  const std::string workspace_uuid = owned_workspace->uuid();
  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  ai_chat_service_->AssociateOwnedContent(std::move(owned_workspace),
                                          handler->get_conversation_uuid());
  auto* manager = handler->associated_content_manager();
  ASSERT_TRUE(manager->AssociateContentWithTurn(workspace_uuid, "turn"));

  // Removing other entries keeps the workspace.
  manager->RemoveContentAssociatedWithTurns({"other-turn"});
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());

  manager->RemoveContentAssociatedWithTurns({"turn"});
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(workspace_url));
}

// Entries are removed from the database after the content attached with them
// is removed from the conversation, so the workspace is only checked for
// references once that removal has been persisted.
TEST_P(AIChatServiceUnitTest,
       RemoveContentAssociatedWithTurns_DeletesWorkspaceOnceEntryIsDeleted) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  bool entry_deleted = false;
  ON_CALL(*mock_db, GetWorkspaceUrls()).WillByDefault([&] {
    return std::make_optional(entry_deleted
                                  ? base::flat_set<GURL>()
                                  : base::flat_set<GURL>({workspace_url}));
  });
  ON_CALL(*mock_db, DeleteConversationEntry("turn"))
      .WillByDefault([&](std::string_view) {
        entry_deleted = true;
        return true;
      });

  auto owned_workspace = std::make_unique<NiceMock<MockAssociatedContent>>();
  owned_workspace->SetContentType(mojom::ContentType::Workspace);
  owned_workspace->SetUrl(workspace_url);
  const std::string workspace_uuid = owned_workspace->uuid();
  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  ai_chat_service_->AssociateOwnedContent(std::move(owned_workspace),
                                          handler->get_conversation_uuid());
  auto* manager = handler->associated_content_manager();
  ASSERT_TRUE(manager->AssociateContentWithTurn(workspace_uuid, "turn"));

  // As the conversation does when an entry is removed.
  manager->RemoveContentAssociatedWithTurns({"turn"});
  ai_chat_service_->OnConversationEntryRemoved(handler, "turn");
  WaitForWorkspaceDeletions();
  EXPECT_TRUE(entry_deleted);
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(workspace_url));
}

// A workspace removed from one conversation is kept while the database still
// references it.
TEST_P(AIChatServiceUnitTest,
       DisassociateContent_KeepsWorkspacesTheDatabaseReferences) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces);

  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  SetSavedWorkspaces(*mock_db, {workspace_url});

  NiceMock<MockAssociatedContent> workspace;
  workspace.SetContentType(mojom::ContentType::Workspace);
  workspace.SetUrl(workspace_url);
  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  const std::string uuid = handler->get_conversation_uuid();
  ai_chat_service_->MaybeAssociateContent(&workspace, uuid);

  auto content = mojom::AssociatedContent::New();
  content->uuid = workspace.uuid();
  content->content_id = workspace.content_id();
  ai_chat_service_->DisassociateContent(content, uuid);
  WaitForWorkspaceDeletions();
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());
}

TEST_P(AIChatServiceUnitTest,
       DeleteTemporaryConversations_DeletesWorkspaceData) {
  TestDeletingUnpersistedConversationsDeletesWorkspaceData(
      /*temporary=*/true);
}

TEST_P(AIChatServiceUnitTest,
       DeleteConversationsWithStorageDisabled_DeletesWorkspaceData) {
  DisableStorage();
  TestDeletingUnpersistedConversationsDeletesWorkspaceData(
      /*temporary=*/false);
}

// A temporary conversation still loaded at shutdown leaves its workspace's
// data behind, as it can't be relied on to be deleted while the profile shuts
// down, so it's deleted at the next startup.
TEST_P(AIChatServiceUnitTest,
       TemporaryConversationAtShutdown_WorkspaceDeletedAtStartup) {
  std::vector<GURL> deleted_at_shutdown;
  UseWorkspaceDataDeleter(deleted_at_shutdown);
  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  ConversationHandler* handler =
      CreateConversationWithWorkspace(workspace_url, /*temporary=*/true);
  // Kept open, so it's still loaded at shutdown.
  auto client = CreateConversationClient(handler);
  WaitForWorkspaceDeletions();

  client.reset();
  RestartService();
  EXPECT_THAT(deleted_at_shutdown, testing::IsEmpty());

  std::vector<GURL> deleted_at_startup;
  UseWorkspaceDataDeleter(deleted_at_startup, {workspace_url});
  if (!features::IsAIChatHistoryEnabled()) {
    // Storage is on, but the database isn't opened while the history feature
    // is off, so what it references isn't known. That's decided as the deleter
    // is set, so nothing is pending.
    EXPECT_FALSE(
        ai_chat_service_
            ->unreferenced_stored_workspaces_deletion_started_for_testing()
            .is_signaled());
    EXPECT_THAT(deleted_at_startup, testing::IsEmpty());
    return;
  }
  WaitForStartupWorkspaceCleanup();
  EXPECT_THAT(deleted_at_startup, testing::ElementsAre(workspace_url));
}

// With history off, no conversation is persisted, so the workspaces with
// stored data at startup are those of conversations still loaded at the last
// shutdown, and are all deleted.
TEST_P(AIChatServiceUnitTest,
       ConversationAtShutdownWithStorageDisabled_WorkspaceDeletedAtStartup) {
  DisableStorage();
  std::vector<GURL> deleted_at_shutdown;
  UseWorkspaceDataDeleter(deleted_at_shutdown);
  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  ConversationHandler* handler =
      CreateConversationWithWorkspace(workspace_url, /*temporary=*/false);
  auto client = CreateConversationClient(handler);
  WaitForWorkspaceDeletions();

  client.reset();
  RestartService();
  EXPECT_THAT(deleted_at_shutdown, testing::IsEmpty());

  const GURL other_url("workspace://22222222-2222-4222-8222-222222222222");
  std::vector<GURL> deleted_at_startup;
  UseWorkspaceDataDeleter(deleted_at_startup, {workspace_url, other_url});
  WaitForStartupWorkspaceCleanup();
  EXPECT_THAT(deleted_at_startup,
              testing::UnorderedElementsAre(workspace_url, other_url));
}

// The workspaces of persisted conversations keep their data at startup.
TEST_P(AIChatServiceUnitTest, Startup_KeepsWorkspacesTheDatabaseReferences) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  const GURL saved_url("workspace://11111111-1111-4111-8111-111111111111");
  const GURL unsaved_url("workspace://22222222-2222-4222-8222-222222222222");
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  SetSavedWorkspaces(*mock_db, {saved_url});

  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces, {saved_url, unsaved_url});
  WaitForStartupWorkspaceCleanup();
  EXPECT_THAT(deleted_workspaces, testing::ElementsAre(unsaved_url));
}

// Nothing is deleted at startup if the persisted conversations' workspaces
// can't be read, as they may reference any of them.
TEST_P(AIChatServiceUnitTest, Startup_KeepsWorkspacesIfDatabaseCantBeRead) {
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  NiceMock<MockAIChatDatabase>* mock_db = UseMockDatabase();
  ON_CALL(*mock_db, GetWorkspaceUrls())
      .WillByDefault(testing::Return(std::optional<base::flat_set<GURL>>()));

  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(
      deleted_workspaces,
      {GURL("workspace://11111111-1111-4111-8111-111111111111")});
  WaitForStartupWorkspaceCleanup();
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());
}

// Workspaces attached to a conversation of this session keep their data,
// whether or not it can be persisted.
TEST_P(AIChatServiceUnitTest, Startup_KeepsWorkspacesOfLoadedConversations) {
  // Nothing is cleaned up at startup while the history feature is off and
  // storage is on (see TemporaryConversationAtShutdown_*).
  if (!features::IsAIChatHistoryEnabled()) {
    return;
  }
  const GURL workspace_url("workspace://11111111-1111-4111-8111-111111111111");
  ConversationHandler* handler =
      CreateConversationWithWorkspace(workspace_url, /*temporary=*/true);
  auto client = CreateConversationClient(handler);

  std::vector<GURL> deleted_workspaces;
  UseWorkspaceDataDeleter(deleted_workspaces, {workspace_url});
  WaitForStartupWorkspaceCleanup();
  EXPECT_THAT(deleted_workspaces, testing::IsEmpty());
}

TEST_P(
    AIChatServiceUnitTest,
    CreateConversationHandlerForContent_ShouldNotAssociate_WhenPageContextEnabledInitiallyDisabled) {
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndDisableFeature(
      features::kPageContextEnabledInitially);

  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));
  ConversationHandler* conversation =
      ai_chat_service_->CreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation);
  EXPECT_FALSE(conversation->should_send_page_contents());

  // Conversation should still be associated with the content, even though its
  // not being sent.
  EXPECT_EQ(
      conversation,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));
}

TEST_P(
    AIChatServiceUnitTest,
    CreateConversationHandlerForContent_ShouldAssociate_WhenPageContextEnabledInitiallyEnabled) {
  base::test::ScopedFeatureList scoped_feature_list;
  scoped_feature_list.InitAndEnableFeature(
      features::kPageContextEnabledInitially);

  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));
  ConversationHandler* conversation =
      ai_chat_service_->CreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr());
  ASSERT_TRUE(conversation);
  EXPECT_TRUE(conversation->should_send_page_contents());

  // Conversation should be associated with the content
  EXPECT_EQ(
      conversation,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest, MaybeAssociateContent) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler = CreateConversation();
  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler->get_conversation_uuid());

  EXPECT_TRUE(handler->associated_content_manager()->HasAssociatedContent());

  EXPECT_EQ(handler, ai_chat_service_->GetOrCreateConversationHandlerForContent(
                         associated_content.content_id(),
                         associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest,
       MaybeAssociateContent_AlreadyAttachedToOtherConversation) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler1 = CreateConversation();
  ConversationHandler* handler2 = CreateConversation();
  auto client1 = CreateConversationClient(handler1);
  auto client2 = CreateConversationClient(handler2);

  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler1->get_conversation_uuid());

  EXPECT_TRUE(handler1->associated_content_manager()->HasAssociatedContent());

  EXPECT_EQ(
      handler1,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));

  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler2->get_conversation_uuid());

  EXPECT_TRUE(handler1->associated_content_manager()->HasAssociatedContent());
  EXPECT_TRUE(handler2->associated_content_manager()->HasAssociatedContent());

  EXPECT_EQ(
      handler2,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest, MaybeAssociateContent_InvalidScheme) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("chrome://example"));

  ConversationHandler* handler = CreateConversation();
  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler->get_conversation_uuid());

  EXPECT_FALSE(handler->associated_content_manager()->HasAssociatedContent());
  EXPECT_EQ(handler, ai_chat_service_->GetOrCreateConversationHandlerForContent(
                         associated_content.content_id(),
                         associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest, DisassociateContent) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler->get_conversation_uuid());

  ASSERT_TRUE(handler->associated_content_manager()->HasAssociatedContent());
  EXPECT_EQ(handler, ai_chat_service_->GetOrCreateConversationHandlerForContent(
                         associated_content.content_id(),
                         associated_content.GetWeakPtr()));

  auto content = std::move(
      handler->associated_content_manager()->GetAssociatedContent()[0]);
  ai_chat_service_->DisassociateContent(content,
                                        handler->get_conversation_uuid());

  EXPECT_FALSE(handler->associated_content_manager()->HasAssociatedContent());
  EXPECT_NE(handler, ai_chat_service_->GetOrCreateConversationHandlerForContent(
                         associated_content.content_id(),
                         associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest, DisassociateContent_NotAttached) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);

  EXPECT_FALSE(handler->associated_content_manager()->HasAssociatedContent());

  auto content = mojom::AssociatedContent::New();
  content->uuid = associated_content.uuid();
  ai_chat_service_->DisassociateContent(content,
                                        handler->get_conversation_uuid());

  EXPECT_FALSE(handler->associated_content_manager()->HasAssociatedContent());
  EXPECT_NE(handler, ai_chat_service_->GetOrCreateConversationHandlerForContent(
                         associated_content.content_id(),
                         associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest, DisassociateContent_NotAttachedInvalidScheme) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("chrome://example"));

  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);

  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler->get_conversation_uuid());

  EXPECT_FALSE(handler->associated_content_manager()->HasAssociatedContent());
  EXPECT_EQ(handler, ai_chat_service_->GetOrCreateConversationHandlerForContent(
                         associated_content.content_id(),
                         associated_content.GetWeakPtr()));

  auto content = mojom::AssociatedContent::New();
  content->uuid = associated_content.uuid();
  content->content_id = associated_content.content_id();
  ai_chat_service_->DisassociateContent(content,
                                        handler->get_conversation_uuid());

  EXPECT_FALSE(handler->associated_content_manager()->HasAssociatedContent());
  EXPECT_NE(handler, ai_chat_service_->GetOrCreateConversationHandlerForContent(
                         associated_content.content_id(),
                         associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest, DisassociateContent_AttachedToOtherConversation) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler1 = CreateConversation();
  ConversationHandler* handler2 = CreateConversation();
  auto client1 = CreateConversationClient(handler1);
  auto client2 = CreateConversationClient(handler2);

  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler1->get_conversation_uuid());

  EXPECT_TRUE(handler1->associated_content_manager()->HasAssociatedContent());
  EXPECT_EQ(
      handler1,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));

  ai_chat_service_->MaybeAssociateContent(&associated_content,
                                          handler2->get_conversation_uuid());

  EXPECT_TRUE(handler2->associated_content_manager()->HasAssociatedContent());
  EXPECT_EQ(
      handler2,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));

  auto content = mojom::AssociatedContent::New();
  content->uuid = associated_content.uuid();
  ai_chat_service_->DisassociateContent(content,
                                        handler1->get_conversation_uuid());

  EXPECT_FALSE(handler1->associated_content_manager()->HasAssociatedContent());
  EXPECT_TRUE(handler2->associated_content_manager()->HasAssociatedContent());
  EXPECT_EQ(
      handler2,
      ai_chat_service_->GetOrCreateConversationHandlerForContent(
          associated_content.content_id(), associated_content.GetWeakPtr()));
}

TEST_P(AIChatServiceUnitTest, DeleteAssociatedWebContent) {
  // Only valid when history is enabled
  if (!IsAIChatHistoryEnabled()) {
    return;
  }

  const GURL content_url("https://example.com");
  const std::u16string page_title = u"page title";
  const std::string page_content = "page content";

  struct Data {
    NiceMock<MockAssociatedContent> associated_content;
    raw_ptr<ConversationHandler> conversation_handler;
    std::unique_ptr<MockConversationHandlerClient> client;
  };
  std::array<Data, 3> data;

  // First conversation and its content should stay alive and still report
  // actual content info even though it falls in the deletion time range.
  // Second conversation should have its content archived and should report
  // empty content info since it falls in the deletion time range.
  // Third conversation should have its content archived but should report
  // actual content info since it does not fall in the deletion time range.

  for (int i = 0; i < 3; i++) {
    data[i].associated_content.SetUrl(content_url);
    data[i].associated_content.SetTitle(page_title);
    data[i].associated_content.SetTextContent(page_content);
    data[i].associated_content.SetContentId(i);

    data[i].conversation_handler =
        ai_chat_service_->GetOrCreateConversationHandlerForContent(
            data[i].associated_content.content_id(),
            data[i].associated_content.GetWeakPtr());
    ASSERT_TRUE(data[i].conversation_handler);
    WaitForAssociatedContentFetch(
        data[i].conversation_handler->associated_content_manager());
    data[i].client = CreateConversationClient(data[i].conversation_handler);
    data[i].conversation_handler->SetChatHistoryForTesting(
        CreateSampleChatHistory(1u, -3 + i));

    // Verify associated are initially correct
    {
      SCOPED_TRACE(testing::Message() << "data index: " << i);
      base::test::TestFuture<std::vector<mojom::AssociatedContentPtr>> future;
      data[i].conversation_handler->GetAssociatedContentInfo(
          future.GetCallback());
      std::vector<mojom::AssociatedContentPtr> site_info = future.Take();
      ASSERT_EQ(site_info.size(), 1u);
      EXPECT_EQ(site_info[0]->url, content_url);
      EXPECT_EQ(site_info[0]->title, base::UTF16ToUTF8(page_title));
    }
  }

  // Archive content for conversations 2 and 3
  data[1].conversation_handler->associated_content_manager()->OnRequestArchive(
      &data[1].associated_content);
  data[2].conversation_handler->associated_content_manager()->OnRequestArchive(
      &data[2].associated_content);

  // Delete associated content from conversations between 1 hours ago and 3
  // hours ago.
  base::test::TestFuture<bool> deletion_future;
  ai_chat_service_->DeleteAssociatedWebContent(
      base::Time::Now() - base::Minutes(182),
      base::Time::Now() - base::Minutes(70), deletion_future.GetCallback());
  EXPECT_TRUE(deletion_future.Get());

  ExpectConversationsSize(FROM_HERE, 3);

  // The reload after the deletion refreshes each handler's archived content
  // from the database; wait for those reads and their replies.
  FlushDatabase();

  for (int i = 0; i < 3; i++) {
    SCOPED_TRACE(testing::Message() << "data index: " << i);
    {
      base::test::TestFuture<std::vector<mojom::AssociatedContentPtr>> future;
      data[i].conversation_handler->GetAssociatedContentInfo(
          future.GetCallback());
      std::vector<mojom::AssociatedContentPtr> site_info = future.Take();
      if (i == 1) {
        EXPECT_EQ(0u, site_info.size());
      } else {
        ASSERT_EQ(site_info.size(), 1u);
        EXPECT_EQ(site_info[0]->url, content_url);
        EXPECT_EQ(site_info[0]->title, base::UTF16ToUTF8(page_title));
      }
    }

    base::test::TestFuture<void> page_content_future;
    data[i].conversation_handler->associated_content_manager()->GetContent(
        page_content_future.GetCallback());
    ASSERT_TRUE(page_content_future.Wait());
    auto page_contents = data[i]
                             .conversation_handler->associated_content_manager()
                             ->GetCachedContents();
    if (i == 1) {
      EXPECT_TRUE(page_contents.empty()) << i << " content was not empty";
    } else {
      ASSERT_EQ(page_contents.size(), 1u);
      EXPECT_EQ(page_contents[0].get().content, page_content)
          << i << " content did not match";
    }
  }
}

TEST_P(AIChatServiceUnitTest, GetSuggestedTopics_CacheTopics) {
  ai_chat_service_->SetTabOrganizationEngineForTesting(
      std::make_unique<testing::NiceMock<ai_chat::MockEngineConsumer>>());
  auto* engine = static_cast<MockEngineConsumer*>(
      ai_chat_service_->GetTabOrganizationEngineForTesting());

  std::vector<std::string> topics1{"topic1"};
  std::vector<std::string> topics2{"topic2"};
  EXPECT_CALL(*engine, GetSuggestedTopics(_, _))
      .WillOnce(base::test::RunOnceCallback<1>(topics1))
      .WillOnce(base::test::RunOnceCallback<1>(topics2));

  TestGetSuggestedTopics(topics1);
  TestGetSuggestedTopics(topics1);
  ai_chat_service_->TabDataChanged({});
  TestGetSuggestedTopics(topics2);
}

TEST_P(AIChatServiceUnitTest, GetSuggestedTopics_ModelChangeDropsCache) {
  ai_chat_service_->SetTabOrganizationEngineForTesting(
      std::make_unique<testing::NiceMock<ai_chat::MockEngineConsumer>>());
  auto* engine = static_cast<MockEngineConsumer*>(
      ai_chat_service_->GetTabOrganizationEngineForTesting());

  std::vector<std::string> topics1{"topic1"};
  EXPECT_CALL(*engine, GetSuggestedTopics(_, _))
      .WillOnce(base::test::RunOnceCallback<1>(topics1));

  TestGetSuggestedTopics(topics1);
  TestGetSuggestedTopics(topics1);

  // Topics describe what one model made of the tabs, so picking a different
  // model for tab focus has to ask again rather than reuse them.
  prefs_.SetString(prefs::kBraveAIChatTabOrganizationModelKey,
                   kClaudeSonnetModelKey);

  ai_chat_service_->SetTabOrganizationEngineForTesting(
      std::make_unique<testing::NiceMock<ai_chat::MockEngineConsumer>>());
  auto* new_engine = static_cast<MockEngineConsumer*>(
      ai_chat_service_->GetTabOrganizationEngineForTesting());
  std::vector<std::string> topics2{"topic2"};
  EXPECT_CALL(*new_engine, GetSuggestedTopics(_, _))
      .WillOnce(base::test::RunOnceCallback<1>(topics2));

  TestGetSuggestedTopics(topics2);
}

TEST_P(AIChatServiceUnitTest,
       GetSuggestedTopics_SendPageContentChangeDropsCache) {
  ai_chat_service_->SetTabOrganizationEngineForTesting(
      std::make_unique<testing::NiceMock<ai_chat::MockEngineConsumer>>());
  auto* engine = static_cast<MockEngineConsumer*>(
      ai_chat_service_->GetTabOrganizationEngineForTesting());

  std::vector<std::string> topics1{"topic1"};
  std::vector<std::string> topics2{"topic2"};
  EXPECT_CALL(*engine, GetSuggestedTopics(_, _))
      .WillOnce(base::test::RunOnceCallback<1>(topics1))
      .WillOnce(base::test::RunOnceCallback<1>(topics2));

  TestGetSuggestedTopics(topics1);
  TestGetSuggestedTopics(topics1);

  // Whether page excerpts went out is part of what the model was asked, so
  // changing it has to ask again rather than reuse the previous answer.
  prefs_.SetBoolean(prefs::kBraveAIChatTabOrganizationSendPageContent, true);

  TestGetSuggestedTopics(topics2);
}

// Page excerpts arrive from background indexing, which is neither a pref
// change nor a tab list change, so the cache has to notice them itself.
TEST_P(AIChatServiceUnitTest, GetSuggestedTopics_PassagesArrivingDropCache) {
  ai_chat_service_->SetTabOrganizationEngineForTesting(
      std::make_unique<testing::NiceMock<ai_chat::MockEngineConsumer>>());
  auto* engine = static_cast<MockEngineConsumer*>(
      ai_chat_service_->GetTabOrganizationEngineForTesting());

  std::vector<std::string> title_only_topics{"from the title"};
  std::vector<std::string> content_topics{"from the page text"};
  EXPECT_CALL(*engine, GetSuggestedTopics(_, _))
      .WillOnce(base::test::RunOnceCallback<1>(title_only_topics))
      .WillOnce(base::test::RunOnceCallback<1>(content_topics));

  // The same tab either way: only its passages differ.
  std::vector<Tab> before_indexing{{"id", "title", url::Origin()}};
  std::vector<Tab> after_indexing{
      {"id", "title", url::Origin(), {"an indexed excerpt"}}};

  TestGetSuggestedTopics(title_only_topics, before_indexing);
  // Still nothing indexed, so the answer is reused rather than asked again.
  TestGetSuggestedTopics(title_only_topics, before_indexing);
  // Passages showed up, so ask again instead of serving the title-only topics.
  TestGetSuggestedTopics(content_topics, after_indexing);
  // And the new count is what gets cached, so this one is reused too.
  TestGetSuggestedTopics(content_topics, after_indexing);
}

TEST_P(AIChatServiceUnitTest, GetSuggestedTopics_EmptyTabs) {
  base::test::TestFuture<
      base::expected<std::vector<std::string>, mojom::APIError>>
      future;
  ai_chat_service_->GetSuggestedTopics({}, future.GetCallback());
  EXPECT_EQ(future.Take(), base::unexpected(mojom::APIError::InternalError));
}

TEST_P(AIChatServiceUnitTest, GetFocusTabs_EmptyTabs) {
  base::test::TestFuture<
      base::expected<std::vector<std::string>, mojom::APIError>>
      future;
  ai_chat_service_->GetFocusTabs({}, "topic", future.GetCallback());
  EXPECT_EQ(future.Take(), base::unexpected(mojom::APIError::InternalError));
}

TEST_P(AIChatServiceUnitTest,
       CreateTabOrganizationEngineIfNeeded_InvalidModelKey) {
  // Set the pref to a key that doesn't resolve to any valid model.
  prefs_.SetString(prefs::kBraveAIChatTabOrganizationModelKey,
                   "nonexistent-model");

  // The first request creates the tab organization engine, falling back to the
  // automatic model for the unresolvable key. A credential manager whose
  // premium status is never answered keeps the request pending, so its
  // callback is not expected to run.
  ai_chat_service_->SetCredentialManagerForTesting(
      std::make_unique<NiceMock<MockAIChatCredentialManager>>(
          base::NullCallback(), &local_state_));
  ai_chat_service_->GetSuggestedTopics({{"id", "title", url::Origin()}},
                                       base::DoNothing());

  auto* engine = ai_chat_service_->GetTabOrganizationEngineForTesting();
  ASSERT_NE(engine, nullptr);

  EXPECT_EQ(engine->GetModelName(), "automatic");
}

TEST_P(AIChatServiceUnitTest, TemporaryConversation_NoDatabaseInteraction) {
  // We create mock DB object regardless of whether history is enabled.
  // In real case, there's no DB object at all if history is disabled, this
  // test is irrelevant when there's no DB object at all.
  if (!IsAIChatHistoryEnabled()) {
    return;
  }

  // Create a mock database. It is bound as its concrete type so the mock is
  // constructed in place, then upcast-moved into the AIChatDatabase-typed
  // SetDatabaseForTesting() below. Grab a pointer to it off the sequence to
  // set expectations on.
  auto mock_db = base::SequenceBound<NiceMock<MockAIChatDatabase>>(
      task_environment_.GetMainThreadTaskRunner());
  MockAIChatDatabase* mock_db_ptr = nullptr;
  mock_db.PostTaskWithThisObject(base::BindLambdaForTesting(
      [&](NiceMock<MockAIChatDatabase>* db) { mock_db_ptr = db; }));
  ASSERT_TRUE(base::test::RunUntil([&] { return mock_db_ptr != nullptr; }));

  // Set up expectations - no database calls should be made
  EXPECT_CALL(*mock_db_ptr, AddConversation(_, _, _)).Times(0);
  EXPECT_CALL(*mock_db_ptr, AddConversationEntry(_, _, _)).Times(0);
  EXPECT_CALL(*mock_db_ptr, AddOrUpdateAssociatedContent(_, _, _)).Times(0);
  EXPECT_CALL(*mock_db_ptr, UpdateConversationTitle(_, _)).Times(0);
  EXPECT_CALL(*mock_db_ptr, UpdateConversationModelKey).Times(0);
  EXPECT_CALL(*mock_db_ptr, UpdateConversationTokenInfo(_, _, _)).Times(0);
  EXPECT_CALL(*mock_db_ptr, UpdateThreadTokenInfo(_, _, _)).Times(0);
  EXPECT_CALL(*mock_db_ptr, DeleteConversationEntry(_)).Times(0);
  EXPECT_CALL(*mock_db_ptr, DeleteConversation(_)).Times(0);
  EXPECT_CALL(*mock_db_ptr, UpdateUploadedFiles(_, _)).Times(0);

  // Replace the real database with our mock
  ai_chat_service_->SetDatabaseForTesting(std::move(mock_db));

  // Create a temporary conversation
  ConversationHandler* conversation = CreateConversation();
  auto client = CreateConversationClient(conversation);

  conversation->SetTemporary(true);
  auto uuid = conversation->get_conversation_uuid();

  // This would trigger OnConversationEntryAdded.
  conversation->SetChatHistoryForTesting(CreateSampleChatHistory(1u));

  // Test title change
  ai_chat_service_->OnConversationTitleChanged(uuid, "New Title");

  // Test token info change
  ai_chat_service_->OnConversationTokenInfoChanged(uuid, std::nullopt, 100, 50);

  // Test removing a message
  ai_chat_service_->OnConversationEntryRemoved(conversation, "uuid");

  // Test screenshots added to an entry once it was sent
  ai_chat_service_->OnConversationEntryUploadedFilesChanged(
      conversation, *conversation->GetConversationHistory()[0]);

  DisconnectConversationClient(client.get());

  // Verify no database calls were made
  testing::Mock::VerifyAndClearExpectations(mock_db_ptr);

  // Also do a simple sanity test with permanent conversation (test add only),
  // just for making sure our mock is working as expected. Permanent
  // conversation is already tested in other test cases.
  ConversationHandler* permanent_conversation = CreateConversation();
  auto client2 = CreateConversationClient(permanent_conversation);
  ASSERT_FALSE(permanent_conversation->GetIsTemporary());
  permanent_conversation->SetChatHistoryForTesting(CreateSampleChatHistory(1u));
  EXPECT_CALL(*mock_db_ptr, AddConversation(_, _, _)).Times(1);
  EXPECT_CALL(*mock_db_ptr, AddConversationEntry(_, _, _)).Times(1);
  EXPECT_CALL(*mock_db_ptr, UpdateConversationModelKey).Times(1);
  DisconnectConversationClient(client2.get());
  testing::Mock::VerifyAndClearExpectations(mock_db_ptr);
}

TEST_P(AIChatServiceUnitTest, GetDefaultAIEngineFallsBackToAutomaticWhenStale) {
  model_service_->SetDefaultModelKeyWithoutValidationForTesting(
      "this-model-key-does-not-exist");

  auto engine = ai_chat_service_->GetDefaultAIEngine();
  ASSERT_TRUE(engine);
  auto expected_name =
      model_service_->GetLeoModelNameByKey(kChatAutomaticModelKey);
  ASSERT_TRUE(expected_name.has_value());
  EXPECT_EQ(engine->GetModelName(), expected_name.value());
}

TEST_P(AIChatServiceUnitTest,
       OnConversationEntryAdded_GetsLatestAssociatedContent) {
  NiceMock<MockAssociatedContent> associated_content;
  associated_content.SetUrl(GURL("https://example.com"));

  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);

  // Don't notify listeners the content has been updated.
  handler->associated_content_manager()->AddContent(&associated_content,
                                                    /*notify_updated=*/false);

  // |associated_content| shouldn't have been updated on the metadata yet.
  EXPECT_EQ(handler->GetMetadataForTesting().associated_content.size(), 0u);

  handler->SubmitHumanConversationEntry("Human message", {});

  EXPECT_EQ(handler->GetMetadataForTesting().associated_content.size(), 1u);
}

TEST_P(AIChatServiceUnitTest, InitializeTools_MemoryDisabled) {
  // Test that no memory tool is created when memory is disabled
  prefs_.SetBoolean(prefs::kBraveAIChatUserMemoryEnabled, false);
  ResetService();

  EXPECT_FALSE(ai_chat_service_->GetMemoryToolForTesting());
}

TEST_P(AIChatServiceUnitTest, InitializeTools_MemoryEnabled) {
  // Test that memory tool is created when memory is enabled
  prefs_.SetBoolean(prefs::kBraveAIChatUserMemoryEnabled, true);
  ResetService();

  EXPECT_TRUE(ai_chat_service_->GetMemoryToolForTesting());
}

TEST_P(AIChatServiceUnitTest, OnMemoryEnabledChanged_EnabledToDisabled) {
  // Start with memory enabled
  prefs_.SetBoolean(prefs::kBraveAIChatUserMemoryEnabled, true);
  ResetService();

  // Verify memory tool exists
  EXPECT_TRUE(ai_chat_service_->GetMemoryToolForTesting());

  // Disable memory
  prefs_.SetBoolean(prefs::kBraveAIChatUserMemoryEnabled, false);

  // Verify memory tool is removed
  EXPECT_FALSE(ai_chat_service_->GetMemoryToolForTesting());
}

TEST_P(AIChatServiceUnitTest, OnMemoryEnabledChanged_DisabledToEnabled) {
  // Start with memory disabled
  prefs_.SetBoolean(prefs::kBraveAIChatUserMemoryEnabled, false);
  ResetService();

  // Verify no memory tool exists
  EXPECT_FALSE(ai_chat_service_->GetMemoryToolForTesting());

  // Enable memory
  prefs_.SetBoolean(prefs::kBraveAIChatUserMemoryEnabled, true);

  // Verify memory tool is added
  EXPECT_TRUE(ai_chat_service_->GetMemoryToolForTesting());
}

TEST_P(AIChatServiceUnitTest, GetSkills) {
  // Add a skill to preferences directly
  prefs::AddSkillToPrefs("test", "Test prompt", "model", prefs_);

  base::test::TestFuture<std::vector<mojom::SkillPtr>> future;
  ai_chat_service_->GetSkills(future.GetCallback());
  std::vector<mojom::SkillPtr> result = future.Take();
  ASSERT_EQ(result.size(), 1u);
  EXPECT_EQ(result[0]->shortcut, "test");
  EXPECT_EQ(result[0]->prompt, "Test prompt");
  EXPECT_EQ(result[0]->model, "model");
}

TEST_P(AIChatServiceUnitTest, ServiceStateHasContentAgentUserSelectable) {
  for (bool is_user_selectable : {false, true}) {
    SCOPED_TRACE(testing::Message()
                 << "is_user_selectable: " << is_user_selectable);
    ai_chat_service_->set_content_agent_user_selectable(is_user_selectable);

    mojo::PendingRemote<mojom::ServiceObserver> observer;
    auto observer_receiver = observer.InitWithNewPipeAndPassReceiver();
    base::test::TestFuture<mojom::ServiceStatePtr, GenerationStates>
        state_future;
    ai_chat_service_->BindObserver(
        std::move(observer),
        state_future
            .GetCallback<mojom::ServiceStatePtr, const GenerationStates&>());

    EXPECT_EQ(state_future.Get<0>()->is_content_agent_user_selectable,
              is_user_selectable);
  }
}

TEST_P(AIChatServiceUnitTest, CreateSkill) {
  MockServiceClient mock_client(ai_chat_service_.get());
  base::test::TestFuture<void> future;
  EXPECT_CALL(mock_client, OnSkillsChanged(_))
      .WillOnce([&](std::vector<mojom::SkillPtr> skills) {
        ASSERT_EQ(skills.size(), 1u);
        EXPECT_EQ(skills[0]->shortcut, "test_shortcut");
        EXPECT_EQ(skills[0]->prompt, "Test prompt");
        EXPECT_EQ(skills[0]->model, "test_model");
        future.SetValue();
      });

  ai_chat_service_->CreateSkill("test_shortcut", "Test prompt", "test_model");
  ASSERT_TRUE(future.Wait());
}

TEST_P(AIChatServiceUnitTest, UpdateSkill) {
  // First create a skill
  prefs::AddSkillToPrefs("original", "Original prompt", "original_model",
                         prefs_);
  auto skills = prefs::GetSkillsFromPrefs(prefs_);
  ASSERT_EQ(skills.size(), 1u);
  std::string id = skills[0]->id;

  MockServiceClient mock_client(ai_chat_service_.get());
  base::test::TestFuture<void> future;
  EXPECT_CALL(mock_client, OnSkillsChanged(_))
      .WillOnce([&](std::vector<mojom::SkillPtr> skills) {
        ASSERT_EQ(skills.size(), 1u);
        EXPECT_EQ(skills[0]->shortcut, "updated_shortcut");
        EXPECT_EQ(skills[0]->prompt, "Updated prompt");
        EXPECT_EQ(skills[0]->model, "updated_model");
        future.SetValue();
      });

  ai_chat_service_->UpdateSkill(id, "updated_shortcut", "Updated prompt",
                                "updated_model");
  ASSERT_TRUE(future.Wait());
}

TEST_P(AIChatServiceUnitTest, DeleteSkill) {
  prefs::AddSkillToPrefs("test", "Test prompt", "model", prefs_);
  auto skills = prefs::GetSkillsFromPrefs(prefs_);
  ASSERT_EQ(skills.size(), 1u);
  std::string id = skills[0]->id;

  MockServiceClient mock_client(ai_chat_service_.get());
  base::test::TestFuture<void> future;
  EXPECT_CALL(mock_client, OnSkillsChanged(_))
      .WillOnce([&](std::vector<mojom::SkillPtr> skills) {
        EXPECT_TRUE(skills.empty());
        future.SetValue();
      });

  ai_chat_service_->DeleteSkill(id);
  ASSERT_TRUE(future.Wait());

  // Verify it was deleted
  auto mode = prefs::GetSkillFromPrefs(prefs_, id);
  EXPECT_FALSE(mode);

  auto all_skills = prefs::GetSkillsFromPrefs(prefs_);
  EXPECT_TRUE(all_skills.empty());
}

TEST_P(AIChatServiceUnitTest, GenerationState_SetsGenerating) {
  ConversationHandler* handler = CreateConversation();
  CompleteGeneration(StartGeneration(handler, *client_));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_CompletedNotViewed_WhenBackground) {
  ConversationHandler* handler = CreateConversation();
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
}

TEST_P(AIChatServiceUnitTest, GenerationState_CompletionWhileViewed_StaysIdle) {
  ConversationHandler* handler = CreateConversation();
  auto client = CreateVisibleConversationClient(handler);
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationIdle(*client_, handler->get_conversation_uuid(),
                       base::BindOnce(&CompleteGeneration, std::move(resolve)));
}

TEST_P(AIChatServiceUnitTest, GenerationState_StopWhileIdle_StaysIdle) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  EXPECT_CALL(*notifications, ShowCompletionNotification).Times(0);

  ConversationHandler* idle = CreateConversation();
  EXPECT_CALL(*client_, OnConversationGenerationStateChanged).Times(0);
  ai_chat_service_->OnRequestInProgressChanged(idle, false);

  // Observer messages arrive in order, so once a later change arrives, any
  // change for |idle| would already have been delivered.
  ConversationHandler* other = CreateConversation();
  ExpectGenerationState(
      *client_, other->get_conversation_uuid(),
      mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting(
          [&] { ai_chat_service_->OnRequestInProgressChanged(other, true); }));
}

TEST_P(AIChatServiceUnitTest, GenerationState_RepeatedInProgressNotifiesOnce) {
  ConversationHandler* handler = CreateConversation();
  auto resolve = StartGeneration(handler, *client_);

  EXPECT_CALL(*client_, OnConversationGenerationStateChanged).Times(0);
  ai_chat_service_->OnRequestInProgressChanged(handler, true);

  // Observer messages arrive in order, so once a later change arrives, a
  // repeated notification for |handler| would already have been delivered.
  ConversationHandler* other = CreateConversation();
  ExpectGenerationState(
      *client_, other->get_conversation_uuid(),
      mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting(
          [&] { ai_chat_service_->OnRequestInProgressChanged(other, true); }));
  CompleteGeneration(std::move(resolve));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_BindObserverReturnsCurrentStates) {
  ConversationHandler* handler = CreateConversation();
  auto resolve = StartGeneration(handler, *client_);

  EXPECT_THAT(GetGenerationStatesOnBind(ai_chat_service_.get()),
              testing::ElementsAre(testing::Pair(
                  handler->get_conversation_uuid(),
                  mojom::ConversationGenerationState::kGenerating)));
  CompleteGeneration(std::move(resolve));
}

TEST_P(AIChatServiceUnitTest, GenerationState_StaysGeneratingThroughToolLoop) {
  int show_count = 0;
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  EXPECT_CALL(*notifications, ShowCompletionNotification).WillRepeatedly([&] {
    ++show_count;
  });

  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto* provider =
      handler->AddToolProviderForTesting(std::make_unique<MockToolProvider>());
  auto* tool = provider->AddToolForTesting(
      std::make_unique<testing::NiceMock<MockTool>>("test_tool"));
  Tool::UseToolCallback tool_callback;
  EXPECT_CALL(*tool, UseTool)
      .WillOnce([&](const std::string&, Tool::UseToolCallback callback) {
        tool_callback = std::move(callback);
      });

  auto resolve = StartGeneration(handler, *client_, ToolUse());
  base::test::TestFuture<EngineConsumer::GenerationCompletedCallback>
      post_tool_generation;
  EXPECT_CALL(*static_cast<MockEngineConsumer*>(handler->GetEngineForTesting()),
              GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    Answer(), std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                post_tool_generation.SetValue(std::move(callback));
              })));

  // Neither the response handing over to the tool, nor the tool handing over
  // to the post-tool generation, completes it.
  EXPECT_CALL(*client_, OnConversationGenerationStateChanged).Times(0);
  CompleteGeneration(std::move(resolve));
  ASSERT_TRUE(handler->IsToolUseInProgress());
  std::vector<mojom::ContentBlockPtr> result;
  result.push_back(mojom::ContentBlock::NewTextContentBlock(
      mojom::TextContentBlock::New("Result")));
  std::move(tool_callback).Run(std::move(result), {});
  auto resolve_post_tool = post_tool_generation.Take();
  EXPECT_EQ(show_count, 0);

  // Observer messages arrive in order, so once a later change arrives, any
  // change for |handler| would already have been delivered.
  ConversationHandler* other = CreateConversation();
  ExpectGenerationState(
      *client_, other->get_conversation_uuid(),
      mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting(
          [&] { ai_chat_service_->OnRequestInProgressChanged(other, true); }));

  // Completed as soon as the loop stops.
  ExpectGenerationState(*client_, uuid,
                        mojom::ConversationGenerationState::kCompletedNotViewed,
                        base::BindLambdaForTesting([&] {
                          CompleteGeneration(std::move(resolve_post_tool));
                          EXPECT_EQ(show_count, 1);
                        }));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_StaysGeneratingIntoQueuedRequest) {
  int show_count = 0;
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  EXPECT_CALL(*notifications, ShowCompletionNotification).WillRepeatedly([&] {
    ++show_count;
  });

  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_, Answer());
  base::test::TestFuture<EngineConsumer::GenerationCompletedCallback>
      queued_generation;
  EXPECT_CALL(*static_cast<MockEngineConsumer*>(handler->GetEngineForTesting()),
              GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    Answer(), std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                queued_generation.SetValue(std::move(callback));
              })));
  // Submitted while the first response generates, so it waits its turn.
  handler->SubmitHumanConversationEntry(mojom::ConversationTurn::New());

  // The first response handing over to the queued request doesn't complete it.
  EXPECT_CALL(*client_, OnConversationGenerationStateChanged).Times(0);
  CompleteGeneration(std::move(resolve));
  auto resolve_queued = queued_generation.Take();
  EXPECT_EQ(show_count, 0);

  ConversationHandler* other = CreateConversation();
  ExpectGenerationState(
      *client_, other->get_conversation_uuid(),
      mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting(
          [&] { ai_chat_service_->OnRequestInProgressChanged(other, true); }));

  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve_queued)));
  EXPECT_EQ(show_count, 1);
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_AwaitingUserInput_WhenToolAsksPermission) {
  ConversationHandler* handler = CreateConversation();
  auto* provider =
      handler->AddToolProviderForTesting(std::make_unique<MockToolProvider>());
  auto* tool = provider->AddToolForTesting(
      std::make_unique<testing::NiceMock<MockTool>>("test_tool"));
  ON_CALL(*tool, RequiresUserInteractionBeforeHandling)
      .WillByDefault([](const mojom::ToolUseEvent&)
                         -> std::variant<bool, mojom::PermissionChallengePtr> {
        return mojom::PermissionChallenge::New(
            std::nullopt, "plan", std::nullopt, std::nullopt, std::nullopt,
            /*supports_allow_session=*/false);
      });

  // The loop is reported stopped once the Tool's challenge is in place.
  auto resolve = StartGeneration(handler, *client_, ToolUse());
  ExpectGenerationState(
      *client_, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  EXPECT_TRUE(handler->IsAwaitingUserInput());
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_DirectHandlerBindClearsNotViewed) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // Binding straight to the handler, as the tab-associated route does,
  // bypasses AIChatService::BindConversation.
  std::unique_ptr<MockConversationHandlerClient> client;
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    client = CreateVisibleConversationClient(handler);
  }));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_AwaitingUserInput_WhenBackgroundToolNeedsPermission) {
  ConversationHandler* handler = CreateConversation();
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  ExpectGenerationState(
      *client_, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  EXPECT_TRUE(handler->IsAwaitingUserInput());
}

TEST_P(AIChatServiceUnitTest, GenerationState_ViewingClearsAwaitingUserInput) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  std::unique_ptr<MockConversationHandlerClient> client;
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    client = CreateVisibleConversationClient(handler);
  }));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_LeavingUnansweredChallengeFlagsAwaitingUserInput) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto client = CreateVisibleConversationClient(handler);
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  // Stopping on the challenge while open needs no indicator.
  ExpectGenerationIdle(*client_, uuid,
                       base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // Leaving without answering it does.
  ExpectGenerationState(*client_, uuid,
                        mojom::ConversationGenerationState::kAwaitingUserInput,
                        base::BindLambdaForTesting([&] { client.reset(); }));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_ApprovingChallengeResumesGenerating) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto* provider =
      handler->AddToolProviderForTesting(std::make_unique<MockToolProvider>());
  auto* tool = provider->AddToolForTesting(
      std::make_unique<testing::NiceMock<MockTool>>("test_tool"));
  // Keep the tool running so the conversation stays mid tool use.
  Tool::UseToolCallback tool_callback;
  EXPECT_CALL(*tool, UseTool)
      .WillOnce([&](const std::string&, Tool::UseToolCallback callback) {
        tool_callback = std::move(callback);
      });

  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  std::unique_ptr<MockConversationHandlerClient> client;
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    client = CreateVisibleConversationClient(handler);
  }));

  // The approved tool runs without a generation request in progress.
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting([&] {
        handler->ProcessPermissionChallenge(
            "tool_id_1", mojom::PermissionChallengeDecision::kAllowOnce);
      }));
  EXPECT_TRUE(handler->IsToolUseInProgress());
}

TEST_P(AIChatServiceUnitTest, GenerationState_StoppedChallengeIsNotAwaiting) {
  ConversationHandler* handler = CreateConversation();
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  ExpectGenerationState(
      *client_, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // Stopping happens from an open conversation. A stopped task won't
  // continue, so leaving it doesn't flag it and it can unload.
  auto client = CreateVisibleConversationClient(handler);
  handler->StopTask();
  EXPECT_FALSE(handler->IsAwaitingUserInput());
  client.reset();
  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_FailedLoopChallengeIsNotAwaiting) {
  ConversationHandler* handler = CreateConversation();
  auto* provider =
      handler->AddToolProviderForTesting(std::make_unique<MockToolProvider>());
  auto* tool = provider->AddToolForTesting(
      std::make_unique<testing::NiceMock<MockTool>>("test_tool"));
  EXPECT_CALL(*tool, UseTool)
      .WillOnce([](const std::string&, Tool::UseToolCallback callback) {
        std::vector<mojom::ContentBlockPtr> result;
        result.push_back(mojom::ContentBlock::NewTextContentBlock(
            mojom::TextContentBlock::New("Result")));
        std::move(callback).Run(std::move(result), {});
      });

  auto resolve = StartGeneration(handler, *client_, ToolUse());
  base::test::TestFuture<EngineConsumer::GenerationCompletedCallback>
      post_tool_generation;
  EXPECT_CALL(*static_cast<MockEngineConsumer*>(handler->GetEngineForTesting()),
              GenerateAssistantResponse)
      .WillOnce(testing::DoAll(
          testing::WithArg<6>(
              [](EngineConsumer::GenerationDataCallback callback) {
                callback.Run(EngineConsumer::GenerationResultData(
                    ToolUseNeedingPermission(), std::nullopt));
              }),
          testing::WithArg<7>(
              [&](EngineConsumer::GenerationCompletedCallback callback) {
                post_tool_generation.SetValue(std::move(callback));
              })));
  CompleteGeneration(std::move(resolve));
  auto resolve_post_tool = post_tool_generation.Take();

  // The failure stops the task, so the challenge it streamed has nothing left
  // to approve.
  ExpectGenerationState(
      *client_, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindLambdaForTesting([&] {
        std::move(resolve_post_tool)
            .Run(base::unexpected(mojom::APIError::InternalError));
      }));
  EXPECT_FALSE(handler->IsAwaitingUserInput());
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_CompletedNotViewedSurvivesUnload) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  ASSERT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);

  if (!IsAIChatHistoryEnabled()) {
    // Without history the conversation itself is removed on unload.
    ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
      task_environment_.FastForwardBy(base::Seconds(10));
    }));
    return;
  }

  task_environment_.FastForwardBy(base::Seconds(10));
  ASSERT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);

  EXPECT_THAT(
      GetGenerationStatesOnBind(ai_chat_service_.get()),
      testing::ElementsAre(testing::Pair(
          uuid, mojom::ConversationGenerationState::kCompletedNotViewed)));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_DisablingStorageClearsUnloadedNotViewed) {
  // Without history the conversation is removed on unload.
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  task_environment_.FastForwardBy(base::Seconds(10));
  ASSERT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);

  // Turning history off drops the unloaded conversation, and its state with it.
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
  }));
}

TEST_P(AIChatServiceUnitTest, GenerationState_AwaitingUserInputIsNotUnloaded) {
  ConversationHandler* handler = CreateConversation();
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  ExpectGenerationState(
      *client_, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // Unloading would drop the unpersisted permission challenge.
  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);
}

TEST_P(AIChatServiceUnitTest, GenerationState_VisibleBindClearsNotViewed) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // The WebUI reports its visibility straight after binding.
  mojo::Remote<mojom::ConversationHandler> handler_remote;
  mojo::PendingReceiver<mojom::ConversationUI> ui_receiver;
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    ai_chat_service_->BindConversation(
        uuid, handler_remote.BindNewPipeAndPassReceiver(),
        ui_receiver.InitWithNewPipeAndPassRemote());
    handler_remote->ReportConversationIsVisible(true);
  }));
  // Binding finishes asynchronously; wait so it doesn't outlive the test.
  ASSERT_TRUE(
      base::test::RunUntil([&] { return handler->IsAnyClientConnected(); }));
}

TEST_P(AIChatServiceUnitTest, GenerationState_ToolUseKeepsConversationLoaded) {
  ConversationHandler* handler = CreateConversation();
  auto* provider =
      handler->AddToolProviderForTesting(std::make_unique<MockToolProvider>());
  auto* tool = provider->AddToolForTesting(
      std::make_unique<testing::NiceMock<MockTool>>("test_tool"));
  Tool::UseToolCallback tool_callback;
  EXPECT_CALL(*tool, UseTool)
      .WillOnce([&](const std::string&, Tool::UseToolCallback callback) {
        tool_callback = std::move(callback);
      });
  auto resolve = StartGeneration(handler, *client_, ToolUse());

  // No client is connected, so only the running tool keeps it loaded. An
  // unloaded handler would never report the response finishing.
  CompleteGeneration(std::move(resolve));
  ASSERT_TRUE(handler->IsToolUseInProgress());
  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);

  // Once the response after the tool finishes, it unloads as usual.
  base::test::TestFuture<EngineConsumer::GenerationCompletedCallback>
      post_tool_generation;
  EXPECT_CALL(*static_cast<MockEngineConsumer*>(handler->GetEngineForTesting()),
              GenerateAssistantResponse)
      .WillOnce(testing::WithArg<7>(
          [&](EngineConsumer::GenerationCompletedCallback callback) {
            post_tool_generation.SetValue(std::move(callback));
          }));
  std::vector<mojom::ContentBlockPtr> result;
  result.push_back(mojom::ContentBlock::NewTextContentBlock(
      mojom::TextContentBlock::New("Result")));
  std::move(tool_callback).Run(std::move(result), {});
  CompleteGeneration(post_tool_generation.Take());
  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);
}

TEST_P(AIChatServiceUnitTest, GenerationState_DeleteClears) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    ai_chat_service_->DeleteConversation(uuid);
  }));
}

TEST_P(AIChatServiceUnitTest, GenerationState_BulkDeleteClears) {
  for (ConversationHandler* handler :
       {CreateConversation(), CreateConversation()}) {
    auto resolve = StartGeneration(handler, *client_);
    ExpectGenerationState(
        *client_, handler->get_conversation_uuid(),
        mojom::ConversationGenerationState::kCompletedNotViewed,
        base::BindOnce(&CompleteGeneration, std::move(resolve)));
  }

  base::test::TestFuture<void> cleared;
  EXPECT_CALL(*client_,
              OnConversationGenerationStateChanged(testing::IsEmpty()))
      .WillOnce(base::test::RunOnceClosure(cleared.GetCallback()));
  ai_chat_service_->DeleteConversations();
  ASSERT_TRUE(cleared.Wait());
}

TEST_P(AIChatServiceUnitTest, Notification_TriggersOnBackgroundCompletion) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  EXPECT_CALL(*notifications, ShowCompletionNotification).Times(0);

  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  testing::Mock::VerifyAndClearExpectations(notifications);

  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
}

TEST_P(AIChatServiceUnitTest, Notification_NeedsApprovalOnToolRequest) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  EXPECT_CALL(*notifications,
              ShowCompletionNotification(uuid, _, /*needs_approval=*/true));
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // Opening the conversation to answer the request closes the notification.
  base::test::TestFuture<void> closed;
  EXPECT_CALL(*notifications, CloseCompletionNotification(uuid))
      .WillOnce(base::test::RunOnceClosure(closed.GetCallback()));
  auto client = CreateVisibleConversationClient(handler);
  ASSERT_TRUE(closed.Wait());
}

TEST_P(AIChatServiceUnitTest, Notification_NotTriggeredWhenViewed) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  EXPECT_CALL(*notifications, ShowCompletionNotification).Times(0);

  ConversationHandler* handler = CreateConversation();
  auto client = CreateVisibleConversationClient(handler);
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationIdle(*client_, handler->get_conversation_uuid(),
                       base::BindOnce(&CompleteGeneration, std::move(resolve)));
}

TEST_P(AIChatServiceUnitTest, Notification_CloseWhenDisablingStorageDropsIt) {
  // Without history the conversation is removed on unload.
  if (!IsAIChatHistoryEnabled()) {
    return;
  }
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  EXPECT_CALL(*notifications, CloseCompletionNotification).Times(0);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  task_environment_.FastForwardBy(base::Seconds(10));
  ASSERT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 0u);
  testing::Mock::VerifyAndClearExpectations(notifications);

  EXPECT_CALL(*notifications, CloseCompletionNotification(uuid));
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    prefs_.SetBoolean(prefs::kBraveChatStorageEnabled, false);
  }));
}

TEST_P(AIChatServiceUnitTest, Notification_CloseOnVisibleBind) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  EXPECT_CALL(*notifications, CloseCompletionNotification(uuid));
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  mojo::Remote<mojom::ConversationHandler> handler_remote;
  mojo::PendingReceiver<mojom::ConversationUI> ui_receiver;
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    ai_chat_service_->BindConversation(
        uuid, handler_remote.BindNewPipeAndPassReceiver(),
        ui_receiver.InitWithNewPipeAndPassRemote());
    handler_remote->ReportConversationIsVisible(true);
  }));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return handler->IsAnyClientConnected(); }));
}

TEST_P(AIChatServiceUnitTest, Notification_CloseOnDirectHandlerBind) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  EXPECT_CALL(*notifications, CloseCompletionNotification(uuid));
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // Binding straight to the handler, as the tab-associated route does.
  std::unique_ptr<MockConversationHandlerClient> client;
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    client = CreateVisibleConversationClient(handler);
  }));
}

TEST_P(AIChatServiceUnitTest, Notification_CloseOnDelete) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  EXPECT_CALL(*notifications, CloseCompletionNotification(uuid));
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    ai_chat_service_->DeleteConversation(uuid);
  }));
}

TEST_P(AIChatServiceUnitTest, Notification_CloseWhenGenerationRestarts) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto resolve = StartGeneration(handler, *client_);
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  EXPECT_CALL(*notifications, CloseCompletionNotification).Times(0);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
  testing::Mock::VerifyAndClearExpectations(notifications);

  // A new response makes the "response ready" notification out of date.
  EXPECT_CALL(*notifications, CloseCompletionNotification(uuid));
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting([&] {
        ai_chat_service_->OnRequestInProgressChanged(handler, true);
      }));
}

TEST_P(AIChatServiceUnitTest, GenerationState_HiddenClientDoesNotView) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  auto client = CreateVisibleConversationClient(handler);
  auto resolve = StartGeneration(handler, *client_);

  // e.g. the full page's tab is switched away from while it generates.
  client->SetVisible(false);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // The hidden client still keeps the conversation loaded.
  task_environment_.FastForwardBy(base::Seconds(10));
  EXPECT_EQ(ai_chat_service_->GetInMemoryConversationCountForTesting(), 1u);
}

TEST_P(AIChatServiceUnitTest, GenerationState_HiddenBindKeepsNotViewed) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  EXPECT_CALL(*notifications, CloseCompletionNotification).Times(0);
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // e.g. the conversation is opened straight into a background tab. A client
  // counts as hidden from binding until it reports otherwise.
  EXPECT_CALL(*client_, OnConversationGenerationStateChanged).Times(0);
  auto client = CreateConversationClient(handler);
  client->SetVisible(false);

  // Observer messages arrive in order, so once a later change arrives, any
  // change for |uuid| would already have been delivered.
  ConversationHandler* other = CreateConversation();
  ExpectGenerationState(
      *client_, other->get_conversation_uuid(),
      mojom::ConversationGenerationState::kGenerating,
      base::BindLambdaForTesting(
          [&] { ai_chat_service_->OnRequestInProgressChanged(other, true); }));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_ShowingHiddenClientClearsNotViewed) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  EXPECT_CALL(*notifications, ShowCompletionNotification(uuid, _, false));
  EXPECT_CALL(*notifications, CloseCompletionNotification(uuid));
  auto client = CreateConversationClient(handler);
  client->SetVisible(false);
  auto resolve = StartGeneration(handler, *client_);
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kCompletedNotViewed,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));

  ExpectGenerationIdle(*client_, uuid, base::BindLambdaForTesting([&] {
    client->SetVisible(true);
  }));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_AwaitingUserInput_WhenHiddenClientToolNeedsPermission) {
  auto* notifications = SetMockNotificationDelegate(*ai_chat_service_);
  EXPECT_CALL(*notifications,
              ShowCompletionNotification(_, _, /*needs_approval=*/true));

  // e.g. a tab's side panel while another tab is active.
  ConversationHandler* handler = CreateConversation();
  auto client = CreateConversationClient(handler);
  client->SetVisible(false);
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  ExpectGenerationState(
      *client_, handler->get_conversation_uuid(),
      mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindOnce(&CompleteGeneration, std::move(resolve)));
}

TEST_P(AIChatServiceUnitTest,
       GenerationState_HidingUnansweredChallengeFlagsAwaitingUserInput) {
  ConversationHandler* handler = CreateConversation();
  const std::string uuid = handler->get_conversation_uuid();
  auto client = CreateVisibleConversationClient(handler);
  auto resolve = StartGeneration(handler, *client_, ToolUseNeedingPermission());
  ExpectGenerationIdle(*client_, uuid,
                       base::BindOnce(&CompleteGeneration, std::move(resolve)));

  // Hiding it without answering the challenge, while it stays connected,
  // flags it like leaving does.
  ExpectGenerationState(
      *client_, uuid, mojom::ConversationGenerationState::kAwaitingUserInput,
      base::BindLambdaForTesting([&] { client->SetVisible(false); }));
  EXPECT_TRUE(handler->IsAnyClientConnected());
}

}  // namespace ai_chat
