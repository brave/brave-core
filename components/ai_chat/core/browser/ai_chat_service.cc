// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/core/browser/ai_chat_service.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "brave/components/ai_chat/core/browser/ai_chat_credential_manager.h"
#include "brave/components/ai_chat/core/browser/ai_chat_database.h"
#include "brave/components/ai_chat/core/browser/ai_chat_metrics.h"
#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"
#include "brave/components/ai_chat/core/browser/associated_content_manager.h"
#include "brave/components/ai_chat/core/browser/constants.h"
#include "brave/components/ai_chat/core/browser/conversation_handler.h"
#include "brave/components/ai_chat/core/browser/conversation_share_manager.h"
#include "brave/components/ai_chat/core/browser/conversation_tools.h"
#include "brave/components/ai_chat/core/browser/model_service.h"
#include "brave/components/ai_chat/core/browser/sync/ai_chat_sync_backend.h"
#include "brave/components/ai_chat/core/browser/sync/ai_chat_sync_bridge.h"
#include "brave/components/ai_chat/core/browser/tab_tracker_service.h"
#include "brave/components/ai_chat/core/browser/tools/memory_storage_tool.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/browser/workspace_data_deleter.h"
#include "brave/components/ai_chat/core/common/constants.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/mojom/ai_chat.mojom.h"
#include "brave/components/ai_chat/core/common/mojom/common.mojom.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/ai_chat/core/common/prefs.h"
#include "build/build_config.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/prefs/pref_service.h"
#include "components/sync/model/client_tag_based_data_type_processor.h"
#include "components/sync/model/data_type_controller_delegate.h"
#include "components/sync/model/proxy_data_type_controller_delegate.h"
#include "mojo/public/cpp/bindings/clone_traits.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/struct_ptr.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "url/gurl.h"

