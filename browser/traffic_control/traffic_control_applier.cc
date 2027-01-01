// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/traffic_control/traffic_control_applier.h"

#include <string>
#include <utility>

#include "base/logging.h"
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/browser/traffic_control/traffic_control_reroute_state.h"
#include "brave/browser/traffic_control/traffic_control_tab_utils.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/browser/temporary_container.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "brave/components/traffic_control/core/mojom/traffic_control.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"

namespace traffic_control {

TrafficControlApplier::TrafficControlApplier(content::WebContents* source,
                                             NavigationIntent navigation_intent)
    : navigation_intent_(std::move(navigation_intent)) {
  if (tabs::TabInterface* source_tab =
          tabs::TabInterface::MaybeGetFromContents(source)) {
    source_tab_ = source_tab->GetHandle();
  }
}

TrafficControlApplier::~TrafficControlApplier() = default;

// static
bool TrafficControlApplier::AlreadyAtTarget(content::WebContents* web_contents,
                                            const mojom::Target& target) {
  if (!web_contents) {
    return false;
  }

  // Null when the Containers feature is disabled, in which case nothing can be
  // in a container.
  Profile* profile =
      Profile::FromBrowserContext(web_contents->GetBrowserContext());
  containers::ContainersService* containers_service =
      profile ? ContainersServiceFactory::GetForProfile(profile) : nullptr;

  // A confined container's tabs stay in it, whatever the target.
  if (containers_service &&
      containers_service->IsContainerConfined(
          containers::GetContainerIdForWebContents(web_contents))) {
    return true;
  }

  // Temporary destinations always open a new tab from non-temporary sources.
  // Once already in a temporary container, proceed to avoid an apply loop on
  // the newly opened tab's navigation.
  if (target.temporary_container) {
    return containers::IsTemporaryContainerId(
        containers::GetContainerIdForWebContents(web_contents));
  }

  // Unset destination: nothing to apply.
  if (!target.container_id.has_value()) {
    return true;
  }

  const std::string current =
      containers::GetContainerIdForWebContents(web_contents);
  if (target.container_id->empty()) {
    // Non-contained destination: already there if not in a container.
    return current.empty();
  }
  if (current == *target.container_id) {
    return true;
  }

  // A missing destination is a no-op. In particular, do not move a tab from
  // another container into the default partition when a rule is stale.
  if (containers_service &&
      !containers_service->GetRuntimeContainerById(*target.container_id)) {
    return true;
  }
  return false;
}

// static
void TrafficControlApplier::Apply(base::WeakPtr<content::WebContents> source,
                                  NavigationIntent navigation_intent) {
  if (!source) {
    return;
  }
  TrafficControlApplier(source.get(), std::move(navigation_intent)).Run();
}

void TrafficControlApplier::Run() {
  CHECK(navigation_intent_.target);
  if (!navigation_intent_.url.is_valid()) {
    return;
  }
  if (!Initialize()) {
    LOG(ERROR) << "Traffic Control: failed to initialize";
    return;
  }
  if (!OpenTargetTab()) {
    LOG(ERROR) << "Traffic Control: failed to open target tab";
    return;
  }
  MaybeCloseEmptySourceTab();
}

bool TrafficControlApplier::Initialize() {
  tabs::TabInterface* source_tab = source_tab_.Get();
  if (!source_tab) {
    LOG(ERROR) << "Traffic Control: source tab not found";
    return false;
  }

  browser_window_ = source_tab->GetBrowserWindowInterface();
  if (!browser_window_) {
    LOG(ERROR) << "Traffic Control: browser window not found";
    return false;
  }

  profile_ = browser_window_->GetProfile();
  tab_strip_ = browser_window_->GetTabStripModel();
  content::WebContents* source = source_tab->GetContents();
  close_source_after_ = IsDiscardableEmptyTab(source);
  // A background source tab (middle-click, open-in-new-tab) must not steal
  // focus when it is replaced by the re-routed tab.
  source_was_active_ =
      tab_strip_ && tab_strip_->GetActiveWebContents() == source;
  return true;
}

bool TrafficControlApplier::OpenTargetTab() {
  auto* containers_service = ContainersServiceFactory::GetForProfile(profile_);
  if (!containers_service) {
    LOG(ERROR) << "Traffic Control: ContainersService unavailable";
    return false;
  }

  if (navigation_intent_.target->temporary_container) {
    return OpenUrl(containers_service->CreateAndPersistTemporaryContainer());
  }

  // A non-temporary target must explicitly name its destination partition.
  if (!navigation_intent_.target->container_id.has_value()) {
    LOG(ERROR) << "Traffic Control: target container ID not specified";
    return false;
  }

  // An empty ID intentionally targets the default, non-container partition.
  if (navigation_intent_.target->container_id->empty()) {
    return OpenUrl({});
  }

  containers::mojom::ContainerPtr container =
      containers_service->GetRuntimeContainerById(
          *navigation_intent_.target->container_id);
  // Never fall back to the default partition for an unknown container.
  if (!container) {
    LOG(WARNING) << "Traffic Control: unknown container id "
                 << *navigation_intent_.target->container_id;
    return false;
  }

  return OpenUrl(container);
}

bool TrafficControlApplier::OpenUrl(
    const containers::mojom::ContainerPtr& container) {
  NavigateParams params(browser_window_, navigation_intent_.url,
                        navigation_intent_.page_transition);
  params.disposition =
      source_was_active_ ? ui::mojom::WindowOpenDisposition::kNewForegroundTab
                         : ui::mojom::WindowOpenDisposition::kNewBackgroundTab;
  params.is_renderer_initiated = navigation_intent_.is_renderer_initiated;
  params.initiator_origin = navigation_intent_.initiator_origin;
  // NavigateParams defaults these to true, which would manufacture activation.
  params.user_gesture = navigation_intent_.user_gesture;
  params.original_user_gesture = navigation_intent_.user_gesture;
  if (container) {
    params.storage_partition_config = content::StoragePartitionConfig::Create(
        profile_, containers::kContainersStoragePartitionDomain, container->id,
        profile_->IsOffTheRecord());
  }
  Navigate(&params);
  if (!params.navigated_or_inserted_contents) {
    return false;
  }
  TrafficControlRerouteState::RecordReroute(
      params.navigated_or_inserted_contents, navigation_intent_.reroute_count);
  return true;
}

void TrafficControlApplier::MaybeCloseEmptySourceTab() {
  if (!close_source_after_ || !tab_strip_) {
    return;
  }

  tabs::TabInterface* source_tab = source_tab_.Get();
  if (!source_tab) {
    return;
  }

  content::WebContents* source_contents = source_tab->GetContents();
  // The source may have been changed after the initial empty-tab snapshot.
  if (!IsDiscardableEmptyTab(source_contents)) {
    return;
  }
  // The cancelled reroute remains visible while its replacement opens. Keep the
  // source only when a different pending navigation has superseded it.
  if (source_contents->IsLoading() &&
      source_contents->GetVisibleURL() != navigation_intent_.url) {
    return;
  }

  // Re-resolve by handle; indices can shift when the new tab is inserted.
  const int source_index_after = tab_strip_->GetIndexOfTab(source_tab);
  if (source_index_after != TabStripModel::kNoTab) {
    tab_strip_->CloseWebContentsAt(source_index_after,
                                   TabCloseTypes::CLOSE_NONE);
  }
}

}  // namespace traffic_control
