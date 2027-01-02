// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_PAGE_HANDLER_BRIDGE_H_
#define BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_PAGE_HANDLER_BRIDGE_H_

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Browser-side handler for brave://recap actions (see brave_recap.mojom)
NS_SWIFT_NAME(BraveRecapPageHandler)
@protocol BraveRecapPageHandlerBridge
@required

/// Handle an external link the user taps in brave://recap
- (void)openTab:(NSURL*)url;

@end

NS_ASSUME_NONNULL_END

#endif  // BRAVE_IOS_BROWSER_UI_WEBUI_BRAVE_RECAP_BRAVE_RECAP_PAGE_HANDLER_BRIDGE_H_
