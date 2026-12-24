/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/ios/web_view/public/cwv_web_view_extras.h"

#include <algorithm>

#include "base/apple/foundation_util.h"
#include "base/json/json_writer.h"
#include "base/strings/sys_string_conversions.h"
#include "brave/ios/web_view/internal/cwv_favicon_status_internal.h"
#include "ios/web/common/user_agent.h"
#include "ios/web/js_messaging/java_script_feature_manager.h"
#include "ios/web/js_messaging/web_frame_internal.h"
#include "ios/web/js_messaging/web_view_js_utils.h"
#include "ios/web/public/download/crw_web_view_download.h"
#include "ios/web/public/favicon/favicon_status.h"
#include "ios/web/public/find_in_page/crw_find_interaction.h"
#include "ios/web/public/js_messaging/web_frames_manager.h"
#include "ios/web/public/navigation/navigation_item.h"
#include "ios/web/public/navigation/navigation_manager.h"
#include "ios/web/public/ui/crw_web_view_proxy.h"
#include "ios/web/public/web_state.h"
#include "ios/web/web_state/ui/crw_web_controller.h"
#include "ios/web/web_state/ui/wk_web_view_configuration_provider.h"
#include "ios/web/web_state/web_state_impl.h"
#include "ios/web_view/internal/cwv_back_forward_list_item_internal.h"
#include "ios/web_view/internal/cwv_web_view_configuration_internal.h"
#include "ios/web_view/internal/cwv_web_view_internal.h"
#include "ios/web_view/internal/web_view_browser_state.h"
#include "ios/web_view/public/cwv_navigation_delegate.h"
#include "net/base/apple/url_conversions.h"
#include "net/base/filename_util.h"

// WebKit SPI used to override the sizes WebKit uses for the layout viewport and
// CSS viewport units.
@interface WKWebView (BraveLayoutParametersSPI)
- (void)_overrideLayoutParametersWithMinimumLayoutSize:(CGSize)minimumLayoutSize
                         minimumUnobscuredSizeOverride:
                             (CGSize)minimumUnobscuredSizeOverride
                         maximumUnobscuredSizeOverride:
                             (CGSize)maximumUnobscuredSizeOverride;
- (void)_clearOverrideLayoutParameters;
@end

namespace {

// Returns the size of `bounds` inset by `insets`, clamped to be non-negative.
CGSize SizeInsetByInsets(CGRect bounds, UIEdgeInsets insets) {
  CGRect rect = UIEdgeInsetsInsetRect(bounds, insets);
  return CGSizeMake(std::max<CGFloat>(0, CGRectGetWidth(rect)),
                    std::max<CGFloat>(0, CGRectGetHeight(rect)));
}

}  // namespace

const CWVUserAgentType CWVUserAgentTypeNone =
    static_cast<CWVUserAgentType>(web::UserAgentType::NONE);
const CWVUserAgentType CWVUserAgentTypeAutomatic =
    static_cast<CWVUserAgentType>(web::UserAgentType::AUTOMATIC);
const CWVUserAgentType CWVUserAgentTypeMobile =
    static_cast<CWVUserAgentType>(web::UserAgentType::MOBILE);
const CWVUserAgentType CWVUserAgentTypeDesktop =
    static_cast<CWVUserAgentType>(web::UserAgentType::DESKTOP);

@interface CWVWebViewDownload () <CRWWebViewDownloadDelegate>
- (instancetype)initWithCompletionHandler:
    (void (^)(NSError* _Nullable error))completionHandler;
@property(nonatomic, nullable) id<CRWWebViewDownload> download;
@property(nonatomic, copy, nullable) void (^completionHandler)
    (NSError* _Nullable error);
@end

@implementation CWVWebViewDownload

- (instancetype)initWithCompletionHandler:
    (void (^)(NSError* _Nullable error))completionHandler {
  if ((self = [super init])) {
    self.completionHandler = completionHandler;
  }
  return self;
}

- (void)dealloc {
  // The underlying download only holds a weak reference to its delegate, so
  // stop it if nothing is retaining this handle anymore.
  [_download cancelDownload:nil];
}

- (void)cancel {
  // Complete immediately since the underlying `WKDownload` is created
  // asynchronously and its cancellation callback is not invoked if it has not
  // been created yet. Any later delegate callbacks are ignored.
  [self.download cancelDownload:nil];
  [self completeWithError:[NSError errorWithDomain:NSURLErrorDomain
                                              code:NSURLErrorCancelled
                                          userInfo:nil]];
}

- (void)completeWithError:(nullable NSError*)error {
  if (self.completionHandler) {
    self.completionHandler(error);
    self.completionHandler = nil;
  }
  self.download = nil;
}

#pragma mark - CRWWebViewDownloadDelegate

- (void)downloadDidFinish {
  [self completeWithError:nil];
}

