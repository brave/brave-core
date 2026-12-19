/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/check_is_test.h"
#include "base/notreached.h"
#include "base/strings/strcat.h"
#include "base/supports_user_data.h"
#include "components/sessions/content/content_serialized_navigation_driver.h"
#include "components/sessions/content/extended_info_handler.h"
#include "content/public/browser/child_process_security_policy.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_handle_user_data.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "net/base/isolation_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {

class ShieldsSettingsOrigin::WorkerContext
    : public base::SupportsUserData::Data {
 public:
  explicit WorkerContext(ShieldsSettingsOrigin value) : value(value) {}

  std::unique_ptr<Data> Clone() override {
    return std::make_unique<WorkerContext>(value);
  }

  const ShieldsSettingsOrigin value;
};

struct ShieldsSettingsOrigin::DocumentValues {
  ShieldsSettingsOrigin key;
  ShieldsSettingsOrigin opener;
};

struct ShieldsSettingsOrigin::NavigationCommitSettingsOrigin
    : content::NavigationHandleUserData<NavigationCommitSettingsOrigin> {
  explicit NavigationCommitSettingsOrigin(content::NavigationHandle& handle)
      : values(ForCommit(handle)) {}

  const DocumentValues values;
  NAVIGATION_HANDLE_USER_DATA_KEY_DECL();
};
NAVIGATION_HANDLE_USER_DATA_KEY_IMPL(
    ShieldsSettingsOrigin::NavigationCommitSettingsOrigin);

namespace {

// Stored with the service-worker version. Change the prefix if its format
// changes; registrations can outlive a browser update.
constexpr std::string_view kWorkerContextVersion = "1:";

class DocumentSettingsOrigin
    : public content::DocumentUserData<DocumentSettingsOrigin> {
 public:
  const ShieldsSettingsOrigin value;
  // Navigations that replace this document copy it.
  const ShieldsSettingsOrigin opener;

 private:
  friend content::DocumentUserData<DocumentSettingsOrigin>;

  // No public constructors to force going through static methods of
  // DocumentUserData (e.g. CreateForCurrentDocument).
  DocumentSettingsOrigin(content::RenderFrameHost* frame,
                         ShieldsSettingsOrigin value,
                         ShieldsSettingsOrigin opener)
      : DocumentUserData(frame), value(value), opener(opener) {}

  DOCUMENT_USER_DATA_KEY_DECL();
};
DOCUMENT_USER_DATA_KEY_IMPL(DocumentSettingsOrigin);

struct NavigationOpenerSettingsOrigin
    : content::NavigationHandleUserData<NavigationOpenerSettingsOrigin> {
  NavigationOpenerSettingsOrigin(content::NavigationHandle&,
                                 ShieldsSettingsOrigin opener)
      : opener(opener) {}
  const ShieldsSettingsOrigin opener;
  NAVIGATION_HANDLE_USER_DATA_KEY_DECL();
};
NAVIGATION_HANDLE_USER_DATA_KEY_IMPL(NavigationOpenerSettingsOrigin);

// Navigation entries can outlive the document and the page it inherited from.
struct NavigationEntrySettingsOrigin : base::SupportsUserData::Data {
  static constexpr char kKey = 0;

  std::unique_ptr<Data> Clone() override {
    auto clone = std::make_unique<NavigationEntrySettingsOrigin>();
    clone->value = value;
    clone->opener = opener;
    return clone;
  }

