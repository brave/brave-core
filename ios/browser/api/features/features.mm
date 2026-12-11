// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "features.h"

#include "base/memory/raw_ptr.h"
#include "base/strings/sys_string_conversions.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/brave_component_updater/browser/features.h"
#include "brave/components/brave_news/common/features.h"
#include "brave/components/brave_origin/features.h"
#include "brave/components/brave_recap/common/features.h"
#include "brave/components/brave_rewards/core/features.h"
#include "brave/components/brave_search/common/features.h"
#include "brave/components/brave_search_conversion/features.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_sync/features.h"
#include "brave/components/brave_user_agent/common/features.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/de_amp/common/features.h"
#include "brave/components/debounce/core/common/features.h"
#include "brave/components/ntp_background_images/browser/features.h"
#include "brave/components/p3a/features.h"
#include "brave/components/playlist/core/common/features.h"
#include "brave/components/serp_metrics/serp_metrics_feature.h"
#include "brave/components/skus/common/features.h"
#include "brave/ios/browser/api/translate/features.h"
#include "brave/ios/browser/most_visited_sites/features.h"
#include "brave/ios/browser/playlist/features.h"
#include "brave/ios/browser/saved_tab_groups/features.h"
#include "brave/ios/browser/search_engines/features.h"
#include "brave/ios/browser/toolbar/features.h"
#include "brave/ios/browser/ui/commerce/features.h"
#include "brave/ios/browser/ui/quick_search/features.h"
#include "brave/ios/browser/ui/quick_view/features.h"
#include "brave/ios/browser/ui/web_view/features.h"
#import "build/blink_buildflags.h"
#include "build/build_config.h"
#include "net/base/features.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/common/features.h"
#include "brave/ios/browser/brave_wallet/features.h"
#endif

@interface Feature () {
  raw_ptr<const base::Feature> _feature;
}
@end

@implementation Feature
- (instancetype)initWithFeature:(const base::Feature*)feature {
  if ((self = [super init])) {
    _feature = feature;
  }
  return self;
}

- (NSString*)name {
  return base::SysUTF8ToNSString(_feature->name);
}

- (bool)enabled {
  return base::FeatureList::IsEnabled(std::cref(*_feature));
}

//- (void)setEnabled:(bool)enabled {
//  std::vector<base::FeatureList::FeatureOverrideInfo> overrides = {
//    {
//        std::cref(*_value), enabled ?
//        base::FeatureList::OverrideState::OVERRIDE_ENABLE_FEATURE :
//        base::FeatureList::OverrideState::OVERRIDE_DISABLE_FEATURE
//    }
//  };
//  base::FeatureList::GetInstance()->RegisterExtraFeatureOverrides(overrides);
//}
@end

@implementation FeatureList

// MARK: - Brave Features

+ (Feature*)kAIChat {
  return [[Feature alloc] initWithFeature:&ai_chat::features::kAIChat];
}

+ (Feature*)kAIChatHistory {
  return [[Feature alloc] initWithFeature:&ai_chat::features::kAIChatHistory];
}

+ (Feature*)kAdblockOverrideRegexDiscardPolicy {
  return
      [[Feature alloc] initWithFeature:&brave_shields::features::
                                           kAdblockOverrideRegexDiscardPolicy];
}

+ (Feature*)kAllowUnsupportedWalletProvidersFeature {
  return [[Feature alloc]
      initWithFeature:&brave_rewards::features::
                          kAllowUnsupportedWalletProvidersFeature];
}

+ (Feature*)kBraveAdblockCnameUncloaking {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveAdblockCnameUncloaking];
}

+ (Feature*)kBraveAdblockCollapseBlockedElements {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::
                          kBraveAdblockCollapseBlockedElements];
}

+ (Feature*)kBraveAdblockCookieListDefault {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveAdblockCookieListDefault];
}

+ (Feature*)kBraveAdblockCosmeticFiltering {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveAdblockCosmeticFiltering];
}

+ (Feature*)kBraveAdblockCspRules {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveAdblockCspRules];
}

+ (Feature*)kBraveAdblockDefault1pBlocking {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveAdblockDefault1pBlocking];
}

+ (Feature*)kBraveAdblockMobileNotificationsListDefault {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::
                          kBraveAdblockMobileNotificationsListDefault];
}

+ (Feature*)kBraveAdblockScriptletDebugLogs {
  return [[Feature alloc] initWithFeature:&brave_shields::features::
                                              kBraveAdblockScriptletDebugLogs];
}

+ (Feature*)kBraveDeAMP {
  return [[Feature alloc] initWithFeature:&de_amp::features::kBraveDeAMP];
}