- (void)downloadDidFailWithError:(NSError*)error {
  [self completeWithError:error];
}

@end

@implementation CWVWebView (Extras)

- (int32_t)uniqueSessionID {
  return self.webState->GetUniqueIdentifier().identifier();
}

- (UIEdgeInsets)obscuredInsets {
  return self.webState->GetWebViewProxy().obscuredInsets;
}

- (void)setObscuredInsets:(UIEdgeInsets)obscuredInsets {
  self.webState->GetWebViewProxy().obscuredInsets = obscuredInsets;
}

- (void)updateMinimumViewportInset:(UIEdgeInsets)minInset
              maximumViewportInset:(UIEdgeInsets)maxInset {
  if (@available(iOS 26.0, *)) {
    // Upstream's setter also re-applies the insets after a WebState reset.
    [self setMinimumViewportInset:minInset maximumViewportInset:maxInset];
    return;
  }
  [self.webState->GetWebViewProxy() setMinimumViewportInset:minInset
                                       maximumViewportInset:maxInset];
}

+ (BOOL)isRestoreDataValid:(NSData*)data {
  return [self _isRestoreDataValid:data];
}

- (void)updateScripts {
  // This runs `UpdateScripts` on the configuration provider which we will need
  // to call in-place of `-[WKUserContentController removeAllUserScripts]` until
  // all Brave JavaScript features are ported over to actual Chromium
  // JavascriptFeature types and added to BraveWebClient
  web::WKWebViewConfigurationProvider& config_provider =
      web::WKWebViewConfigurationProvider::FromBrowserState(
          self.webState->GetBrowserState());
  config_provider.UpdateScripts();
}

- (void)createPDFWithRect:(CGRect)rect
        completionHandler:(void (^)(NSData* _Nullable))completionHandler {
  web::WebState::CreatePdfParams params;
  if (!CGRectIsNull(rect)) {
    params.document_rect = rect;
  }
  self.webState->CreatePdf(params, base::BindOnce(completionHandler));
}

- (CWVWebViewDownload*)downloadCurrentPageToPath:(NSString*)path
                               completionHandler:
                                   (void (^)(NSError* _Nullable error))
                                       completionHandler {
  if (!self.webState->IsRealized() || !self.internalWebView) {
    completionHandler([NSError errorWithDomain:NSURLErrorDomain
                                          code:NSURLErrorUnknown
                                      userInfo:nil]);
    return nil;
  }
  CWVWebViewDownload* download =
      [[CWVWebViewDownload alloc] initWithCompletionHandler:completionHandler];
  __weak CWVWebViewDownload* weakDownload = download;
  self.webState->DownloadCurrentPage(path, download,
                                     ^(id<CRWWebViewDownload> webViewDownload) {
                                       weakDownload.download = webViewDownload;
                                     });
  return download;
}

- (NSString*)suggestedFilenameForCurrentPageWithContentDisposition:
    (NSString*)contentDisposition {
  web::NavigationItem* item =
      self.webState->GetNavigationManager()->GetLastCommittedItem();
  const GURL url = item ? item->GetURL() : GURL();
  return base::SysUTF16ToNSString(net::GetSuggestedFilename(
      url, base::SysNSStringToUTF8(contentDisposition),
      /*referrer_charset=*/"", /*suggested_name=*/"",
      self.webState->GetContentsMimeType(), /*default_name=*/"document"));
}

- (BOOL)canTakeSnapshot {
  return self.webState->CanTakeSnapshot();
}

- (void)takeSnapshotWithRect:(CGRect)rect
           completionHandler:(void (^)(UIImage* _Nullable))completionHandler {
  self.webState->TakeSnapshot(rect, base::BindRepeating(completionHandler));
}

- (CWVUserAgentType)currentItemUserAgentType {
  web::NavigationItem* visibleItem =
      self.webState->GetNavigationManager()->GetVisibleItem();
  if (!visibleItem) {
    return CWVUserAgentTypeNone;
  }
  return static_cast<CWVUserAgentType>(visibleItem->GetUserAgentType());
}

- (void)reloadWithUserAgentType:(CWVUserAgentType)userAgentType {
  self.webState->GetNavigationManager()->ReloadWithUserAgentType(
      static_cast<web::UserAgentType>(userAgentType));
}

- (CWVFaviconStatus*)faviconStatus {
  web::FaviconStatus status = self.webState->GetFaviconStatus();
  if (!status.valid) {
    return nil;
  }
  return [[CWVFaviconStatus alloc] initWithFaviconStatus:status];
}

