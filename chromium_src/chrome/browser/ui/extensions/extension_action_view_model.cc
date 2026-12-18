/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "build/build_config.h"

#include <chrome/browser/ui/extensions/extension_action_view_model.cc>

#if BUILDFLAG(IS_ANDROID)

#include <optional>
#include <string>
#include <string_view>

#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/extensions/extension_tab_util.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "extensions/browser/extension_host.h"
#include "extensions/browser/extension_host_registry.h"
#include "extensions/common/mojom/view_type.mojom.h"

namespace {

// Does for a side panel shown as a popup what ExtensionSidePanelCoordinator
// does for the real side panel: dispatches sidePanel.onOpened/onClosed and
// closes the panel once the extension disables it. Lives as long as the side
// panel's contents, which go away when the popup closes.
class SidePanelPopupController
    : public content::WebContentsObserver,
      public content::WebContentsUserData<SidePanelPopupController>,
      public extensions::SidePanelService::Observer {
 public:
  ~SidePanelPopupController() override {
    if (opened_ && service_observation_.IsObserving()) {
      service_observation_.GetSource()->DispatchOnClosedEvent(
          extension_id_, window_id_, tab_id_, path_);
    }
  }

  int window_id() const { return window_id_; }

  // Closes the popup if it shows the side panel for `tab_id`, or the global
  // side panel if `tab_id` is null.
  void CloseFor(std::optional<int> tab_id) {
    if (tab_id == tab_id_ && action_) {
      // May destroy `this` right away, so nothing may follow it.
      action_->HidePopup();
    }
  }

  // content::WebContentsObserver:
  void DidStopLoading() override {
    if (opened_ || !service_observation_.IsObserving()) {
      return;
    }
    opened_ = true;
    service_observation_.GetSource()->DispatchOnOpenedEvent(
        extension_id_, window_id_, tab_id_, path_);
  }

  // extensions::SidePanelService::Observer:
  void OnPanelOptionsChanged(const extensions::ExtensionId& extension_id,
                             const extensions::api::side_panel::PanelOptions&
                                 updated_options) override {
    if (extension_id == extension_id_ &&
        updated_options.enabled == std::optional<bool>(false)) {
      CloseFor(updated_options.tab_id);
    }
  }

  void OnSidePanelServiceShutdown() override { service_observation_.Reset(); }

 private:
  friend class content::WebContentsUserData<SidePanelPopupController>;

  SidePanelPopupController(content::WebContents* web_contents,
                           base::WeakPtr<ExtensionActionViewModel> action,
                           const extensions::ExtensionId& extension_id,
                           int window_id,
                           std::optional<int> tab_id,
                           std::string_view path)
      : content::WebContentsObserver(web_contents),
        content::WebContentsUserData<SidePanelPopupController>(*web_contents),
        action_(std::move(action)),
        extension_id_(extension_id),
        window_id_(window_id),
        tab_id_(tab_id),
        path_(path) {
    service_observation_.Observe(
        extensions::SidePanelService::Get(web_contents->GetBrowserContext()));
  }

  const base::WeakPtr<ExtensionActionViewModel> action_;
  const extensions::ExtensionId extension_id_;
  const int window_id_;
  const std::optional<int> tab_id_;
  const std::string path_;
  bool opened_ = false;
  base::ScopedObservation<extensions::SidePanelService,
                          extensions::SidePanelService::Observer>
      service_observation_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(SidePanelPopupController);

}  // namespace

// Mirrors IsSidePanelEnabled() and GetSidePanelURL() in
// extension_side_panel_coordinator.cc.
void ExtensionActionViewModel::ShowSidePanelAsPopup() {
  content::WebContents* const web_contents = GetCurrentWebContents();
  if (!ExtensionIsValid() || !web_contents) {
    return;
  }

  const int tab_id = extensions::ExtensionTabUtil::GetTabId(web_contents);
  extensions::SidePanelService* const service =
      extensions::SidePanelService::Get(profile_);
  const extensions::api::side_panel::PanelOptions options =
      service->GetOptions(*extension_, tab_id);
  if (!options.enabled.value_or(false) || !options.path.has_value()) {
    return;
  }

  GURL url(*options.path);
  if (!url.SchemeIsHTTPOrHTTPS()) {
    url = extension_->ResolveExtensionURL(*options.path);
  }

  std::unique_ptr<extensions::ExtensionViewHost> host =
      extensions::ExtensionViewHostFactory::CreateSidePanelHost(
          *extension_, url, browser_, /*tab_interface=*/nullptr);
  if (!host) {
    return;
  }

  // Like SidePanelService::HasContextualPanelAvailableForTab(), which is
  // private.
  const extensions::api::side_panel::PanelOptions tab_options =
      service->GetSpecificOptionsForTab(*extension_, tab_id);
  const bool for_tab =
      tab_options.path.has_value() && tab_options.enabled.value_or(false);
  SidePanelPopupController::CreateForWebContents(
      host->host_contents(), weak_ptr_factory_.GetWeakPtr(), extension_->id(),
      extensions::ExtensionTabUtil::GetWindowId(browser_),
      for_tab ? std::optional<int>(tab_id) : std::nullopt, url.path());

  delegate_->TriggerPopup(std::move(host), PopupShowAction::kShow,
                          /*by_user=*/true, ShowPopupCallback());
}

void ExtensionActionViewModel::CloseSidePanelPopup(
    content::WebContents* tab_contents) {
  const std::optional<int> tab_id =
      tab_contents ? std::optional<int>(
                         extensions::ExtensionTabUtil::GetTabId(tab_contents))
                   : std::nullopt;
  const int window_id = extensions::ExtensionTabUtil::GetWindowId(browser_);
  for (extensions::ExtensionHost* host :
       extensions::ExtensionHostRegistry::Get(profile_)->GetHostsForExtension(
           GetId())) {
    if (host->extension_host_type() !=
        extensions::mojom::ViewType::kExtensionSidePanel) {
      continue;
    }
    SidePanelPopupController* const controller =
        SidePanelPopupController::FromWebContents(host->host_contents());
    if (controller && controller->window_id() == window_id) {
      controller->CloseFor(tab_id);
      return;
    }
  }
}

#endif  // BUILDFLAG(IS_ANDROID)