+ (Feature*)kBraveDebounce {
  return [[Feature alloc] initWithFeature:&debounce::features::kBraveDebounce];
}

+ (Feature*)kBraveDomainBlock {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveDomainBlock];
}

+ (Feature*)kBraveDomainBlock1PES {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveDomainBlock1PES];
}

+ (Feature*)kBraveNTPNewTabTakeoverWallpaper {
  return [[Feature alloc] initWithFeature:&ntp_background_images::features::
                                              kBraveNTPNewTabTakeoverWallpaper];
}

+ (Feature*)kBraveNewsCardPeekFeature {
  return [[Feature alloc]
      initWithFeature:&brave_news::features::kBraveNewsCardPeekFeature];
}

+ (Feature*)kBraveNewsFeedUpdate {
  return [[Feature alloc]
      initWithFeature:&brave_news::features::kBraveNewsFeedUpdate];
}

+ (Feature*)kBraveReduceLanguage {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveReduceLanguage];
}

+ (Feature*)kBraveSearchDefaultAPIFeature {
  return [[Feature alloc]
      initWithFeature:&brave_search::features::kBraveSearchDefaultAPIFeature];
}

+ (Feature*)kBraveRecap {
  return [[Feature alloc] initWithFeature:&brave_recap::features::kBraveRecap];
}

+ (Feature*)kBraveShredFeature {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveShredFeature];
}

+ (Feature*)kBraveShredCacheData {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveShredCacheData];
}

+ (Feature*)kShowUpdatedShieldsPanel {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kShowUpdatedShieldsPanel];
}

+ (Feature*)kBraveIOSDebugAdblock {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveIOSDebugAdblock];
}

+ (Feature*)kBraveIOSEnableFarblingPlugins {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveIOSEnableFarblingPlugins];
}

+ (Feature*)kTransitionToUpstreamHttpsUpgrades {
  return
      [[Feature alloc] initWithFeature:&brave_shields::features::
                                           kTransitionToUpstreamHttpsUpgrades];
}

+ (Feature*)kBraveShowStrictFingerprintingMode {
  return
      [[Feature alloc] initWithFeature:&brave_shields::features::
                                           kBraveShowStrictFingerprintingMode];
}

+ (Feature*)kBraveSync {
  return [[Feature alloc] initWithFeature:&brave_sync::features::kBraveSync];
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
+ (Feature*)kBraveWalletAnkrBalancesFeature {
  return [[Feature alloc]
      initWithFeature:&brave_wallet::features::kBraveWalletAnkrBalancesFeature];
}

+ (Feature*)kBraveWalletBitcoinFeature {
  return [[Feature alloc]
      initWithFeature:&brave_wallet::features::kBraveWalletBitcoinFeature];
}

+ (Feature*)kBraveWalletZCashFeature {
  return [[Feature alloc]
      initWithFeature:&brave_wallet::features::kBraveWalletZCashFeature];
}

+ (Feature*)kBraveWalletCardanoEnabled {
  return [[Feature alloc]
      initWithFeature:&brave_wallet::features::kBraveWalletCardanoFeature];
}
#else
+ (nullable Feature*)kBraveWalletAnkrBalancesFeature {
  return nil;
}

+ (nullable Feature*)kBraveWalletBitcoinFeature {
  return nil;
}

+ (nullable Feature*)kBraveWalletZCashFeature {
  return nil;
}

+ (nullable Feature*)kBraveWalletCardanoEnabled {
  return nil;
}
#endif

+ (Feature*)kConstellationEnclaveAttestation {
  return [[Feature alloc]
      initWithFeature:&p3a::features::kConstellationEnclaveAttestation];
}

+ (Feature*)kCosmeticFilteringExtraPerfMetrics {
  return
      [[Feature alloc] initWithFeature:&brave_shields::features::
                                           kCosmeticFilteringExtraPerfMetrics];
}

+ (Feature*)kCosmeticFilteringJsPerformance {
  return [[Feature alloc] initWithFeature:&brave_shields::features::
                                              kCosmeticFilteringJsPerformance];
}

+ (Feature*)kCosmeticFilteringSyncLoad {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kCosmeticFilteringSyncLoad];
}

+ (Feature*)kNTP {
  return [[Feature alloc]
      initWithFeature:&brave_search_conversion::features::kNTP];
}

+ (Feature*)kSkusFeature {
  return [[Feature alloc] initWithFeature:&skus::features::kSkusFeature];
}

+ (Feature*)kUseDevUpdaterUrl {
  return [[Feature alloc]
      initWithFeature:&brave_component_updater::kUseDevUpdaterUrl];
}

