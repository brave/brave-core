// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_RENDERER_ANDROID_WEB_STORE_LAYOUT_OBSERVER_H_
#define BRAVE_RENDERER_ANDROID_WEB_STORE_LAYOUT_OBSERVER_H_

#include "content/public/renderer/render_frame_observer.h"

// The Chrome Web Store has no mobile layout; with the desktop UA the browser
// sends it, its pages are ~1280px wide. Restyles them to fit a phone.
class WebStoreLayoutObserver : public content::RenderFrameObserver {
 public:
  explicit WebStoreLayoutObserver(content::RenderFrame* render_frame);
  WebStoreLayoutObserver(const WebStoreLayoutObserver&) = delete;
  WebStoreLayoutObserver& operator=(const WebStoreLayoutObserver&) = delete;
  ~WebStoreLayoutObserver() override;

  // content::RenderFrameObserver:
  void DidCreateDocumentElement() override;
  void OnDestruct() override;
};

#endif  // BRAVE_RENDERER_ANDROID_WEB_STORE_LAYOUT_OBSERVER_H_