namespace ai_chat {
namespace {

constexpr base::FilePath::StringViewType kDBFileName =
    FILE_PATH_LITERAL("AIChat");

std::vector<mojom::Conversation*> GetConversationsSortedByUpdatedTime(
    std::map<std::string, mojom::ConversationPtr, std::less<>>&
        conversations_map) {
  std::vector<mojom::Conversation*> conversations;
  for (const auto& kv : conversations_map) {
    auto& conversation = kv.second;
    conversations.push_back(conversation.get());
  }
  std::ranges::sort(conversations, std::greater<>(),
                    &mojom::Conversation::updated_time);
  return conversations;
}

bool IsConversationUpdatedTimeWithinRange(
    std::optional<base::Time> begin_time,
    std::optional<base::Time> end_time,
    mojom::ConversationPtr& conversation) {
  return ((!begin_time.has_value() || begin_time->is_null() ||
           conversation->updated_time >= begin_time) &&
          (!end_time.has_value() || end_time->is_null() || end_time->is_max() ||
           conversation->updated_time <= end_time));
}

std::vector<mojom::AssociatedContentPtr> CloneAssociatedContent(
    const std::vector<mojom::AssociatedContentPtr>& associated_content) {
  std::vector<mojom::AssociatedContentPtr> cloned_content;
  for (const auto& content : associated_content) {
    cloned_content.push_back(content->Clone());
  }
  return cloned_content;
}

// Writes |text| (UTF-8) to the system clipboard, marking the entry as
// confidential so it is excluded from clipboard history and other
// data-leak-prevention surfaces.
void CopyTextToClipboardAsConfidential(std::string_view text) {
  ui::ScopedClipboardWriter scw(ui::ClipboardBuffer::kCopyPaste);
  scw.WriteText(base::UTF8ToUTF16(text));
  scw.MarkAsConfidential();
}

}  // namespace

// Determines whether its safe to associate content with a conversation.
bool CanAssociateContent(AssociatedContentDelegate* delegate) {
  if (!delegate) {
    return false;
  }
  // Always allow workspace content (identified by content type).
  if (delegate->cached_page_content().content_type ==
      mojom::ContentType::Workspace) {
    return true;
  }
  std::string_view scheme = delegate->url().scheme();
  return kAllowedContentSchemes.contains(scheme);
}

AIChatService::AIChatService(
    ModelService* model_service,
    TabTrackerService* tab_tracker_service,
    std::unique_ptr<AIChatCredentialManager> ai_chat_credential_manager,
    PrefService* profile_prefs,
    AIChatMetrics* ai_chat_metrics,
    os_crypt_async::OSCryptAsync* os_crypt_async,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    std::string_view channel_string,
    base::FilePath profile_path,
    std::vector<std::unique_ptr<ToolProviderFactory>> tool_provider_factories)
    : model_service_(model_service),
      tab_tracker_service_(tab_tracker_service),
      profile_prefs_(profile_prefs),
      ai_chat_metrics_(ai_chat_metrics),
      os_crypt_async_(os_crypt_async),
      url_loader_factory_(url_loader_factory),
      feedback_api_(
          std::make_unique<AIChatFeedbackAPI>(url_loader_factory_,
                                              std::string(channel_string))),
      conversation_share_manager_(
          std::make_unique<ConversationShareManager>(url_loader_factory_)),
      conversation_share_store_(
          std::make_unique<ConversationShareStore>(profile_prefs,
                                                   os_crypt_async)),
      credential_manager_(std::move(ai_chat_credential_manager)),
      tool_provider_factories_(std::move(tool_provider_factories)),
      profile_path_(profile_path) {
  DCHECK(profile_prefs_);

  // Initialize tools based on current pref settings which can be used across
  // all conversations.
  InitializeTools();

  pref_change_registrar_.Init(profile_prefs_);
  pref_change_registrar_.Add(
      prefs::kLastAcceptedDisclaimer,
      base::BindRepeating(&AIChatService::OnUserOptedIn,
                          weak_ptr_factory_.GetWeakPtr()));
  pref_change_registrar_.Add(
      prefs::kBraveChatStorageEnabled,
      base::BindRepeating(&AIChatService::MaybeInitStorage,
                          weak_ptr_factory_.GetWeakPtr()));
  pref_change_registrar_.Add(
      prefs::kUserDismissedPremiumPrompt,
      base::BindRepeating(&AIChatService::OnStateChanged,
                          weak_ptr_factory_.GetWeakPtr()));
  pref_change_registrar_.Add(
      prefs::kUserDismissedStorageNotice,
      base::BindRepeating(&AIChatService::OnStateChanged,
                          weak_ptr_factory_.GetWeakPtr()));
  pref_change_registrar_.Add(
      prefs::kBraveAIChatUserMemoryEnabled,
      base::BindRepeating(&AIChatService::OnMemoryEnabledChanged,
                          weak_ptr_factory_.GetWeakPtr()));
  pref_change_registrar_.Add(
      prefs::kBraveAIChatSkills,
      base::BindRepeating(&AIChatService::OnSkillsChanged,
                          weak_ptr_factory_.GetWeakPtr()));
  pref_change_registrar_.Add(
      prefs::kBraveAIChatTabOrganizationModelKey,
      base::BindRepeating(&AIChatService::OnTabOrganizationModelPrefChanged,
                          weak_ptr_factory_.GetWeakPtr()));
  pref_change_registrar_.Add(
      prefs::kBraveAIChatTabOrganizationSendPageContent,
      base::BindRepeating(
          &AIChatService::OnTabOrganizationSendPageContentPrefChanged,
          weak_ptr_factory_.GetWeakPtr()));

  MaybeInitStorage();

  // Get current premium status to report metrics
  GetPremiumStatus(base::DoNothing());
}

AIChatService::~AIChatService() = default;

mojo::PendingRemote<mojom::Service> AIChatService::MakeRemote() {
  mojo::PendingRemote<mojom::Service> remote;
  receivers_.Add(this, remote.InitWithNewPipeAndPassReceiver());
  return remote;
}

void AIChatService::Bind(mojo::PendingReceiver<mojom::Service> receiver) {
  receivers_.Add(this, std::move(receiver));
}

void AIChatService::Shutdown() {
  // Disconnect remotes
  receivers_.ClearWithReason(0, "Shutting down");
  weak_ptr_factory_.InvalidateWeakPtrs();
  // Nothing is deleted once the profile is shutting down, including by
  // replies to database reads already in flight.
  workspace_data_deleter_.reset();
  // Tear down the sync bridge on the DB sequence BEFORE destroying the
  // database. The bridge holds a raw_ptr<AIChatDatabase>; if the database
  // were destroyed first, the raw_ptr would dangle until the
  // AIChatSyncBackend's last reference (held by any still-alive
  // ProxyDataTypeControllerDelegate) is released and the bridge destructor
  // finally runs. Posting Shutdown() and ai_chat_db_.Reset() in order on the
  // same sequenced task runner guarantees bridge-then-database destruction
  // order.
  //
  // A non-null |sync_backend_| always implies a non-null |db_task_runner_|
  // (the backend is only ever constructed with the runner, which is never
  // reset), so CHECK_DEREF() the runner rather than guarding on it. Move the
  // backend into the posted closure so it also serves as the UI-side release.
  if (sync_backend_) {
    CHECK_DEREF(db_task_runner_)
        .PostTask(FROM_HERE, base::BindOnce(&AIChatSyncBackend::Shutdown,
                                            std::move(sync_backend_)));
  }
  if (ai_chat_db_) {
    ai_chat_db_.Reset();
  }

  receivers_.Clear();
  observer_remotes_.Clear();

  conversation_observations_.RemoveAllObservations();

  conversation_handlers_.clear();
  conversations_.clear();
  conversation_generation_state_.clear();
}

std::unique_ptr<syncer::DataTypeControllerDelegate>
AIChatService::CreateSyncControllerDelegate() {
  // Trigger storage init eagerly so that |db_task_runner_| and
  // |sync_backend_| exist by the time we return — the proxy must be bound to a
  // real task runner. The bridge is installed asynchronously on that sequence;
  // the proxy's callback resolves it lazily once
  // AIChatSyncBackend::SetBridge() runs there.
  MaybeInitStorage();
  if (!db_task_runner_ || !sync_backend_) {
    return nullptr;
  }
  return std::make_unique<syncer::ProxyDataTypeControllerDelegate>(
      db_task_runner_,
      base::BindRepeating(&AIChatSyncBackend::GetControllerDelegate,
                          sync_backend_));
}

bool AIChatService::IsSyncDatabaseReady() const {
  // OnOsCryptAsyncReady() attaches each database it creates, and turning
  // storage off detaches the database as it resets |ai_chat_db_|.
  return sync_backend_ && ai_chat_db_;
}

base::CallbackListSubscription AIChatService::RegisterSyncDatabaseReadyCallback(
    base::RepeatingClosure callback) {
  return sync_database_ready_callbacks_.Add(std::move(callback));
}

ConversationHandler* AIChatService::CreateConversation() {
  base::Uuid uuid = base::Uuid::GenerateRandomV4();
  std::string conversation_uuid = uuid.AsLowercaseString();
  // Create the conversation metadata
  {
    mojom::ConversationPtr conversation = mojom::Conversation::New(
        conversation_uuid, "", base::Time::Now(), false, std::nullopt, 0, 0,
        false, std::vector<mojom::AssociatedContentPtr>());
    conversations_.insert_or_assign(conversation_uuid, std::move(conversation));
  }
  mojom::Conversation* conversation =
      conversations_.at(conversation_uuid).get();
  // Create the ConversationHandler. We don't persist it until it has data.
  std::unique_ptr<ConversationHandler> conversation_handler =
      std::make_unique<ConversationHandler>(
          conversation, this, model_service_, credential_manager_.get(),
          feedback_api_.get(), profile_prefs_, url_loader_factory_,
          /*tool_providers=*/std::vector<std::unique_ptr<ToolProvider>>());
  AddToolProvidersToConversation(conversation_handler.get());
  conversation_observations_.AddObservation(conversation_handler.get());

  // Own it
  conversation_handlers_.insert_or_assign(conversation_uuid,
                                          std::move(conversation_handler));

  DVLOG(1) << "Created conversation " << conversation_uuid << "\nNow have "
           << conversations_.size() << " conversations and "
           << conversation_handlers_.size() << " loaded in memory.";

  // TODO(petemill): Is this neccessary? This conversation won't be
  // considered visible until it has entries.
  OnConversationListChanged();

  // Return the raw pointer
  return GetConversation(conversation_uuid);
}

MemoryStorageTool* AIChatService::GetMemoryToolForTesting() {
  return memory_tool_.get();
}

void AIChatService::OnMemoryEnabledChanged() {
  bool memory_enabled =
      profile_prefs_->GetBoolean(prefs::kBraveAIChatUserMemoryEnabled);

  if (memory_enabled && !memory_tool_) {
    // Memory enabled but tool doesn't exist, add it.
    memory_tool_ = std::make_unique<MemoryStorageTool>(profile_prefs_);
  } else if (!memory_enabled && memory_tool_) {
    // Memory disabled but tool exists, remove it.
    memory_tool_.reset();
  }
}

void AIChatService::InitializeTools() {
  // Add memory storage tool if memory is enabled.
  if (profile_prefs_->GetBoolean(prefs::kBraveAIChatUserMemoryEnabled)) {
    memory_tool_ = std::make_unique<MemoryStorageTool>(profile_prefs_);
  }
}

ConversationHandler* AIChatService::GetConversation(
    std::string_view conversation_uuid) {
  auto conversation_handler_it =
      conversation_handlers_.find(conversation_uuid.data());
  if (conversation_handler_it == conversation_handlers_.end()) {
    return nullptr;
  }
  return conversation_handler_it->second.get();
}

void AIChatService::GetConversationThreadEntries(
    const std::string& thread_uuid,
    base::OnceCallback<void(std::vector<mojom::ConversationTurnPtr>)>
        callback) {
  if (!base::FeatureList::IsEnabled(features::kAIChatThreads) || !ai_chat_db_) {
    std::move(callback).Run({});
    return;
  }
  ai_chat_db_.AsyncCall(&AIChatDatabase::GetConversationThreadEntries)
      .WithArgs(thread_uuid)
      .Then(std::move(callback));
}

void AIChatService::GetConversation(
    std::string_view conversation_uuid,
    base::OnceCallback<void(ConversationHandler*)> callback) {
  if (ConversationHandler* cached_conversation =
          GetConversation(conversation_uuid)) {
    DVLOG(4) << __func__ << " found cached conversation for "
             << conversation_uuid;
    std::move(callback).Run(cached_conversation);
    return;
  }
  // Load from database
  if (!ai_chat_db_) {
    std::move(callback).Run(nullptr);
    return;
  }
  LoadConversationsLazy(base::BindOnce(
      [](base::WeakPtr<AIChatService> instance, std::string conversation_uuid,
         base::OnceCallback<void(ConversationHandler*)> callback,
         ConversationMap& conversations) {
        auto conversation_it = conversations.find(conversation_uuid);
        if (conversation_it == conversations.end()) {
          std::move(callback).Run(nullptr);
          return;
        }
        mojom::ConversationPtr& metadata = conversation_it->second;
        // Get archive content and conversation entries
        instance->ai_chat_db_.AsyncCall(&AIChatDatabase::GetConversationData)
            .WithArgs(metadata->uuid)
            .Then(base::BindOnce(&AIChatService::OnConversationDataReceived,
                                 std::move(instance), metadata->uuid,
                                 std::move(callback)));
      },
      weak_ptr_factory_.GetWeakPtr(), std::string(conversation_uuid),
      std::move(callback)));
}

void AIChatService::OnConversationDataReceived(
    std::string conversation_uuid,
    base::OnceCallback<void(ConversationHandler*)> callback,
    mojom::ConversationArchivePtr data) {
  DVLOG(4) << __func__ << " for " << conversation_uuid
           << " with data: " << data->entries.size() << " entries and "
           << data->associated_content.size() << " contents";
  auto conversation_it = conversations_.find(conversation_uuid);
  if (conversation_it == conversations_.end()) {
    std::move(callback).Run(nullptr);
    return;
  }
  mojom::Conversation* conversation = conversation_it->second.get();
  std::unique_ptr<ConversationHandler> conversation_handler =
      std::make_unique<ConversationHandler>(
          conversation, this, model_service_, credential_manager_.get(),
          feedback_api_.get(), profile_prefs_, url_loader_factory_,
          /*tool_providers=*/std::vector<std::unique_ptr<ToolProvider>>(),
          std::move(data));
  AddToolProvidersToConversation(conversation_handler.get());
  conversation_observations_.AddObservation(conversation_handler.get());
  conversation_handlers_.insert_or_assign(conversation_uuid,
                                          std::move(conversation_handler));
  std::move(callback).Run(GetConversation(conversation_uuid));
}

ConversationHandler* AIChatService::GetOrCreateConversationHandlerForContent(
    int associated_content_id,
    base::WeakPtr<AssociatedContentDelegate> associated_content) {
  ConversationHandler* conversation = nullptr;
  auto conversation_uuid_it =
      content_conversations_.find(associated_content_id);
  if (conversation_uuid_it != content_conversations_.end()) {
    auto conversation_uuid = conversation_uuid_it->second;
    // Load from memory or database, but probably not database as if the
    // conversation is in the associated content map then it's probably recent
    // and still in memory.
    conversation = GetConversation(conversation_uuid);
  }
  if (!conversation) {
    // New conversation needed
    conversation = CreateConversationHandlerForContent(associated_content_id,
                                                       associated_content);
  }

  return conversation;
}

ConversationHandler* AIChatService::CreateConversationHandlerForContent(
    int associated_content_id,
    base::WeakPtr<AssociatedContentDelegate> associated_content) {
  ConversationHandler* conversation = CreateConversation();
  // Provide the content delegate, if allowed. If we aren't initially enabling
  // the context we still need to call MaybeAssociateContent so the conversation
  // knows what the current tab is.
  MaybeAssociateContent(
      conversation, associated_content_id,
      features::IsPageContextEnabledInitially() ? associated_content : nullptr);

  return conversation;
}

void AIChatService::DeleteConversations(std::optional<base::Time> begin_time,
                                        std::optional<base::Time> end_time) {
  // An unbounded range, e.g. "All time" from clearing browsing data, covers
  // every conversation, including those not loaded into memory yet, so it is
  // the same as deleting everything.
  const bool unbounded_begin = !begin_time || begin_time->is_null();
  const bool unbounded_end =
      !end_time || end_time->is_null() || end_time->is_max();
  if (unbounded_begin && unbounded_end) {
    // Every workspace becomes unreferenced, so collect the in-memory ones
    // before the data referencing them is gone.
    base::flat_set<GURL> workspace_urls = GetInMemoryWorkspaceUrls();

    // Delete all conversations
    // Delete in-memory data
    conversation_observations_.RemoveAllObservations();
    conversation_handlers_.clear();
    conversations_.clear();
    content_conversations_.clear();
    if (!std::exchange(conversation_generation_state_, {}).empty()) {
      NotifyConversationGenerationStateChanged();
    }

    // Delete database data. With AI Chat sync, the backend first sends a
    // deletion for every synced record, so other devices delete them too.
    if (ai_chat_db_) {
      // The database also reports the workspaces only it referenced, e.g. from
      // conversations that haven't been loaded.
      auto on_deleted = base::BindOnce(
          &AIChatService::OnAllConversationsDeleted,
          weak_ptr_factory_.GetWeakPtr(), std::move(workspace_urls));
      if (sync_backend_) {
        ai_chat_db_.PostTaskWithThisObject(
            base::BindOnce(&AIChatSyncBackend::DeleteAllData, sync_backend_)
                .Then(
                    base::BindPostTaskToCurrentDefault(std::move(on_deleted))));
      } else {
        ai_chat_db_.AsyncCall(&AIChatDatabase::DeleteAllDataAndGetWorkspaceUrls)
            .Then(std::move(on_deleted));
      }
      ReloadConversations();
    } else {
      DeleteWorkspacesIfUnreferenced(std::move(workspace_urls));
    }
    if (ai_chat_metrics_ != nullptr) {
      ai_chat_metrics_->RecordConversationsCleared();
    }
    OnConversationListChanged();
    return;
  }

  // Get all keys from conversations_
  std::vector<std::string> conversation_keys;

  for (auto& [uuid, conversation] : conversations_) {
    if (IsConversationUpdatedTimeWithinRange(begin_time, end_time,
                                             conversation)) {
      conversation_keys.push_back(uuid);
    }
  }

  // Avoid notifying the list once per deleted conversation.
  base::flat_set<GURL> workspace_urls;
  for (const auto& uuid : conversation_keys) {
    base::flat_set<GURL> urls = DeleteConversationWithoutNotifyingList(uuid);
    workspace_urls.insert(urls.begin(), urls.end());
  }
  if (!conversation_keys.empty()) {
    OnConversationListChanged();
  }
  DeleteWorkspacesIfUnreferenced(std::move(workspace_urls));
}

void AIChatService::DeleteAssociatedWebContent(
    std::optional<base::Time> begin_time,
    std::optional<base::Time> end_time,
    base::OnceCallback<void(bool)> callback) {
  if (!ai_chat_db_) {
    std::move(callback).Run(true);
    return;
  }

  ai_chat_db_.AsyncCall(&AIChatDatabase::DeleteAssociatedWebContent)
      .WithArgs(begin_time, end_time)
      .Then(base::BindOnce(&AIChatService::OnAssociatedWebContentDeleted,
                           weak_ptr_factory_.GetWeakPtr(),
                           std::move(callback)));

  // Update local data
  ReloadConversations();
}

void AIChatService::OnAssociatedWebContentDeleted(
    base::OnceCallback<void(bool)> callback,
    std::optional<std::vector<ClearedAssociatedContentEntry>> cleared) {
  // Notify the sync bridge that each affected entry changed so the cleared
  // associated content propagates. This runs from the delete's reply, i.e.
  // after the delete completed, so the bridge re-reads the now-cleared content
  // when it rebuilds each entry's specifics.
  if (cleared && sync_backend_) {
    for (const auto& entry : *cleared) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(
              FROM_HERE,
              base::BindOnce(&AIChatSyncBackend::OnConversationEntryModified,
                             sync_backend_, entry.conversation_uuid,
                             entry.entry_uuid));
    }
  }
  std::move(callback).Run(cleared.has_value());
}

