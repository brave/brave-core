/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_

#include <optional>

#include "base/types/optional_ref.h"
#include "content/public/browser/content_browser_client.h"
#include "url/gurl.h"

namespace network {
struct ResourceRequest;
}  // namespace network

namespace brave {
class BraveRequestInfo;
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

namespace net {
class IsolationInfo;
}

namespace brave_shields {

// A snapshot of the site whose Shields settings apply. An empty settings URL
// selects the profile defaults. Callers cannot supply a candidate origin.
class ShieldsSettingsOrigin {
 public:
  ShieldsSettingsOrigin() = default;
  static void RegisterSessionHandler();

  // Worker factories can be created without a frame, and their requests do
  // not always carry TrustedParams. Other factory types already get their
  // context from the request or frame.
  static bool UsesFactoryContext(
      content::ContentBrowserClient::URLLoaderFactoryType type);

  // Returns the key of the outermost page that contains `frame`.
  static ShieldsSettingsOrigin ForFrame(content::RenderFrameHost& frame);

  // An about:blank popup can retain its opening subframe's factory after
  // the subframe goes away. Copy the key while its outermost document exists.
  static std::optional<ShieldsSettingsOrigin> ForEmbeddedDocumentFactory(
      const content::GlobalRenderFrameHostToken& token,
      content::ContentBrowserClient::URLLoaderFactoryType type);

  // Returns the key for a network request before its first Shields lookup.
  // The request's trusted `IsolationInfo` is used, or `factory_info` for a
  // worker request without one when `factory_type` allows it. A main-frame
  // navigation, identified only by that isolation request type, uses its
  // top-frame origin. Any other request uses `document_key` when given, then
  // the outermost page of the frame named by `token`. A frameless request
  // uses the isolation top-frame origin. Missing or opaque origins select
  // the profile defaults.
  static ShieldsSettingsOrigin ForRequest(
      const network::ResourceRequest& request,
      const content::GlobalRenderFrameHostToken& token,
      std::optional<content::ContentBrowserClient::URLLoaderFactoryType>
          factory_type = std::nullopt,
      base::optional_ref<const net::IsolationInfo> factory_info = std::nullopt,
      base::optional_ref<const ShieldsSettingsOrigin> document_key =
          std::nullopt);

  // Subresources still belong to the original document after a redirect.
  // A main-frame redirect carries the next destination's isolation info.
  ShieldsSettingsOrigin ForRedirect(
      const network::ResourceRequest& request) const;

  // Returns the origin URL to pass to Shields settings lookups. An empty URL
  // means the profile defaults apply.
  const GURL& GetURL() const { return url_; }

 private:
  // Saves each document's key in its NavigationEntry's session data and
  // restores it, so session restore after a browser restart keeps the key.
  class SessionHandler;
  // Builds the key for each request from the request and its document.
  friend class brave::BraveRequestInfo;
  // The observer calls the lifecycle hooks below. Nothing else may write the
  // stored keys.
  friend class BraveShieldsWebContentsObserver;

  explicit ShieldsSettingsOrigin(const url::Origin& origin);

  // Returns the key for the isolation info's top-frame origin, or the profile
  // defaults when it is missing or opaque.
  static ShieldsSettingsOrigin ForIsolationInfo(const net::IsolationInfo& info);

  // Returns the key of the outermost main-frame document of the frame that
  // started `handle`, or the profile defaults when no frame started it. A
  // committed document whose URL origin is opaque uses this key.
  static ShieldsSettingsOrigin ForNavigationHandle(
      content::NavigationHandle& handle);

  // Returns the key for the document `handle` commits: the value saved on its
  // NavigationEntry, otherwise its URL's origin when that is not opaque,
  // otherwise the value `OnNavigationStarted()` captured.
  static ShieldsSettingsOrigin ForCommit(content::NavigationHandle& handle);

  // Gives a new tab's initial empty document the opener page's key. That
  // document never commits, so `ForCommit()` never runs for it. Called from
  // DidOpenRequestedURL.
  static void SetForNewWindow(content::WebContents* contents,
                              content::RenderFrameHost* opener);

  // Captures `ForNavigationHandle()` when the navigation starts, while the
  // frame that started it still exists.
  static void OnNavigationStarted(content::NavigationHandle* handle);

  // Sets the key on a new RenderFrameHost before its document can make
  // requests.
  static void OnReadyToCommitNavigation(content::NavigationHandle* handle);

  // Sets the key when the commit reused the RenderFrameHost, and saves the
  // document's key on its NavigationEntry for history and session restore.
  static void OnNavigationFinished(content::NavigationHandle* handle);

  GURL url_;
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_