  // Unset only while session restore has restored the opener value but not
  // the key.
  std::optional<ShieldsSettingsOrigin> value;
  ShieldsSettingsOrigin opener;
};

NavigationEntrySettingsOrigin* GetEntryData(content::NavigationEntry* entry) {
  return static_cast<NavigationEntrySettingsOrigin*>(
      entry->GetUserData(&NavigationEntrySettingsOrigin::kKey));
}

const NavigationEntrySettingsOrigin* GetSavedValues(
    content::NavigationEntry* entry) {
  const auto* data = entry ? GetEntryData(entry) : nullptr;
  return data && data->value ? data : nullptr;
}

// An origin is a key when it is not opaque and a non-privileged renderer may
// navigate to its scheme. That excludes, for example, chrome:// pages.
bool IsKey(const url::Origin& origin) {
  return !origin.opaque() &&
         content::ChildProcessSecurityPolicy::GetInstance()->IsWebSafeScheme(
             origin.scheme());
}

bool ShouldTrack(content::NavigationHandle* handle) {
  return handle->IsInOutermostMainFrame() && !handle->IsSameDocument() &&
         !handle->IsPageActivation();
}

void SetForDocument(content::RenderFrameHost* render_frame_host,
                    ShieldsSettingsOrigin value,
                    ShieldsSettingsOrigin opener) {
  if (DocumentSettingsOrigin::GetForCurrentDocument(render_frame_host)) {
    DocumentSettingsOrigin::DeleteForCurrentDocument(render_frame_host);
  }
  DocumentSettingsOrigin::CreateForCurrentDocument(render_frame_host, value,
                                                   opener);
}

// Returns the key of the page whose frame started `handle`. Used for the first
// navigation of a tab opened from a link with a middle click or a modifier
// key: Chrome creates that navigation before DidOpenRequestedURL gives the
// tab's initial empty document its values, and Android never calls
// DidOpenRequestedURL for such a tab. The frame still exists, because the tab
// is created while handling that frame's OpenURL request.
ShieldsSettingsOrigin KeyOfInitiatorPage(content::NavigationHandle& handle) {
  const auto& frame_token = handle.GetInitiatorFrameToken();
  if (!frame_token) {
    return ShieldsSettingsOrigin();
  }
  auto* initiator = content::RenderFrameHost::FromFrameToken(
      content::GlobalRenderFrameHostToken(handle.GetInitiatorProcessId(),
                                          *frame_token));
  return initiator ? ShieldsSettingsOrigin::ForFrame(*initiator)
                   : ShieldsSettingsOrigin();
}

}  // namespace

// Each value is saved under its own key as an origin URL, or the opaque
// origin's serialization for the profile defaults. The session builder drops
// empty values, so the defaults need their own value to be restored. The format
// is unversioned, and saved sessions outlive browser updates. If the format
// changes, add a version marker and keep restoring this format.
class ShieldsSettingsOrigin::SessionHandler
    : public sessions::ExtendedInfoHandler {
 public:
  enum class SessionField { kKey, kOpener };

  explicit SessionHandler(SessionField field) : field_(field) {}

  std::string GetExtendedInfo(content::NavigationEntry* entry) const override {
    const auto* data = GetSavedValues(entry);
    if (!data) {
      return std::string();
    }
    const ShieldsSettingsOrigin& value =
        field_ == SessionField::kKey ? *data->value : data->opener;
    const GURL& url = value.GetURL();
    return url.is_empty() ? url::Origin().Serialize() : url.spec();
  }

  void RestoreExtendedInfo(const std::string& info,
                           content::NavigationEntry* entry) override {
    ShieldsSettingsOrigin value;
    if (info != url::Origin().Serialize()) {
      const auto origin = url::Origin::Create(GURL(info));
      if (!IsKey(origin) || origin.GetURL().spec() != info) {
        return;
      }
      value = ShieldsSettingsOrigin(origin);
    }
    auto* data = GetEntryData(entry);
    if (!data) {
      auto created = std::make_unique<NavigationEntrySettingsOrigin>();
      data = created.get();
      entry->SetUserData(&NavigationEntrySettingsOrigin::kKey,
                         std::move(created));
    }
    if (field_ == SessionField::kKey) {
      data->value = value;
    } else {
      data->opener = value;
    }
  }

 private:
  const SessionField field_;
};

// static
void ShieldsSettingsOrigin::RegisterSessionHandler() {
  auto* driver = sessions::ContentSerializedNavigationDriver::GetInstance();
  driver->RegisterExtendedInfoHandler(
      kShieldsSettingsOriginSessionKey,
      std::make_unique<SessionHandler>(SessionHandler::SessionField::kKey));
  driver->RegisterExtendedInfoHandler(
      kShieldsSettingsOriginOpenerSessionKey,
      std::make_unique<SessionHandler>(SessionHandler::SessionField::kOpener));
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
  return ForUrl(main->GetLastCommittedURL(), ShieldsSettingsOrigin());
}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForCommittingDocument(
    content::NavigationHandle& handle) {
  CHECK(ShouldTrack(&handle));
  CHECK(handle.IsWaitingToCommit() || handle.HasCommitted());
  return GetOrCreateCommitValues(handle).key;
}

// static
std::optional<ShieldsSettingsOrigin> ShieldsSettingsOrigin::ForURLLoaderFactory(
    content::RenderFrameHost* frame,
    content::ContentBrowserClient::URLLoaderFactoryType type,
    content::NavigationHandle* committing_document,
    const base::SupportsUserData::Data* worker_context) {
  using FactoryType = content::ContentBrowserClient::URLLoaderFactoryType;
  switch (type) {
    case FactoryType::kDocumentSubResource:
      if (committing_document && ShouldTrack(committing_document)) {
        return ForCommittingDocument(*committing_document);
      }
      return frame ? ForFrame(*frame) : ShieldsSettingsOrigin();
    case FactoryType::kWorkerMainResource:
    case FactoryType::kWorkerSubResource:
    case FactoryType::kServiceWorkerScript:
    case FactoryType::kServiceWorkerSubResource:
      if (worker_context) {
        return ForWorkerContext(worker_context);
      }
      return frame ? ForFrame(*frame) : ShieldsSettingsOrigin();
    case FactoryType::kNavigation:
    case FactoryType::kDownload:
    case FactoryType::kPrefetch:
    case FactoryType::kDevTools:
    case FactoryType::kEarlyHints:
      return std::nullopt;
  }
  NOTREACHED();
}

