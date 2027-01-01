// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/api/web_view/brave_web_view.h"

#include <Foundation/Foundation.h>

#include <memory>

#include "base/apple/foundation_util.h"
#include "base/functional/bind.h"
#include "base/notreached.h"
#include "base/strings/sys_string_conversions.h"
#include "brave/components/ai_chat/ios/browser/ai_chat_associated_content_page_fetcher.h"
#include "brave/components/ai_chat/ios/browser/ai_chat_tab_helper.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/serp_metrics/serp_metrics_feature.h"
#include "brave/ios/browser/ai_chat/ai_chat_ui_handler_bridge_holder.h"
#include "brave/ios/browser/ai_chat/tab_data_web_state_observer.h"
#include "brave/ios/browser/ai_chat/tab_tracker_service_factory.h"
#include "brave/ios/browser/api/web_view/autofill/brave_autofill_controller.h"
#include "brave/ios/browser/api/web_view/autofill/brave_web_view_autofill_client.h"
#include "brave/ios/browser/api/web_view/brave_web_frame_internal.h"
#include "brave/ios/browser/api/web_view/passwords/brave_web_view_password_manager_client.h"
#include "brave/ios/browser/brave_account/brave_account_dialog_mode_holder.h"
#include "brave/ios/browser/brave_account/brave_account_screen_opener_bridge.h"
#include "brave/ios/browser/brave_account/brave_account_screen_opener_bridge_holder.h"
#include "brave/ios/browser/brave_ads/ads_tab_helper.h"
#include "brave/ios/browser/brave_search/brave_search_ad_results_javascript_feature.h"
#include "brave/ios/browser/brave_search/brave_search_make_default_tab_helper.h"
#include "brave/ios/browser/brave_search/brave_search_make_default_tab_helper_bridge.h"
#include "brave/ios/browser/brave_shields/cosmetic_filtering/cosmetic_filtering_tab_helper.h"
#include "brave/ios/browser/brave_shields/element_picker/element_picker_javascript_feature.h"
#include "brave/ios/browser/brave_shields/element_picker/element_picker_tab_helper.h"
#include "brave/ios/browser/brave_shields/protection_stats_tab_helper.h"
#include "brave/ios/browser/brave_shields/protection_stats_tab_helper_bridge.h"
#include "brave/ios/browser/brave_shields/request_blocking/request_blocking_tab_helper.h"
#include "brave/ios/browser/brave_shields/scriptlets/scriptlets_tab_helper.h"
#include "brave/ios/browser/brave_talk/brave_talk_tab_helper_bridge.h"
#include "brave/ios/browser/brave_wallet/cardano_provider_tab_helper.h"
#include "brave/ios/browser/brave_wallet/ethereum_provider_tab_helper.h"
#include "brave/ios/browser/favicon/brave_ios_web_favicon_driver.h"
#include "brave/ios/browser/serp_metrics/serp_metrics_tab_helper.h"
#include "brave/ios/browser/ui/web_view/features.h"
#include "brave/ios/browser/ui/webui/brave_recap/brave_recap_page_handler_bridge_holder.h"
#include "brave/ios/browser/ui/webui/brave_wallet/wallet_page_handler_bridge_holder.h"
#include "brave/ios/browser/web/force_paste/force_paste_javascript_feature.h"
#include "brave/ios/browser/web/logins/logins_tab_helper.h"
#include "brave/ios/browser/web/logins/logins_tab_helper_bridge.h"
#include "brave/ios/browser/web/page_metadata/page_metadata_javascript_feature.h"
#include "brave/ios/browser/web/reader_mode/reader_mode_javascript_feature.h"
#include "brave/ios/browser/web/text_content_distiller/text_content_distiller_javascript_feature.h"
#include "brave/ios/browser/youtube/youtube_network_change_observer.h"
#include "components/autofill/core/browser/logging/log_manager.h"
#include "components/autofill/core/browser/logging/log_router.h"
#include "components/autofill/ios/browser/autofill_agent.h"
#include "components/autofill/ios/browser/autofill_client_ios.h"
#include "components/favicon/core/favicon_driver_observer.h"
#include "components/favicon/core/favicon_service.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/language/core/browser/language_model_manager.h"
#include "components/password_manager/core/browser/leak_detection/leak_detection_request_utils.h"
#include "components/password_manager/core/browser/password_form.h"
#include "components/password_manager/core/browser/password_manager_client.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/password_manager/ios/password_controller_driver_helper.h"
#include "components/password_manager/ios/password_manager_ios_util.h"
#include "components/password_manager/ios/password_suggestion_helper.h"
#include "components/password_manager/ios/shared_password_controller.h"
#include "ios/chrome/browser/autofill/model/autofill_log_router_factory.h"
#include "ios/chrome/browser/autofill/model/personal_data_manager_factory.h"
#include "ios/chrome/browser/favicon/model/favicon_service_factory.h"
#include "ios/chrome/browser/language/model/accept_languages_service_factory.h"
#include "ios/chrome/browser/language/model/language_model_manager_factory.h"
#include "ios/chrome/browser/language/model/url_language_histogram_factory.h"
#include "ios/chrome/browser/passwords/model/ios_chrome_account_password_store_factory.h"
#include "ios/chrome/browser/passwords/model/ios_chrome_profile_password_store_factory.h"
#include "ios/chrome/browser/passwords/model/password_controller.h"
#include "ios/chrome/browser/shared/model/profile/profile_ios.h"
#include "ios/chrome/browser/signin/model/identity_manager_factory.h"
#include "ios/chrome/browser/sync/model/sync_service_factory.h"
#include "ios/chrome/browser/tabs/model/tab_helper_util.h"
#include "ios/chrome/browser/translate/model/translate_ranker_factory.h"
#include "ios/chrome/browser/web/model/error_page_util.h"
#include "ios/chrome/browser/web/model/print/print_handler.h"
#include "ios/chrome/browser/web/model/print/print_tab_helper.h"
#include "ios/net/protocol_handler_util.h"
#include "ios/web/common/crw_input_view_provider.h"
#include "ios/web/public/browser_state.h"
#include "ios/web/public/js_messaging/content_world.h"
#include "ios/web/public/js_messaging/web_frames_manager_observer_bridge.h"
#include "ios/web/public/navigation/navigation_context.h"
#include "ios/web/public/navigation/navigation_manager.h"
#include "ios/web/public/navigation/web_state_policy_decider.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/web_state_user_data.h"
#include "ios/web_view/internal/autofill/cwv_autofill_controller_internal.h"
#include "ios/web_view/internal/cwv_navigation_action_internal.h"
#include "ios/web_view/internal/cwv_navigation_type_internal.h"
#include "ios/web_view/internal/cwv_web_view_internal.h"
#include "ios/web_view/internal/passwords/web_view_password_manager_client.h"
#include "ios/web_view/internal/translate/web_view_translate_client.h"
#include "ios/web_view/public/cwv_autofill_controller.h"
#include "net/base/apple/url_conversions.h"
#include "net/base/net_errors.h"
#include "net/http/http_status_code.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/ios/browser/brave_talk/brave_talk_tab_helper.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/ios/browser/playlist/playlist_compatibility_flag_data.h"
#include "brave/ios/browser/playlist/playlist_javascript_feature.h"
#include "brave/ios/browser/playlist/playlist_tab_helper.h"
#include "brave/ios/browser/playlist/playlist_tab_helper_bridge.h"
#endif

