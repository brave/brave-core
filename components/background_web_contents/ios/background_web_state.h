// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BACKGROUND_WEB_CONTENTS_IOS_BACKGROUND_WEB_STATE_H_
#define BRAVE_COMPONENTS_BACKGROUND_WEB_CONTENTS_IOS_BACKGROUND_WEB_STATE_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/background_web_contents/core/background_web_contents.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/web_state_observer.h"
#include "url/gurl.h"

namespace web {
class BrowserState;
}  // namespace web

namespace background_web_contents {

// BackgroundWebContents on iOS: a web::WebState that is never shown (its
// view is not put in a window), loading one URL. The page runs in its own
// WebContent process; losing that process, or the page leaving `url`,
// reports to the delegate.
class BackgroundWebState : public BackgroundWebContents,
                           public web::WebStateObserver {
 public:
  // Runs with the new WebState before it starts loading, e.g. to attach
  // user data the page's WebUI looks for.
  using WebStateCreatedCallback = base::OnceCallback<void(web::WebState*)>;

  BackgroundWebState(web::BrowserState* browser_state,
                     const GURL& url,
                     Delegate* delegate,
                     WebStateCreatedCallback on_created);
  BackgroundWebState(const BackgroundWebState&) = delete;
  BackgroundWebState& operator=(const BackgroundWebState&) = delete;
  ~BackgroundWebState() override;

  web::WebState* web_state() { return web_state_.get(); }

 private:
  // web::WebStateObserver:
  void PageLoaded(
      web::WebState* web_state,
      web::PageLoadCompletionStatus load_completion_status) override;
  void RenderProcessGone(web::WebState* web_state) override;
  void WebStateDestroyed(web::WebState* web_state) override;

  // `this` may be deleted by the delegate.
  void NotifyDestroyed(DestroyReason reason);

  raw_ptr<Delegate> delegate_;
  const GURL expected_url_;
  std::unique_ptr<web::WebState> web_state_;
  base::ScopedObservation<web::WebState, web::WebStateObserver> observation_{
      this};
};

}  // namespace background_web_contents

#endif  // BRAVE_COMPONENTS_BACKGROUND_WEB_CONTENTS_IOS_BACKGROUND_WEB_STATE_H_
