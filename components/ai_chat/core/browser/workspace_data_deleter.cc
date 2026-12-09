// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ai_chat/core/browser/workspace_data_deleter.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "brave/components/ai_chat/core/browser/ai_chat_service.h"

namespace ai_chat {

WorkspaceDataDeleter::WorkspaceDataDeleter(AIChatService& service,
                                           std::unique_ptr<Delegate> delegate)
    : service_(service), delegate_(std::move(delegate)) {
  CHECK(delegate_);
}

WorkspaceDataDeleter::~WorkspaceDataDeleter() = default;

void WorkspaceDataDeleter::DeleteIfUnreferenced(
    base::flat_set<GURL> disassociated_workspace_urls,
    base::OnceClosure callback) {
  if (disassociated_workspace_urls.empty()) {
    std::move(callback).Run();
    return;
  }
  service_->GetReferencedWorkspaceUrls(base::BindOnce(
      &WorkspaceDataDeleter::DeleteIfNotReferencedBy,
      weak_ptr_factory_.GetWeakPtr(), std::move(disassociated_workspace_urls),
      std::move(callback)));
}

void WorkspaceDataDeleter::DeleteAllUnreferenced(base::OnceClosure callback) {
  // The stored workspaces are found before the referenced ones are read, so a
  // workspace created in the meantime is referenced by its conversation.
  delegate_->GetStoredWorkspaceUrls(base::BindOnce(
      [](base::WeakPtr<WorkspaceDataDeleter> deleter,
         base::OnceClosure callback, base::flat_set<GURL> stored) {
        if (deleter) {
          deleter->DeleteIfUnreferenced(std::move(stored), std::move(callback));
        }
      },
      weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void WorkspaceDataDeleter::DeleteIfNotReferencedBy(
    base::flat_set<GURL> candidates,
    base::OnceClosure callback,
    std::optional<base::flat_set<GURL>> referenced_workspace_urls) {
  if (!referenced_workspace_urls) {
    DVLOG(1) << "Keeping workspace data, as the referenced workspaces couldn't "
                "be read";
    std::move(callback).Run();
    return;
  }
  for (const GURL& url : candidates) {
    if (referenced_workspace_urls->contains(url)) {
      continue;
    }
    DVLOG(1) << "Deleting data for unreferenced workspace " << url.spec();
    delegate_->DeleteWorkspaceData(url);
  }
  std::move(callback).Run();
}

}  // namespace ai_chat