// static
std::unique_ptr<base::SupportsUserData::Data>
ShieldsSettingsOrigin::CaptureWorkerContext(content::RenderFrameHost* creator) {
  return std::make_unique<WorkerContext>(creator ? ForFrame(*creator)
                                                 : ShieldsSettingsOrigin());
}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForWorkerContext(
    const base::SupportsUserData::Data* context) {
  return context ? static_cast<const WorkerContext*>(context)->value
                 : ShieldsSettingsOrigin();
}

// static
std::string ShieldsSettingsOrigin::SerializeWorkerContext(
    const base::SupportsUserData::Data* context) {
  const auto key = ForWorkerContext(context);
  return base::StrCat({kWorkerContextVersion,
                       key.GetURL().is_empty() ? "null" : key.GetURL().spec()});
}

// static
std::unique_ptr<base::SupportsUserData::Data>
ShieldsSettingsOrigin::RestoreWorkerContext(std::string_view serialized) {
  if (!serialized.starts_with(kWorkerContextVersion)) {
    return CaptureWorkerContext(nullptr);
  }
  serialized.remove_prefix(kWorkerContextVersion.size());
  const auto origin = url::Origin::Create(GURL(serialized));
  // "null" explicitly records defaults. A stored site must be a canonical
  // origin URL, with no path, credentials, query or fragment.
  const auto key = IsKey(origin) && origin.GetURL().spec() == serialized
                       ? ShieldsSettingsOrigin(origin)
                       : ShieldsSettingsOrigin();
  return std::make_unique<WorkerContext>(key);
}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForRequest(
    const network::ResourceRequest& request,
    const content::GlobalRenderFrameHostToken& frame_token,
    base::optional_ref<const ShieldsSettingsOrigin> factory_origin) {
  // ResourceType is not a navigation test: WebSockets leave it unset, and a
  // service worker fetching a navigation keeps its kMainFrame resource type.
  if (request.trusted_params &&
      request.trusted_params->isolation_info.IsMainFrameRequest()) {
    return ForUrl(request.url, ShieldsSettingsOrigin());
  }
  if (factory_origin) {
    return *factory_origin;
  }
  if (auto* frame = content::RenderFrameHost::FromFrameToken(frame_token)) {
    return ForFrame(*frame);
  }
  return ShieldsSettingsOrigin();
}

ShieldsSettingsOrigin ShieldsSettingsOrigin::ForRedirect(
    const network::ResourceRequest& request) const {
  if (request.trusted_params &&
      request.trusted_params->isolation_info.IsMainFrameRequest()) {
    return ForUrl(request.url, ShieldsSettingsOrigin());
  }
  return *this;
}

// static
void ShieldsSettingsOrigin::SetForNewWindow(ObserverPassKey,
                                            content::WebContents* new_contents,
                                            content::RenderFrameHost* opener,
                                            bool renderer_initiated) {
  // The initial empty document never commits, so it gets its values here. Any
  // document the window has already committed got its values at commit.
  if (!new_contents->GetController().IsInitialBlankNavigation()) {
    return;
  }
  const ShieldsSettingsOrigin value =
      renderer_initiated ? ForFrame(*opener) : ShieldsSettingsOrigin();
  SetForDocument(new_contents->GetPrimaryMainFrame(), value, value);
}

// static
void ShieldsSettingsOrigin::OnNavigationCreated(
    ObserverPassKey,
    content::NavigationHandle& handle,
    content::RenderFrameHost& current_frame_host) {
  // Whether the navigation is a page activation is not known yet. Activations
  // never use the value.
  if (!handle.IsInOutermostMainFrame() || handle.IsSameDocument()) {
    return;
  }
  // A navigation, whoever started it, copies the value of the tab's current
  // document. `ForCommit()` drops it if Chromium moves the tab to a new
  // browsing context group because of the navigation's page transition.
  ShieldsSettingsOrigin opener;
  if (const auto* data =
          DocumentSettingsOrigin::GetForCurrentDocument(&current_frame_host)) {
    opener = data->opener;
  } else if (handle.IsRendererInitiated() &&
             current_frame_host.GetController().IsInitialBlankNavigation()) {
    // A tab opened from a link that is still on its initial empty document has
    // no values if DidOpenRequestedURL hasn't run, as on Android. Like
    // `SetForNewWindow()`, it gets the key of the page that opened it only if
    // that page opened it; the browser opening it from a context menu doesn't.
    opener = KeyOfInitiatorPage(handle);
    SetForDocument(&current_frame_host, opener, opener);
  }
  NavigationOpenerSettingsOrigin::CreateForNavigationHandle(handle, opener);
}

