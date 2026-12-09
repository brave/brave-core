/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_

#include "base/types/pass_key.h"
#include "url/gurl.h"

namespace url {
class Origin;
}

namespace content {
class NavigationHandle;
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace brave_shields {

class BraveShieldsWebContentsObserver;

// The session data key under which each NavigationEntry's key is saved.
inline constexpr char kShieldsSettingsOriginSessionKey[] =
    "brave_shields_settings_origin";

// A snapshot of the site whose Shields settings apply. An empty settings URL
// selects the profile defaults. Callers cannot supply a candidate origin.
class ShieldsSettingsOrigin {
 public:
  ShieldsSettingsOrigin() = default;
  static void RegisterSessionHandler();

  // Returns the key of the outermost page that contains `frame`.
  static ShieldsSettingsOrigin ForFrame(content::RenderFrameHost& frame);

  // Returns the origin URL to pass to Shields settings lookups. An empty URL
  // means the profile defaults apply.
  const GURL& GetURL() const { return url_; }

  // Lifecycle hooks. Only BraveShieldsWebContentsObserver can create the pass
  // key, so nothing else can write the stored keys.
  using ObserverPassKey = base::PassKey<BraveShieldsWebContentsObserver>;

  // Gives a new tab's initial empty document the opener page's key. That
  // document never commits, so `ForCommit()` never runs for it. Called from
  // DidOpenRequestedURL.
  static void SetForNewWindow(ObserverPassKey,
                              content::WebContents* new_contents,
                              content::RenderFrameHost* opener);

  // Captures `ForNavigationHandle()` when the navigation starts, while the
  // frame that started it still exists.
  static void OnNavigationStarted(ObserverPassKey,
                                  content::NavigationHandle* handle);

  // Sets the key on a new RenderFrameHost before its document can make
  // requests.
  static void OnReadyToCommitNavigation(ObserverPassKey,
                                        content::NavigationHandle* handle);

  // Sets the key when the commit reused the RenderFrameHost, and saves the
  // document's key on its NavigationEntry for history and session restore.
  static void OnNavigationFinished(ObserverPassKey,
                                   content::NavigationHandle* handle);

 private:
  // Saves each document's key in its NavigationEntry's session data and
  // restores it, so session restore after a browser restart keeps the key.
  class SessionHandler;

  // Uses `origin` as the key when it is an http or https origin. Any other
  // origin, such as a chrome:// page, has no site settings and selects the
  // profile defaults.
  explicit ShieldsSettingsOrigin(const url::Origin& origin);

  // Returns the key of the outermost main-frame document of the frame that
  // started `handle`, or the profile defaults when no frame started it. A
  // committed document whose URL origin is opaque uses this key.
  static ShieldsSettingsOrigin ForNavigationHandle(
      content::NavigationHandle& handle);

  // Returns the key for the document `handle` commits: the value saved on its
  // NavigationEntry, otherwise its URL's origin when that is not opaque,
  // otherwise the value `OnNavigationStarted()` captured.
  static ShieldsSettingsOrigin ForCommit(content::NavigationHandle& handle);

  GURL url_;
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SHIELDS_SETTINGS_ORIGIN_H_
