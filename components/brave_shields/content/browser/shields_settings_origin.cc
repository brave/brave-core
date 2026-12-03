/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include <memory>
#include <string>

#include "base/supports_user_data.h"
#include "components/sessions/content/content_serialized_navigation_driver.h"
#include "components/sessions/content/extended_info_handler.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {

namespace {

constexpr char kDocumentSessionKey[] = "brave_shields_settings_origin";
constexpr char kOpenerSessionKey[] = "brave_shields_opener_settings_origin";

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

// The key of the page that opened this window, which documents with an opaque
// origin use. It is never set to the profile defaults.
class OpenerSettingsOrigin
    : public content::WebContentsUserData<OpenerSettingsOrigin> {
 public:
  const ShieldsSettingsOrigin value;

 private:
  OpenerSettingsOrigin(content::WebContents* contents,
                       ShieldsSettingsOrigin origin)
      : WebContentsUserData(*contents), value(origin) {}

  friend content::WebContentsUserData<OpenerSettingsOrigin>;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};
WEB_CONTENTS_USER_DATA_KEY_IMPL(OpenerSettingsOrigin);

// Navigation entries can outlive the document and the opener. Each entry keeps
// the key of its document and the window's opener key.
struct EntrySettingsOrigin : base::SupportsUserData::Data {
  explicit EntrySettingsOrigin(ShieldsSettingsOrigin origin) : value(origin) {}

  std::unique_ptr<Data> Clone() override {
    return std::make_unique<EntrySettingsOrigin>(value);
  }