void AIChatService::MaybeInitStorage() {
  const bool sync_enabled = features::IsBraveSyncAIChatEnabled();
  const bool storage_enabled = IsAIChatHistoryEnabled();

  if ((sync_enabled || storage_enabled) && !db_task_runner_) {
    db_task_runner_ = base::ThreadPool::CreateSequencedTaskRunner(
        {base::MayBlock(), base::WithBaseSyncPrimitives(),
         base::TaskPriority::USER_BLOCKING,
         base::TaskShutdownBehavior::BLOCK_SHUTDOWN});
  }

  // Bring the sync backend up on the feature flag alone, not on the storage
  // pref, because AIChatDataTypeController is registered on the flag alone
  // (see its class comment) and its delegate needs the backend. The backend
  // lives for the whole service lifetime and is never swapped, so the delegate
  // always resolves to the same object.
  if (sync_enabled && !sync_backend_) {
    sync_backend_ = base::MakeRefCounted<AIChatSyncBackend>(db_task_runner_);
    // Install the bridge (and its change processor) now, before the database
    // exists. This is what the ProxyDataTypeControllerDelegate resolves to, so
    // the change processor is present to receive OnSyncStarting() from the sync
    // engine even if that arrives before the database is ready — it just
    // buffers the start until SetDatabase() reports the model ready. The
    // database is attached in OnOsCryptAsyncReady() once the encryptor is
    // available. A bridge with no database is a supported steady state: it is
    // also what ClearDatabase() leaves behind on a storage off toggle.
    //
    // Hop from the bridge sequence back to this service's sequence (UI) when
    // remote changes are applied, so we can refresh the in-memory
    // conversation list and any active ConversationHandlers.
    auto on_remote_changes_applied = base::BindPostTask(
        base::SequencedTaskRunner::GetCurrentDefault(),
        base::BindRepeating(&AIChatService::OnRemoteSyncDataApplied,
                            weak_ptr_factory_.GetWeakPtr()));
    db_task_runner_->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](scoped_refptr<AIChatSyncBackend> backend,
               AIChatSyncBridge::RemoteChangesAppliedCallback
                   on_remote_changes_applied) {
              backend->SetBridge(std::make_unique<AIChatSyncBridge>(
                  std::make_unique<syncer::ClientTagBasedDataTypeProcessor>(
                      syncer::AI_CHAT_CONVERSATION, base::DoNothing()),
                  std::move(on_remote_changes_applied)));
            },
            sync_backend_, std::move(on_remote_changes_applied)));
  }

  if (storage_enabled) {
    if (!ai_chat_db_ && !os_crypt_init_pending_) {
      DVLOG(0) << "Initializing OS Crypt Async";
      os_crypt_init_pending_ = true;
      os_crypt_async_->GetInstance(base::BindOnce(
          &AIChatService::OnOsCryptAsyncReady, weak_ptr_factory_.GetWeakPtr()));
      // Don't init DB until oscrypt is ready - we don't want to use the DB
      // if we can't use encryption.
    }
  } else {
    // Detach the database from the bridge on the DB sequence before ai_chat_db_
    // is reset later in this branch, so the bridge's raw_ptr to the database
    // never dangles. The backend and bridge are kept alive (not torn down): the
    // sync engine already holds a delegate resolving to this bridge, and its
    // change processor must survive the storage toggle so sync resumes without
    // getting stuck once storage is re-enabled.
    // A non-null |sync_backend_| always implies a non-null |db_task_runner_|
    // (see AIChatService::Shutdown()), so CHECK_DEREF() the runner rather than
    // guarding on it. The backend is intentionally kept alive here.
    if (sync_backend_) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(FROM_HERE, base::BindOnce(&AIChatSyncBackend::ClearDatabase,
                                              sync_backend_));
    }
    // Delete all stored data from database
    if (ai_chat_db_) {
      DVLOG(0) << "Unloading AI Chat database due to pref change";
      base::SequenceBound<AIChatDatabase> ai_chat_db = std::move(ai_chat_db_);
      ai_chat_db.AsyncCall(&AIChatDatabase::DeleteAllDataAndGetWorkspaceUrls)
          .Then(base::BindOnce(&AIChatService::OnDataDeletedForDisabledStorage,
                               weak_ptr_factory_.GetWeakPtr()));
    }
  }
  OnStateChanged();
}

void AIChatService::OnOsCryptAsyncReady(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  CHECK(features::IsAIChatHistoryEnabled());
  CHECK(db_task_runner_)
      << "MaybeInitStorage() must run before the os_crypt callback";
  os_crypt_init_pending_ = false;
  // Pref might have changed since we started this process
  if (!profile_prefs_->GetBoolean(prefs::kBraveChatStorageEnabled)) {
    return;
  }
  ai_chat_db_ = base::SequenceBound<AIChatDatabase>(
      db_task_runner_, profile_path_.Append(kDBFileName), std::move(encryptor));

  // Attach the database to the sync bridge on the same background sequence as
  // the database. The bridge was installed eagerly in MaybeInitStorage(), so
  // this task runs after it; the first attach loads sync metadata and reports
  // the model ready. PostTaskWithThisObject() hands the bound object to the
  // backend on its own sequence without exposing a raw pointer.
  if (sync_backend_) {
    ai_chat_db_.PostTaskWithThisObject(
        base::BindOnce(&AIChatSyncBackend::SetDatabase, sync_backend_));
    // Notified after SetDatabase() is posted, so anything sync posts to the
    // database sequence in response, such as a first sync, runs after the
    // attach.
    sync_database_ready_callbacks_.Notify();
  }

  MaybeDeleteUnreferencedStoredWorkspaces();
}

void AIChatService::OnDataDeletedForDisabledStorage(
    std::optional<base::flat_set<GURL>> deleted_workspace_urls) {
  // Remove any conversations from in-memory that aren't connected to UI.
  // This is done now, in the callback from DeleteAllData, in case there
  // was any in-progress operations that would have resulted in adding data
  // back to conversations_ whilst waiting for DeleteAllData to complete.
  std::vector<ConversationHandler*> all_conversation_handlers;
  for (auto& [_, conversation_handler] : conversation_handlers_) {
    all_conversation_handlers.push_back(conversation_handler.get());
  }
  for (auto* conversation_handler : all_conversation_handlers) {
    QueueMaybeUnloadConversation(conversation_handler);
  }
  // Remove any conversation metadata that isn't connected to a still-alive
  // handler.
  bool generation_state_changed = false;
  for (auto it = conversations_.begin(); it != conversations_.end();) {
    if (!conversation_handlers_.contains(it->first)) {
      if (conversation_generation_state_.erase(it->first) > 0) {
        generation_state_changed = true;
      }
      it = conversations_.erase(it);
    } else {
      ++it;
    }
  }
  if (generation_state_changed) {
    NotifyConversationGenerationStateChanged();
  }
  OnConversationListChanged();
  // The saved conversations are gone, so their workspaces go too, except those
  // of conversations still open. Those go once the conversations unload, as
  // they can no longer be persisted. If the deletion failed, the data may still
  // reference them once storage is re-enabled, so they are kept.
  if (deleted_workspace_urls) {
    DeleteWorkspacesIfUnreferenced(std::move(*deleted_workspace_urls));
  }
  // Re-check the preference since it could have been re-enabled
  // whilst the database operation was in progress. If so, we can re-use
  // the same database instance (post data deletion).
  if (!IsAIChatHistoryEnabled()) {
    // If there is a LoadConversationsLazy in progress, it will get cancelled
    // on destruction of ai_chat_db_ so call the callbacks.
    if (on_conversations_loaded_callbacks_.has_value() &&
        !on_conversations_loaded_callbacks_->empty()) {
      for (auto& callback : on_conversations_loaded_callbacks_.value()) {
        std::move(callback).Run(conversations_);
      }
    }

    ai_chat_db_.Reset();
    cancel_conversation_load_callback_ = base::NullCallback();
    on_conversations_loaded_callbacks_ = std::nullopt;
  }
}

void AIChatService::LoadConversationsLazy(ConversationMapCallback callback) {
  // Send immediately if we have finished loading from storage
  if (!ai_chat_db_ || (on_conversations_loaded_callbacks_.has_value() &&
                       on_conversations_loaded_callbacks_->empty())) {
    std::move(callback).Run(conversations_);
    return;
  }
  if (on_conversations_loaded_callbacks_.has_value()) {
    on_conversations_loaded_callbacks_->push_back(std::move(callback));
    return;
  }

  on_conversations_loaded_callbacks_ = std::vector<ConversationMapCallback>();
  on_conversations_loaded_callbacks_->push_back(std::move(callback));
  ai_chat_db_.AsyncCall(&AIChatDatabase::GetAllConversations)
      .Then(base::BindOnce(&AIChatService::OnLoadConversationsLazyData,
                           weak_ptr_factory_.GetWeakPtr()));
}

