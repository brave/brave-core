// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#import "brave/ios/browser/api/brave_shields/domain_block_interstitial.h"

#include "brave/ios/browser/brave_shields/domain_block/domain_block_error.h"
#include "brave/ios/browser/brave_shields/domain_block/domain_block_tab_storage.h"
#import "ios/web_view/internal/cwv_web_view_internal.h"
#import "net/base/apple/url_conversions.h"

@implementation BraveDomainBlockInterstitial

+ (NSError*)error {
  return brave_shields::CreateDomainBlockError();
}

+ (BOOL)isBypassedForURL:(NSURL*)URL inWebView:(CWVWebView*)webView {
  web::WebState* webState = webView.webState;
  if (!webState) {
    return NO;
  }
  auto* storage = brave_shields::DomainBlockTabStorage::FromWebState(webState);
  return storage && storage->IsDomainAllowed(net::GURLWithNSURL(URL));
}

@end