  const ShieldsSettingsOrigin value;
};

const ShieldsSettingsOrigin* GetEntryValue(content::NavigationEntry* entry,
                                           const char* key) {
  const auto* data =
      entry ? static_cast<const EntrySettingsOrigin*>(entry->GetUserData(key))
            : nullptr;
  return data ? &data->value : nullptr;
}

// Stores `value` on `entry` and returns whether the session data changed.
bool SetEntryValue(content::NavigationEntry* entry,
                   const char* key,
                   ShieldsSettingsOrigin value) {
  const auto* prior = GetEntryValue(entry, key);
  const bool changed =
      prior ? prior->GetURL() != value.GetURL() : !value.GetURL().is_empty();
  entry->SetUserData(key, std::make_unique<EntrySettingsOrigin>(value));
  return changed;
}

// A server redirect commits a different URL in the same entry, so the entry's
// saved key belongs to the URL it redirected from.
const ShieldsSettingsOrigin* GetSavedValue(content::NavigationHandle& handle) {
  return handle.WasServerRedirect()
             ? nullptr
             : GetEntryValue(handle.GetNavigationEntry(), kDocumentSessionKey);
}

// Returns the opener key of the window, or of the entry being restored when
// the window lost it to a browser restart. Returns defaults without an opener.
ShieldsSettingsOrigin GetOpenerValue(content::WebContents* contents,
                                     content::NavigationEntry* entry) {
  if (const auto* data = OpenerSettingsOrigin::FromWebContents(contents)) {
    return data->value;
  }
  const auto* saved = GetEntryValue(entry, kOpenerSessionKey);
  return saved ? *saved : ShieldsSettingsOrigin();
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

// Only origins are session data. An absent field selects the profile
// defaults. The stored value is an unversioned origin URL, and saved sessions
// outlive browser updates. If the format changes, add a version marker and
// keep restoring this format.
class ShieldsSettingsOrigin::SessionHandler
    : public sessions::ExtendedInfoHandler {
 public:
  explicit SessionHandler(const char* key) : key_(key) {}

  std::string GetExtendedInfo(content::NavigationEntry* entry) const override {
    const auto* value = GetEntryValue(entry, key_);
    return value ? value->GetURL().spec() : std::string();
  }

  void RestoreExtendedInfo(const std::string& info,
                           content::NavigationEntry* entry) override {
    const auto origin = url::Origin::Create(GURL(info));
    if (!origin.opaque() && origin.GetURL().spec() == info) {
      SetEntryValue(entry, key_, ShieldsSettingsOrigin(origin));
    }
  }

 private:
  const char* const key_;
};

void ShieldsSettingsOrigin::RegisterSessionHandler() {
  auto* driver = sessions::ContentSerializedNavigationDriver::GetInstance();
  driver->RegisterExtendedInfoHandler(
      kDocumentSessionKey,
      std::make_unique<SessionHandler>(kDocumentSessionKey));
  driver->RegisterExtendedInfoHandler(
      kOpenerSessionKey, std::make_unique<SessionHandler>(kOpenerSessionKey));
}

ShieldsSettingsOrigin::ShieldsSettingsOrigin(const url::Origin& origin)
    : url_(origin.GetURL()) {}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForFrame(
    content::RenderFrameHost& frame) {
  auto* main = frame.GetOutermostMainFrame();
  if (const auto* data = DocumentSettingsOrigin::GetForCurrentDocument(main)) {
    return data->value;
  }
  const auto origin = url::Origin::Create(main->GetLastCommittedURL());
  if (!origin.opaque()) {
    return ShieldsSettingsOrigin(origin);
  }
  return GetOpenerValue(content::WebContents::FromRenderFrameHost(main),
                        nullptr);
}

// static
ShieldsSettingsOrigin ShieldsSettingsOrigin::ForCommit(
    content::NavigationHandle& handle) {
  if (const auto* saved = GetSavedValue(handle)) {
    return *saved;
  }
  const auto origin = url::Origin::Create(handle.GetURL());
  if (!origin.opaque()) {
    return ShieldsSettingsOrigin(origin);
  }
  // A navigation that no document started, such as one typed in the address
  // bar, has no opener.
  if (!handle.IsRendererInitiated() && !handle.GetInitiatorOrigin()) {
    return ShieldsSettingsOrigin();
  }
  return GetOpenerValue(handle.GetWebContents(), handle.GetNavigationEntry());
}

// static
void ShieldsSettingsOrigin::SetForNewWindow(content::WebContents* new_contents,
                                            content::RenderFrameHost* opener) {
  // The opener's key already follows its own opener chain.
  const ShieldsSettingsOrigin value = ForFrame(*opener);
  if (!value.GetURL().is_empty() &&
      !OpenerSettingsOrigin::FromWebContents(new_contents)) {
    OpenerSettingsOrigin::CreateForWebContents(new_contents, value);
  }
  // The initial empty document never commits, so it gets its value here. A
  // document that has already committed keeps its own value.
  if (new_contents->GetController().IsInitialBlankNavigation()) {
    SetForDocument(new_contents->GetPrimaryMainFrame(), value);
  }
}

// static
void ShieldsSettingsOrigin::OnReadyToCommitNavigation(
    content::NavigationHandle* handle) {
  if (!ShouldTrack(handle)) {
    return;
  }
  // A new RenderFrameHost keeps document data set while it is pending commit,
  // so the new document has its value before it can make requests. A reused
  // RenderFrameHost still hosts the current document, which keeps its own
  // value until `OnNavigationFinished()`.
  content::RenderFrameHost* render_frame_host = handle->GetRenderFrameHost();
  if (render_frame_host &&
      render_frame_host->IsInLifecycleState(
          content::RenderFrameHost::LifecycleState::kPendingCommit)) {
    SetForDocument(render_frame_host, ForCommit(*handle));
  }
}

// static
void ShieldsSettingsOrigin::OnNavigationFinished(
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
  auto* contents = handle->GetWebContents();
  auto& controller = contents->GetController();
  auto* entry = controller.GetLastCommittedEntry();
  // A window restored after a browser restart gets its opener key back from
  // the restored entry.
  const ShieldsSettingsOrigin opener = GetOpenerValue(contents, entry);
  if (!opener.GetURL().is_empty() &&
      !OpenerSettingsOrigin::FromWebContents(contents)) {
    OpenerSettingsOrigin::CreateForWebContents(contents, opener);
  }
  bool session_data_changed = SetEntryValue(
      entry, kDocumentSessionKey,
      DocumentSettingsOrigin::GetForCurrentDocument(render_frame_host)->value);
  if (!opener.GetURL().is_empty()) {
    session_data_changed |= SetEntryValue(entry, kOpenerSessionKey, opener);
  }
  // The session service already serialized the entry at
  // NavigationEntryCommitted.
  if (session_data_changed) {
    controller.NotifyEntryChanged(entry);
  }
}

}  // namespace brave_shields
