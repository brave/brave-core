/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_TABS_PUBLIC_WEB_PANEL_MARKER_H_
#define BRAVE_BROWSER_UI_TABS_PUBLIC_WEB_PANEL_MARKER_H_

#include "content/public/browser/web_contents_user_data.h"

namespace content {
class WebContents;
}  // namespace content

// Attached to the WebContents of the sidebar web panel's tab, a pinned tab that
// isn't one of the user's pinned tabs. SharedPinnedTabService never tracks or
// mirrors it, and pinned tab reset never records a URL for it nor resets it.
// Lives here rather than in the sidebar, as the tab code can't depend on it.
//
// Attach this *before* the WebContents is inserted into any TabStripModel.
// Insertion notifies TabStripModelObservers (such as SharedPinnedTabService)
// synchronously, so attaching it only afterwards is already too late.
class WebPanelMarker : public content::WebContentsUserData<WebPanelMarker> {
 public:
  WebPanelMarker(const WebPanelMarker&) = delete;
  WebPanelMarker& operator=(const WebPanelMarker&) = delete;
  ~WebPanelMarker() override;

 private:
  explicit WebPanelMarker(content::WebContents* contents);

  friend WebContentsUserData;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

#endif  // BRAVE_BROWSER_UI_TABS_PUBLIC_WEB_PANEL_MARKER_H_
