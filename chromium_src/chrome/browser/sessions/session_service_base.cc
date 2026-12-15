/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <optional>

#include "brave/browser/sessions/brave_session_keys.h"
#include "brave/components/tabs/public/tree_tab_node.h"
#include "brave/components/tabs/public/tree_tab_node_tab_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/command_storage_manager.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/session_service_commands.h"
#include "url/gurl.h"

namespace pinned_tab_reset {

std::optional<GURL> GetPinnedUrl(const content::WebContents* contents);

}  // namespace pinned_tab_reset

namespace {

// Keeps the URL a pinned tab is reset to when the session file is rebuilt.
void BuildCommandsForPinnedTabUrl(
    const tabs::TabInterface* tab_interface,
    sessions::CommandStorageManager* command_storage_manager) {
  const content::WebContents* contents = tab_interface->GetContents();
  if (!contents) {
    return;
  }
  if (const auto url = pinned_tab_reset::GetPinnedUrl(contents)) {
    command_storage_manager->AppendRebuildCommand(
        sessions::CreateAddTabExtraDataCommand(
            sessions::SessionTabHelper::IdForTab(contents),
            kBravePinnedTabUrlKey, url->spec()));
  }
}

// Constructs commands for tree tab metadata. We walk up the tab-collection
// hierarchy to find an enclosing TREE_NODE collection and, if found, append
// AddTabExtraData commands for the three brave tree-node keys.
void BuildCommandsForTreeTab(
    const tabs::TabInterface* tab_interface,
    sessions::CommandStorageManager* command_storage_manager) {
  const tabs::TabCollection* parent = tab_interface->GetParentCollection();
  if (!parent || parent->type() != tabs::TabCollection::Type::TREE_NODE) {
    return;
  }

  const auto* tree_collection =
      static_cast<const tabs::TreeTabNodeTabCollection*>(parent);
  const auto& node = tree_collection->node();
  const SessionID session_id =
      sessions::SessionTabHelper::IdForTab(tab_interface->GetContents());
  const std::string node_id = node.id().ToString();
  auto parent_node_id = node.GetParentTreeNodeId();
  const std::string parent_id =
      parent_node_id ? parent_node_id->ToString() : "";
  command_storage_manager->AppendRebuildCommand(
      sessions::CreateAddTabExtraDataCommand(session_id, kBraveTreeNodeIdKey,
                                             node_id));
  command_storage_manager->AppendRebuildCommand(
      sessions::CreateAddTabExtraDataCommand(
          session_id, kBraveTreeParentNodeIdKey, parent_id));
  command_storage_manager->AppendRebuildCommand(
      sessions::CreateAddTabExtraDataCommand(session_id,
                                             kBraveTreeNodeCollapsedKey,
                                             node.collapsed() ? "1" : "0"));
}

// This will be called in SessionTabBase::BuildCommandsForBrowser(). Plaster
// will insert this function there. Rebuilds the extra data Brave stores for
// each tab: tree tab metadata and the URL a pinned tab was pinned with.
void BuildCommandsForTabs(
    TabStripModel* tab_strip_model,
    sessions::CommandStorageManager* command_storage_manager) {
  for (const auto* tab : *tab_strip_model) {
    BuildCommandsForTreeTab(tab, command_storage_manager);
    BuildCommandsForPinnedTabUrl(tab, command_storage_manager);
  }
}

}  // namespace

#include <chrome/browser/sessions/session_service_base.cc>