+ (Feature*)kVerboseLoggingFeature {
  return [[Feature alloc]
      initWithFeature:&brave_rewards::features::kVerboseLoggingFeature];
}

+ (Feature*)kBraveHttpsByDefault {
  return [[Feature alloc] initWithFeature:&net::features::kBraveHttpsByDefault];
}

+ (Feature*)kBlockAllCookiesToggle {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBlockAllCookiesToggle];
}

+ (Feature*)kBraveShieldsElementPicker {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kBraveShieldsElementPicker];
}

+ (Feature*)kBraveTranslateEnabled {
  return [[Feature alloc]
      initWithFeature:&brave::features::kBraveTranslateEnabled];
}

+ (Feature*)kBraveAppleTranslateEnabled {
  return [[Feature alloc]
      initWithFeature:&brave::features::kBraveAppleTranslateEnabled];
}

+ (Feature*)kUseBraveUserAgent {
  return [[Feature alloc]
      initWithFeature:&brave_user_agent::features::kUseBraveUserAgent];
}

+ (Feature*)kShouldCancelRequestsForUserAgentChange {
  return [[Feature alloc]
      initWithFeature:&brave_user_agent::features::
                          kShouldCancelRequestsForUserAgentChange];
}

+ (Feature*)kUseProfileWebViewConfiguration {
  return [[Feature alloc]
      initWithFeature:&brave::features::kUseProfileWebViewConfiguration];
}

+ (Feature*)kBraveAllowExternalPurchaseLinks {
  return [[Feature alloc]
      initWithFeature:&brave::features::kBraveAllowExternalPurchaseLinks];
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
+ (Feature*)kBraveWalletCardanoDAppSupportIOS {
  return
      [[Feature alloc] initWithFeature:&brave_wallet::features::
                                           kBraveWalletCardanoDAppSupportIOS];
}
#else
+ (nullable Feature*)kBraveWalletCardanoDAppSupportIOS {
  return nil;
}
#endif

+ (Feature*)kBraveSyncDefaultPasswords {
  return [[Feature alloc]
      initWithFeature:&brave_sync::features::kBraveSyncDefaultPasswords];
}

+ (Feature*)kWebKitAdvancedPrivacyProtections {
  return
      [[Feature alloc] initWithFeature:&brave_shields::features::
                                           kWebKitAdvancedPrivacyProtections];
}

+ (Feature*)kWebKitGlobalPrivacyControl {
  return [[Feature alloc]
      initWithFeature:&brave_shields::features::kWebKitGlobalPrivacyControl];
}

+ (Feature*)kBraveOrigin {
  return
      [[Feature alloc] initWithFeature:&brave_origin::features::kBraveOrigin];
}

+ (Feature*)kUseChromiumWebViewsAutofill {
  return [[Feature alloc]
      initWithFeature:&brave::features::kUseChromiumWebViewsAutofill];
}

+ (Feature*)kQuickViewEnabled {
  return [[Feature alloc] initWithFeature:&brave::features::kQuickViewEnabled];
}

+ (Feature*)kSerpMetricsFeature {
  return [[Feature alloc] initWithFeature:&serp_metrics::kSerpMetricsFeature];
}

+ (Feature*)kPlaylist {
  return [[Feature alloc] initWithFeature:&playlist::features::kPlaylist];
}

+ (Feature*)kPlaylistOfflineCacheEnabled {
  return [[Feature alloc]
      initWithFeature:&playlist::features::kPlaylistOfflineCacheEnabled];
}

+ (Feature*)kPlaylistCacheFirstEnabled {
  return [[Feature alloc]
      initWithFeature:&playlist::features::kPlaylistCacheFirstEnabled];
}

+ (Feature*)kTopsitesEnabled {
  return
      [[Feature alloc] initWithFeature:&topsites::features::kTopsitesEnabled];
}

+ (Feature*)kBrowserToolbarRefactorEnabled {
  return [[Feature alloc]
      initWithFeature:&brave::features::kBrowserToolbarRefactorEnabled];
}

+ (Feature*)kUseChromiumSearchEngines {
  return [[Feature alloc]
      initWithFeature:&brave::features::kUseChromiumSearchEngines];
}

+ (Feature*)kTabGroupsEnabled {
  return [[Feature alloc] initWithFeature:&brave::features::kTabGroupsEnabled];
}

+ (Feature*)kBraveSearchVerticalsEnabled {
  return [[Feature alloc]
      initWithFeature:&brave::features::kBraveSearchVerticalsEnabled];
}

+ (Feature*)kOverrideWebViewLayoutParameters {
  return [[Feature alloc]
      initWithFeature:&brave::features::kOverrideWebViewLayoutParameters];
}

@end
