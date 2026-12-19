/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/supports_user_data.h"
#include "base/types/optional_ref.h"
#include "base/types/pass_key.h"
#include "content/public/browser/content_browser_client.h"
#include "url/gurl.h"

namespace network {
struct ResourceRequest;
}

namespace url {
class Origin;
}

namespace content {
struct GlobalRenderFrameHostToken;
class NavigationHandle;
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace brave_shields {

class BraveShieldsWebContentsObserver;

// The session data keys under which each NavigationEntry's key and opener
// value are saved.
inline constexpr char kShieldsSettingsOriginSessionKey[] =
    "brave_shields_settings_origin";
inline constexpr char kShieldsSettingsOriginOpenerSessionKey[] =
    "brave_shields_settings_origin_opener";

// A snapshot of the site whose Shields settings apply. An empty settings URL
// selects the profile defaults. Callers cannot supply a candidate origin.
//
// A top-level document's key is its URL's origin when that origin is not
// opaque and has a scheme a non-privileged renderer may navigate to.
// Otherwise it is the opener value its navigation recorded:
// - a new window's initial empty document records the key of its opener's
//   outermost page;
// - a navigation copies the value of the document it replaces, whoever
//   started it;
// - a typed, bookmark or search navigation that Chromium moves to a new
//   browsing context group records none, so the profile defaults apply.
// Both values are fixed for the document's lifetime and saved on its
// NavigationEntry, so history navigations and session restore return to them.
class ShieldsSettingsOrigin {
 public:
  ShieldsSettingsOrigin() = default;

  // Registers the extended-info handlers for kShieldsSettingsOriginSessionKey
  // and kShieldsSettingsOriginOpenerSessionKey. Call once from
  // PreBrowserStart(), before saving or restoring sessions. Registering either
  // key twice DCHECKs.
  static void RegisterSessionHandler();

  // Returns the key of the outermost page that contains `frame`.
  static ShieldsSettingsOrigin ForFrame(content::RenderFrameHost& frame);

  // Returns the fixed key for the document `handle` is committing. Call from
  // ReadyToCommit onward for outermost main-frame cross-document navigations,
  // excluding page activations. May precede our ReadyToCommit observer.
  static ShieldsSettingsOrigin ForCommittingDocument(
      content::NavigationHandle& handle);

  // Captures a document or worker factory's key before its owning frame can
  // navigate or disappear. Navigation factories have no fixed key. A document
  // factory created during commit uses that navigation, including when it
  // reuses the outgoing document's RenderFrameHost.
  static std::optional<ShieldsSettingsOrigin> ForURLLoaderFactory(
      content::RenderFrameHost* frame,
      content::ContentBrowserClient::URLLoaderFactoryType type,
      content::NavigationHandle* committing_document = nullptr,
      const base::SupportsUserData::Data* worker_context = nullptr);

  // Captures the creator's key for a worker's lifetime. Content carries this
  // opaque data through worker factories and WebSocket connectors. Cloning it
  // preserves the key when a worker creates another worker or restarts.
  static std::unique_ptr<base::SupportsUserData::Data> CaptureWorkerContext(
      content::RenderFrameHost* creator);

  // Reads only context produced by CaptureWorkerContext() or its Clone().
  static ShieldsSettingsOrigin ForWorkerContext(
      const base::SupportsUserData::Data* context);

  // The versioned storage representation is an origin URL or explicit
  // defaults. Missing, malformed and unknown-version records restore defaults.
  static std::string SerializeWorkerContext(
      const base::SupportsUserData::Data* context);
  static std::unique_ptr<base::SupportsUserData::Data> RestoreWorkerContext(
      std::string_view serialized);

  // Captures the key for a network request. Main-frame navigations use the
  // current destination. Other requests use their factory's captured key,
  // including an empty key, or the owning frame's key. A frameless request
  // without captured context uses defaults. Isolation origins, initiators and
  // opaque precursors are never substitutes for a missing key.
  static ShieldsSettingsOrigin ForRequest(
      const network::ResourceRequest& request,
      const content::GlobalRenderFrameHostToken& frame_token,
      base::optional_ref<const ShieldsSettingsOrigin> factory_origin =
          std::nullopt);

  // A top-level navigation uses each hop's destination; all other requests
  // retain the captured key through redirects.
  ShieldsSettingsOrigin ForRedirect(
      const network::ResourceRequest& request) const;

  // Returns the origin URL to pass to Shields settings lookups. An empty URL
  // means the profile defaults apply.
  const GURL& GetURL() const { return url_; }

  // Lifecycle hooks. Only BraveShieldsWebContentsObserver can capture opener
  // values or install document values.
  using ObserverPassKey = base::PassKey<BraveShieldsWebContentsObserver>;

  // Gives a new tab's initial empty document the opener page's key as its key
  // and opener value. That document never commits, so `ForCommit()` never
  // runs for it. A tab the browser opened, such as from a context menu, has no
  // opener value. Called from DidOpenRequestedURL, which Android doesn't call
  // for a tab opened from a link with a middle click or a modifier key.
  static void SetForNewWindow(ObserverPassKey,
                              content::WebContents* new_contents,
                              content::RenderFrameHost* opener,
                              bool renderer_initiated);

  // Records the navigation's opener value when it is created, while
  // `current_frame_host` still hosts the document that was current then. For
  // the first navigation of a tab opened from a link, which is created before
  // `SetForNewWindow()` runs, if that runs at all, this is the key of the page
  // it was opened from, which also becomes the initial empty document's key
  // and opener value.
  // Called from ContentBrowserClient::OnNavigationCreated.
  static void OnNavigationCreated(ObserverPassKey,
                                  content::NavigationHandle& handle,
                                  content::RenderFrameHost& current_frame_host);

  // Caches the committing document's values on the navigation and installs
  // them on a new RenderFrameHost before its document can make requests.
  static void OnReadyToCommitNavigation(ObserverPassKey,
                                        content::NavigationHandle* handle);

  // Sets the values when the commit reused the RenderFrameHost, and saves
  // them on the document's NavigationEntry for history and session restore.
  static void OnNavigationFinished(ObserverPassKey,
                                   content::NavigationHandle* handle);

 private:
  // Saves each NavigationEntry's key and opener value in its session data and
  // restores them, so session restore after a browser restart keeps them.
  class SessionHandler;

  class WorkerContext;

  // A document's key and its navigation's opener value.
  struct DocumentValues;

  // The immutable commit values stored on a NavigationHandle.
  struct NavigationCommitSettingsOrigin;

  // Takes `origin` as is. Callers check that it can be a key.
  explicit ShieldsSettingsOrigin(const url::Origin& origin);

  // Returns the key of a document at `url` whose navigation recorded
  // `opener`.
  static ShieldsSettingsOrigin ForUrl(const GURL& url,
                                      const ShieldsSettingsOrigin& opener);

  // Returns the values for the document `handle` commits: the ones saved on
  // its NavigationEntry, otherwise the key for its URL and the opener value
  // `OnNavigationCreated()` recorded, unless the navigation ends it.
  static DocumentValues ForCommit(content::NavigationHandle& handle);

  // Returns the navigation-owned snapshot, computing it once on first use.
  static const DocumentValues& GetOrCreateCommitValues(
      content::NavigationHandle& handle);

  GURL url_;
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_
