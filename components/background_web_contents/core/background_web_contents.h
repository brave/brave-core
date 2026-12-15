// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BACKGROUND_WEB_CONTENTS_CORE_BACKGROUND_WEB_CONTENTS_H_
#define BRAVE_COMPONENTS_BACKGROUND_WEB_CONTENTS_CORE_BACKGROUND_WEB_CONTENTS_H_

namespace background_web_contents {

// Abstract interface for a hidden background web environment that hosts
// compute workers (local AI models, the Zcash wallet core). Users talk only
// through this interface -- they never see WebContents, BrowserContext, or any
// content-layer type.
//
// Desktop and Android: implemented by BackgroundWebContentsImpl (content/).
// iOS: would be implemented by a WKWebView-based equivalent.
class BackgroundWebContents {
 public:
  enum class DestroyReason {
    kClose,         // window.close() or CloseContents
    kInvalidUrl,    // Navigated to an unexpected URL
    kRendererGone,  // Renderer process crashed or was killed
  };

  class Delegate {
   public:
    // Called when the background environment is destroyed unexpectedly
    // (renderer crash, window.close, invalid URL). The BackgroundWebContents
    // instance is invalid after this call.
    virtual void OnBackgroundContentsDestroyed(DestroyReason reason) = 0;

   protected:
    virtual ~Delegate() = default;
  };

  virtual ~BackgroundWebContents() = default;
};

}  // namespace background_web_contents

#endif  // BRAVE_COMPONENTS_BACKGROUND_WEB_CONTENTS_CORE_BACKGROUND_WEB_CONTENTS_H_
