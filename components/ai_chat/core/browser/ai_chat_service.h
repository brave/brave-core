// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_AI_CHAT_SERVICE_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_AI_CHAT_SERVICE_H_

#include <stddef.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/functional/callback.h"
#include "base/functional/callback_forward.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/one_shot_event.h"
#include "base/scoped_multi_source_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/threading/sequence_bound.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/ai_chat_database.h"
#include "brave/components/ai_chat/core/browser/ai_chat_feedback_api.h"
#include "brave/components/ai_chat/core/browser/ai_chat_metrics.h"
#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/conversation_share_manager.h"
#include "brave/components/ai_chat/core/browser/conversation_share_store.h"
#include "brave/components/ai_chat/core/browser/engine/engine_consumer.h"
#include "brave/components/ai_chat/core/browser/tools/tool_provider_factory.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom-forward.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom-forward.h"
#include "brave/components/ai_chat/core/common/mojom/tab_tracker.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/untrusted_frame.mojom.h"
#include "brave/components/skus/common/skus_sdk.mojom.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote_set.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "url/gurl.h"

namespace syncer {
class DataTypeControllerDelegate;
}  // namespace syncer

namespace os_crypt_async {
class Encryptor;
class OSCryptAsync;
}  // namespace os_crypt_async

class PrefService;
namespace network {
class SharedURLLoaderFactory;
}  // namespace network