// static
void ShieldsSettingsOrigin::OnReadyToCommitNavigation(
    ObserverPassKey,
    content::NavigationHandle* handle) {
  if (!ShouldTrack(handle)) {
    return;
  }
  const DocumentValues& values = GetOrCreateCommitValues(*handle);
  // A new RenderFrameHost keeps document data set before it commits, so the
  // new document has its values before it can make requests. A reused
  // RenderFrameHost still hosts the current document, which keeps its own
  // values until `OnNavigationFinished()`. From ReadyToCommit on, the previous
  // RenderFrameHost id no longer changes.
  content::RenderFrameHost* render_frame_host = handle->GetRenderFrameHost();
  if (render_frame_host && render_frame_host->GetGlobalId() !=
                               handle->GetPreviousRenderFrameHostId()) {
    SetForDocument(render_frame_host, values.key, values.opener);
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
  // The document already has values if they were set while pending commit,
  // or if the commit kept the initial empty document of a new window.
  if (!DocumentSettingsOrigin::GetForCurrentDocument(render_frame_host)) {
    const DocumentValues& values = GetOrCreateCommitValues(*handle);
    DocumentSettingsOrigin::CreateForCurrentDocument(render_frame_host,
                                                     values.key, values.opener);
  }
  auto& controller = render_frame_host->GetController();
  auto* entry = controller.GetLastCommittedEntry();
  const auto* document =
      DocumentSettingsOrigin::GetForCurrentDocument(render_frame_host);
  const auto* prior = GetSavedValues(entry);
  // Every value, including the defaults, is session data.
  const bool session_data_changed =
      !prior || prior->value->GetURL() != document->value.GetURL() ||
      prior->opener.GetURL() != document->opener.GetURL();
  auto data = std::make_unique<NavigationEntrySettingsOrigin>();
  data->value = document->value;
  data->opener = document->opener;
  entry->SetUserData(&NavigationEntrySettingsOrigin::kKey, std::move(data));
  // The session service already serialized the entry at
  // NavigationEntryCommitted.
  if (session_data_changed) {
    controller.NotifyEntryChanged(entry);
  }
}

ShieldsSettingsOrigin::ShieldsSettingsOrigin(const url::Origin& origin)
    : url_(origin.GetURL()) {}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForUrl(
    const GURL& url,
    const ShieldsSettingsOrigin& opener) {
  const auto origin = url::Origin::Create(url);
  return IsKey(origin) ? ShieldsSettingsOrigin(origin) : opener;
}

// static
ShieldsSettingsOrigin::DocumentValues ShieldsSettingsOrigin::ForCommit(
    content::NavigationHandle& handle) {
  // Back/Forward, reloads, and session restore return to an entry that already
  // has its document's values. A server redirect commits a different URL in
  // the same entry, so only the opener value still applies.
  if (const auto* saved = GetSavedValues(handle.GetNavigationEntry())) {
    return {handle.WasServerRedirect() ? ForUrl(handle.GetURL(), saved->opener)
                                       : *saved->value,
            saved->opener};
  }
  // `OnNavigationCreated()` records the opener value for every outermost
  // main-frame navigation, so it is missing only if the embedder did not call
  // it.
  const auto* data =
      NavigationOpenerSettingsOrigin::GetForNavigationHandle(handle);
  if (!data) {
    CHECK_IS_TEST();
    return {ForUrl(handle.GetURL(), ShieldsSettingsOrigin()),
            ShieldsSettingsOrigin()};
  }
  // A typed, bookmark or search navigation that Chromium moves to a new
  // browsing context group has no opener value.
  const ShieldsSettingsOrigin opener =
      handle.BrowsingInstanceSwappedForPageTransition()
          ? ShieldsSettingsOrigin()
          : data->opener;
  return {ForUrl(handle.GetURL(), opener), opener};
}

// static
const ShieldsSettingsOrigin::DocumentValues&
ShieldsSettingsOrigin::GetOrCreateCommitValues(
    content::NavigationHandle& handle) {
  return NavigationCommitSettingsOrigin::GetOrCreateForNavigationHandle(handle)
      ->values;
}

}  // namespace brave_shields
