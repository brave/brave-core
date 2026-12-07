// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_WORKSPACE_DATA_DELETER_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_WORKSPACE_DATA_DELETER_H_

#include <memory>
#include <optional>

#include "base/containers/flat_set.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "url/gurl.h"

namespace ai_chat {

class AIChatService;

// Deletes a workspace's stored data (site data, storage, permissions) once no
// conversation of |service|, in memory or persisted, references it any more.
// Owned by |service|, which tells it when conversations stop referencing
// workspaces, and has it delete what nothing references at startup.
class WorkspaceDataDeleter {
 public:
  // Finds and deletes workspaces' stored data, which lives outside this
  // component.
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // Deletes the stored data of the workspace at |workspace_url|
    // (workspace://<uuid>).
    virtual void DeleteWorkspaceData(const GURL& workspace_url) = 0;

    // Gets the URLs (workspace://<uuid>) of the workspaces with stored data.
    virtual void GetStoredWorkspaceUrls(
        base::OnceCallback<void(base::flat_set<GURL>)> callback) = 0;
  };

  WorkspaceDataDeleter(AIChatService& service,
                       std::unique_ptr<Delegate> delegate);
  ~WorkspaceDataDeleter();
  WorkspaceDataDeleter(const WorkspaceDataDeleter&) = delete;
  WorkspaceDataDeleter& operator=(const WorkspaceDataDeleter&) = delete;

  // Conversations referencing |disassociated_workspace_urls| were removed:
  // deleted, or unloaded without having been persisted. Deletes the data of
  // each that no conversation references any more, once the database writes
  // already requested, e.g. those removing the conversations, are done.
  // |callback| runs once the deletions have been started.
  void DeleteIfUnreferenced(base::flat_set<GURL> disassociated_workspace_urls,
                            base::OnceClosure callback = base::DoNothing());

  // Deletes the data of every workspace with stored data that no conversation
  // references. This catches those whose conversations were never persisted
  // and were still loaded at shutdown, e.g. temporary ones or any while
  // history is off, as their data can't be relied on to be deleted while the
  // profile shuts down. |callback| runs once the deletions have been started.
  void DeleteAllUnreferenced(base::OnceClosure callback);

 private:
  // Deletes every workspace in |candidates| that |referenced_workspace_urls|
  // doesn't contain. Deletes none if the referenced ones couldn't be read.
  void DeleteIfNotReferencedBy(
      base::flat_set<GURL> candidates,
      base::OnceClosure callback,
      std::optional<base::flat_set<GURL>> referenced_workspace_urls);

  const raw_ref<AIChatService> service_;
  std::unique_ptr<Delegate> delegate_;
  base::WeakPtrFactory<WorkspaceDataDeleter> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_WORKSPACE_DATA_DELETER_H_