void AIChatService::OnLoadConversationsLazyData(
    std::vector<mojom::ConversationPtr> conversations) {
  if (!cancel_conversation_load_callback_.is_null()) {
    std::move(cancel_conversation_load_callback_).Run();
    cancel_conversation_load_callback_ = base::NullCallback();
    return;
  }
  DVLOG(1) << "Loaded " << conversations.size() << " conversations.";
  const bool load_is_for_sync_only =
      std::exchange(conversation_load_is_for_sync_only_, false);
  // Taken before the loop moves the conversations.
  base::flat_set<std::string> loaded_uuids;
  if (!sync_changed_conversation_uuids_.empty()) {
    loaded_uuids = base::MakeFlatSet<std::string>(conversations, {},
                                                  &mojom::Conversation::uuid);
  }
  for (auto& conversation : conversations) {
    std::string uuid = conversation->uuid;
    DVLOG(2) << "Loaded conversation " << conversation->uuid
             << " with details: " << "\n has content: "
             << conversation->has_content
             << "\n last updated: " << conversation->updated_time
             << "\n title: " << conversation->title
             << "\n total tokens: " << conversation->total_tokens
             << "\n trimmed tokens: " << conversation->trimmed_tokens;
    // It's ok to overwrite existing metadata - some operations may modify
    // the database data and we want to keep the in-memory data synchronised.
    auto existing_conversation_it = conversations_.find(uuid);
    if (existing_conversation_it != conversations_.end()) {
      auto& existing_conversation = existing_conversation_it->second;
      existing_conversation->title = conversation->title;
      existing_conversation->total_tokens = conversation->total_tokens;
      existing_conversation->trimmed_tokens = conversation->trimmed_tokens;
      existing_conversation->updated_time = conversation->updated_time;
      existing_conversation->has_content = conversation->has_content;
      existing_conversation->model_key = conversation->model_key;
      existing_conversation->associated_content =
          std::move(conversation->associated_content);
    } else {
      conversations_.emplace(uuid, std::move(conversation));
    }
    auto handler_it = conversation_handlers_.find(uuid);
    // Storage can have been turned off while the conversations loaded.
    if (handler_it != conversation_handlers_.end() && ai_chat_db_) {
      // Notify the handler that metadata is possibly changed
      ConversationHandler* handler = handler_it->second.get();
      // Remote sync changed this conversation. Its own reload kept only the
      // content its metadata listed, which this load has just updated, so
      // reload it again. That reload reads again if a turn is saved while it
      // reads.
      if (sync_changed_conversation_uuids_.contains(uuid)) {
        ReloadRemotelyChangedConversation(*handler);
        continue;
      }
      // A load only remote sync asked for leaves alone the content of an open
      // conversation the batch didn't change, which can hold attachments not
      // saved yet.
      if (load_is_for_sync_only) {
        continue;
      }
      // If a reload was asked for, then we should also update the deeper
      // conversation data from the database, since the reload was likely due
      // to underlying data changing.
      ai_chat_db_.AsyncCall(&AIChatDatabase::GetConversationData)
          .WithArgs(uuid)
          .Then(base::BindOnce(
              [](base::WeakPtr<ConversationHandler> handler,
                 mojom::ConversationArchivePtr updated_data) {
                if (!handler) {
                  return;
                }
                DVLOG(1) << handler->get_conversation_uuid() << " read "
                         << updated_data->associated_content.size()
                         << " pieces of associated content from DB";
                handler->OnArchiveContentUpdated(std::move(updated_data));
              },
              handler->GetWeakPtr()));
    }
  }
  // A conversation remote sync named that the database no longer lists was
  // deleted on another device. An open one stays, because its handler points
  // at its metadata, and is marked as not saved, so that its next turn saves
  // it again. OnRemoteSyncDataApplied() did that for the ones open then, but
  // one can have been opened since, while the deletion was being applied. With
  // no history, it's erased when the handler unloads.
  for (const std::string& uuid :
       std::exchange(sync_changed_conversation_uuids_, {})) {
    if (loaded_uuids.contains(uuid)) {
      continue;
    }
    if (!conversation_handlers_.contains(uuid)) {
      conversations_.erase(uuid);
    } else if (mojom::ConversationPtr* conversation =
                   base::FindOrNull(conversations_, uuid)) {
      (*conversation)->has_content = false;
    }
  }
  if (on_conversations_loaded_callbacks_.has_value()) {
    // Taken first, since a callback can ask for the conversations again, and
    // must then get them straight away.
    std::vector<ConversationMapCallback> callbacks;
    callbacks.swap(*on_conversations_loaded_callbacks_);
    for (auto& callback : callbacks) {
      std::move(callback).Run(conversations_);
    }
  }
  OnConversationListChanged();
}

void AIChatService::ReloadConversations(bool from_cancel) {
  if (!from_cancel) {
    conversation_load_is_for_sync_only_ = false;
  }
  // If in the middle of a conversation load, then make sure data is ignored,
  // and ask again when current load is complete.
  if (!from_cancel && on_conversations_loaded_callbacks_.has_value() &&
      !on_conversations_loaded_callbacks_->empty()) {
    cancel_conversation_load_callback_ =
        base::BindOnce(&AIChatService::ReloadConversations,
                       weak_ptr_factory_.GetWeakPtr(), true);
    return;
  }

  // Collect any previous callbacks and force conversations to load again
  std::vector<ConversationMapCallback> previous_callbacks;
  if (on_conversations_loaded_callbacks_.has_value()) {
    on_conversations_loaded_callbacks_->swap(previous_callbacks);
  }
  on_conversations_loaded_callbacks_ = std::nullopt;
  LoadConversationsLazy(base::DoNothing());

  // Re-queue any previous callbacks
  for (auto& callback : previous_callbacks) {
    LoadConversationsLazy(std::move(callback));
  }
}

void AIChatService::MaybeAssociateContent(
    ConversationHandler* conversation,
    int associated_content_id,
    base::WeakPtr<AssociatedContentDelegate> associated_content) {
  if (CanAssociateContent(associated_content.get())) {
    conversation->associated_content_manager()->AddContent(
        associated_content.get(),
        /*notify_updated=*/true);
  }
  // Record that this is the latest conversation for this content. Even
  // if we don't call SetAssociatedContentDelegate, the conversation still
  // has a default Tab's navigation for which is is associated. The Conversation
  // won't use that Tab's Page for context.
  content_conversations_.insert_or_assign(
      associated_content_id, conversation->get_conversation_uuid());
}

void AIChatService::MarkAgreementAccepted() {
  SetUserOptedIn(profile_prefs_, true);
}

void AIChatService::EnableStoragePref() {
  profile_prefs_->SetBoolean(prefs::kBraveChatStorageEnabled, true);
}

void AIChatService::DismissStorageNotice() {
  profile_prefs_->SetBoolean(prefs::kUserDismissedStorageNotice, true);
}

void AIChatService::DismissPremiumPrompt() {
  profile_prefs_->SetBoolean(prefs::kUserDismissedPremiumPrompt, true);
}

void AIChatService::GetSkills(GetSkillsCallback callback) {
  auto skills = prefs::GetSkillsFromPrefs(*profile_prefs_);
  std::move(callback).Run(std::move(skills));
}

void AIChatService::CreateSkill(const std::string& shortcut,
                                const std::string& prompt,
                                const std::optional<std::string>& model) {
  prefs::AddSkillToPrefs(shortcut, prompt, model, *profile_prefs_);
  if (ai_chat_metrics_) {
    ai_chat_metrics_->EnsureSkillsMetrics()->NotifySkillChange();
  }
}

void AIChatService::UpdateSkill(const std::string& id,
                                const std::string& shortcut,
                                const std::string& prompt,
                                const std::optional<std::string>& model) {
  prefs::UpdateSkillInPrefs(id, shortcut, prompt, model, *profile_prefs_);
}

void AIChatService::DeleteSkill(const std::string& id) {
  prefs::DeleteSkillFromPrefs(id, *profile_prefs_);
  if (ai_chat_metrics_) {
    ai_chat_metrics_->EnsureSkillsMetrics()->NotifySkillChange();
  }
}

void AIChatService::GetActionMenuList(GetActionMenuListCallback callback) {
  std::move(callback).Run(ai_chat::GetActionMenuList());
}

