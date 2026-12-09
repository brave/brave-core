/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include <memory>
#include <string>
#include <utility>

#include "base/supports_user_data.h"
#include "components/sessions/content/content_serialized_navigation_driver.h"
#include "components/sessions/content/extended_info_handler.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_handle_user_data.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {

namespace {

class DocumentSettingsOrigin
    : public content::DocumentUserData<DocumentSettingsOrigin> {
 public:
  const ShieldsSettingsOrigin value;

 private:
  // No public constructors to force going through static methods of
  // DocumentUserData (e.g. CreateForCurrentDocument).
  DocumentSettingsOrigin(content::RenderFrameHost* frame,
                         ShieldsSettingsOrigin origin)
      : DocumentUserData(frame), value(origin) {}

  friend content::DocumentUserData<DocumentSettingsOrigin>;
  DOCUMENT_USER_DATA_KEY_DECL();
};
DOCUMENT_USER_DATA_KEY_IMPL(DocumentSettingsOrigin);

struct InitiatorSettingsOrigin
    : content::NavigationHandleUserData<InitiatorSettingsOrigin> {
  InitiatorSettingsOrigin(content::NavigationHandle&,
                          ShieldsSettingsOrigin initiator)
      : inherited(initiator) {}
  const ShieldsSettingsOrigin inherited;
  NAVIGATION_HANDLE_USER_DATA_KEY_DECL();
};
NAVIGATION_HANDLE_USER_DATA_KEY_IMPL(InitiatorSettingsOrigin);

// Navigation entries can outlive the document and the page it inherited from.
struct NavigationEntrySettingsOrigin : base::SupportsUserData::Data {
  static constexpr char kKey = 0;

  explicit NavigationEntrySettingsOrigin(ShieldsSettingsOrigin origin)
      : value(origin) {}

  std::unique_ptr<Data> Clone() override {
    return std::make_unique<NavigationEntrySettingsOrigin>(value);
  }

  const ShieldsSettingsOrigin value;
};

const NavigationEntrySettingsOrigin* GetNavigationEntrySettingsOrigin(
    content::NavigationHandle* handle) {
  // A server redirect commits a different URL in the same entry, so the saved
  // key belongs to the URL it redirected from.
  if (handle->WasServerRedirect()) {
    return nullptr;
  }
  const auto* entry = handle->GetNavigationEntry();
  return entry ? static_cast<const NavigationEntrySettingsOrigin*>(
                     entry->GetUserData(&NavigationEntrySettingsOrigin::kKey))
               : nullptr;
}

bool ShouldTrack(content::NavigationHandle* handle) {
  return handle->IsInOutermostMainFrame() && !handle->IsSameDocument() &&
         !handle->IsPageActivation();
}

void SetForDocument(content::RenderFrameHost* render_frame_host,
                    ShieldsSettingsOrigin value) {
  if (DocumentSettingsOrigin::GetForCurrentDocument(render_frame_host)) {
    DocumentSettingsOrigin::DeleteForCurrentDocument(render_frame_host);
  }
  DocumentSettingsOrigin::CreateForCurrentDocument(render_frame_host, value);
}

}  // namespace

// Only the origin is session data: an origin URL for a site key, or the opaque
// origin's serialization for the profile defaults. The session builder drops
// empty values, so the defaults need their own value to be restored. The format
// is unversioned, and saved sessions outlive browser updates. If the format
// changes, add a version marker and keep restoring this format.
class ShieldsSettingsOrigin::SessionHandler
    : public sessions::ExtendedInfoHandler {
 public:
  std::string GetExtendedInfo(content::NavigationEntry* entry) const override {
    const auto* data = static_cast<const NavigationEntrySettingsOrigin*>(
        entry->GetUserData(&NavigationEntrySettingsOrigin::kKey));
    if (!data) {
      return std::string();
    }
    return data->value.GetURL().is_empty() ? url::Origin().Serialize()
                                           : data->value.GetURL().spec();
  }

  void RestoreExtendedInfo(const std::string& info,
                           content::NavigationEntry* entry) override {
    ShieldsSettingsOrigin value;
    if (info != url::Origin().Serialize()) {
      const auto origin = url::Origin::Create(GURL(info));
      if (origin.opaque() || origin.GetURL().spec() != info) {
        return;
      }
      value = ShieldsSettingsOrigin(origin);
    }
    entry->SetUserData(&NavigationEntrySettingsOrigin::kKey,
                       std::make_unique<NavigationEntrySettingsOrigin>(value));
  }
};

void ShieldsSettingsOrigin::RegisterSessionHandler() {
  sessions::ContentSerializedNavigationDriver::GetInstance()
      ->RegisterExtendedInfoHandler(kShieldsSettingsOriginSessionKey,
                                    std::make_unique<SessionHandler>());
}