@interface BraveNavigationAction ()
- (instancetype)initWithRequest:(NSURLRequest*)request
                    requestInfo:
                        (web::WebStatePolicyDecider::RequestInfo)requestInfo;
@end

@protocol FaviconDriverObserverBridge <NSObject>
@required
- (void)faviconDriverDidUpdateFavicon:(favicon::FaviconDriver*)driver;
@end

namespace {
ResetConfigurationCallback gDidResetConfigurationCallback;

web::WebStatePolicyDecider::PolicyDecision CancelDecision(NSError* error) {
  if (error) {
    return web::WebStatePolicyDecider::PolicyDecision::CancelAndDisplayError(
        error);
  }
  return web::WebStatePolicyDecider::PolicyDecision::Cancel();
}

class BraveWebViewWebStatePolicyDecider : public web::WebStatePolicyDecider {
 public:
  BraveWebViewWebStatePolicyDecider(web::WebState* web_state,
                                    BraveWebView* web_view)
      : web::WebStatePolicyDecider(web_state), web_view_(web_view) {}

  // web::WebStatePolicyDecider overrides:
  void ShouldAllowRequest(
      NSURLRequest* request,
      web::WebStatePolicyDecider::RequestInfo request_info,
      web::WebStatePolicyDecider::PolicyDecisionCallback callback) override {
    id<BraveWebViewNavigationDelegate> delegate = web_view_.navigationDelegate;
    if ([delegate
            respondsToSelector:@selector(
                                   webView:decidePolicyForBraveNavigationAction:
                                   decisionHandler:)]) {
      BraveNavigationAction* navigationAction =
          [[BraveNavigationAction alloc] initWithRequest:request
                                             requestInfo:request_info];

      __block web::WebStatePolicyDecider::PolicyDecisionCallback
          block_callback = std::move(callback);
      [delegate webView:web_view_
          decidePolicyForBraveNavigationAction:navigationAction
                               decisionHandler:^(
                                   CWVNavigationActionPolicy policy,
                                   NSError* error) {
                                 switch (policy) {
                                   case CWVNavigationActionPolicyCancel:
                                     std::move(block_callback)
                                         .Run(CancelDecision(error));
                                     break;
                                   case CWVNavigationActionPolicyAllow:
                                     std::move(block_callback)
                                         .Run(web::WebStatePolicyDecider::
                                                  PolicyDecision::Allow());
                                     break;
                                 }
                               }];
      return;
    }
    std::move(callback).Run(
        web::WebStatePolicyDecider::PolicyDecision::Allow());
  }

  void ShouldAllowResponse(NSURLResponse* response,
                           ResponseInfo response_info,
                           PolicyDecisionCallback callback) override {
    if (@available(iOS 26.2, *)) {
      // On iOS 26.2 and up, requests to pages that respond with a 204 or 205
      // status code will abort without calling any further delegate methods.
      // Due to a bug in Chromium's handling of the frame load interruption
      // error code (https://crbug.com/488310974) we have to handle these
      // responses in Brave as a workaround.
      if (auto http_response =
              base::apple::ObjCCast<NSHTTPURLResponse>(response)) {
        auto status_code = net::TryToGetHttpStatusCode(http_response.statusCode)
                               .value_or(net::HTTP_STATUS_CODE_MAX);
        if (status_code == net::HTTP_NO_CONTENT ||
            status_code == net::HTTP_RESET_CONTENT) {
          // Instead of allowing WebKit to abort this navigation, we'll just
          // respond with a cancellation so that the navigation doesnt fail
          // automatically with a frame load interruption error.
          std::move(callback).Run(
              web::WebStatePolicyDecider::PolicyDecision::Cancel());
          return;
        }
      }
    }
    std::move(callback).Run(
        web::WebStatePolicyDecider::PolicyDecision::Allow());
  }

 private:
  // Delegates to |delegate| property of this web view.
  __weak BraveWebView* web_view_ = nil;
};

// A WebStateUserData to hold a reference to a corresponding BraveWebView.
class BraveWebViewHolder : public web::WebStateUserData<BraveWebViewHolder> {
 public:
  explicit BraveWebViewHolder(web::WebState* web_state, BraveWebView* web_view)
      : web_view_(web_view) {}
  BraveWebView* web_view() const { return web_view_; }

