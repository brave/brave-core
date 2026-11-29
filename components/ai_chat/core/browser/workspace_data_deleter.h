// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_WORKSPACE_DATA_DELETER_H_
#define BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_WORKSPACE_DATA_DELETER_H_

#include <memory>

#include "base/containers/flat_set.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "url/gurl.h"

namespace ai_chat {

class AIChatService;

// Deletes a workspace's stored data (site data, storage, permissions) once no
// conversation of |service|, in memory or persisted, references it any more.
// Owned by |service|, which tells it when conversations stop referencing
// workspaces.
class WorkspaceDataDeleter {
 public:
  // Deletes a workspace's stored data, which lives outside this component.
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // Deletes the stored data of the workspace at |workspace_url|
    // (workspace://<uuid>).
    virtual void DeleteWorkspaceData(const GURL& workspace_url) = 0;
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
  void DeleteIfUnreferenced(base::flat_set<GURL> disassociated_workspace_urls);

 private:
  // Deletes every workspace in |candidates| that |referenced_workspace_urls|
  // doesn't contain.
  void DeleteIfNotReferencedBy(base::flat_set<GURL> candidates,
                               base::flat_set<GURL> referenced_workspace_urls);

  const raw_ref<AIChatService> service_;
  std::unique_ptr<Delegate> delegate_;
  base::WeakPtrFactory<WorkspaceDataDeleter> weak_ptr_factory_{this};
};

}  // namespace ai_chat

#endif  // BRAVE_COMPONENTS_AI_CHAT_CORE_BROWSER_WORKSPACE_DATA_DELETER_H_
