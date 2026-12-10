/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_EXTENSIONS_ANDROID_WEB_STORE_DESKTOP_MODE_TAB_HELPER_H_
#define BRAVE_BROWSER_EXTENSIONS_ANDROID_WEB_STORE_DESKTOP_MODE_TAB_HELPER_H_

#include <memory>

#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"

namespace blink::web_pref {
struct WebPreferences;
}  // namespace blink::web_pref

namespace content {
class NavigationHandle;
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace extensions {

// The Chrome Web Store only offers installs to desktop UAs, so this requests
// it in desktop mode, as the "Desktop site" menu item would. The UA can only be
// chosen when a navigation starts, so this covers navigations that start at the
// store or its known aliases, not ones that redirect into it. It also relabels
// the store's "Chrome" buttons as "Brave".
class WebStoreDesktopModeTabHelper : public tabs::ContentsObservingTabFeature {
 public:
  // Returns null when Android extensions are not allowed.
  static std::unique_ptr<WebStoreDesktopModeTabHelper> MaybeCreate(
      tabs::TabInterface& tab);

  explicit WebStoreDesktopModeTabHelper(tabs::TabInterface& tab);
  ~WebStoreDesktopModeTabHelper() override;

  WebStoreDesktopModeTabHelper(const WebStoreDesktopModeTabHelper&) = delete;
  WebStoreDesktopModeTabHelper& operator=(const WebStoreDesktopModeTabHelper&) =
      delete;

  // content::WebContentsObserver:
  void DidStartNavigation(
      content::NavigationHandle* navigation_handle) override;
  void PrimaryMainDocumentElementAvailable() override;
};

// Keeps the store's mobile viewport, which desktop mode turns off. Returns
// whether `prefs` changed.
bool UpdateViewportMetaForWebStore(content::WebContents* web_contents,
                                   blink::web_pref::WebPreferences* prefs);

}  // namespace extensions

#endif  // BRAVE_BROWSER_EXTENSIONS_ANDROID_WEB_STORE_DESKTOP_MODE_TAB_HELPER_H_