 private:
  friend class web::WebStateUserData<BraveWebViewHolder>;

  __weak BraveWebView* web_view_ = nil;
};

class FaviconDriverObserver : public favicon::FaviconDriverObserver {
 public:
  explicit FaviconDriverObserver(id<FaviconDriverObserverBridge> bridge)
      : bridge_(bridge) {}

  // favicon::FaviconDriverObserver
  void OnFaviconUpdated(favicon::FaviconDriver* favicon_driver,
                        NotificationIconType notification_icon_type,
                        const GURL& icon_url,
                        bool icon_url_changed,
                        const gfx::Image& image) override {
    if (bridge_) {
      [bridge_ faviconDriverDidUpdateFavicon:favicon_driver];
    }
  }

 private:
  __weak id<FaviconDriverObserverBridge> bridge_;
};

}  // namespace

@implementation BraveNavigationAction
- (instancetype)initWithRequest:(NSURLRequest*)request
                    requestInfo:
                        (web::WebStatePolicyDecider::RequestInfo)requestInfo {
  if ((self = [super initWithRequest:request
                       userInitiated:requestInfo.is_user_initiated
                      navigationType:CWVNavigationTypeFromPageTransition(
                                         requestInfo.transition_type)])) {
    _targetFrameIsMain = requestInfo.target_frame_is_main;
    _targetFrameIsCrossOrigin = requestInfo.target_frame_is_cross_origin;
    _targetWindowIsCrossOrigin = requestInfo.target_window_is_cross_origin;
    _hasTappedRecently = requestInfo.user_tapped_recently;
  }
  return self;
}
@end

@interface CWVWebView ()
@property(nonatomic, readwrite) BOOL loading;
- (void)resetWebStateWithCoder:(NSCoder*)coder
               WKConfiguration:(WKWebViewConfiguration*)wkConfiguration
                createdWebView:(WKWebView**)createdWebView;
- (void)attachSecurityInterstitialHelpersToWebStateIfNecessary;
- (void)updateCurrentURLs;
- (void)updateVisibleSSLStatus;
- (void)updateNavigationAvailability;
- (CWVAutofillController*)newAutofillController;
- (id<CRWResponderInputView>)webStateInputViewProvider:(web::WebState*)webState;
- (void)webState:(web::WebState*)webState
    didFinishNavigation:(web::NavigationContext*)navigation;
@end

@interface BraveWebView () <FaviconDriverObserverBridge,
                            CRWWebFramesManagerObserver>
@property(nonatomic, weak)
    id<AIChatUIHandlerBridge, AIChatAssociatedContentPageFetcher>
        aiChatUIHandler;
@property(nonatomic) BraveAccountDialogMode braveAccountDialogMode;
@property(nonatomic, weak) id<BraveAccountScreenOpenerBridge>
    braveAccountScreenOpener;
@property(nonatomic, weak) id<WalletPageHandlerBridge> walletPageHandler;
@property(nonatomic, weak) id<BraveRecapPageHandlerBridge>
    braveRecapPageHandler;
@property(nonatomic, weak) id<LoginsTabHelperBridge> loginsHelper;
#if BUILDFLAG(ENABLE_BRAVE_TALK)
@property(nonatomic, weak) id<BraveTalkTabHelperBridge> braveTalkHelper;
#endif
#if BUILDFLAG(ENABLE_PLAYLIST)
@property(nonatomic, weak) id<PlaylistTabHelperBridge> playlistHelper;
@property(nonatomic) BOOL isPlaylistCompatibilityModeEnabled;
#endif
@property(nonatomic, weak) id<BraveSearchMakeDefaultTabHelperBridge>
    braveSearchHelper;
@property(nonatomic, weak) id<ProtectionStatsTabHelperBridge>
    protectionStatsHelper;
@property(nonatomic, weak) id<PrintHandler> printHandler;
@property(nonatomic, weak) id<RequestBlockingTabHelperBridge>
    requestBlockingTabHelperBridge;
@property(nonatomic, weak) id<CosmeticFilteringTabHelperBridge>
    cosmeticFilteringTabHelperBridge;
@property(nonatomic, weak) id<ElementPickerTabHelperBridge>
    elementPickerTabHelperBridge;
@property(nonatomic, weak) id<ScriptletsTabHelperBridge>
    scriptletsTabHelperBridge;
@property(nonatomic, weak) id<BraveWalletProviderDelegate>
    walletProviderDelegate;
@end

@implementation BraveWebView {
  std::unique_ptr<BraveWebViewWebStatePolicyDecider> _webStatePolicyDecider;
  std::unique_ptr<FaviconDriverObserver> _faviconObserver;
  std::unique_ptr<web::WebFramesManagerObserverBridge> _webFrameObserverBridge;
}

// These are shadowed CWVWebView properties
@dynamic navigationDelegate, UIDelegate;

- (void)dealloc {
  if (self.webState) {
    BraveWebViewHolder::RemoveFromWebState(self.webState);
    self.webState->GetWebFramesManager(web::ContentWorld::kIsolatedWorld)
        ->RemoveObserver(self.webFrameObserverBridge);
  }
  if (auto* faviconDriver =
          brave_favicon::BraveIOSWebFaviconDriver::FromWebState(
              self.webState)) {
    faviconDriver->RemoveObserver(self.faviconDriverObserver);
  }
}

- (FaviconDriverObserver*)faviconDriverObserver {
  if (!_faviconObserver) {
    _faviconObserver = std::make_unique<FaviconDriverObserver>(self);
  }
  return _faviconObserver.get();
}

- (web::WebFramesManagerObserverBridge*)webFrameObserverBridge {
  if (!_webFrameObserverBridge) {
    _webFrameObserverBridge =
        std::make_unique<web::WebFramesManagerObserverBridge>(self);
  }
  return _webFrameObserverBridge.get();
}