void AIChatService::GetPremiumStatus(
    mojom::Service::GetPremiumStatusCallback callback) {
  credential_manager_->GetPremiumStatus(
      base::BindOnce(&AIChatService::OnPremiumStatusReceived,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void AIChatService::DeleteConversation(const std::string& id) {
  base::flat_set<GURL> workspace_urls =
      DeleteConversationWithoutNotifyingList(id);
  OnConversationListChanged();
  DeleteWorkspacesIfUnreferenced(std::move(workspace_urls));
}

base::flat_set<GURL> AIChatService::GetWorkspaceUrlsForConversation(
    const std::string& id) const {
  base::flat_set<GURL> urls;
  auto add = [&urls](const std::vector<mojom::AssociatedContentPtr>& contents) {
    for (const auto& content : contents) {
      if (content->content_type == mojom::ContentType::Workspace &&
          content->url.is_valid()) {
        urls.insert(content->url);
      }
    }
  };
  if (const auto* conversation = base::FindPtrOrNull(conversations_, id)) {
    add(conversation->associated_content);
  }
  // A live conversation may have a workspace attached which isn't in its
  // metadata yet, e.g. before its first entry is sent.
  if (const auto* handler = base::FindOrNull(conversation_handlers_, id)) {
    add((*handler)->associated_content_manager()->GetAssociatedContent());
  }
  return urls;
}

void AIChatService::SetWorkspaceDataDeleter(
    std::unique_ptr<WorkspaceDataDeleter> deleter) {
  workspace_data_deleter_ = std::move(deleter);
  MaybeDeleteUnreferencedStoredWorkspaces();
}

void AIChatService::MaybeDeleteUnreferencedStoredWorkspaces() {
  if (unreferenced_stored_workspaces_deletion_requested_ ||
      !workspace_data_deleter_) {
    return;
  }
  if (profile_prefs_->GetBoolean(prefs::kBraveChatStorageEnabled)) {
    // With the history feature off, the database is kept but never opened, so
    // what its conversations reference isn't known.
    if (!features::IsAIChatHistoryEnabled()) {
      return;
    }
    // Waits for OnOsCryptAsyncReady(), as without the database only the
    // in-memory conversations would be checked.
    if (!ai_chat_db_) {
      return;
    }
  }
  unreferenced_stored_workspaces_deletion_requested_ = true;
  workspace_data_deleter_->DeleteAllUnreferenced(base::BindOnce(
      [](base::WeakPtr<AIChatService> service) {
        if (service) {
          service->unreferenced_stored_workspaces_deletion_started_.Signal();
        }
      },
      weak_ptr_factory_.GetWeakPtr()));
}

void AIChatService::GetReferencedWorkspaceUrls(
    base::OnceCallback<void(std::optional<base::flat_set<GURL>>)> callback) {
  if (!ai_chat_db_) {
    std::move(callback).Run(GetInMemoryWorkspaceUrls());
    return;
  }
  // Database tasks run in order, so this is read after any write already
  // requested, e.g. the deletion of a conversation. The in-memory ones are
  // added once it completes, in case a workspace has been attached to another
  // conversation since.
  ai_chat_db_.AsyncCall(&AIChatDatabase::GetWorkspaceUrls)
      .Then(base::BindOnce(
          [](base::WeakPtr<AIChatService> service,
             base::OnceCallback<void(std::optional<base::flat_set<GURL>>)>
                 callback,
             std::optional<base::flat_set<GURL>> urls) {
            if (!service) {
              return;
            }
            // Without the persisted ones, what's referenced isn't known, so
            // the in-memory ones alone aren't reported, as anything else would
            // be taken to be unreferenced.
            if (urls) {
              base::flat_set<GURL> in_memory =
                  service->GetInMemoryWorkspaceUrls();
              urls->insert(in_memory.begin(), in_memory.end());
            }
            std::move(callback).Run(std::move(urls));
          },
          weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

base::flat_set<GURL> AIChatService::GetInMemoryWorkspaceUrls() const {
  std::vector<GURL> urls;
  for (const auto& [id, conversation] : conversations_) {
    std::ranges::move(GetWorkspaceUrlsForConversation(id),
                      std::back_inserter(urls));
  }
  // Handlers without metadata, e.g. conversations that have no entries yet.
  for (const auto& [id, handler] : conversation_handlers_) {
    if (!conversations_.contains(id)) {
      std::ranges::move(GetWorkspaceUrlsForConversation(id),
                        std::back_inserter(urls));
    }
  }
  return base::flat_set<GURL>(std::move(urls));
}

void AIChatService::DeleteWorkspacesIfUnreferenced(
    base::flat_set<GURL> disassociated_workspace_urls) {
  if (!workspace_data_deleter_ || disassociated_workspace_urls.empty()) {
    return;
  }
  workspace_data_deleter_->DeleteIfUnreferenced(
      std::move(disassociated_workspace_urls));
}

void AIChatService::OnAllConversationsDeleted(
    base::flat_set<GURL> disassociated_workspace_urls,
    std::optional<base::flat_set<GURL>> deleted_workspace_urls) {
  // If the deletion failed, the data may still reference the workspaces of
  // conversations that weren't loaded, so only those that were are candidates.
  // Either way, the deleter checks what the database still references.
  if (deleted_workspace_urls) {
    disassociated_workspace_urls.insert(deleted_workspace_urls->begin(),
                                        deleted_workspace_urls->end());
  } else {
    // Nothing that asks to delete every conversation waits for the result, so
    // a failure is only logged. The list reload that follows shows what's left.
    DVLOG(0) << "Failed to delete all AI Chat conversations";
  }
  DeleteWorkspacesIfUnreferenced(std::move(disassociated_workspace_urls));
}

base::flat_set<GURL> AIChatService::DeleteConversationWithoutNotifyingList(
    const std::string& id) {
  base::flat_set<GURL> workspace_urls = GetWorkspaceUrlsForConversation(id);
  if (auto node = conversation_handlers_.extract(id)) {
    conversation_observations_.RemoveObservation(node.mapped().get());
    if (ai_chat_metrics_) {
      ai_chat_metrics_->RecordConversationUnload(id);
    }
  }
  bool temporary = false;
  if (auto node = conversations_.extract(id)) {
    temporary = node.mapped()->temporary;
  }
  DVLOG(1) << "Erased conversation due to deletion request (" << id
           << "). Now have " << conversations_.size()
           << " Conversation metadata items and "
           << conversation_handlers_.size()
           << " ConversationHandler instances.";
  if (conversation_generation_state_.erase(id) > 0) {
    NotifyConversationGenerationStateChanged();
  }

  // Update database
  if (ai_chat_db_ && !temporary) {
    // Notify the sync bridge BEFORE the DB delete so it can enumerate the
    // conversation's entries (still present in the DB) and emit deletes for
    // each entry sync record. Both tasks run on db_task_runner_ in order.
    if (sync_backend_) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(FROM_HERE,
                    base::BindOnce(&AIChatSyncBackend::OnConversationDeleted,
                                   sync_backend_, id));
    }
    ai_chat_db_
        .AsyncCall(base::IgnoreResult(&AIChatDatabase::DeleteConversation))
        .WithArgs(id);
  }
  return workspace_urls;
}

void AIChatService::RenameConversation(const std::string& id,
                                       const std::string& new_name) {
  OnConversationTitleChanged(id, new_name);
}

void AIChatService::ConversationExists(const std::string& conversation_uuid,
                                       ConversationExistsCallback callback) {
  std::move(callback).Run(conversations_.contains(conversation_uuid));
}

void AIChatService::ShareConversation(const std::string& encrypted_contents,
                                      const std::string& key_fragment,
                                      const std::string& conversation_uuid,
                                      const std::string& conversation_title,
                                      bool copy_to_clipboard,
                                      ShareConversationCallback callback) {
  // Only the ciphertext is handed to the share manager (which talks to the
  // server). The decryption key fragment stays here and is combined with the
  // returned viewer URL in OnShareConversationComplete, so it never reaches the
  // network layer or the server.
  conversation_share_manager_->ShareConversation(
      encrypted_contents,
      base::BindOnce(&AIChatService::OnShareConversationComplete,
                     weak_ptr_factory_.GetWeakPtr(), key_fragment,
                     conversation_uuid, conversation_title, copy_to_clipboard,
                     std::move(callback)));
}

void AIChatService::OnShareConversationComplete(
    const std::string& key_fragment,
    const std::string& conversation_uuid,
    const std::string& conversation_title,
    bool copy_to_clipboard,
    ShareConversationCallback callback,
    const std::optional<ConversationShareResult>& share_result) {
  if (!share_result) {
    std::move(callback).Run(std::nullopt);
    return;
  }

  // Set the decryption key as the URL fragment to build the full shareable
  // link. |key_fragment| is URL-safe base64, so it needs no further encoding.
  GURL::Replacements replacements;
  replacements.SetRefStr(key_fragment);
  GURL shared_conversation_url =
      share_result->viewer_url.ReplaceComponents(replacements);
  if (!shared_conversation_url.is_valid()) {
    std::move(callback).Run(std::nullopt);
    return;
  }

  // Remember the share so the user can find and delete it later. The link
  // contains the decryption key, which is why the store encrypts what it
  // writes.
  conversation_share_store_->AddShare(
      share_result->share_id, share_result->deletion_id, conversation_uuid,
      conversation_title, shared_conversation_url);

  if (copy_to_clipboard) {
    CopyTextToClipboardAsConfidential(shared_conversation_url.spec());
  }
  std::move(callback).Run(std::move(shared_conversation_url));
}

void AIChatService::GetConversationShares(
    GetConversationSharesCallback callback) {
  conversation_share_store_->GetShares(std::move(callback));
}

void AIChatService::DeleteConversationShare(
    const std::string& share_id,
    DeleteConversationShareCallback callback) {
  conversation_share_store_->GetDeletionId(
      share_id, base::BindOnce(&AIChatService::OnShareDeletionIdRetrieved,
                               weak_ptr_factory_.GetWeakPtr(), share_id,
                               std::move(callback)));
}

void AIChatService::OnShareDeletionIdRetrieved(
    const std::string& share_id,
    DeleteConversationShareCallback callback,
    std::optional<std::string> deletion_id) {
  if (!deletion_id) {
    // Nothing is known about this share, so there is nothing to delete and no
    // way to authorize deleting it. Report success so the UI doesn't offer a
    // retry that could never work.
    std::move(callback).Run(true);
    return;
  }
  conversation_share_manager_->DeleteShare(
      *deletion_id, base::BindOnce(&AIChatService::OnConversationShareDeleted,
                                   weak_ptr_factory_.GetWeakPtr(), share_id,
                                   std::move(callback)));
}

void AIChatService::CopyConversationShareLink(const std::string& share_id) {
  conversation_share_store_->GetShareUrl(
      share_id, base::BindOnce([](std::optional<GURL> url) {
        if (url && url->is_valid()) {
          CopyTextToClipboardAsConfidential(url->spec());
        }
      }));
}

void AIChatService::OnConversationShareDeleted(
    const std::string& share_id,
    DeleteConversationShareCallback callback,
    bool success) {
  // Keep the record when the server didn't confirm the deletion, so the user
  // can retry rather than losing track of a share that still exists.
  if (success) {
    conversation_share_store_->RemoveShare(share_id);
  }
  std::move(callback).Run(success);
}

void AIChatService::OnPremiumStatusReceived(GetPremiumStatusCallback callback,
                                            mojom::PremiumStatus status,
                                            mojom::PremiumInfoPtr info) {
#if BUILDFLAG(IS_ANDROID)
  // There is no UI for android to "refresh" with an iAP - we are likely still
  // authenticating after first iAP, so we should show as active.
  if (status == mojom::PremiumStatus::ActiveDisconnected &&
      profile_prefs_->GetBoolean(prefs::kBraveChatSubscriptionActiveAndroid)) {
    status = mojom::PremiumStatus::Active;
  }
#endif

  last_premium_status_ = status;
  if (ai_chat_metrics_ != nullptr) {
    ai_chat_metrics_->OnPremiumStatusUpdated(
        ai_chat::HasUserOptedIn(profile_prefs_), false, status, info.Clone());
  }
  model_service_->OnPremiumStatus(status);
  std::move(callback).Run(status, std::move(info));
}

bool AIChatService::CanUnloadConversation(ConversationHandler* conversation) {
  // Don't unload if there is active UI for the conversation
  if (conversation->IsAnyClientConnected()) {
    return false;
  }

  // We can keep a conversation with history in memory until there is no active
  // content unless it is a temporary chat which we remove it if no active UI.
  // TODO(petemill): With the history feature enabled, we should unload (if
  // there is no request in progress). However, we can only do this when
  // GetOrCreateConversationHandlerForContent allows a callback so that it
  // can provide an answer after loading the conversation content from storage.
  if (!conversation->GetIsTemporary() &&
      conversation->associated_content_manager()->HasLiveContent() &&
      conversation->HasAnyHistory()) {
    return false;
  }

  // Don't unload conversations that are in the middle of a request (they will
  // be unloaded when the request completes).
  //
  // Note: We wait for the request to complete even when history is disabled, as
  // it gives the UI a chance to connect before the conversation is unloaded.
  // This prevents a conversation from being unloaded synchronously when
  // submitting a conversation entry (as we won't delete it until the request
  // resolves), making the below possible:
  //
  // auto conversation = CreateConversation();
  // conversation->SubmitHumanConversationEntry(...);
  // auto id = conversation->get_conversation_uuid();
  //
  // There is still a risk the the will be unloaded before the UI connects, if
  // the request to the backend completes before the UI connects and in that
  // case if:
  // 1. History is enabled: We'll reload the conversation from storage.
  // 2. History is disabled: We'll show a blank conversation.

  if (conversation->IsRequestInProgress()) {
    return false;
  }

  // Tool use runs between requests, so the request flag alone doesn't mean the
  // response is finished.
  if (conversation->IsToolUseInProgress()) {
    return false;
  }

  // Permission challenges aren't persisted, so a reloaded conversation would
  // lose the request the user still has to answer.
  if (conversation->IsAwaitingUserInput()) {
    return false;
  }

  return true;
}

void AIChatService::QueueMaybeUnloadConversation(
    ConversationHandler* conversation_handler) {
  // Only queue the MaybeUnload if we can unload the conversation now.
  if (!CanUnloadConversation(conversation_handler)) {
    return;
  }

  constexpr base::TimeDelta kUnloadDelay = base::Seconds(5);
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&AIChatService::MaybeUnloadConversation,
                     weak_ptr_factory_.GetWeakPtr(),
                     conversation_handler->GetWeakPtr()),
      kUnloadDelay);
}

void AIChatService::MaybeUnloadConversation(
    base::WeakPtr<ConversationHandler> conversation_handler) {
  // If the conversation has already been destroyed there's nothing to do.
  if (!conversation_handler) {
    return;
  }

  if (!CanUnloadConversation(conversation_handler.get())) {
    return;
  }

  bool has_history = conversation_handler->HasAnyHistory();
  bool is_temporary = conversation_handler->GetIsTemporary();
  // A conversation that isn't persisted is gone for good once unloaded, so it
  // stops referencing its workspaces just as if it had been deleted.
  const bool erase = !IsAIChatHistoryEnabled() || !has_history || is_temporary;

  auto uuid = conversation_handler->get_conversation_uuid();
  // Collected before the handler goes, as it holds any live workspace content.
  base::flat_set<GURL> workspace_urls;
  if (erase) {
    workspace_urls = GetWorkspaceUrlsForConversation(uuid);
  }
  conversation_observations_.RemoveObservation(conversation_handler.get());
  conversation_handlers_.erase(uuid);

  DVLOG(1) << "Unloaded conversation (" << uuid << ") from memory. Now have "
           << conversations_.size() << " Conversation metadata items and "
           << conversation_handlers_.size()
           << " ConversationHandler instances.";
  if (erase) {
    // Can erase because no active UI and no history, so it's
    // not a real / persistable conversation
    conversations_.erase(uuid);
    std::erase_if(content_conversations_,
                  [&uuid](const auto& kv) { return kv.second == uuid; });
    if (conversation_generation_state_.erase(uuid) > 0) {
      NotifyConversationGenerationStateChanged();
    }
    DVLOG(1) << "Erased conversation (" << uuid << "). Now have "
             << conversations_.size() << " Conversation metadata items and "
             << conversation_handlers_.size()
             << " ConversationHandler instances.";
    OnConversationListChanged();
    DeleteWorkspacesIfUnreferenced(std::move(workspace_urls));
  }
}

mojom::ServiceStatePtr AIChatService::BuildState() {
  bool has_user_dismissed_storage_notice =
      profile_prefs_->GetBoolean(prefs::kUserDismissedStorageNotice);
  base::Time last_accepted_disclaimer =
      profile_prefs_->GetTime(ai_chat::prefs::kLastAcceptedDisclaimer);

  bool is_user_opted_in = !last_accepted_disclaimer.is_null();

  // Premium prompt is only shown conditionally (e.g. the user hasn't dismissed
  // it and it's been some time since the user started using the feature).
  bool can_show_premium_prompt =
      !profile_prefs_->GetBoolean(prefs::kUserDismissedPremiumPrompt) &&
      !last_accepted_disclaimer.is_null() &&
      last_accepted_disclaimer < base::Time::Now() - base::Days(1);

  bool is_storage_enabled =
      profile_prefs_->GetBoolean(prefs::kBraveChatStorageEnabled);

  mojom::ServiceStatePtr state = mojom::ServiceState::New();
  state->has_accepted_agreement = is_user_opted_in;
  state->is_storage_pref_enabled = is_storage_enabled;
  state->is_storage_notice_dismissed = has_user_dismissed_storage_notice;
  state->can_show_premium_prompt = can_show_premium_prompt;
  state->is_content_agent_user_selectable = content_agent_user_selectable_;
  return state;
}

void AIChatService::OnStateChanged() {
  mojom::ServiceStatePtr state = BuildState();
  for (auto& remote : observer_remotes_) {
    remote->OnStateChanged(state.Clone());
  }
  for (auto& remote : untrusted_service_observer_remotes_) {
    remote->OnStateChanged(state.Clone());
  }
}

void AIChatService::OnSkillsChanged() {
  for (auto& remote : observer_remotes_) {
    remote->OnSkillsChanged(prefs::GetSkillsFromPrefs(*profile_prefs_));
  }
}

bool AIChatService::IsAIChatHistoryEnabled() {
  return (features::IsAIChatHistoryEnabled() &&
          profile_prefs_->GetBoolean(prefs::kBraveChatStorageEnabled));
}

std::unique_ptr<AssociatedContentDelegate>
AIChatService::RestoreWorkspaceAssociatedContentFromUrl(
    const GURL& url,
    const std::string& content_uuid) {
  // Note: This can happen if there's a workspace in the DB but the flag has
  // been disabled.
  if (!workspace_content_restorer_) {
    return nullptr;
  }

  return workspace_content_restorer_.Run(url, content_uuid);
}

void AIChatService::OnRequestInProgressChanged(ConversationHandler* handler,
                                               bool in_progress) {
  if (ai_chat_metrics_) {
    ai_chat_metrics_->MaybeRecordLastError(handler);
  }

  const std::string uuid = handler->get_conversation_uuid();
  // A tool approved by the user runs without a request, so count it too.
  if (in_progress || handler->IsToolUseInProgress()) {
    // Follow-up requests (e.g. tool use) report true again while generating.
    auto [it, inserted] = conversation_generation_state_.try_emplace(
        uuid, mojom::ConversationGenerationState::kGenerating);
    if (inserted ||
        it->second != mojom::ConversationGenerationState::kGenerating) {
      it->second = mojom::ConversationGenerationState::kGenerating;
      NotifyConversationGenerationStateChanged();
    }
  } else {
    MaybeMarkGenerationComplete(handler);
  }

  // We don't unload a conversation if it has a request in progress, so check
  // again when that changes.
  if (!in_progress) {
    QueueMaybeUnloadConversation(handler);
  }
}

void AIChatService::OnNewConversationThread(ConversationHandler* handler,
                                            const mojom::Thread& thread) {
  auto* conversation =
      base::FindPtrOrNull(conversations_, handler->get_conversation_uuid());
  CHECK(conversation);

  if (ai_chat_db_ && !conversation->temporary) {
    ai_chat_db_
        .AsyncCall(base::IgnoreResult(&AIChatDatabase::AddConversationThread))
        .WithArgs(thread.Clone());
  }
}

void AIChatService::OnConversationEntryAdded(
    ConversationHandler* handler,
    mojom::ConversationTurnPtr& entry,
    std::optional<PageContents> maybe_associated_content) {
  auto conversation_it = conversations_.find(handler->get_conversation_uuid());
  CHECK(conversation_it != conversations_.end());
  mojom::ConversationPtr& conversation = conversation_it->second;
  // Ensure the conversation has the latest associated content metadata.
  conversation->associated_content =
      handler->associated_content_manager()->GetAssociatedContent();
  std::optional<std::vector<std::string>> associated_content;
  if (maybe_associated_content.has_value()) {
    associated_content = std::vector<std::string>();
    std::ranges::transform(
        maybe_associated_content.value(),
        std::back_inserter(associated_content.value()),
        [](const auto& page_content) { return page_content.get().content; });
  }

  if (!conversation->has_content) {
    HandleFirstEntry(handler, entry, std::move(associated_content),
                     conversation);
  } else {
    HandleNewEntry(handler, entry, std::move(associated_content), conversation);
  }

  conversation->has_content = true;
  conversation->updated_time = entry->created_time;
  OnConversationListChanged();
}

void AIChatService::HandleFirstEntry(
    ConversationHandler* handler,
    mojom::ConversationTurnPtr& entry,
    std::optional<std::vector<std::string>> maybe_associated_content,
    mojom::ConversationPtr& conversation) {
  DVLOG(1) << __func__ << " Conversation " << conversation->uuid
           << " being persisted for first time.";
  CHECK(entry->uuid.has_value());

  // We can persist the conversation metadata for the first time as well as the
  // entry.
  if (ai_chat_db_ && !conversation->temporary) {
    ai_chat_db_.AsyncCall(base::IgnoreResult(&AIChatDatabase::AddConversation))
        .WithArgs(conversation->Clone(),
                  std::move(maybe_associated_content).value_or({}),
                  entry->Clone());
    // Notify the sync bridge of the new conversation and its first entry as
    // separate sync records.
    if (sync_backend_) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(FROM_HERE,
                    base::BindOnce(&AIChatSyncBackend::OnConversationAdded,
                                   sync_backend_, conversation->uuid));
      CHECK_DEREF(db_task_runner_)
          .PostTask(
              FROM_HERE,
              base::BindOnce(&AIChatSyncBackend::OnConversationEntryAdded,
                             sync_backend_, conversation->uuid, *entry->uuid));
    }
  }
  // Record metrics
  if (ai_chat_metrics_ != nullptr) {
    if (handler->GetConversationHistory().size() == 1) {
      ai_chat_metrics_->RecordNewPrompt(handler, conversation, entry);
    }
  }
}

void AIChatService::HandleNewEntry(
    ConversationHandler* handler,
    mojom::ConversationTurnPtr& entry,
    std::optional<std::vector<std::string>> maybe_associated_content,
    mojom::ConversationPtr& conversation) {
  CHECK(entry->uuid.has_value());
  DVLOG(1) << __func__ << " Conversation " << conversation->uuid
           << " persisting new entry. Count of entries: "
           << handler->GetConversationHistory().size();

  // Persist the new entry and update the associated content data, if present
  if (ai_chat_db_ && !conversation->temporary) {
    ai_chat_db_
        .AsyncCall(base::IgnoreResult(&AIChatDatabase::AddConversationEntry))
        .WithArgs(handler->get_conversation_uuid(), entry.Clone(),
                  std::nullopt);

    // update the model name if it changed for this entry
    ai_chat_db_
        .AsyncCall(
            base::IgnoreResult(&AIChatDatabase::UpdateConversationModelKey))
        .WithArgs(handler->get_conversation_uuid(), conversation->model_key);

    if (maybe_associated_content.has_value() &&
        !conversation->associated_content.empty()) {
      ai_chat_db_
          .AsyncCall(
              base::IgnoreResult(&AIChatDatabase::AddOrUpdateAssociatedContent))
          .WithArgs(conversation->uuid,
                    CloneAssociatedContent(conversation->associated_content),
                    std::move(maybe_associated_content.value()));
    }
    // Notify the sync bridge that a new entry exists and that conversation
    // metadata (model_key, last_modified time) may have changed.
    if (sync_backend_) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(
              FROM_HERE,
              base::BindOnce(&AIChatSyncBackend::OnConversationEntryAdded,
                             sync_backend_, handler->get_conversation_uuid(),
                             *entry->uuid));
      CHECK_DEREF(db_task_runner_)
          .PostTask(
              FROM_HERE,
              base::BindOnce(&AIChatSyncBackend::OnConversationModified,
                             sync_backend_, handler->get_conversation_uuid()));
    }
  }

  // Record metrics
  if (ai_chat_metrics_ != nullptr &&
      entry->character_type == mojom::CharacterType::HUMAN) {
    ai_chat_metrics_->RecordNewPrompt(handler, conversation, entry);
  }
}

void AIChatService::OnConversationEntryRemoved(ConversationHandler* handler,
                                               const std::string& entry_uuid) {
  // Persist the removal
  if (ai_chat_db_ && !handler->GetIsTemporary()) {
    ai_chat_db_
        .AsyncCall(base::IgnoreResult(&AIChatDatabase::DeleteConversationEntry))
        .WithArgs(entry_uuid);
    if (sync_backend_) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(
              FROM_HERE,
              base::BindOnce(&AIChatSyncBackend::OnConversationEntryDeleted,
                             sync_backend_, entry_uuid));
    }
  }
}

