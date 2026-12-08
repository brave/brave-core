// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/background_web_contents/ios/background_web_state.h"

#include <utility>

#include "base/logging.h"
#include "ios/web/public/navigation/navigation_manager.h"
#include "ios/web/public/web_state.h"
#include "ui/base/page_transition_types.h"

namespace background_web_contents {

BackgroundWebState::BackgroundWebState(web::BrowserState* browser_state,
                                       const GURL& url,
                                       Delegate* delegate,
                                       WebStateCreatedCallback on_created)
    : delegate_(delegate), expected_url_(url) {
  web_state_ =
      web::WebState::Create(web::WebState::CreateParams(browser_state));
  std::move(on_created).Run(web_state_.get());
  observation_.Observe(web_state_.get());
  // As prerendering does: usable without being shown, and keeps its
  // WebContent process.
  web_state_->SetWebUsageEnabled(true);
  web_state_->SetKeepRenderProcessAlive(true);
  // Creates the WKWebView, which loading needs; it stays out of any window.
  web_state_->GetView();
  web::NavigationManager::WebLoadParams params(url);
  // Browser-initiated, like a bookmark: app-specific (WebUI) URLs only load
  // for typed, generated or bookmark navigations (crw_wk_navigation_handler).
  params.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  web_state_->GetNavigationManager()->LoadURLWithParams(params);
  web_state_->GetNavigationManager()->LoadIfNecessary();
}

BackgroundWebState::~BackgroundWebState() {
  delegate_ = nullptr;
  observation_.Reset();
}

void BackgroundWebState::PageLoaded(
    web::WebState* web_state,
    web::PageLoadCompletionStatus load_completion_status) {
  if (web_state->GetLastCommittedURL() != expected_url_) {
    DVLOG(1) << "BackgroundWebState: unexpected page "
             << web_state->GetLastCommittedURL();
    NotifyDestroyed(DestroyReason::kInvalidUrl);
  }
}

void BackgroundWebState::RenderProcessGone(web::WebState* web_state) {
  DVLOG(1) << "BackgroundWebState: WebContent process gone";
  NotifyDestroyed(DestroyReason::kRendererGone);
}

void BackgroundWebState::WebStateDestroyed(web::WebState* web_state) {
  observation_.Reset();
  NotifyDestroyed(DestroyReason::kClose);
}

void BackgroundWebState::NotifyDestroyed(DestroyReason reason) {
  if (auto* delegate = delegate_.get()) {
    delegate_ = nullptr;
    delegate->OnBackgroundContentsDestroyed(reason);
  }
}

}  // namespace background_web_contents