+ (nullable BraveWebView*)braveWebViewForWebState:(web::WebState*)webState {
  if (!webState || webState->IsBeingDestroyed()) {
    // Check web state for safety
    return nil;
  }
  BraveWebViewHolder* holder = BraveWebViewHolder::FromWebState(webState);
  if (!holder) {
    // The holder may have already been destroyed if the web view is deallocated
    // or the web state was reset on the web view itself, even if the underlying
    // WebState is alive
    return nil;
  }
  return holder->web_view();
}

+ (ResetConfigurationCallback)didResetConfiguration {
  return gDidResetConfigurationCallback;
}

+ (void)setDidResetConfiguration:(ResetConfigurationCallback)callback {
  gDidResetConfigurationCallback = callback;
}

- (void)resetWebStateWithCoder:(NSCoder*)coder
               WKConfiguration:(WKWebViewConfiguration*)wkConfiguration
                createdWebView:(WKWebView**)createdWebView {
  if (self.webState) {
    BraveWebViewHolder::RemoveFromWebState(self.webState);
  }

  [super resetWebStateWithCoder:coder
                WKConfiguration:wkConfiguration
                 createdWebView:createdWebView];

  BraveWebViewHolder::CreateForWebState(self.webState, /*web_view=*/self);

  _webStatePolicyDecider =
      std::make_unique<BraveWebViewWebStatePolicyDecider>(self.webState, self);

  if (auto* favicon_driver =
          brave_favicon::BraveIOSWebFaviconDriver::FromWebState(
              self.webState)) {
    // This matches the values set on FaviconDriver from the Swift side
    favicon_driver->SetMaximumFaviconImageSize(/*max_image_width=*/1024,
                                               /*max_image_height=*/1024);
    favicon_driver->AddObserver(self.faviconDriverObserver);
  }

  self.webState->GetWebFramesManager(web::ContentWorld::kIsolatedWorld)
      ->AddObserver(self.webFrameObserverBridge);
}

- (void)attachSecurityInterstitialHelpersToWebStateIfNecessary {
  [super attachSecurityInterstitialHelpersToWebStateIfNecessary];
  AttachTabHelpers(self.webState);

  ai_chat::UIHandlerBridgeHolder::CreateForWebState(self.webState);
  ai_chat::UIHandlerBridgeHolder::FromWebState(self.webState)
      ->SetBridge(self.aiChatUIHandler);
  ai_chat::AIChatTabHelper::CreateForWebState(self.webState);
  ai_chat::AIChatTabHelper::FromWebState(self.webState)
      ->SetPageFetcher(self.aiChatUIHandler);

  brave_account::BraveAccountDialogModeHolder::CreateForWebState(self.webState);
  brave_account::BraveAccountDialogModeHolder::FromWebState(self.webState)
      ->SetDialogMode(static_cast<brave_account::mojom::DialogMode>(
          self.braveAccountDialogMode));

  brave_account::BraveAccountScreenOpenerBridgeHolder::CreateForWebState(
      self.webState);
  brave_account::BraveAccountScreenOpenerBridgeHolder::FromWebState(
      self.webState)
      ->SetBridge(self.braveAccountScreenOpener);

  brave_wallet::PageHandlerBridgeHolder::CreateForWebState(self.webState);
  brave_wallet::PageHandlerBridgeHolder::FromWebState(self.webState)
      ->SetBridge(self.walletPageHandler);

  brave_recap::PageHandlerBridgeHolder::CreateForWebState(self.webState);
  brave_recap::PageHandlerBridgeHolder::FromWebState(self.webState)
      ->SetBridge(self.braveRecapPageHandler);

  ProfileIOS* profile =
      ProfileIOS::FromBrowserState(self.webState->GetBrowserState());
  ai_chat::TabTrackerService* tab_tracker_service =
      ai_chat::TabTrackerServiceFactory::GetForProfile(profile);
  if (tab_tracker_service) {
    ai_chat::TabDataWebStateObserver::CreateForWebState(self.webState,
                                                        *tab_tracker_service);
  }

  brave_ads::AdsTabHelper::MaybeCreateForWebState(self.webState);
  if (base::FeatureList::IsEnabled(serp_metrics::kSerpMetricsFeature)) {
    serp_metrics::SerpMetricsTabHelper::MaybeCreateForWebState(self.webState);
  }
#if BUILDFLAG(ENABLE_BRAVE_TALK)
  BraveTalkTabHelper::CreateForWebState(self.webState);
  BraveTalkTabHelper::FromWebState(self.webState)
      ->SetBridge(self.braveTalkHelper);
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
  playlist::PlaylistTabHelper::CreateForWebState(self.webState);
  playlist::PlaylistTabHelper::FromWebState(self.webState)
      ->SetBridge(self.playlistHelper);
  if (self.isPlaylistCompatibilityModeEnabled) {
    playlist::PlaylistCompatibilityFlagData::CreateForWebState(self.webState);
  }
#endif

  BraveSearchMakeDefaultTabHelper::CreateForWebState(self.webState);
  BraveSearchMakeDefaultTabHelper::FromWebState(self.webState)
      ->SetBridge(self.braveSearchHelper);

  brave_shields::ProtectionStatsTabHelper::CreateForWebState(self.webState);
  brave_shields::ProtectionStatsTabHelper::FromWebState(self.webState)
      ->SetBridge(self.protectionStatsHelper);

  brave_wallet::EthereumProviderTabHelper::MaybeCreateForWebState(
      self.webState);
  if (auto* tabHelper = brave_wallet::EthereumProviderTabHelper::FromWebState(
          self.webState)) {
    tabHelper->SetBridge(self.walletProviderDelegate);
  }

  brave_wallet::CardanoProviderTabHelper::MaybeCreateForWebState(self.webState);
  if (auto* tabHelper =
          brave_wallet::CardanoProviderTabHelper::FromWebState(self.webState)) {
    tabHelper->SetBridge(self.walletProviderDelegate);
  }

  LoginsTabHelper::MaybeCreateForWebState(self.webState, _loginsHelper);

  if (base::FeatureList::IsEnabled(
          brave::features::kUseProfileWebViewConfiguration)) {
    // When UseProfileWebViewConfiguration is removed, move this to
    // tab_helper_util.mm chromium_src override
    PrintTabHelper::CreateForWebState(self.webState);

    brave_favicon::BraveIOSWebFaviconDriver::CreateForWebState(
        self.webState,
        ios::FaviconServiceFactory::GetForProfile(
            profile->GetOriginalProfile(), ServiceAccessType::IMPLICIT_ACCESS));

    youtube::YouTubeNetworkChangeObserver::CreateForWebState(self.webState);

    RequestBlockingTabHelper::CreateForWebState(self.webState);
    RequestBlockingTabHelper::FromWebState(self.webState)
        ->SetBridge(self.requestBlockingTabHelperBridge);

    CosmeticFilteringTabHelper::CreateForWebState(self.webState);
    CosmeticFilteringTabHelper::FromWebState(self.webState)
        ->SetBridge(self.cosmeticFilteringTabHelperBridge);

    if (!profile->IsOffTheRecord()) {
      ElementPickerTabHelper::CreateForWebState(self.webState);
      ElementPickerTabHelper::FromWebState(self.webState)
          ->SetBridge(self.elementPickerTabHelperBridge);
    }

    ScriptletsTabHelper::CreateForWebState(self.webState);
    ScriptletsTabHelper::FromWebState(self.webState)
        ->SetBridge(self.scriptletsTabHelperBridge);
  }
}

