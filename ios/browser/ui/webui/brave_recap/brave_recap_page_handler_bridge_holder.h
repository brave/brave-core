// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_PAGE_HANDLER_BRIDGE_HOLDER_H_
#define BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_PAGE_HANDLER_BRIDGE_HOLDER_H_

#include "ios/web/public/web_state_user_data.h"

@protocol BraveRecapPageHandlerBridge;

namespace brave_recap {

class PageHandlerBridgeHolder
    : public web::WebStateUserData<PageHandlerBridgeHolder> {
 public:
  void SetBridge(id<BraveRecapPageHandlerBridge> bridge) { bridge_ = bridge; }
  id<BraveRecapPageHandlerBridge> bridge() { return bridge_; }

 private:
  explicit PageHandlerBridgeHolder(web::WebState*);
  friend class web::WebStateUserData<PageHandlerBridgeHolder>;
  __weak id<BraveRecapPageHandlerBridge> bridge_ = nullptr;
};

}  // namespace brave_recap

#endif  // BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_PAGE_HANDLER_BRIDGE_HOLDER_H_