namespace ai_chat {

class AIChatSyncBackend;
class ModelService;
class TabTrackerService;
class AIChatMetrics;
class MemoryStorageTool;
class WorkspaceDataDeleter;

bool CanAssociateContent(AssociatedContentDelegate* delegate);

// Main entry point for creating and consuming AI Chat conversations
class AIChatService : public KeyedService,
                      public mojom::Service,
                      public mojom::UntrustedService,
                      public ConversationHandler::Observer,
                      public mojom::TabDataObserver {
 public:
  using SkusServiceGetter =
      base::RepeatingCallback<mojo::PendingRemote<skus::mojom::SkusService>()>;
  using GetSuggestedTopicsCallback = base::OnceCallback<void(
      base::expected<std::vector<std::string>, mojom::APIError>)>;
  using GetFocusTabsCallback = base::OnceCallback<void(
      base::expected<std::vector<std::string>, mojom::APIError>)>;

  // Tells the user when a response finishes in the background.
  class NotificationDelegate {
   public:
    virtual ~NotificationDelegate() = default;

    // |needs_approval| if it stopped on a tool use permission request rather
    // than finishing. |conversation_title| is empty if it has none.
    virtual void ShowCompletionNotification(
        const std::string& conversation_uuid,
        const std::u16string& conversation_title,
        bool needs_approval) = 0;

    // The conversation was viewed or removed.
    virtual void CloseCompletionNotification(
        const std::string& conversation_uuid) = 0;
  };

  AIChatService(
      ModelService* model_service,
      TabTrackerService* tab_tracker_service,
      std::unique_ptr<AIChatCredentialManager> ai_chat_credential_manager,
      PrefService* profile_prefs,
      AIChatMetrics* ai_chat_metrics,
      os_crypt_async::OSCryptAsync* os_crypt_async,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      std::string_view channel_string,
      base::FilePath profile_path,
      // Factories of ToolProviders from other layers
      std::vector<std::unique_ptr<ToolProviderFactory>>
          tool_provider_factories = {});

  ~AIChatService() override;
  AIChatService(const AIChatService&) = delete;
  AIChatService& operator=(const AIChatService&) = delete;

  mojo::PendingRemote<mojom::Service> MakeRemote();
  void Bind(mojo::PendingReceiver<mojom::Service> receiver);

  // KeyedService
  void Shutdown() override;

  // Creates a sync controller delegate for the AI Chat data type. Uses
  // ProxyDataTypeControllerDelegate to forward from UI thread to the
  // background sequence where the bridge lives. Returns non-null whenever AI
  // Chat sync is enabled, even with chat history storage off, as
  // AIChatDataTypeController is registered then too.
  std::unique_ptr<syncer::DataTypeControllerDelegate>
  CreateSyncControllerDelegate();

  // Whether the database is attached to the AI Chat sync bridge. AI Chat sync
  // can't start before it is.
  bool IsSyncDatabaseReady() const;

  // Registers `callback` to run each time the database is attached to the AI
  // Chat sync bridge, which happens when chat history storage is turned on.
  // AIChatDataTypeController uses it to have sync check again whether AI Chat
  // sync can start. Destroying the returned subscription unregisters
  // `callback`.
  base::CallbackListSubscription RegisterSyncDatabaseReadyCallback(
      base::RepeatingClosure callback);

  // After remote sync changed the conversation of `handler`, reads it from the
  // database for `ConversationHandler::OnRemoteSyncDataApplied()`.
  void ReloadRemotelyChangedConversation(ConversationHandler& handler);

  // ConversationHandler::Observer
  void OnRequestInProgressChanged(ConversationHandler* handler,
                                  bool in_progress) override;
  void OnConversationEntryAdded(
      ConversationHandler* handler,
      mojom::ConversationTurnPtr& entry,
      std::optional<PageContents> maybe_associated_content) override;
  void OnConversationEntryRemoved(ConversationHandler* handler,
                                  const std::string& entry_uuid) override;
  void OnNewConversationThread(ConversationHandler* handler,
                               const mojom::Thread& thread) override;
  void OnToolUseEventOutput(ConversationHandler* handler,
                            const std::string& entry_uuid,
                            size_t event_order,
                            mojom::ToolUseEventPtr tool_use) override;
  void OnConversationEntryUploadedFilesChanged(
      ConversationHandler* handler,
      const mojom::ConversationTurn& entry) override;
  void OnClientConnectionChanged(ConversationHandler* handler) override;
  void OnClientVisibilityChanged(ConversationHandler* handler) override;
  void OnConversationTitleChanged(const std::string& conversation_uuid,
                                  const std::string& title) override;
  void OnConversationTokenInfoChanged(
      const std::string& conversation_uuid,
      std::optional<std::string_view> thread_uuid,
      uint64_t total_tokens,
      uint64_t trimmed_tokens) override;
  void OnAssociatedContentUpdated(ConversationHandler* handler) override;
  void OnWorkspacesRemoved(ConversationHandler* handler,
                           const base::flat_set<GURL>& workspace_urls) override;

  // mojom::TabDataObserver
  void TabDataChanged(std::vector<mojom::TabDataPtr> tab_data) override;

  // Adds new conversation and returns the handler
  ConversationHandler* CreateConversation();

  // Provides memory tool for testing
  MemoryStorageTool* GetMemoryToolForTesting();

  ConversationHandler* GetConversation(std::string_view uuid);
  void GetConversation(std::string_view conversation_uuid,
                       base::OnceCallback<void(ConversationHandler*)>);

  void GetConversationThreadEntries(
      const std::string& thread_uuid,
      base::OnceCallback<void(std::vector<mojom::ConversationTurnPtr>)>
          callback);

  // Creates and owns a ConversationHandler if one hasn't been made for the
  // associated_content_id yet. |associated_content_id| should not be stored. It
  // is an ephemeral identifier for active browser content.
  ConversationHandler* GetOrCreateConversationHandlerForContent(
      int associated_content_id,
      base::WeakPtr<AssociatedContentDelegate> associated_content);

  // Creates and owns a new ConversationHandler and associated with the provided
  // content ID. |associated_content_id| should not be stored. It
  // is an ephemeral identifier for active browser content.
  ConversationHandler* CreateConversationHandlerForContent(
      int associated_content_id,
      base::WeakPtr<AssociatedContentDelegate> associated_content);

  // Removes all in-memory and persisted data for the conversations updated
  // between |begin_time| and |end_time|. A missing or null |begin_time|, and a
  // missing, null or max |end_time|, leave that side of the range open, so
  // with neither bounded every conversation is removed.
  void DeleteConversations(std::optional<base::Time> begin_time = std::nullopt,
                           std::optional<base::Time> end_time = std::nullopt);

  // Remove only web-content data from conversations
  void DeleteAssociatedWebContent(
      std::optional<base::Time> begin_time = std::nullopt,
      std::optional<base::Time> end_time = std::nullopt,
      base::OnceCallback<void(bool)> callback = base::DoNothing());

  void OpenConversationWithStagedEntries(
      base::WeakPtr<AssociatedContentDelegate> associated_content,
      base::OnceClosure open_ai_chat);

  void MaybeAssociateContent(AssociatedContentDelegate* content,
                             const std::string& conversation_uuid);
  void AssociateOwnedContent(std::unique_ptr<AssociatedContentDelegate> content,
                             const std::string& conversation_uuid);
  void DisassociateContent(const mojom::AssociatedContentPtr& content,
                           const std::string& conversation_uuid);

  void GetFocusTabs(const std::vector<Tab>& tabs,
                    const std::string& topic,
                    GetFocusTabsCallback callback);
  void GetSuggestedTopics(const std::vector<Tab>& tabs,
                          GetSuggestedTopicsCallback callback);

  // mojom::Service
  void MarkAgreementAccepted() override;
  void EnableStoragePref() override;
  void DismissStorageNotice() override;
  void DismissPremiumPrompt() override;
  void GetSkills(GetSkillsCallback callback) override;
  void CreateSkill(const std::string& shortcut,
                   const std::string& prompt,
                   const std::optional<std::string>& model) override;
  void UpdateSkill(const std::string& id,
                   const std::string& shortcut,
                   const std::string& prompt,
                   const std::optional<std::string>& model) override;
  void DeleteSkill(const std::string& id) override;
  void GetConversations(GetConversationsCallback callback) override;
  void GetActionMenuList(GetActionMenuListCallback callback) override;
  void GetPremiumStatus(
      mojom::Service::GetPremiumStatusCallback callback) override;
  void DeleteConversation(const std::string& id) override;
  void RenameConversation(const std::string& id,
                          const std::string& new_name) override;
  void ConversationExists(const std::string& conversation_uuid,
                          ConversationExistsCallback callback) override;
  void ShareConversation(const std::string& encrypted_contents,
                         const std::string& key_fragment,
                         const std::string& conversation_uuid,
                         const std::string& conversation_title,
                         bool copy_to_clipboard,
                         ShareConversationCallback callback) override;
  void GetConversationShares(GetConversationSharesCallback callback) override;
  void DeleteConversationShare(
      const std::string& share_id,
      DeleteConversationShareCallback callback) override;
  void CopyConversationShareLink(const std::string& share_id) override;
  void BindConversation(
      const std::string& uuid,
      mojo::PendingReceiver<mojom::ConversationHandler> receiver,
      mojo::PendingRemote<mojom::ConversationUI> conversation_ui_handler)
      override;

  void BindMetrics(mojo::PendingReceiver<mojom::Metrics> metrics) override;
  void BindObserver(mojo::PendingRemote<mojom::ServiceObserver> ui,
                    mojom::Service::BindObserverCallback callback) override;
  void BindObserver(
      mojo::PendingRemote<mojom::UntrustedServiceObserver> observer,
      mojom::UntrustedService::BindObserverCallback callback) override;
  void BindUntrustedService(
      mojo::PendingReceiver<mojom::UntrustedService> receiver);

  bool content_agent_tools_allowed() const {
    return content_agent_tools_allowed_;
  }
  void set_content_agent_tools_allowed(bool allowed) {
    content_agent_tools_allowed_ = allowed;
  }

  bool content_agent_user_selectable() const {
    return content_agent_user_selectable_;
  }
  void set_content_agent_user_selectable(bool user_selectable) {
    content_agent_user_selectable_ = user_selectable;
  }

  bool HasUserOptedIn();
  bool IsPremiumStatus();

  // Whether the feature and user preference for history storage is enabled
  bool IsAIChatHistoryEnabled();

  std::unique_ptr<AssociatedContentDelegate>
  RestoreWorkspaceAssociatedContentFromUrl(const GURL& url,
                                           const std::string& content_uuid);

  void SetNotificationDelegate(std::unique_ptr<NotificationDelegate> delegate);

  std::unique_ptr<EngineConsumer> GetDefaultAIEngine();
  std::unique_ptr<EngineConsumer> GetEngineForModel(
      const std::string& model_key);

  void SetCredentialManagerForTesting(
      std::unique_ptr<AIChatCredentialManager> credential_manager) {
    credential_manager_ = std::move(credential_manager);
  }
  AIChatCredentialManager* GetCredentialManagerForTesting() {
    return credential_manager_.get();
  }
  AIChatFeedbackAPI* GetFeedbackAPIForTesting() { return feedback_api_.get(); }

  void SetConversationShareManagerForTesting(
      std::unique_ptr<ConversationShareManager> share_manager) {
    conversation_share_manager_ = std::move(share_manager);
  }

  void SetConversationShareStoreForTesting(
      std::unique_ptr<ConversationShareStore> share_store) {
    conversation_share_store_ = std::move(share_store);
  }

  size_t GetInMemoryConversationCountForTesting();

  EngineConsumer* GetTabOrganizationEngineForTesting() {
    return tab_organization_engine_.get();
  }

  void SetTabOrganizationEngineForTesting(
      std::unique_ptr<EngineConsumer> engine) {
    tab_organization_engine_ = std::move(engine);
  }

  void SetTabTrackerServiceForTesting(TabTrackerService* tab_tracker_service) {
    tab_tracker_service_ = tab_tracker_service;
  }

  void SetDatabaseForTesting(base::SequenceBound<AIChatDatabase> db) {
    ai_chat_db_ = std::move(db);
  }
  bool HasDatabaseForTesting() const { return !ai_chat_db_.is_null(); }
  // Lets tests write to the database without telling the service, as the sync
  // bridge does when it applies changes from another device.
  base::SequenceBound<AIChatDatabase>& GetDatabaseForTesting() {
    return ai_chat_db_;
  }
  void OnRemoteSyncDataAppliedForTesting(
      std::vector<std::string> conversation_uuids,
      std::vector<std::string> deleted_conversation_uuids) {
    OnRemoteSyncDataApplied(std::move(conversation_uuids),
                            std::move(deleted_conversation_uuids));
  }
  // Null until storage has been initialized.
  scoped_refptr<base::SequencedTaskRunner> GetDatabaseTaskRunnerForTesting()
      const {
    return db_task_runner_;
  }

  void SetWorkspaceContentRestorer(
      base::RepeatingCallback<
          std::unique_ptr<AssociatedContentDelegate>(GURL, std::string)>
          workspace_content_restorer) {
    workspace_content_restorer_ = std::move(workspace_content_restorer);
  }

  // Takes ownership of the deleter of workspaces' stored data, which is told
  // whenever conversations stop referencing workspaces. Once the persisted
  // conversations can be read, it also deletes the stored data of the
  // workspaces nothing references, e.g. those of conversations that couldn't
  // be persisted and were still loaded at the last shutdown.
  void SetWorkspaceDataDeleter(std::unique_ptr<WorkspaceDataDeleter> deleter);

  // Runs |callback| with the workspace URLs referenced by any conversation:
  // those persisted, read after every database write already requested, and
  // those in memory when the read completes. Without a database, it runs
  // straight away with the in-memory ones. Runs it with std::nullopt if the
  // persisted ones couldn't be read.
  void GetReferencedWorkspaceUrls(
      base::OnceCallback<void(std::optional<base::flat_set<GURL>>)> callback);

  // Signaled once the deletion of the stored data of the workspaces nothing
  // references, which SetWorkspaceDataDeleter() sets off, has been started.
  const base::OneShotEvent&
  unreferenced_stored_workspaces_deletion_started_for_testing() const {
    return unreferenced_stored_workspaces_deletion_started_;
  }

 private:
  // Key is uuid
  using ConversationMap =
      std::map<std::string, mojom::ConversationPtr, std::less<>>;
  using ConversationMapCallback = base::OnceCallback<void(ConversationMap&)>;

  void MaybeInitStorage();
  // Called when the database encryptor is ready.
  void OnOsCryptAsyncReady(scoped_refptr<os_crypt_async::Encryptor> encryptor);
  void LoadConversationsLazy(ConversationMapCallback callback);
  void OnLoadConversationsLazyData(
      std::vector<mojom::ConversationPtr> conversations);
  void ReloadConversations(bool from_cancel = false);
  void OnConversationDataReceived(
      std::string conversation_uuid,
      base::OnceCallback<void(ConversationHandler*)> callback,
      mojom::ConversationArchivePtr data);

  // Reply for DeleteAssociatedWebContent(): emits a sync change for each entry
  // whose associated content was cleared, then runs |callback| with success.
  void OnAssociatedWebContentDeleted(
      base::OnceCallback<void(bool)> callback,
      std::optional<std::vector<ClearedAssociatedContentEntry>> cleared);

  // Completes ShareConversation once the sharing server has returned the viewer
  // URL: appends |key_fragment| to build the full shareable link, records the
  // share so the user can manage it later, optionally copies the link to the
  // clipboard as confidential, and returns it via |callback|.
  void OnShareConversationComplete(
      const std::string& key_fragment,
      const std::string& conversation_uuid,
      const std::string& conversation_title,
      bool copy_to_clipboard,
      ShareConversationCallback callback,
      const std::optional<ConversationShareResult>& share_result);

  // Steps of DeleteConversationShare(): look up the capability token stored
  // when the share was created, ask the server to delete the share with it,
  // and forget the local record once the server has.
  void OnShareDeletionIdRetrieved(const std::string& share_id,
                                  DeleteConversationShareCallback callback,
                                  std::optional<std::string> deletion_id);
  void OnConversationShareDeleted(const std::string& share_id,
                                  DeleteConversationShareCallback callback,
                                  bool success);

  void MaybeAssociateContent(
      ConversationHandler* conversation,
      int associated_content_id,
      base::WeakPtr<AssociatedContentDelegate> associated_content);

  // Determines whether a conversation could be unloaded.
  bool CanUnloadConversation(ConversationHandler* conversation);

  // If a conversation is unloadable, queues an event to unload it after a
  // delay. The delay is to allow for these situations:
  // - Primarily to guarantee that any references to the conversation during the
  // current stack frame will remain valid during the current stack frame.
  //   Solves this in a block:
  //       auto conversation = CreateConversation();
  //       conversation->SomeMethodThatTriggersMaybeUnload();
  //       /* conversation is unloaded */
  //       conversation->SomeOtherMethod(); // use after free!
  // - To give clients a chance to connect, which often happens in a separate
  // process, e.g. WebUI. This is not critical, but it avoids unloading and then
  // re-loading the conversation data whilst waiting for the UI to connect.
  void QueueMaybeUnloadConversation(ConversationHandler* conversation);

  // Unloads |conversation| if:
  // 1. It hasn't already been unloaded
  // 2. |CanUnloadConversation| is true
  void MaybeUnloadConversation(base::WeakPtr<ConversationHandler> conversation);
  void HandleFirstEntry(ConversationHandler* handler,
                        mojom::ConversationTurnPtr& entry,
                        std::optional<std::vector<std::string>> maybe_content,
                        mojom::ConversationPtr& conversation);
  void HandleNewEntry(
      ConversationHandler* handler,
      mojom::ConversationTurnPtr& entry,
      std::optional<std::vector<std::string>> maybe_associated_content,
      mojom::ConversationPtr& conversation);

  void OnUserOptedIn();
  void OnSkusServiceReceived(
      SkusServiceGetter getter,
      mojo::PendingRemote<skus::mojom::SkusService> service);
  void OnConversationListChanged();
  // Called on this sequence (UI thread) by AIChatSyncBridge after it applies a
  // batch of remote changes, with the uuids of the conversations the batch
  // wrote to or deleted, and of those it deleted. Reloads the conversation
  // list, and pushes the new data into the active ConversationHandler of each
  // named conversation — stopping any in-flight LLM request or tool-use loop
  // on those handlers first, since their local state has been superseded by
  // the remote write.
  void OnRemoteSyncDataApplied(
      std::vector<std::string> conversation_uuids,
      std::vector<std::string> deleted_conversation_uuids);
  void OnPremiumStatusReceived(GetPremiumStatusCallback callback,
                               mojom::PremiumStatus status,
                               mojom::PremiumInfoPtr info);
  // |deleted_workspace_urls| are those the deleted data referenced, or
  // std::nullopt if the deletion failed.
  void OnDataDeletedForDisabledStorage(
      std::optional<base::flat_set<GURL>> deleted_workspace_urls);
  mojom::ServiceStatePtr BuildState();
  void OnStateChanged();
  void OnSkillsChanged();
  void OnMemoryEnabledChanged();
  void InitializeTools();

  void CreateTabOrganizationEngineIfNeeded();
  void OnTabOrganizationModelPrefChanged();
  void OnTabOrganizationSendPageContentPrefChanged();

  void OnSuggestedTopicsReceived(
      size_t passage_count,
      GetSuggestedTopicsCallback callback,
      base::expected<std::vector<std::string>, mojom::APIError> topics);
  void OnGetFocusTabs(
      GetFocusTabsCallback callback,
      base::expected<std::vector<std::string>, mojom::APIError> result);
  // Creates the tool providers for |conversation| and adds them to it.
  void AddToolProvidersToConversation(ConversationHandler* conversation);
  // Sends |conversation_generation_state_| to all |observer_remotes_| and
  // closes out-of-date notifications.
  void NotifyConversationGenerationStateChanged();
  // Marks |handler|'s conversation as no longer generating now that it is
  // neither generating nor running tools: idle if a client is visible,
  // otherwise kAwaitingUserInput if it stopped on a permission challenge, or
  // else kCompletedNotViewed.
  void MaybeMarkGenerationComplete(ConversationHandler* handler);
  // DeleteConversation() without OnConversationListChanged(), for callers that
  // delete several conversations and then send the list once. Returns the
  // workspace URLs the deleted conversation referenced.
  base::flat_set<GURL> DeleteConversationWithoutNotifyingList(
      const std::string& id);

  // Returns the workspace URLs referenced by conversation |id|, from both its
  // metadata and, if loaded, its live associated content.
  base::flat_set<GURL> GetWorkspaceUrlsForConversation(
      const std::string& id) const;
  // Returns the workspace URLs referenced by any in-memory conversation.
  base::flat_set<GURL> GetInMemoryWorkspaceUrls() const;
  // Has the WorkspaceDataDeleter, if any, delete the data of every workspace
  // in |disassociated_workspace_urls| that no conversation references any
  // more. Call once any database deletion the removal of the conversations
  // that referenced them needs has been requested.
  void DeleteWorkspacesIfUnreferenced(
      base::flat_set<GURL> disassociated_workspace_urls);
  // Has the WorkspaceDataDeleter delete the stored data of every workspace
  // nothing references, once, when the deleter is set and the persisted
  // conversations can be read.
  void MaybeDeleteUnreferencedStoredWorkspaces();
  // Called once every persisted conversation was deleted.
  // |disassociated_workspace_urls| are those of the in-memory conversations
  // deleted along with them, and |deleted_workspace_urls| those the deleted
  // data referenced, or std::nullopt if the deletion failed.
  void OnAllConversationsDeleted(
      base::flat_set<GURL> disassociated_workspace_urls,
      std::optional<base::flat_set<GURL>> deleted_workspace_urls);
  void ShowCompletionNotification(const std::string& uuid, bool needs_approval);

  raw_ptr<ModelService> model_service_;
  raw_ptr<TabTrackerService> tab_tracker_service_;
  raw_ptr<PrefService> profile_prefs_;
  raw_ptr<AIChatMetrics> ai_chat_metrics_;
  raw_ptr<os_crypt_async::OSCryptAsync> os_crypt_async_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  PrefChangeRegistrar pref_change_registrar_;

  std::unique_ptr<AIChatFeedbackAPI> feedback_api_;
  std::unique_ptr<ConversationShareManager> conversation_share_manager_;
  std::unique_ptr<ConversationShareStore> conversation_share_store_;
  std::unique_ptr<AIChatCredentialManager> credential_manager_;

  // Factories of ToolProviders from other layers
  std::vector<std::unique_ptr<ToolProviderFactory>> tool_provider_factories_;

  // Engine for tab organization, created on demand and owned by AIChatService.
  std::unique_ptr<ai_chat::EngineConsumer> tab_organization_engine_;

  // Memory tool that is available and shared across all conversations.
  std::unique_ptr<MemoryStorageTool> memory_tool_;

  base::FilePath profile_path_;

  // Storage for conversations
  base::SequenceBound<AIChatDatabase> ai_chat_db_;

  // nullopt if haven't started fetching, empty if done fetching
  std::optional<std::vector<ConversationMapCallback>>
      on_conversations_loaded_callbacks_;
  base::OnceClosure cancel_conversation_load_callback_ = base::NullCallback();

  // All conversation metadata. Mainly just titles and uuids.
  ConversationMap conversations_;

  // Conversations remote sync batches named since the conversation list last
  // loaded. The next load erases those it doesn't find, unless they're open.
  base::flat_set<std::string> sync_changed_conversation_uuids_;

  // Whether only remote sync asked for the conversation load in progress. That
  // load leaves the content of open conversations alone.
  bool conversation_load_is_for_sync_only_ = false;

  // Used to restore a WorkspaceAssociatedContent from a url.
  base::RepeatingCallback<
      std::unique_ptr<AssociatedContentDelegate>(GURL, std::string)>
      workspace_content_restorer_;

  // Only keep ConversationHandlers around that are being
  // actively used. Any metadata that needs to stay in-memory
  // should be kept in |conversations_|. Any other data only for viewing
  // conversation detail should be persisted to database.
  // TODO(djandries): If the above requirement for this map changes,
  // adjust the metrics that depend on loaded conversation state accordingly.
  std::map<std::string, std::unique_ptr<ConversationHandler>>
      conversation_handlers_;

  // Map associated content id (a.k.a navigation id) to conversation uuid. This
  // acts as a cache for back-navigation to find the most recent conversation
  // for that navigation. This should be periodically cleaned up by removing any
  // keys where the ConversationHandler has had a destroyed
  // associated_content_delegate_ for some time.
  std::map<int, std::string> content_conversations_;

  // Cached suggested topics for users to be focused on from the latest
  // GetSuggestedTopics call, would be cleared when there are tab data changes.
  std::vector<std::string> cached_focus_topics_;
  // Total passages `cached_focus_topics_` was derived from, so it only means
  // anything while that is non-empty. Excerpts arrive from background indexing,
  // which clears nothing, and any tab change clears the cache anyway, so with
  // the same tabs a different total means different excerpts.
  size_t cached_focus_passage_count_ = 0;

  base::ScopedMultiSourceObservation<ConversationHandler,
                                     ConversationHandler::Observer>
      conversation_observations_{this};
  mojo::ReceiverSet<mojom::Service> receivers_;
  mojo::RemoteSet<mojom::ServiceObserver> observer_remotes_;

  mojo::ReceiverSet<mojom::UntrustedService> untrusted_service_receivers_;
  mojo::RemoteSet<mojom::UntrustedServiceObserver>
      untrusted_service_observer_remotes_;

  // Session-only generation state per conversation uuid. A conversation with
  // no entry is idle.
  base::flat_map<std::string, mojom::ConversationGenerationState>
      conversation_generation_state_;

  mojo::Receiver<mojom::TabDataObserver> tab_data_observer_receiver_{this};

  // AIChatCredentialManager / Skus does not provide an event when
  // subscription status changes. So we cache it and fetch latest fairly
  // often (whenever UI is focused).
  mojom::PremiumStatus last_premium_status_ = mojom::PremiumStatus::Unknown;

  // Whether conversations can utilize content agent capabilities, i.e. whether
  // the content agent's tools are registered for this profile. For now, this is
  // profile-specific.
  bool content_agent_tools_allowed_ = false;

  // Whether the user decides, per conversation, if the content agent is used.
  // Independent of |content_agent_tools_allowed_|: main profiles offer the
  // choice before the tools are registered there, and the dedicated agent
  // profile registers the tools without offering a choice.
  bool content_agent_user_selectable_ = false;

  // Background task runner for the database and sync bridge. Created
  // synchronously the first time MaybeInitStorage() succeeds so that a
  // ProxyDataTypeControllerDelegate can be handed out even before the bridge
  // has finished initializing on it.
  scoped_refptr<base::SequencedTaskRunner> db_task_runner_;

  // True while an os_crypt_async GetInstance() call is in flight, to
  // prevent MaybeInitStorage() from starting a second one (which would
  // race and cause a double bridge install when the second callback
  // fires).
  bool os_crypt_init_pending_ = false;

  // Thread-safe, sequence-affine holder for the sync bridge (see
  // AIChatSyncBackend). Constructed eagerly so CreateSyncControllerDelegate()
  // can hand out a proxy delegate before the bridge itself exists; the bridge
  // is owned, accessed, and destroyed only on |db_task_runner_|.
  scoped_refptr<AIChatSyncBackend> sync_backend_;

  // Notified each time the database is attached to |sync_backend_|'s bridge;
  // see RegisterSyncDatabaseReadyCallback().
  base::RepeatingClosureList sync_database_ready_callbacks_;

  std::unique_ptr<NotificationDelegate> notification_delegate_;
  // Conversations we've shown a notification for.
  base::flat_set<std::string> notified_conversations_;

  std::unique_ptr<WorkspaceDataDeleter> workspace_data_deleter_;
  // Whether MaybeDeleteUnreferencedStoredWorkspaces() has asked the deleter to
  // delete the stored data nothing references, and signaled once it has
  // started to.
  bool unreferenced_stored_workspaces_deletion_requested_ = false;
  base::OneShotEvent unreferenced_stored_workspaces_deletion_started_;

  base::WeakPtrFactory<AIChatService> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_AI_CHAT_SERVICE_H_