- (void)updateForOnDownloadCreated {
  // There is a bug in Chromium where OnNavigationFinished is not called when a
  // root navigation turns into a download, this workaround ensures that the
  // info typically updated in that observer method are updated when a download
  // task is created.
  if (!self.webState || self.webState->IsBeingDestroyed()) {
    return;
  }
  [self updateNavigationAvailability];
  [self updateCurrentURLs];
  [self updateVisibleSSLStatus];
  self.loading = self.webState->IsLoading();
}

- (CWVAutofillController*)newAutofillController {
  // Reimplements CWVWebView's `newAutofillController` method to  create a
  // CWVAutofillController using Chrome factories instead of `//ios/web_view`
  // specific factories.
  if (!base::FeatureList::IsEnabled(
          brave::features::kUseChromiumWebViewsAutofill)) {
    return nil;
  }
  if (!self.webState) {
    return nil;
  }
  ProfileIOS* profile =
      ProfileIOS::FromBrowserState(self.webState->GetBrowserState());
  AutofillAgent* autofillAgent =
      [[AutofillAgent alloc] initWithPrefService:profile->GetPrefs()
                                        webState:self.webState];

  auto profile_store = IOSChromeProfilePasswordStoreFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  auto account_store = IOSChromeAccountPasswordStoreFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  auto passwordManagerClient =
      std::make_unique<BraveWebViewPasswordManagerClient>(
          self.webState, SyncServiceFactory::GetForProfile(profile),
          profile->GetPrefs(), IdentityManagerFactory::GetForProfile(profile),
          autofill::AutofillLogRouterFactory::GetForProfile(profile),
          profile_store.get(), account_store.get(),
          /* reuse_manager */ nullptr,
          /* requirements_service */ nullptr);

  auto passwordManager = std::make_unique<password_manager::PasswordManager>(
      passwordManagerClient.get());

  PasswordFormHelper* formHelper =
      [[PasswordFormHelper alloc] initWithWebState:self.webState];
  PasswordSuggestionHelper* suggestionHelper =
      [[PasswordSuggestionHelper alloc] initWithWebState:self.webState
                                         passwordManager:passwordManager.get()];
  PasswordControllerDriverHelper* driverHelper =
      [[PasswordControllerDriverHelper alloc] initWithWebState:self.webState];
  SharedPasswordController* passwordController =
      [[SharedPasswordController alloc] initWithWebState:self.webState
                                                 manager:passwordManager.get()
                                              formHelper:formHelper
                                        suggestionHelper:suggestionHelper
                                            driverHelper:driverHelper];
  return [[BraveAutofillController alloc]
           initWithWebState:self.webState
              autofillAgent:autofillAgent
            passwordManager:std::move(passwordManager)
      passwordManagerClient:std::move(passwordManagerClient)
         passwordController:passwordController];
}

- (CWVTranslationController*)newTranslationController {
  // Reimplements CWVWebView's `newTranslationController` method to  create a
  // CWVTranslationController using Chrome factories instead of `//ios/web_view`
  // specific factories.
  auto* profile =
      ProfileIOS::FromBrowserState(self.webState->GetBrowserState());
  auto translateClient = std::make_unique<ios_web_view::WebViewTranslateClient>(
      profile->GetPrefs(),
      translate::TranslateRankerFactory::GetForProfile(profile),
      LanguageModelManagerFactory::GetForProfile(profile)->GetPrimaryModel(),
      UrlLanguageHistogramFactory::GetForProfile(profile), self.webState,
      AcceptLanguagesServiceFactory::GetForProfile(profile));
  return [[CWVTranslationController alloc]
      initWithWebState:self.webState
       translateClient:std::move(translateClient)];
}

#pragma mark - CRWWebStateDelegate

- (id<CRWResponderInputView>)webStateInputViewProvider:
    (web::WebState*)webState {
  if (self.inputAccessoryViewController != nil ||
      self.inputViewController != nil || self.inputView != nil ||
      self.inputAccessoryView != nil) {
    return self;
  }
  return nil;
}

