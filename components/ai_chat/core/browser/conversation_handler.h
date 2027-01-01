// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_CONVERSATION_HANDLER_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_CONVERSATION_HANDLER_H_

#include <concepts>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"
#include "base/gtest_prod_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "base/types/expected.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/ai_chat_metrics.h"
#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"
#include "brave/components/ai_chat/core/browser/associated_content_manager.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/model_service.h"
#include "brave/components/ai_chat/core/browser/tools/tool.h"
#include "brave/components/ai_chat/core/browser/tools/tool_provider.h"
#include "brave/components/ai_chat/core/browser/types.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom-forward.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/untrusted_frame.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote_set.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_map.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_set.h"
#include "url/gurl.h"

class AIChatUIBrowserTest;
namespace mojo {
class MessageFilter;
template <typename Interface>
class PendingRemote;
template <typename T>
class PendingReceiver;
}  // namespace mojo

namespace network {
class SharedURLLoaderFactory;
}  // namespace network

class PrefService;

namespace ai_chat {

class AIChatFeedbackAPI;
class AIChatService;
class AIChatCredentialManager;
class AssociatedContentManager;

// Performs all conversation-related operations, responsible for sending
// messages to the conversation engine, handling the responses, and owning
// the in-memory conversation history.
class ConversationHandler : public mojom::ConversationHandler,
                            public mojom::UntrustedConversationHandler,
                            public mojom::UntrustedConversationUserActions,
                            public ModelService::Observer,
                            public ToolProvider::Observer,
                            public ConversationHandlerForMetrics {
 public:
  using GeneratedTextCallback =
      base::RepeatingCallback<void(const std::string& text)>;

  class Observer : public base::CheckedObserver {
   public:
    // |in_progress| and IsToolUseInProgress() are both false only once the
    // tool loop has stopped.
    virtual void OnRequestInProgressChanged(ConversationHandler* handler,
                                            bool in_progress) {}
    virtual void OnConversationEntryAdded(
        ConversationHandler* handler,
        mojom::ConversationTurnPtr& entry,
        std::optional<PageContents> associated_content_value) {}
    virtual void OnConversationEntryRemoved(ConversationHandler* handler,
                                            const std::string& turn_uuid) {}

    // Called when a new thread's metadata has been created, before the
    // thread's first entry is notified via OnConversationEntryAdded.
    virtual void OnNewConversationThread(ConversationHandler* handler,
                                         const mojom::Thread& thread) {}

    virtual void OnToolUseEventOutput(ConversationHandler* handler,
                                      const std::string& entry_uuid,
                                      size_t event_order,
                                      mojom::ToolUseEventPtr tool_use) {}

    // Called when the uploaded files of an entry already in the conversation
    // change, e.g. screenshots are added once the entry was sent.
    virtual void OnConversationEntryUploadedFilesChanged(
        ConversationHandler* handler,
        const mojom::ConversationTurn& entry) {}

    // Called when a mojo client connects or disconnects
    virtual void OnClientConnectionChanged(ConversationHandler* handler) {}
    // Called when IsAnyClientVisible() changes.
    virtual void OnClientVisibilityChanged(ConversationHandler* handler) {}
    virtual void OnConversationTitleChanged(
        const std::string& conversation_uuid,
        const std::string& title) {}
    virtual void OnConversationTokenInfoChanged(
        const std::string& conversation_uuid,
        std::optional<std::string_view> thread_uuid,
        uint64_t total_tokens,
        uint64_t trimmed_tokens) {}
    virtual void OnAssociatedContentUpdated(ConversationHandler* handler) {}
    // Called when the workspaces at |workspace_urls| have been removed from the
    // conversation, other than by it being unloaded or deleted.
    virtual void OnWorkspacesRemoved(
        ConversationHandler* handler,
        const base::flat_set<GURL>& workspace_urls) {}
  };

  struct Suggestion {
    std::string title;
    std::optional<std::string> prompt;
    mojom::ActionType action_type = mojom::ActionType::SUGGESTION;

    explicit Suggestion(std::string title);
    Suggestion(std::string title, std::string prompt);
    Suggestion(std::string title,
               std::string prompt,
               mojom::ActionType action_type);
    Suggestion(const Suggestion&) = delete;
    Suggestion& operator=(const Suggestion&) = delete;
    Suggestion(Suggestion&&);
    Suggestion& operator=(Suggestion&&);
    ~Suggestion();
  };

  ConversationHandler(
      mojom::Conversation* conversation,
      AIChatService* ai_chat_service,
      ModelService* model_service,
      AIChatCredentialManager* credential_manager,
      AIChatFeedbackAPI* feedback_api,
      PrefService* prefs,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      std::vector<std::unique_ptr<ToolProvider>> tool_providers);

  ConversationHandler(
      mojom::Conversation* conversation,
      AIChatService* ai_chat_service,
      ModelService* model_service,
      AIChatCredentialManager* credential_manager,
      AIChatFeedbackAPI* feedback_api,
      PrefService* prefs,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      std::vector<std::unique_ptr<ToolProvider>> tool_providers,
      std::optional<mojom::ConversationArchivePtr> initial_state);

  ~ConversationHandler() override;
  ConversationHandler(const ConversationHandler&) = delete;
  ConversationHandler& operator=(const ConversationHandler&) = delete;

  void Bind(mojo::PendingRemote<mojom::ConversationUI> conversation_ui_handler);
  void Bind(mojo::PendingReceiver<mojom::ConversationHandler> receiver,
            mojo::PendingRemote<mojom::ConversationUI> conversation_ui_handler);
  void Bind(
      mojo::PendingReceiver<mojom::UntrustedConversationHandler> receiver);
  // |gesture_filter| rejects messages which the untrusted frame sent without a
  // user gesture, closing the pipe. Supplied by the platform layer that owns
  // the frame; null where the platform cannot tell (iOS).
  void BindUserActions(
      mojo::PendingReceiver<mojom::UntrustedConversationUserActions> receiver,
      std::unique_ptr<mojo::MessageFilter> gesture_filter);
  void BindUntrustedConversationUI(
      mojo::PendingRemote<mojom::UntrustedConversationUI>
          untrusted_conversation_ui_handler,
      BindUntrustedConversationUICallback callback) override;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  void OnArchiveContentUpdated(mojom::ConversationArchivePtr conversation_data);

  bool IsAnyClientConnected();
  // Hidden clients still count as connected.
  bool IsAnyClientVisible() const;
  bool HasAnyHistory();
  bool IsRequestInProgress();
  // Whether a tool use loop is running, between generation requests.
  bool IsToolUseInProgress() const;
  // Whether the last response has an unanswered permission challenge.
  bool IsAwaitingUserInput() const;

  const mojom::Model& GetCurrentModel();
  const std::vector<mojom::ConversationTurnPtr>& GetConversationHistory() const;

  // Return if this is a temporary chat.
  bool IsTemporaryChat() const;

  // mojom::ConversationHandler
  void GetState(GetStateCallback callback) override;
  void GetConversationHistory(
      mojom::ConversationHandler::GetConversationHistoryCallback callback)
      override;
  void GetConversationThreads(GetConversationThreadsCallback callback) override;
  void SetTemporary(bool temporary) override;
  void PauseTask() override;
  void ResumeTask() override;
  void StopTask() override;
  void SetToolsAttached(mojom::AssociatedContentPtr content,
                        bool tools_attached) override;
  void GetContentTools(const std::string& content_uuid,
                       GetContentToolsCallback callback) override;
  void SetContentToolPermission(const std::string& content_uuid,
                                mojom::ToolInfoPtr tool) override;
  void SetContentAgentChosen(bool chosen) override;
  // Identifies the client by its receiver, so it must arrive over mojo.
  void ReportConversationIsVisible(bool visible) override;
  void RateMessage(bool is_liked,
                   const std::string& turn_uuid,
                   const std::optional<std::string>& thread_uuid,
                   RateMessageCallback callback) override;
  void SendFeedback(const std::string& category,
                    const std::string& feedback,
                    const std::string& rating_id,
                    bool send_hostname,
                    SendFeedbackCallback callback) override;
  void GetConversationUuid(GetConversationUuidCallback) override;
  void GetModels(GetModelsCallback callback) override;
  void ChangeModel(const std::string& model_key) override;
  void GetIsRequestInProgress(GetIsRequestInProgressCallback callback) override;
  void SubmitHumanConversationEntry(
      const std::string& input,
      std::optional<std::vector<mojom::UploadedFilePtr>> uploaded_files,
      const std::optional<std::string>& thread_uuid = std::nullopt) override;
  void SubmitHumanConversationEntry(mojom::ConversationTurnPtr turn);
  void SubmitHumanConversationEntryWithAction(
      const std::string& input,
      mojom::ActionType action_type,
      const std::optional<std::string>& thread_uuid = std::nullopt) override;
  void SubmitHumanConversationEntryWithSkill(
      const std::string& input,
      const std::string& skill_id,
      std::optional<std::vector<mojom::UploadedFilePtr>> uploaded_files,
      const std::optional<std::string>& thread_uuid = std::nullopt) override;
  void SubmitSummarizationRequest();
  const std::vector<Suggestion>& GetSuggestedQuestionsForTest() const;
  void SetSuggestedQuestionForTest(std::string title, std::string prompt);
  void GetAssociatedContentInfo(
      GetAssociatedContentInfoCallback callback) override;
  void ClearErrorAndGetFailedMessage(
      const std::optional<std::string>& thread_uuid,
      ClearErrorAndGetFailedMessageCallback callback) override;
  void StopGenerationAndMaybeGetHumanEntry(
      StopGenerationAndMaybeGetHumanEntryCallback callback) override;
  void RespondToVisionModelSwitch(
      mojom::VisionModelSwitchDecision decision) override;

  void SubmitSelectedText(const std::string& selected_text,
                          mojom::ActionType action_type);
  void SubmitSelectedTextWithQuestion(const std::string& selected_text,
                                      const std::string& question,
                                      mojom::ActionType action_type);
  bool MaybePopPendingRequests();
  void MaybeUnlinkAssociatedContent();
  void AddSubmitSelectedTextError(const std::string& selected_text,
                                  mojom::ActionType action_type,
                                  mojom::APIError error);
  void OnAssociatedContentUpdated();
  // Called by the AssociatedContentManager after it has removed the workspaces
  // at |workspace_urls|.
  void OnWorkspacesRemoved(const base::flat_set<GURL>& workspace_urls);
  void OnContentToolsChanged(const std::string& content_uuid,
                             std::vector<mojom::ToolInfoPtr> tools);

  // Associates the content with |content_uuid|, which a tool has added, with
  // the assistant entry whose tool use is in progress, so it's persisted with
  // the answer (rather than the user's next message), and removed along with
  // that entry (e.g. when the answer is regenerated). Does nothing if no tool
  // use is in progress, in which case the content will remain associated with
  // the next human entry, like any other staged content.
  void AssociateContentWithToolUseEntry(std::string_view content_uuid);

  // At most this many screenshots are added per TakeScreenshotsForTool() call,
  // and it never uses the last kImagesKeptForUser of the mojom::MAX_IMAGES
  // the conversation can have, so the user can still attach images.
  static constexpr size_t kMaxToolScreenshotsPerCall = 10;
  static constexpr size_t kImagesKeptForUser = 5;

  // How TakeScreenshotsForTool() went.
  enum class ToolScreenshotsResult {
    // Screenshots were added to the human entries the pages were sent with.
    kAdded,
    // The top of each page was added, and the rest of some pages left out to
    // stay within the image limits.
    kAddedSome,
    // Screenshots of some pages were added, and other pages left out to stay
    // within the image limits.
    kAddedSomePages,
    // Those entries already have screenshots of every page.
    kAlreadyAdded,
    // The conversation has no room for more images from the tool.
    kImageLimitReached,
    // No screenshots could be taken.
    kNone,
  };
  // Takes screenshots of the attached pages with text that have none yet, and
  // adds them to the human entry each was first sent with, as automatic
  // screenshots are, so they reach the model in the user's message.
  void TakeScreenshotsForTool(
      base::OnceCallback<void(ToolScreenshotsResult)> callback);

  void OnUserOptedIn();
  size_t GetConversationHistorySize() override;
  void GetScreenshots(GetScreenshotsCallback callback) override;

  // mojom::UntrustedConversationHandler
  void GetConversationHistory(
      const std::optional<std::string>& thread_uuid,
      mojom::UntrustedConversationHandler::GetConversationHistoryCallback
          callback) override;
  void SwitchToNonPremiumModel() override;
  void RegenerateAnswer(const std::string& turn_uuid,
                        const std::string& model_key,
                        const std::optional<std::string>& thread_uuid) override;
  void GenerateQuestions() override;
  void RetryAPIRequest(const std::optional<std::string>& thread_uuid) override;
  void CreateConversationThread(
      const std::string& origin_entry_uuid,
      CreateConversationThreadCallback callback) override;

  // mojom::UntrustedConversationUserActions
  void ModifyConversation(
      const std::string& entry_uuid,
      const std::string& new_text,
      const std::optional<std::string>& skill_shortcut,
      const std::optional<std::string>& thread_uuid) override;
  void RespondToToolUseRequest(
      const std::string& entry_uuid,
      const std::string& tool_id,
      std::vector<mojom::ContentBlockPtr> output_json,
      std::vector<mojom::ToolArtifactPtr> artifacts) override;
  void ProcessPermissionChallenge(
      const std::string& tool_use_id,
      mojom::PermissionChallengeDecision decision) override;
  void SubmitSuggestion(const std::string& suggestion_title) override;

  // Some associated content may provide some conversation that the user wants
  // to continue, e.g. Brave Search.
  void MaybeFetchOrClearContentStagedConversation();

  base::WeakPtr<ConversationHandler> GetWeakPtr() {
    return weak_ptr_factory_.GetWeakPtr();
  }

  bool GetIsTemporary() const { return metadata_->temporary; }

  std::string get_conversation_uuid() const { return metadata_->uuid; }

  bool should_send_page_contents() const override;

  mojom::APIError current_error() const override;

  const std::set<int32_t>& get_task_tab_ids() const { return task_tab_ids_; }

  void SetEngineForTesting(std::unique_ptr<EngineConsumer> engine_for_testing) {
    engine_ = std::move(engine_for_testing);
  }
  EngineConsumer* GetEngineForTesting() { return engine_.get(); }

  // Sets |model_key_| directly, without validation.
  void SetModelKeyForTesting(std::string model_key) {
    model_key_ = std::move(model_key);
  }

  // Adds tool providers for this conversation, for providers that need the
  // conversation, so can't be passed to the constructor. They're listed before
  // any that were (including the AssociatedContentManager), so built-in tools
  // come before content tools.
  void AddToolProviders(std::vector<std::unique_ptr<ToolProvider>> providers);

  ToolProvider* GetFirstToolProviderForTesting() {
    if (tool_providers_.empty()) {
      return nullptr;
    }
    return tool_providers_[0].get();
  }

  // Adds an extra tool provider to this conversation. Returns the added
  // provider; ownership stays with this ConversationHandler and the pointer
  // is valid for the conversation's lifetime.
  template <typename T>
    requires(std::derived_from<T, ToolProvider>)
  T* AddToolProviderForTesting(std::unique_ptr<T> tool_provider) {
    T* raw = tool_provider.get();
    tool_provider->AddObserver(this);
    tool_providers_.push_back(std::move(tool_provider));
    return raw;
  }

  void SetChatHistoryForTesting(
      std::vector<mojom::ConversationTurnPtr> history) {
    chat_history_ = std::move(history);
    for (auto& entry : chat_history_) {
      OnConversationEntryAdded(entry);
    }
  }

  void OnAutoScreenshotsTakenForTesting(
      AssociatedContentManager::ContentScreenshots content_screenshots) {
    OnAutoScreenshotsTaken(base::DoNothing(), std::move(content_screenshots));
  }

  AssociatedContentManager* associated_content_manager() {
    return associated_content_manager_.get();
  }

  AIChatService* ai_chat_service() { return ai_chat_service_; }

  void SetRequestInProgressForTesting(bool in_progress) {
    is_request_in_progress_ = in_progress;
  }

  const mojom::Conversation& GetMetadataForTesting() const {
    return *metadata_;
  }

  std::vector<base::WeakPtr<Tool>> GetToolsForTesting() { return GetTools(); }

  mojom::ConversationEntriesStatePtr
  GetStateForConversationEntriesForTesting() {
    return GetStateForConversationEntries();
  }

  // Lets a test observe the gesture filter closing the pipe.
  size_t GetUserActionReceiverCountForTesting() const {
    return user_action_receivers_.size();
  }

 protected:
  // ModelService::Observer
  void OnModelListUpdated() override;
  void OnDefaultModelChanged(const std::string& old_key,
                             const std::string& new_key) override;
  void OnModelRemoved(const std::string& removed_key) override;

  // ToolProvider::Observer
  void OnContentTaskStarted(int32_t tab_id) override;
  void OnTaskStateChanged(ToolProvider* tool_provider) override;

 private:
  friend class ::AIChatUIBrowserTest;
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           UpdateOrCreateLastAssistantEntry_Delta);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           UpdateOrCreateLastAssistantEntry_DeltaWithSearch);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           UpdateOrCreateLastAssistantEntry_NotDelta);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           UpdateOrCreateLastAssistantEntry_NotDeltaWithSearch);
  FRIEND_TEST_ALL_PREFIXES(
      ConversationHandlerUnitTest,
      UpdateOrCreateLastAssistantEntry_DeltaWithInterleavedInlineSearch);
  FRIEND_TEST_ALL_PREFIXES(
      ConversationHandlerUnitTest,
      UpdateOrCreateLastAssistantEntry_NotDeltaWithInterleavedInlineSearch);
  FRIEND_TEST_ALL_PREFIXES(
      ConversationHandlerUnitTest,
      UpdateOrCreateLastAssistantEntry_ToolUseSplitsCompletion);
  FRIEND_TEST_ALL_PREFIXES(
      ConversationHandlerUnitTest,
      UpdateOrCreateLastAssistantEntry_CompletionMergesAcrossNonSplitting);
  FRIEND_TEST_ALL_PREFIXES(
      ConversationHandlerUnitTest,
      UpdateOrCreateLastAssistantEntry_ToolUseArgsMergeAcrossNonSplitting);
  FRIEND_TEST_ALL_PREFIXES(
      ConversationHandlerUnitTest,
      UpdateOrCreateLastAssistantEntry_CompletionSplitsToolUse);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           OnGetStagedEntriesFromContent);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           OnGetStagedEntriesFromContent_FailedChecks);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest_NoAssociatedContent,
                           ContentReceipt);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           OnAutoScreenshotsTaken_AppliesMaxImagesLimit);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           OnAutoScreenshotsTaken_NoLimitWhenUnderMax);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           OnAutoScreenshotsTaken_SamePercentageNoUIUpdate);
  FRIEND_TEST_ALL_PREFIXES(
      ConversationHandlerUnitTest,
      GetTools_MemoryToolFilteredForTemporaryConversations);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest, ThreadHistory);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           ModifyConversation_Thread);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           ModifyConversation_ThreadAssistantEdit);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           ModifyConversation_RemovesOriginatingThreads);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           RegenerateAnswer_Thread);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           RegenerateAnswer_RemovesOriginatingThreads);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest, RateMessage_Thread);
  FRIEND_TEST_ALL_PREFIXES(ConversationHandlerUnitTest,
                           ClearErrorAndGetFailedMessage_Thread);

  struct ThreadContainer {
    explicit ThreadContainer(mojom::ThreadPtr thread);
    ThreadContainer(ThreadContainer&&);
    ThreadContainer& operator=(ThreadContainer&&);
    ThreadContainer(const ThreadContainer&) = delete;
    ThreadContainer& operator=(const ThreadContainer&) = delete;
    ~ThreadContainer();

    mojom::ThreadPtr thread;
    // Only contains entries belonging to this thread; entries from the
    // main/parent conversation are not included.
    std::vector<mojom::ConversationTurnPtr> entries;
  };

  void InitEngine();

  // Whether the content agent is in force for this conversation.
  bool IsContentAgentEnabled() const;

  void BuildCapabilitiesSet();

  // Setup tools for the conversation. When a new user message is added, we
  // can reset some of the state of the tools, ready for the next loop.
  void InitToolsForNewGenerationLoop(base::OnceClosure on_updated);
  // Runs |closure| if |generation_loop_id| is still the current loop.
  void RunIfGenerationLoopIsCurrent(uint64_t generation_loop_id,
                                    base::OnceClosure closure);

  mojom::ConversationEntriesStatePtr GetStateForConversationEntries();
  void AddToConversationHistory(mojom::ConversationTurnPtr turn);
  // If |thread_uuid| names a known thread, increments its entry count to
  // account for a newly added entry and notifies observers. When this is the
  // thread's first entry, observers also learn the thread now exists before its
  // first entry is reported. A no-op otherwise.
  void MaybeHandleNewThreadEntry(const std::optional<std::string>& thread_uuid);
  void MaybeHandleRemovedThreadEntries(
      const std::optional<std::string>& thread_uuid,
      size_t removed_entry_count);
  // Builds the conversation history to send to the engine for a generation in
  // the given thread (or the root conversation). For a thread, this prepends
  // the root conversation entries up to and including the thread's origin
  // entry, followed by the thread's own entries.
  EngineConsumer::ConversationHistoryView
  BuildConversationHistoryViewForRequest(
      const std::optional<std::string>& thread_uuid);
  void PerformAssistantGenerationWithPossibleContent(
      const std::optional<std::string>& thread_uuid);

  void PerformAssistantGeneration(
      const std::optional<std::string>& thread_uuid);
  // Returns the entry list that entries for the given thread (or the root
  // conversation, if |thread_uuid| is nullopt) should be read from/appended
  // to.
  std::vector<mojom::ConversationTurnPtr>& GetMutableConversationHistory(
      std::optional<std::string_view> thread_uuid);

  // If |thread_uuid| is provided, checks that the thread is valid and that the
  // threads feature is enabled. Returns true if no thread (i.e. the root
  // conversation) is provided.
  bool MaybeCheckValidThread(
      const std::optional<std::string>& thread_uuid) const;

  // When the current batch of tool use requests has been completed, we can
  // send the results to the engine and wait for the next response for the loop.
  void PerformPostToolAssistantGeneration(
      const std::optional<std::string>& thread_uuid);

  void SetAPIError(EngineConsumer::Error error);
  void UpdateOrCreateLastAssistantEntry(
      const std::optional<std::string>& thread_uuid,
      EngineConsumer::GenerationResultData result);

  // Moves any follow-up suggestions the assistant offered via a tool use
  // request into the conversation's suggestions, removing the tool use request
  // from the entry. They mark the end of the assistant's turn rather than
  // something it is waiting on, so leaving the request in place would keep the
  // tool loop waiting for output that may never come.
  void TakeFollowUpSuggestionsFromLastEntry();

  void MaybeSeedOrClearSuggestions();
  void PerformQuestionGeneration();

  void OnGetStagedEntriesFromContent(
      const std::optional<std::vector<SearchQuerySummary>>& entries);

  void GeneratePageContent(base::OnceClosure callback);
  // Same as above but without DCHECKS for testing.
  void GeneratePageContentInternal(base::OnceClosure callback);

  void OnGeneratePageContentComplete(base::OnceClosure callback,
                                     bool content_changed);
  // The entry with |entry_uuid| in the conversation or any of its threads.
  mojom::ConversationTurn* FindConversationEntry(std::string_view entry_uuid);
  // Whether the human entry the content with |content_uuid| was first sent
  // with has screenshots of it, automatic ones or e.g. ones the user took.
  bool HasScreenshotsOfContent(const std::string& content_uuid);
  // Like HasScreenshotsOfContent(), but only counts screenshots of this page:
  // an entry's automatic screenshots may be of another page sent with it.
  bool HasScreenshotsOfPage(const std::string& content_uuid);
  // The images and screenshots in the history the next request is sent with,
  // which count towards mojom::MAX_IMAGES.
  size_t GetImageCountForRequest();
  // Adds each content's screenshots to the human entry it was first sent with.
  void OnAutoScreenshotsTaken(
      base::OnceClosure callback,
      AssociatedContentManager::ContentScreenshots content_screenshots);
  // Whether automatic screenshots would go with a submission to a model that
  // can't read them.
  bool DoAutoScreenshotsNeedVisionModel();
  // Takes automatic screenshots of the content with |content_uuids|.
  void TakeAutoScreenshots(base::OnceClosure callback,
                           std::vector<std::string> content_uuids);
  // Takes automatic screenshots of the content with |content_uuids|, unless
  // |send_images| is false, then runs |callback|.
  void OnAutoScreenshotsDecided(base::OnceClosure callback,
                                std::vector<std::string> content_uuids,
                                bool send_images);
  // Adds the screenshots TakeScreenshotsForTool() took of the content with
  // |content_uuids| to their human entries, then runs |callback|.
  void OnToolScreenshotsTaken(
      std::vector<std::string> content_uuids,
      base::OnceCallback<void(ToolScreenshotsResult)> callback,
      AssociatedContentManager::ContentScreenshots content_screenshots);

  void OnEngineCompletionDataReceived(
      const std::optional<std::string>& thread_uuid,
      EngineConsumer::GenerationResultData result);
  void OnEngineCompletionComplete(const std::optional<std::string>& thread_uuid,
                                  EngineConsumer::GenerationResult result);
  void OnTitleGenerated(EngineConsumer::GenerationResult result);
  void CompleteGeneration(const std::optional<std::string>& thread_uuid,
                          bool success);
  // Schedules a retry for a connection issue if eligible. Returns true if a
  // retry was scheduled.
  bool MaybeAutoRetry(const std::optional<std::string>& thread_uuid,
                      mojom::APIError api_error);
  void RetryAfterConnectionIssue(const std::optional<std::string>& thread_uuid);
  void OnSuggestedQuestionsResponse(
      EngineConsumer::SuggestedQuestionResult result);
  void OnConversationThreadHistoryReceived(
      std::string thread_uuid,
      GetConversationHistoryCallback callback,
      std::vector<mojom::ConversationTurnPtr> entries);

  void OnModelDataChanged();
  void OnConversationDeleted();
  void OnHistoryUpdate(mojom::ConversationTurnPtr entry);
  void OnConversationThreadUpdate(const mojom::Thread& thread);
  void OnConversationThreadRemoved(const std::string& thread_uuid);
  void OnToolUseEventOutput(mojom::ConversationTurn* entry,
                            mojom::ToolUseEvent* tool_use);
  void OnConversationEntryAdded(mojom::ConversationTurnPtr& entry);
  void OnConversationEntryRemoved(std::optional<std::string> turn_id);
  // Removes content and threads associated with any of the assistant entries
  // in |turns|, which are about to be removed. Only content a tool added
  // during an assistant entry is associated with one, so it goes with the
  // entry, letting a regenerated answer add it again. Content associated with
  // human entries is kept, as those entries are resubmitted.
  void RemoveItemsAssociatedWithEntries(
      base::span<const mojom::ConversationTurnPtr> turns);
  void OnSuggestedQuestionsChanged();
  void OnClientConnectionChanged();
  void OnReceiverDisconnected();
  void SetReceiverVisible(mojo::ReceiverId id, bool visible);
  void OnConversationTitleChanged(std::string_view title);
  void OnConversationTokenInfoChanged(
      std::optional<std::string_view> thread_uuid,
      uint64_t total_tokens,
      uint64_t trimmed_tokens);
  void OnConversationUIConnectionChanged(mojo::RemoteSetElementId id);
  void OnAPIRequestInProgressChanged();
  void OnToolUseTaskStateChanged();
  void OnStateForConversationEntriesChanged();

  using ToolUseEventAndThreadUUID =
      std::pair<raw_ptr<mojom::ToolUseEvent>, std::optional<std::string>>;

  // If |tool_id| is provided, finds the matching tool use event. Otherwise,
  // finds the latest pending tool use event across all histories.
  ToolUseEventAndThreadUUID FindLatestToolUseEvent(
      std::optional<std::string_view> tool_id = std::nullopt);

  // Returns true if there are any more tool use requests to handle. Reports
  // the conversation idle if neither a tool nor a generation is left running.
  bool MaybeRespondToNextToolUseRequest(
      const std::optional<std::string>& thread_uuid);

  // We don't own all the available tools for the conversation as:
  // - The available tools can change over time.
  // - Some tools are provided by other classes.
  // Instead, we build a list from all the available tool sources, given
  // the current conversation state.
  std::vector<base::WeakPtr<Tool>> GetTools();

  // Returns the freemium/premium vision-default model key.
  std::string GetVisionDefaultModelKey() const;

  // Switches to `model_key` (e.g. a skill's pinned model) when it is set and
  // differs from the conversation's persisted model.
  void MaybeSwitchModelForSubmission(
      const std::optional<std::string>& model_key);

  // Whether the model that will answer |turn| can read images.
  bool CanModelForTurnReadImages(const mojom::ConversationTurn& turn);

  // Adds the submitted human entry |turn| to history and starts generation.
  void CommitHumanConversationEntry(mojom::ConversationTurnPtr turn);

  // Asks the user whether to switch to the vision-default model before
  // sending images the current model can't read. Either |turn| is the
  // submission held back from history, or |resume| continues a submission
  // already in history. Sends without the images instead when another
  // submission already waits, or there is no vision-default model to offer.
  void RequestVisionModelSwitch(
      mojom::ConversationTurnPtr turn,
      base::OnceCallback<void(bool send_images)> resume);
  void ClearVisionModelSwitch();
  void OnVisionModelSwitchChanged();

  std::string model_key_;
  // Chat conversation entries
  std::vector<mojom::ConversationTurnPtr> chat_history_;
  mojom::ConversationTurnPtr pending_conversation_entry_;

  // Thread metadata map. Entries within each container are lazily loaded
  // by GetConversationHistory when a |thread_uuid| is provided.
  absl::flat_hash_map<std::string, ThreadContainer> threads_;
  // Any previously-generated suggested questions
  std::vector<Suggestion> suggestions_;

  // Is a conversation engine request in progress (does not include
  // non-conversation engine requests.
  bool is_request_in_progress_ = false;

  // Number of automatic retries performed for the current request after
  // receiving a connection issue error.
  size_t connection_issue_retry_count_ = 0;
  // Delays the automatic retry after a connection issue.
  base::OneShotTimer connection_issue_retry_timer_;

  // Are we currently performing a loop of tool uses?
  bool is_tool_use_in_progress_ = false;
  mojom::TaskState tool_use_task_state_ = mojom::TaskState::kNone;

  // UUID of the thread that is currently generating or executing a tool. Set
  // whenever is_request_in_progress_ or is_tool_use_in_progress_ is set, and
  // cleared when generation or execution completes. std::nullopt refers to the
  // root thread.
  std::optional<std::string> thread_uuid_in_progress_;

  // Keep track of whether we've generated suggested questions for the current
  // context. We cannot rely on counting the questions in |suggested_questions_|
  // since they get removed when used, or we might not have received any
  // successfully.
  mojom::SuggestionGenerationStatus suggestion_generation_status_ =
      mojom::SuggestionGenerationStatus::None;

  // When this is true, the most recent content retrieval was different to the
  // previous one.
  bool is_content_different_ = true;
  // Incremented as each generation loop starts, and when it's stopped, so that
  // a loop stopped while it waits for its tools or page content doesn't
  // generate.
  uint64_t generation_loop_id_ = 0;

  // Percentage of visual content used (0-100), tracks image truncation
  // during screenshot capture due to MAX_IMAGES limits
  std::optional<uint32_t> visual_content_used_percentage_;

  // Set while a submission waits for the user to decide whether to switch to
  // this vision model, see RequestVisionModelSwitch.
  std::optional<std::string> vision_model_switch_key_;
  mojom::ConversationTurnPtr vision_model_switch_turn_;
  base::OnceCallback<void(bool send_images)> vision_model_switch_resume_;
  // Set when the user last chose to send without automatic screenshots, so
  // they aren't taken, and asked about, again for every entry.
  bool auto_screenshots_declined_ = false;

  // Whether further assistant responses should be appended to the last or
  // created in a new sibling ConversationEntry.
  bool needs_new_entry_ = false;

  bool is_print_preview_fallback_requested_ = false;

  std::unique_ptr<EngineConsumer> engine_ = nullptr;
  EngineConsumer::Error current_error_;

  // Tool providers for this conversation. This allows those providers or their
  // tools to optionally store state that is only for this conversation. If they
  // want to store global state and share between-conversations then the
  // ToolProvider can obtain its base::WeakPtr<Tool> instances from elsewhere
  // (e.g. a KeyedService, or global singleton).
  std::vector<std::unique_ptr<ToolProvider>> tool_providers_;

  // Pointer into one of the entries in `tool_providers_` above. Declared after
  // `tool_providers_` so that it is destroyed first — otherwise the unique_ptr
  // owning the AssociatedContentManager is freed before this raw_ptr,
  // triggering BackupRefPtr's dangling-pointer check.
  raw_ptr<AssociatedContentManager> associated_content_manager_;

  // Data store UUID for conversation
  raw_ptr<mojom::Conversation> metadata_;

  // |conversation_capabilities_| informs some system prompt behavior,
  // as well as letting ToolProviders know which tools to provide.
  // We might want to phase this out if all tools are part of all conversations
  // or if we have some kind of dynamic ToolProvider-led user toggle choices.
  // If we keep it, should it be part of mojom::Conversation?
  absl::flat_hash_set<mojom::ConversationCapability> conversation_capabilities_;

  // The user's content agent choice for this conversation. Deliberately not
  // persisted: a reloaded conversation starts with the content agent off and
  // the user chooses again. Only consulted where
  // AIChatService::content_agent_user_selectable().
  bool content_agent_chosen_ = false;

  // Set of tab IDs that have been part of tasks whilst this conversation is
  // in-memory. Since conversations are finite (limited by context size) and not
  // held in memory forever, we don't currently prune the tab IDs once they
  // close. Therefore, these are not guaranteed to be active.
  std::set<int32_t> task_tab_ids_;

  raw_ptr<AIChatService> ai_chat_service_;
  raw_ptr<ModelService> model_service_;
  raw_ptr<AIChatCredentialManager> credential_manager_;
  raw_ptr<AIChatFeedbackAPI> feedback_api_;
  raw_ptr<PrefService> prefs_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;

  base::ScopedObservation<ModelService, ModelService::Observer>
      models_observer_{this};

  base::ObserverList<Observer> observers_;
  mojo::ReceiverSet<mojom::ConversationHandler> receivers_;
  base::flat_set<mojo::ReceiverId> visible_receivers_;
  mojo::ReceiverSet<mojom::UntrustedConversationHandler> untrusted_receivers_;
  // std::monostate because ReceiverSet's MessageFilter overload of Add()
  // requires a non-void context type.
  mojo::ReceiverSet<mojom::UntrustedConversationUserActions, std::monostate>
      user_action_receivers_;
  mojo::RemoteSet<mojom::ConversationUI> conversation_ui_handlers_;
  mojo::RemoteSet<mojom::UntrustedConversationUI>
      untrusted_conversation_ui_handlers_;

  base::WeakPtrFactory<ConversationHandler> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_CONVERSATION_HANDLER_H_