void AIChatService::OnToolUseEventOutput(ConversationHandler* handler,
                                         const std::string& entry_uuid,
                                         size_t event_order,
                                         mojom::ToolUseEventPtr tool_use) {
  // Persist the tool use event
  if (ai_chat_db_ && !handler->GetIsTemporary()) {
    ai_chat_db_
        .AsyncCall(base::IgnoreResult(&AIChatDatabase::UpdateToolUseEvent))
        .WithArgs(entry_uuid, event_order, std::move(tool_use));
    if (sync_backend_) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(
              FROM_HERE,
              base::BindOnce(&AIChatSyncBackend::OnConversationEntryModified,
                             sync_backend_, handler->get_conversation_uuid(),
                             entry_uuid));
    }
  }
}

void AIChatService::OnConversationEntryUploadedFilesChanged(
    ConversationHandler* handler,
    const mojom::ConversationTurn& entry) {
  CHECK(entry.uuid.has_value());
  if (!ai_chat_db_ || handler->GetIsTemporary()) {
    return;
  }
  ai_chat_db_
      .AsyncCall(base::IgnoreResult(&AIChatDatabase::UpdateUploadedFiles))
      .WithArgs(*entry.uuid, entry.uploaded_files
                                 ? mojo::Clone(*entry.uploaded_files)
                                 : std::vector<mojom::UploadedFilePtr>());
  if (sync_backend_) {
    CHECK_DEREF(db_task_runner_)
        .PostTask(
            FROM_HERE,
            base::BindOnce(&AIChatSyncBackend::OnConversationEntryModified,
                           sync_backend_, handler->get_conversation_uuid(),
                           *entry.uuid));
  }
}