- (void)evaluateJavaScript:(NSString*)javaScriptString
              contentWorld:(WKContentWorld*)contentWorld
         completionHandler:(void (^)(id result, NSError* error))completion {
  web::WebFrame* mainFrame =
      self.webState->GetPageWorldWebFramesManager()->GetMainWebFrame();
  if (!mainFrame) {
    if (completion) {
      completion(nil, [NSError errorWithDomain:@"org.chromium.chromewebview"
                                          code:0
                                      userInfo:nil]);
    }
    return;
  }
  web::WebFrameInternal* webFrame = mainFrame->GetWebFrameInternal();
  auto worlds = web::JavaScriptFeatureManager::FromBrowserState(
                    self.configuration.browserState)
                    ->GetAllContentWorlds();

  auto jsContentWorld =
      std::find_if(worlds.begin(), worlds.end(), [&contentWorld](auto world) {
        return world->GetWKContentWorld() == contentWorld;
      });
  if (jsContentWorld == worlds.end()) {
    if (completion) {
      completion(nil, [NSError errorWithDomain:@"org.chromium.chromewebview"
                                          code:0
                                      userInfo:nil]);
    }
    return;
  }

  webFrame->ExecuteJavaScriptInContentWorld(
      base::SysNSStringToUTF16(javaScriptString), *jsContentWorld,
      base::BindOnce(^(const base::Value* result, NSError* error) {
        if (completion) {
          id jsResult = nil;
          if (!error && result) {
            jsResult = [CWVWebView objectFromValue:result];
          }
          completion(jsResult, error);
        }
      }));
}

- (WKWebView*)internalWebView {
  CRWWebController* web_controller =
      web::WebStateImpl::FromWebState(self.webState)->GetWebController();
  return base::apple::ObjCCast<WKWebView>(web_controller.webView);
}

- (void)
    overrideLayoutParametersWithObscuredInsets:(UIEdgeInsets)obscuredInsets
                          minimumViewportInset:(UIEdgeInsets)minViewportInset
                          maximumViewportInset:(UIEdgeInsets)maxViewportInset {
  WKWebView* webView = self.internalWebView;
  SEL selector =
      @selector(_overrideLayoutParametersWithMinimumLayoutSize:
                minimumUnobscuredSizeOverride:maximumUnobscuredSizeOverride:);
  if (!webView || ![webView respondsToSelector:selector]) {
    return;
  }
  // Ensure the WKWebView's frame reflects any pending layout changes.
  [self layoutIfNeeded];
  CGRect bounds = webView.bounds;
  if (CGRectIsEmpty(bounds)) {
    return;
  }
  [webView
      _overrideLayoutParametersWithMinimumLayoutSize:SizeInsetByInsets(
                                                         bounds, obscuredInsets)
                       minimumUnobscuredSizeOverride:SizeInsetByInsets(
                                                         bounds,
                                                         maxViewportInset)
                       maximumUnobscuredSizeOverride:SizeInsetByInsets(
                                                         bounds,
                                                         minViewportInset)];
}

- (void)clearOverrideLayoutParameters {
  WKWebView* webView = self.internalWebView;
  if (![webView respondsToSelector:@selector(_clearOverrideLayoutParameters)]) {
    return;
  }
  [webView _clearOverrideLayoutParameters];
}

- (NSURL*)originalRequestURLForLastCommitedNavigation {
  // Since CWVBackForwardItemListItem doesn't provide the original URL request
  web::NavigationItem* item =
      self.webState->GetNavigationManager()->GetLastCommittedItem();
  if (!item) {
    return nil;
  }
  return net::NSURLWithGURL(item->GetOriginalRequestURL());
}

- (NSString*)contentsMIMEType {
  return base::SysUTF8ToNSString(self.webState->GetContentsMimeType());
}

- (NSDate*)lastActiveTime {
  return self.webState->GetLastActiveTime().ToNSDate();
}

- (NSArray<CWVBackForwardListItem*>*)backList {
  std::vector<web::NavigationItem*> items =
      self.webState->GetNavigationManager()->GetBackwardItems();
  NSMutableArray* bridgedItems =
      [[NSMutableArray alloc] initWithCapacity:items.size()];
  for (const auto& item : items) {
    [bridgedItems
        addObject:[[CWVBackForwardListItem alloc] initWithNavigationItem:item]];
  }
  return [bridgedItems copy];
}

- (NSArray<CWVBackForwardListItem*>*)forwardList {
  std::vector<web::NavigationItem*> items =
      self.webState->GetNavigationManager()->GetForwardItems();
  NSMutableArray* bridgedItems =
      [[NSMutableArray alloc] initWithCapacity:items.size()];
  for (const auto& item : items) {
    [bridgedItems
        addObject:[[CWVBackForwardListItem alloc] initWithNavigationItem:item]];
  }
  return [bridgedItems copy];
}

- (BOOL)isKeyboardVisible {
  return self.webState->GetWebViewProxy().keyboardVisible;
}

- (UIViewPrintFormatter*)viewPrintFormatter {
  return [self.webState->GetView() viewPrintFormatter];
}

- (BOOL)isFindNavigatorVisible {
  return self.webState->GetFindInteraction().findNavigatorVisible;
}

@end