- (void)webState:(web::WebState*)webState
    didRequestHTTPAuthForProtectionSpace:(NSURLProtectionSpace*)protectionSpace
                      proposedCredential:(NSURLCredential*)proposedCredential
                       completionHandler:(void (^)(NSString* username,
                                                   NSString* password))handler {
  SEL selector = @selector(webView:didRequestHTTPAuthForProtectionSpace:
                           proposedCredential:completionHandler:);
  if ([self.navigationDelegate respondsToSelector:selector]) {
    [self.navigationDelegate webView:self
        didRequestHTTPAuthForProtectionSpace:protectionSpace
                          proposedCredential:proposedCredential
                           completionHandler:handler];
  } else {
    handler(nil, nil);
  }
}

- (void)webState:(web::WebState*)webState
    didRequestClientCertAuthForProtectionSpace:
        (NSURLProtectionSpace*)protectionSpace
                             completionHandler:
                                 (void (^)(SecIdentityRef))handler {
  SEL selector = @selector(
      webView:didRequestClientCertificateForProtectionSpace:completionHandler:);
  if ([self.navigationDelegate respondsToSelector:selector]) {
    [self.navigationDelegate webView:self
        didRequestClientCertificateForProtectionSpace:protectionSpace
                                    completionHandler:handler];
  } else {
    handler(nil);
  }
}

- (void)webStateDidCreateWebView:(web::WebState*)webState {
  SEL selector = @selector(webViewDidCreateNewWebView:);
  if ([self.UIDelegate respondsToSelector:selector]) {
    [self.UIDelegate webViewDidCreateNewWebView:self];
  }
}

- (web::WebState*)webState:(web::WebState*)webState
         openURLWithParams:(const web::WebState::OpenURLParams&)params {
  // `CWVWebView` loads every URL in the current web view regardless of the
  // requested disposition, so handle the new tab dispositions here to match
  // Chrome.
  const bool inBackground =
      params.disposition == ui::mojom::WindowOpenDisposition::kNewBackgroundTab;
  if ((params.disposition ==
           ui::mojom::WindowOpenDisposition::kNewForegroundTab ||
       inBackground) &&
      [self.UIDelegate
          respondsToSelector:
              @selector(webView:createWebViewForOpeningURL:inBackground:)]) {
    CWVWebView* newWebView =
        [self.UIDelegate webView:self
            createWebViewForOpeningURL:net::NSURLWithGURL(params.url)
                          inBackground:inBackground];
    web::WebState* newWebState = newWebView.webState;
    if (!newWebState) {
      return nullptr;
    }
    web::NavigationManager::WebLoadParams loadParams(params.url);
    loadParams.referrer = params.referrer;
    loadParams.transition_type = params.transition;
    loadParams.is_renderer_initiated = params.is_renderer_initiated;
    loadParams.virtual_url = params.virtual_url;
    newWebState->GetNavigationManager()->LoadURLWithParams(loadParams);
    return newWebState;
  }
  return [super webState:webState openURLWithParams:params];
}

#pragma mark - CRWWebStateObserver

- (void)webState:(web::WebState*)webState
    didRedirectNavigation:(web::NavigationContext*)navigationContext {
  [self updateCurrentURLs];
  if ([self.navigationDelegate
          respondsToSelector:@selector(webViewDidRedirectNavigation:)]) {
    [self.navigationDelegate webViewDidRedirectNavigation:self];
  }
}

- (void)webState:(web::WebState*)webState
    didFinishNavigation:(web::NavigationContext*)navigation {
  [super webState:webState didFinishNavigation:navigation];

  if (navigation->HasCommitted() && navigation->IsSameDocument() &&
      !navigation->GetError() &&
      [self.navigationDelegate
          respondsToSelector:@selector(
                                 webViewDidCommitSameDocumentNavigation:)]) {
    [self.navigationDelegate webViewDidCommitSameDocumentNavigation:self];
  }
}

#pragma mark - FaviconDriverObserverBridge

- (void)faviconDriverDidUpdateFavicon:(favicon::FaviconDriver*)driver {
  if ([self.UIDelegate
          respondsToSelector:@selector(webView:didUpdateFaviconStatus:)]) {
    [self.UIDelegate webView:self didUpdateFaviconStatus:self.faviconStatus];
  }
}

#pragma mark - CRWWebFramesManagerObserver

- (void)webFramesManager:(web::WebFramesManager*)webFramesManager
    frameBecameAvailable:(web::WebFrame*)webFrame {
  if ([self.navigationDelegate
          respondsToSelector:@selector(webView:frameDidBecomeAvailable:)]) {
    BraveWebFrame* frame = [[BraveWebFrame alloc] initWithWebFrame:webFrame];
    [self.navigationDelegate webView:self frameDidBecomeAvailable:frame];
  }
}

@end

@implementation BraveWebView (AdsNotifier)

- (void)notifyTabDidStartPlayingMedia:(NSInteger)playerId {
  auto* adsTabHelper = brave_ads::AdsTabHelper::FromWebState(self.webState);
  if (!adsTabHelper) {
    return;
  }
  adsTabHelper->NotifyTabDidStartPlayingMedia(static_cast<int>(playerId));
}

- (void)notifyTabDidStopPlayingMedia:(NSInteger)playerId {
  auto* adsTabHelper = brave_ads::AdsTabHelper::FromWebState(self.webState);
  if (!adsTabHelper) {
    return;
  }
  adsTabHelper->NotifyTabDidStopPlayingMedia(static_cast<int>(playerId));
}

@end

@implementation BraveWebView (AIChatDistiller)