void AIChatService::OnClientConnectionChanged(ConversationHandler* handler) {
  DVLOG(4) << "Client connection changed for conversation "
           << handler->get_conversation_uuid();
  if (ai_chat_metrics_ != nullptr && !handler->IsAnyClientConnected()) {
    ai_chat_metrics_->RecordConversationUnload(
        handler->get_conversation_uuid());
  }
  QueueMaybeUnloadConversation(handler);
}

void AIChatService::OnClientVisibilityChanged(ConversationHandler* handler) {
  // A hidden client, such as the side panel of an inactive tab, keeps the
  // conversation loaded but doesn't view it.
  const std::string& uuid = handler->get_conversation_uuid();
  if (handler->IsAnyClientVisible()) {
    auto it = conversation_generation_state_.find(uuid);
    if (it != conversation_generation_state_.end() &&
        it->second != mojom::ConversationGenerationState::kGenerating) {
      conversation_generation_state_.erase(it);
      NotifyConversationGenerationStateChanged();
    }
  } else if (handler->IsAwaitingUserInput() &&
             !conversation_generation_state_.contains(uuid)) {
    conversation_generation_state_[uuid] =
        mojom::ConversationGenerationState::kAwaitingUserInput;
    NotifyConversationGenerationStateChanged();
  }
}

void AIChatService::OnConversationTitleChanged(
    const std::string& conversation_uuid,
    const std::string& new_title) {
  auto conversation_it = conversations_.find(conversation_uuid);
  if (conversation_it == conversations_.end()) {
    DLOG(ERROR) << "Conversation not found for title change";
    return;
  }

  auto& conversation_metadata = conversation_it->second;
  conversation_metadata->title = new_title;

  OnConversationListChanged();

  // Persist the change
  if (ai_chat_db_ && !conversation_metadata->temporary) {
    ai_chat_db_
        .AsyncCall(base::IgnoreResult(&AIChatDatabase::UpdateConversationTitle))
        .WithArgs(conversation_uuid, new_title);
    if (sync_backend_) {
      CHECK_DEREF(db_task_runner_)
          .PostTask(FROM_HERE,
                    base::BindOnce(&AIChatSyncBackend::OnConversationModified,
                                   sync_backend_, conversation_uuid));
    }
  }
}

void AIChatService::OnConversationTokenInfoChanged(
    const std::string& conversation_uuid,
    std::optional<std::string_view> thread_uuid,
    uint64_t total_tokens,
    uint64_t trimmed_tokens) {
  auto conversation_it = conversations_.find(conversation_uuid);
  if (conversation_it == conversations_.end()) {
    DLOG(ERROR) << "Conversation not found for token info change";
    return;
  }

  auto& conversation_metadata = conversation_it->second;

  if (thread_uuid.has_value()) {
    // Persist the thread token info
    if (ai_chat_db_ && !conversation_metadata->temporary) {
      ai_chat_db_
          .AsyncCall(base::IgnoreResult(&AIChatDatabase::UpdateThreadTokenInfo))
          .WithArgs(std::string(*thread_uuid), total_tokens, trimmed_tokens);
    }
    return;
  }

  conversation_metadata->total_tokens = total_tokens;
  conversation_metadata->trimmed_tokens = trimmed_tokens;

  OnConversationListChanged();

  // Persist the change
  if (ai_chat_db_ && !conversation_metadata->temporary) {
    ai_chat_db_
        .AsyncCall(
            base::IgnoreResult(&AIChatDatabase::UpdateConversationTokenInfo))
        .WithArgs(conversation_uuid, total_tokens, trimmed_tokens);
  }
}

void AIChatService::OnAssociatedContentUpdated(ConversationHandler* handler) {
  if (handler->associated_content_manager()->HasAssociatedContent()) {
    return;
  }
  QueueMaybeUnloadConversation(handler);
}

void AIChatService::OnWorkspacesRemoved(
    ConversationHandler* handler,
    const base::flat_set<GURL>& workspace_urls) {
  // Posted, as removing the entries a workspace was attached to is persisted
  // after the workspace is removed, and the database would otherwise still
  // reference it.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&AIChatService::DeleteWorkspacesIfUnreferenced,
                     weak_ptr_factory_.GetWeakPtr(), workspace_urls));
}

void AIChatService::GetConversations(GetConversationsCallback callback) {
  LoadConversationsLazy(base::BindOnce(
      [](GetConversationsCallback callback,
         ConversationMap& conversations_map) {
        std::vector<mojom::ConversationPtr> conversations;
        for (const auto& conversation :
             GetConversationsSortedByUpdatedTime(conversations_map)) {
          conversations.push_back(conversation->Clone());
        }
        std::move(callback).Run(std::move(conversations));
      },
      std::move(callback)));
}

void AIChatService::BindConversation(
    const std::string& uuid,
    mojo::PendingReceiver<mojom::ConversationHandler> receiver,
    mojo::PendingRemote<mojom::ConversationUI> conversation_ui_handler) {
  GetConversation(
      std::move(uuid),
      base::BindOnce(
          [](mojo::PendingReceiver<mojom::ConversationHandler> receiver,
             mojo::PendingRemote<mojom::ConversationUI> conversation_ui_handler,
             ConversationHandler* handler) {
            if (!handler) {
              DVLOG(0) << "Failed to get conversation for binding";
              return;
            }
            handler->Bind(std::move(receiver),
                          std::move(conversation_ui_handler));
          },
          std::move(receiver), std::move(conversation_ui_handler)));
}

void AIChatService::BindMetrics(mojo::PendingReceiver<mojom::Metrics> metrics) {
  if (ai_chat_metrics_) {
    ai_chat_metrics_->Bind(std::move(metrics));
  }
}

void AIChatService::BindObserver(
    mojo::PendingRemote<mojom::ServiceObserver> observer,
    mojom::Service::BindObserverCallback callback) {
  observer_remotes_.Add(std::move(observer));
  std::move(callback).Run(BuildState(), conversation_generation_state_);
}

void AIChatService::BindObserver(
    mojo::PendingRemote<mojom::UntrustedServiceObserver> observer,
    mojom::UntrustedService::BindObserverCallback callback) {
  untrusted_service_observer_remotes_.Add(std::move(observer));
  std::move(callback).Run(BuildState());
}

void AIChatService::BindUntrustedService(
    mojo::PendingReceiver<mojom::UntrustedService> receiver) {
  untrusted_service_receivers_.Add(this, std::move(receiver));
}

bool AIChatService::HasUserOptedIn() {
  return ai_chat::HasUserOptedIn(profile_prefs_);
}

bool AIChatService::IsPremiumStatus() {
  return ai_chat::IsPremiumStatus(last_premium_status_);
}

std::unique_ptr<EngineConsumer> AIChatService::GetDefaultAIEngine() {
  return GetEngineForModel(model_service_->GetDefaultModelKey());
}

std::unique_ptr<EngineConsumer> AIChatService::GetEngineForModel(
    const std::string& model_key) {
  return model_service_->GetEngineForModel(model_key, url_loader_factory_,
                                           credential_manager_.get());
}

size_t AIChatService::GetInMemoryConversationCountForTesting() {
  return conversation_handlers_.size();
}

void AIChatService::OnUserOptedIn() {
  OnStateChanged();
  bool is_opted_in = HasUserOptedIn();
  if (!is_opted_in) {
    return;
  }
  for (auto& kv : conversation_handlers_) {
    kv.second->OnUserOptedIn();
  }
  if (ai_chat_metrics_ != nullptr) {
    ai_chat_metrics_->RecordEnabled(true, true, {});
  }
}

void AIChatService::OnConversationListChanged() {
  if (ai_chat_metrics_ != nullptr) {
    ai_chat_metrics_->ReportConversationCount(conversations_.size());
  }
  auto conversations = GetConversationsSortedByUpdatedTime(conversations_);
  for (auto& remote : observer_remotes_) {
    std::vector<mojom::ConversationPtr> client_conversations;
    for (const auto& conversation : conversations) {
      client_conversations.push_back(conversation->Clone());
    }
    remote->OnConversationListChanged(std::move(client_conversations));
  }
}