ShieldsSettingsOrigin::ShieldsSettingsOrigin(const url::Origin& origin) {
  GURL url = origin.GetURL();
  if (url.SchemeIsHTTPOrHTTPS()) {
    url_ = std::move(url);
  }
}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForFrame(
    content::RenderFrameHost& frame) {
  const auto* main = frame.GetOutermostMainFrame();
  if (const auto* data = DocumentSettingsOrigin::GetForCurrentDocument(main)) {
    return data->value;
  }
  // Every committed main-frame document and every initial empty document of a
  // window opened by an observed page has a stored key. Only a WebContents
  // without a BraveShieldsWebContentsObserver, or an initial empty document
  // that no observed page opened, gets here.
  const auto origin = url::Origin::Create(main->GetLastCommittedURL());
  return origin.opaque() ? ShieldsSettingsOrigin()
                         : ShieldsSettingsOrigin(origin);
}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForNavigationHandle(
    content::NavigationHandle& handle) {
  const auto& frame_token = handle.GetInitiatorFrameToken();
  // Navigations no document started, such as a URL typed in the address bar,
  // have no initiator frame and use the profile defaults.
  if (!frame_token) {
    return ShieldsSettingsOrigin();
  }
  auto* initiator = content::RenderFrameHost::FromFrameToken(
      content::GlobalRenderFrameHostToken(handle.GetInitiatorProcessId(),
                                          *frame_token));
  // The initiator frame can be gone by the time the navigation starts, for
  // example when the window that started it closed. Its page is then unknown.
  if (!initiator) {
    return ShieldsSettingsOrigin();
  }
  return ForFrame(*initiator->GetOutermostMainFrame());
}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForCommit(
    content::NavigationHandle& handle) {
  // Back/Forward, reloads, and session restore return to an entry that already
  // has the key its document used.
  if (const auto* saved = GetNavigationEntrySettingsOrigin(&handle)) {
    return saved->value;
  }
  const auto origin = url::Origin::Create(handle.GetURL());
  if (!origin.opaque()) {
    return ShieldsSettingsOrigin(origin);
  }
  // A document whose URL origin is opaque, such as about:blank or data:, uses
  // the key of the page that started its navigation. `OnNavigationStarted()`
  // captures it for every tracked navigation, so it is missing only for
  // navigations that started before the observer was attached.
  const auto* data = InitiatorSettingsOrigin::GetForNavigationHandle(handle);
  return data ? data->inherited : ShieldsSettingsOrigin();
}

// static
void ShieldsSettingsOrigin::SetForNewWindow(ObserverPassKey,
                                            content::WebContents* new_contents,
                                            content::RenderFrameHost* opener) {
  // The initial empty document never commits, so it gets the opener's key
  // here. Any document the window has already committed got its key at commit.
  if (!new_contents->GetController().IsInitialBlankNavigation()) {
    return;
  }
  SetForDocument(new_contents->GetPrimaryMainFrame(), ForFrame(*opener));
}

// static
void ShieldsSettingsOrigin::OnNavigationStarted(
    ObserverPassKey,
    content::NavigationHandle* handle) {
  if (!ShouldTrack(handle)) {
    return;
  }
  InitiatorSettingsOrigin::CreateForNavigationHandle(
      *handle, ForNavigationHandle(*handle));
}

// static
void ShieldsSettingsOrigin::OnReadyToCommitNavigation(
    ObserverPassKey,
    content::NavigationHandle* handle) {
  if (!ShouldTrack(handle)) {
    return;
  }
  // A new RenderFrameHost keeps document data set before it commits, so the
  // new document has its value before it can make requests. A reused
  // RenderFrameHost still hosts the current document, which keeps its own
  // value until `OnNavigationFinished()`. From ReadyToCommit on, the previous
  // RenderFrameHost id no longer changes.
  content::RenderFrameHost* render_frame_host = handle->GetRenderFrameHost();
  if (render_frame_host && render_frame_host->GetGlobalId() !=
                               handle->GetPreviousRenderFrameHostId()) {
    SetForDocument(render_frame_host, ForCommit(*handle));
  }
}

// static
void ShieldsSettingsOrigin::OnNavigationFinished(
    ObserverPassKey,
    content::NavigationHandle* handle) {
  if (!ShouldTrack(handle) || !handle->HasCommitted()) {
    return;
  }
  content::RenderFrameHost* render_frame_host = handle->GetRenderFrameHost();
  // The document already has a value if it was set while pending commit, or
  // if the commit kept the initial empty document of a new window.
  if (!DocumentSettingsOrigin::GetForCurrentDocument(render_frame_host)) {
    DocumentSettingsOrigin::CreateForCurrentDocument(render_frame_host,
                                                     ForCommit(*handle));
  }
  auto& controller = render_frame_host->GetController();
  auto* entry = controller.GetLastCommittedEntry();
  const auto& key =
      DocumentSettingsOrigin::GetForCurrentDocument(render_frame_host)->value;
  const auto* prior = static_cast<const NavigationEntrySettingsOrigin*>(
      entry->GetUserData(&NavigationEntrySettingsOrigin::kKey));
  // Every key, including the defaults, is session data.
  const bool session_data_changed =
      !prior || prior->value.GetURL() != key.GetURL();
  entry->SetUserData(&NavigationEntrySettingsOrigin::kKey,
                     std::make_unique<NavigationEntrySettingsOrigin>(key));
  // The session service already serialized the entry at
  // NavigationEntryCommitted.
  if (session_data_changed) {
    controller.NotifyEntryChanged(entry);
  }
}

}  // namespace brave_shields