- (void)fetchMainArticle:(void (^)(NSString* text))completionHandler {
  TextContentDistillerJavaScriptFeature::GetInstance()->GetTextContent(
      self.webState, base::BindOnce(^(std::string text) {
        completionHandler(base::SysUTF8ToNSString(text));
      }));
}

@end

@implementation BraveWebView (AIChat)

- (void)setAiChatUIHandler:
    (id<AIChatUIHandlerBridge, AIChatAssociatedContentPageFetcher>)bridge {
  _aiChatUIHandler = bridge;

  ai_chat::UIHandlerBridgeHolder::CreateForWebState(self.webState);
  ai_chat::UIHandlerBridgeHolder::FromWebState(self.webState)
      ->SetBridge(bridge);
  ai_chat::AIChatTabHelper::CreateForWebState(self.webState);
  ai_chat::AIChatTabHelper::FromWebState(self.webState)
      ->SetPageFetcher(self.aiChatUIHandler);
}

@end

@implementation BraveWebView (BraveAccountWebUI)

- (void)setBraveAccountDialogMode:(BraveAccountDialogMode)dialogMode {
  _braveAccountDialogMode = dialogMode;
  brave_account::BraveAccountDialogModeHolder::CreateForWebState(self.webState);
  brave_account::BraveAccountDialogModeHolder::FromWebState(self.webState)
      ->SetDialogMode(
          static_cast<brave_account::mojom::DialogMode>(dialogMode));
}

- (void)setBraveAccountScreenOpener:
    (id<BraveAccountScreenOpenerBridge>)braveAccountScreenOpener {
  _braveAccountScreenOpener = braveAccountScreenOpener;
  brave_account::BraveAccountScreenOpenerBridgeHolder::CreateForWebState(
      self.webState);
  brave_account::BraveAccountScreenOpenerBridgeHolder::FromWebState(
      self.webState)
      ->SetBridge(braveAccountScreenOpener);
}

@end

@implementation BraveWebView (Wallet)

- (void)setWalletPageHandler:(id<WalletPageHandlerBridge>)bridge {
  _walletPageHandler = bridge;
  brave_wallet::PageHandlerBridgeHolder::CreateForWebState(self.webState);
  brave_wallet::PageHandlerBridgeHolder::FromWebState(self.webState)
      ->SetBridge(bridge);
}

- (void)setWalletProviderDelegate:
    (id<BraveWalletProviderDelegate>)walletProviderDelegate {
  _walletProviderDelegate = walletProviderDelegate;
  if (auto* tabHelper = brave_wallet::EthereumProviderTabHelper::FromWebState(
          self.webState)) {
    tabHelper->SetBridge(_walletProviderDelegate);
  }
  if (auto* tabHelper =
          brave_wallet::CardanoProviderTabHelper::FromWebState(self.webState)) {
    tabHelper->SetBridge(_walletProviderDelegate);
  }
}

@end

@implementation BraveWebView (BraveRecap)

- (void)setBraveRecapPageHandler:(id<BraveRecapPageHandlerBridge>)bridge {
  _braveRecapPageHandler = bridge;
  brave_recap::PageHandlerBridgeHolder::CreateForWebState(self.webState);
  brave_recap::PageHandlerBridgeHolder::FromWebState(self.webState)
      ->SetBridge(bridge);
}

@end

@implementation BraveWebView (ForcePaste)

- (void)forcePasteContents:(NSString*)contents {
  ForcePasteJavaScriptFeature::GetInstance()->ForcePaste(
      self.webState, base::SysNSStringToUTF8(contents));
}

@end

@implementation BraveWebView (ErrorPage)

- (void)loadGenericErrorPageForURL:(NSURL*)URL {
  web::WebState* webState = self.webState;
  if (!webState) {
    return;
  }
  // `GetErrorPage` requires an error in the net error domain that carries the
  // failing URL.
  NSError* error =
      [NSError errorWithDomain:net::kNSErrorDomain
                          code:net::ERR_FAILED
                      userInfo:@{NSURLErrorFailingURLErrorKey : URL}];
  GURL url = net::GURLWithNSURL(URL);
  NSString* html = GetErrorPage(url, error, /*is_post=*/false,
                                webState->GetBrowserState()->IsOffTheRecord(),
                                IsDinoEasterEggEnabled(webState));
  webState->LoadSimulatedRequest(url, html);
}

@end

@implementation BraveWebView (PageMetadata)

- (void)fetchMetadata:(void (^)(NSString* json))completionHandler {
  PageMetadataJavaScriptFeature::GetInstance()->GetMetadata(
      self.webState, base::BindOnce(^(const base::Value* value) {
        if (value && value->is_string()) {
          completionHandler(base::SysUTF8ToNSString(value->GetString()));
          return;
        }
        completionHandler(nil);
      }));
}

@end

@implementation BraveWebView (Logins)

- (void)setLoginsHelper:(id<LoginsTabHelperBridge>)loginsHelper {
  _loginsHelper = loginsHelper;
  auto* tab_helper = LoginsTabHelper::FromWebState(self.webState);
  if (tab_helper) {
    tab_helper->SetBridge(loginsHelper);
  }
}

@end

@implementation BraveWebView (ReaderMode)

- (void)checkReadability:(void (^)(NSString* _Nullable json))completionHandler {
  brave::ReaderModeJavaScriptFeature::GetInstance()->CheckReadability(
      self.webState, base::BindOnce(^(const std::string& json) {
        completionHandler(json.empty() ? nil : base::SysUTF8ToNSString(json));
      }));
}

- (void)setReaderModeTheme:(NSString*)theme
                  fontType:(NSString*)fontType
                  fontSize:(NSInteger)fontSize {
  base::DictValue style;
  style.Set("theme", base::SysNSStringToUTF8(theme));
  style.Set("fontType", base::SysNSStringToUTF8(fontType));
  style.Set("fontSize", static_cast<int>(fontSize));
  brave::ReaderModeJavaScriptFeature::GetInstance()->SetStyle(self.webState,
                                                              style);
}