void AIChatService::NotifyConversationGenerationStateChanged() {
  for (auto& remote : observer_remotes_) {
    remote->OnConversationGenerationStateChanged(
        conversation_generation_state_);
  }
  base::EraseIf(notified_conversations_, [this](const std::string& uuid) {
    const auto* state = base::FindOrNull(conversation_generation_state_, uuid);
    if (state &&
        (*state == mojom::ConversationGenerationState::kCompletedNotViewed ||
         *state == mojom::ConversationGenerationState::kAwaitingUserInput)) {
      return false;
    }
    notification_delegate_->CloseCompletionNotification(uuid);
    return true;
  });
}

void AIChatService::SetNotificationDelegate(
    std::unique_ptr<NotificationDelegate> delegate) {
  notification_delegate_ = std::move(delegate);
}

void AIChatService::MaybeMarkGenerationComplete(ConversationHandler* handler) {
  const std::string& conversation_uuid = handler->get_conversation_uuid();
  auto it = conversation_generation_state_.find(conversation_uuid);
  if (it == conversation_generation_state_.end() ||
      it->second != mojom::ConversationGenerationState::kGenerating) {
    return;
  }
  if (handler->IsAnyClientVisible()) {
    conversation_generation_state_.erase(it);
    NotifyConversationGenerationStateChanged();
    return;
  }
  const bool needs_approval = handler->IsAwaitingUserInput();
  it->second = needs_approval
                   ? mojom::ConversationGenerationState::kAwaitingUserInput
                   : mojom::ConversationGenerationState::kCompletedNotViewed;
  NotifyConversationGenerationStateChanged();
  ShowCompletionNotification(conversation_uuid, needs_approval);
}

void AIChatService::ShowCompletionNotification(const std::string& uuid,
                                               bool needs_approval) {
  if (!notification_delegate_) {
    return;
  }
  std::u16string title_u16;
  if (auto* conversation = base::FindPtrOrNull(conversations_, uuid)) {
    title_u16 = base::UTF8ToUTF16(conversation->title);
  }
  notified_conversations_.insert(uuid);
  notification_delegate_->ShowCompletionNotification(uuid, title_u16,
                                                     needs_approval);
}

void AIChatService::OnRemoteSyncDataApplied(
    std::vector<std::string> conversation_uuids,
    std::vector<std::string> deleted_conversation_uuids) {
  // This hops here from the bridge sequence, so storage can have been turned
  // off (and ai_chat_db_ reset) since the batch was applied.
  if (!ai_chat_db_) {
    return;
  }
  // An open conversation another device deleted is marked as not saved, so
  // that its next turn saves it again instead of adding to a conversation
  // that's gone.
  for (const std::string& uuid : deleted_conversation_uuids) {
    if (!conversation_handlers_.contains(uuid)) {
      continue;
    }
    if (mojom::ConversationPtr* conversation =
            base::FindOrNull(conversations_, uuid)) {
      (*conversation)->has_content = false;
    }
  }
  // Reload each open conversation the batch wrote to or deleted, so its
  // visible history matches the database. Only those: an open conversation
  // sync didn't touch can hold entries that are not in the database yet
  // (CreateConversation() defers the first write until there is content, and
  // temporary conversations never persist), and reloading it would discard
  // them along with any in-flight response.
  for (const std::string& uuid : conversation_uuids) {
    if (ConversationHandler* handler = GetConversation(uuid)) {
      ReloadRemotelyChangedConversation(*handler);
    }
  }
  // Reload the list, so it shows the conversations the batch added. Loading
  // only adds and updates, so the load also erases the named conversations it
  // no longer finds. This is async and notifies observers itself once the read
  // completes, so don't broadcast the still-stale list here.
  sync_changed_conversation_uuids_.insert(conversation_uuids.begin(),
                                          conversation_uuids.end());
  // A load already in progress for another reason still refreshes the content
  // of open conversations.
  const bool load_in_progress =
      on_conversations_loaded_callbacks_.has_value() &&
      !on_conversations_loaded_callbacks_->empty();
  const bool load_is_for_sync_only =
      !load_in_progress || conversation_load_is_for_sync_only_;
  ReloadConversations();
  conversation_load_is_for_sync_only_ = load_is_for_sync_only;
}

void AIChatService::ReloadRemotelyChangedConversation(
    ConversationHandler& handler) {
  if (!ai_chat_db_) {
    return;
  }
  ai_chat_db_.AsyncCall(&AIChatDatabase::GetConversationData)
      .WithArgs(handler.get_conversation_uuid())
      .Then(base::BindOnce(&ConversationHandler::OnRemoteSyncDataApplied,
                           handler.GetWeakPtr(), handler.local_change_count()));
}

void AIChatService::OpenConversationWithStagedEntries(
    base::WeakPtr<AssociatedContentDelegate> associated_content,
    base::OnceClosure open_ai_chat) {
  if (!associated_content || !associated_content->HasOpenAIChatPermission()) {
    return;
  }

  ConversationHandler* conversation = GetOrCreateConversationHandlerForContent(
      associated_content->content_id(), associated_content);
  CHECK(conversation);

#if !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)
  if (ai_chat_metrics_ != nullptr) {
    ai_chat_metrics_->HandleOpenViaEntryPoint(EntryPoint::kBraveSearch);
  }
#endif
  // Open AI Chat and trigger a fetch of staged conversations from Brave Search.
  std::move(open_ai_chat).Run();
  conversation->MaybeFetchOrClearContentStagedConversation();
}

void AIChatService::MaybeAssociateContent(
    AssociatedContentDelegate* content,
    const std::string& conversation_uuid) {
  CHECK(content);

  auto* conversation = GetConversation(conversation_uuid);
  if (!conversation) {
    return;
  }

  MaybeAssociateContent(conversation, content->content_id(),
                        content->GetWeakPtr());
}

void AIChatService::AssociateOwnedContent(
    std::unique_ptr<AssociatedContentDelegate> delegate,
    const std::string& conversation_uuid) {
  CHECK(delegate);

  auto* conversation = GetConversation(conversation_uuid);
  if (!conversation) {
    return;
  }

  // Don't associate the content if it isn't allowed.
  if (!CanAssociateContent(delegate.get())) {
    return;
  }

  conversation->associated_content_manager()->AddOwnedContent(
      std::move(delegate));
}

void AIChatService::DisassociateContent(
    const mojom::AssociatedContentPtr& content,
    const std::string& conversation_uuid) {
  // Note: This will only work if the conversation is already loaded, which is
  // fine because the content needs to be live to have associated tools.
  auto* conversation = GetConversation(conversation_uuid);
  if (!conversation) {
    return;
  }
  conversation->associated_content_manager()->RemoveContent(content->uuid);

  // If this conversation is the most recent one for the content, remove it from
  // content_conversations_.
  if (content_conversations_[content->content_id] == conversation_uuid) {
    content_conversations_.erase(content->content_id);
  }
}

void AIChatService::GetSuggestedTopics(const std::vector<Tab>& tabs,
                                       GetSuggestedTopicsCallback callback) {
  size_t passage_count = 0;
  for (const auto& tab : tabs) {
    passage_count += tab.passages.size();
  }

  if (!cached_focus_topics_.empty() &&
      passage_count == cached_focus_passage_count_) {
    std::move(callback).Run(cached_focus_topics_);
    return;
  }

  if (tabs.empty()) {
    std::move(callback).Run(base::unexpected(mojom::APIError::InternalError));
    return;
  }

  // First time engaging with tab focus, set up tab data observer.
  // tab_tracker_service_ can be nullptr in tests.
  if (tab_tracker_service_ && !tab_data_observer_receiver_.is_bound()) {
    tab_tracker_service_->AddObserver(
        tab_data_observer_receiver_.BindNewPipeAndPassRemote());
  }

  CreateTabOrganizationEngineIfNeeded();
  tab_organization_engine_->GetSuggestedTopics(
      tabs, base::BindOnce(&AIChatService::OnSuggestedTopicsReceived,
                           weak_ptr_factory_.GetWeakPtr(), passage_count,
                           std::move(callback)));
}

void AIChatService::GetFocusTabs(const std::vector<Tab>& tabs,
                                 const std::string& topic,
                                 GetFocusTabsCallback callback) {
  if (tabs.empty()) {
    std::move(callback).Run(base::unexpected(mojom::APIError::InternalError));
    return;
  }

  CreateTabOrganizationEngineIfNeeded();
  tab_organization_engine_->GetFocusTabs(
      tabs, topic,
      base::BindOnce(&AIChatService::OnGetFocusTabs,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void AIChatService::OnGetFocusTabs(
    GetFocusTabsCallback callback,
    base::expected<std::vector<std::string>, mojom::APIError> result) {
  if (ai_chat_metrics_ && result.has_value() && !result->empty()) {
    ai_chat_metrics_->tab_focus_metrics()->RecordUsage(result.value().size());
  }
  std::move(callback).Run(std::move(result));
}

void AIChatService::AddToolProvidersToConversation(
    ConversationHandler* conversation) {
  std::vector<std::unique_ptr<ToolProvider>> tool_providers;

  for (const auto& factory : tool_provider_factories_) {
    tool_providers.push_back(factory->CreateToolProvider(conversation));
  }

  // Basic set of tools that we can provide
  tool_providers.push_back(std::make_unique<ConversationToolProvider>(
      memory_tool_ ? memory_tool_->GetWeakPtr() : nullptr));

  conversation->AddToolProviders(std::move(tool_providers));
}

void AIChatService::CreateTabOrganizationEngineIfNeeded() {
  if (tab_organization_engine_) {
    return;
  }

  std::string target_key =
      profile_prefs_->GetString(prefs::kBraveAIChatTabOrganizationModelKey);
  if (!model_service_->GetModel(target_key)) {
    target_key = kChatAutomaticModelKey;
  }
  tab_organization_engine_ = GetEngineForModel(target_key);
}

void AIChatService::OnTabOrganizationModelPrefChanged() {
  tab_organization_engine_.reset();
  // Topics are model-specific, so don't serve the previous model's.
  cached_focus_topics_.clear();
}

void AIChatService::OnTabOrganizationSendPageContentPrefChanged() {
  // Topics describe the tabs as the model saw them, and this pref decides
  // whether page excerpts were part of that, so don't serve the old ones.
  cached_focus_topics_.clear();
}

void AIChatService::OnSuggestedTopicsReceived(
    size_t passage_count,
    GetSuggestedTopicsCallback callback,
    base::expected<std::vector<std::string>, mojom::APIError> topics) {
  if (tab_data_observer_receiver_.is_bound() && topics.has_value()) {
    cached_focus_topics_ = topics.value();
    cached_focus_passage_count_ = passage_count;
  }

  std::move(callback).Run(std::move(topics));
}

void AIChatService::TabDataChanged(std::vector<mojom::TabDataPtr> tab_data) {
  cached_focus_topics_.clear();
}

}  // namespace ai_chat
