// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_SIDE_PANEL_LINK_OPENER_H_
#define BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_SIDE_PANEL_LINK_OPENER_H_

#include <memory>

namespace blink::mojom {
class WindowFeatures;
}  // namespace blink::mojom

namespace content {
class RenderFrameHost;
class WebContents;
struct Referrer;
}  // namespace content

class BrowserWindowInterface;
class GURL;

// Opens new windows requested by a side panel WebUI (e.g. `target=_blank`
// links or `window.open()`) in the browser window while keeping the opening
// frame as the initiator. A destination-only browser navigation would send
// SameSite=Strict cookies and `Sec-Fetch-Site: none`.
namespace brave {

// Remembers the frame that created `new_contents`. Call from
// `WebContentsObserver::DidOpenRequestedURL`, which runs before
// `AddNewContents`.
void RecordSidePanelLinkOpener(content::WebContents* new_contents,
                               content::RenderFrameHost* opener,
                               const content::Referrer& referrer);

// Where `OpenSidePanelLinkContents` opens a link.
enum class SidePanelLinkTarget {
  // Navigate the active tab next to the side panel.
  kActiveTab,
  // Open a new foreground tab.
  kNewForegroundTab,
};

// Opens `new_contents` in `browser` at `target`. Returns the contents the link
// was opened in, or null.
content::WebContents* OpenSidePanelLinkContents(
    BrowserWindowInterface* browser,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    SidePanelLinkTarget target);

}  // namespace brave

#endif  // BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_SIDE_PANEL_LINK_OPENER_H_