@end

@implementation BraveWebView (BraveSearchAdResults)

- (void)fetchSearchAdCreatives:
    (void (^)(NSString* _Nullable json))completionHandler {
  BraveSearchAdResultsJavaScriptFeature::GetInstance()->GetCreatives(
      self.webState, base::BindOnce(^(const base::Value* value) {
        if (value && value->is_string()) {
          completionHandler(base::SysUTF8ToNSString(value->GetString()));
          return;
        }
        completionHandler(nil);
      }));
}

@end

@implementation BraveWebView (BraveTalk)

/// A bridge for handling Brave Talk tab features
- (void)setBraveTalkHelper:(id<BraveTalkTabHelperBridge>)braveTalkHelper {
#if BUILDFLAG(ENABLE_BRAVE_TALK)
  _braveTalkHelper = braveTalkHelper;
  BraveTalkTabHelper* tab_helper =
      BraveTalkTabHelper::FromWebState(self.webState);
  if (tab_helper) {
    tab_helper->SetBridge(braveTalkHelper);
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)
}

@end

@implementation BraveWebView (Playlist)

- (void)setPlaylistHelper:(id<PlaylistTabHelperBridge>)playlistHelper {
#if BUILDFLAG(ENABLE_PLAYLIST)
  _playlistHelper = playlistHelper;
  playlist::PlaylistTabHelper* tab_helper =
      playlist::PlaylistTabHelper::FromWebState(self.webState);
  if (tab_helper) {
    tab_helper->SetBridge(playlistHelper);
  }
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
}

- (void)playlistCurrentTimeForTag:(NSString*)tag
                       completion:(void (^)(double currentTime))completion {
#if BUILDFLAG(ENABLE_PLAYLIST)
  playlist::PlaylistJavaScriptFeature::GetInstance()
      ->GetCurrentTimeForVideoWithTag(self.webState,
                                      base::SysNSStringToUTF8(tag),
                                      base::BindOnce(^(double currentTime) {
                                        completion(currentTime);
                                      }));
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
}

- (void)playlistLongPressedAtPoint:(CGPoint)point {
#if BUILDFLAG(ENABLE_PLAYLIST)
  playlist::PlaylistJavaScriptFeature::GetInstance()->LongPressedAtLocation(
      self.webState, point.x, point.y);
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
}

- (void)enablePlaylistCompatibilityMode {
#if BUILDFLAG(ENABLE_PLAYLIST)
  _isPlaylistCompatibilityModeEnabled = YES;
  playlist::PlaylistCompatibilityFlagData::CreateForWebState(self.webState);
#endif  // BUILDFLAG(ENABLE_PLAYLIST)
}

@end

@implementation BraveWebView (Print)

- (void)setPrintHandler:(id<PrintHandler>)printHandler {
  _printHandler = printHandler;
  if (PrintTabHelper* tab_helper =
          PrintTabHelper::FromWebState(self.webState)) {
    tab_helper->set_printer(printHandler);
  }
}

@end

@implementation BraveWebView (BraveSearchHelper)

- (void)setBraveSearchHelper:
    (id<BraveSearchMakeDefaultTabHelperBridge>)braveSearchHelper {
  _braveSearchHelper = braveSearchHelper;
  if (BraveSearchMakeDefaultTabHelper* tab_helper =
          BraveSearchMakeDefaultTabHelper::FromWebState(self.webState)) {
    tab_helper->SetBridge(braveSearchHelper);
  }
}

@end

@implementation BraveWebView (ProtectionStats)

- (void)setProtectionStatsHelper:
    (id<ProtectionStatsTabHelperBridge>)protectionStatsHelper {
  _protectionStatsHelper = protectionStatsHelper;
  if (brave_shields::ProtectionStatsTabHelper* tab_helper =
          brave_shields::ProtectionStatsTabHelper::FromWebState(
              self.webState)) {
    tab_helper->SetBridge(protectionStatsHelper);
  }
}

@end

@implementation BraveWebView (RequestBlocking)

- (void)setRequestBlockingTabHelperBridge:
    (id<RequestBlockingTabHelperBridge>)bridge {
  _requestBlockingTabHelperBridge = bridge;
  if (RequestBlockingTabHelper* tab_helper =
          RequestBlockingTabHelper::FromWebState(self.webState)) {
    tab_helper->SetBridge(bridge);
  }
}

@end

@implementation BraveWebView (CosmeticFiltering)

- (void)setCosmeticFilteringTabHelperBridge:
    (id<CosmeticFilteringTabHelperBridge>)bridge {
  _cosmeticFilteringTabHelperBridge = bridge;
  if (CosmeticFilteringTabHelper* tab_helper =
          CosmeticFilteringTabHelper::FromWebState(self.webState)) {
    tab_helper->SetBridge(bridge);
  }
}

@end

@implementation BraveWebView (ElementPicker)

- (void)setElementPickerTabHelperBridge:
    (id<ElementPickerTabHelperBridge>)bridge {
  _elementPickerTabHelperBridge = bridge;
  if (ElementPickerTabHelper* tab_helper =
          ElementPickerTabHelper::FromWebState(self.webState)) {
    tab_helper->SetBridge(bridge);
  }
}

- (void)showElementPicker {
  ElementPickerJavaScriptFeature::GetInstance()->ShowPicker(self.webState);
}

@end

@implementation BraveWebView (Scriptlets)

- (void)setScriptletsTabHelperBridge:(id<ScriptletsTabHelperBridge>)bridge {
  _scriptletsTabHelperBridge = bridge;
  if (ScriptletsTabHelper* tab_helper =
          ScriptletsTabHelper::FromWebState(self.webState)) {
    tab_helper->SetBridge(bridge);
  }
}

@end
