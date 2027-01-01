// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_BRAVE_NEWS_BRAVE_NEWS_SIDE_PANEL_WEB_VIEW_H_
#define BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_BRAVE_NEWS_BRAVE_NEWS_SIDE_PANEL_WEB_VIEW_H_

#include <memory>

#include "chrome/browser/ui/views/side_panel/side_panel_web_ui_view.h"
#include "ui/base/mojom/window_open_disposition.mojom-forward.h"
#include "ui/base/page_transition_types.h"

namespace content {
class RenderFrameHost;
class WebContents;
struct Referrer;
}  // namespace content

class BraveNewsUI;
class Profile;

class BraveNewsSidePanelWebView : public SidePanelWebUIViewT<BraveNewsUI> {
 public:
  static std::unique_ptr<views::View> CreateView(Profile* profile,
                                                 SidePanelEntryScope& scope);

  BraveNewsSidePanelWebView(
      SidePanelEntryScope& scope,
      std::unique_ptr<WebUIContentsWrapperT<BraveNewsUI>> contents_wrapper);
  BraveNewsSidePanelWebView(const BraveNewsSidePanelWebView&) = delete;
  BraveNewsSidePanelWebView& operator=(const BraveNewsSidePanelWebView&) =
      delete;
  ~BraveNewsSidePanelWebView() override;

  // SidePanelWebUIViewT:
  content::WebContents* AddNewContents(
      content::WebContents* source,
      std::unique_ptr<content::WebContents> new_contents,
      const GURL& target_url,
      ui::mojom::WindowOpenDisposition disposition,
      const blink::mojom::WindowFeatures& window_features,
      bool user_gesture,
      bool* was_blocked) override;

  content::WebContents* OpenURLFromTab(
      content::WebContents* source,
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override;

  // content::WebContentsObserver:
  // Records the opener for `AddNewContents`.
  void DidOpenRequestedURL(content::WebContents* new_contents,
                           content::RenderFrameHost* source_render_frame_host,
                           const GURL& url,
                           const content::Referrer& referrer,
                           ui::mojom::WindowOpenDisposition disposition,
                           ui::PageTransition transition,
                           bool started_from_context_menu,
                           bool renderer_initiated) override;
};

#endif  // BRAVE_BROWSER_UI_VIEWS_SIDE_PANEL_BRAVE_NEWS_BRAVE_NEWS_SIDE_PANEL_WEB_VIEW_H_
