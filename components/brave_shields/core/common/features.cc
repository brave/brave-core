// Copyright (c) 2020 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/core/common/features.h"

namespace brave_shields::features {

BASE_FEATURE(kAdBlockDefaultResourceUpdateInterval,
             base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, Brave will block first-party requests that appear in a filter
// list when Shields is in "standard" blocking mode. When disabled, Brave will
// allow first-party requests in "standard" blocking mode regardless of whether
// or not they appear in a filter list.
BASE_FEATURE(kBraveAdblockDefault1pBlocking, base::FEATURE_DISABLED_BY_DEFAULT);
// When enabled, Brave will issue DNS queries for requests that the adblock
// engine has not blocked, then check them again with the original hostname
// substituted for any canonical name found.
BASE_FEATURE(kBraveAdblockCnameUncloaking, base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, script bodies whose SHA-256 is on the content hash list are
// re-checked against the adblock engine using the list's canonical path, so
// renamed or proxied copies of known trackers can be blocked or replaced.
BASE_FEATURE(kBraveAdblockContentHashBlocking,
             base::FEATURE_DISABLED_BY_DEFAULT);
// Also requires CARB. Replacing a service worker can persist across restarts.
BASE_FEATURE(kBraveAdblockContentHashWorkers,
             base::FEATURE_DISABLED_BY_DEFAULT);
// When enabled, Brave will apply HTML element collapsing to all images and
// iframes that initiate a blocked network request.
BASE_FEATURE(kBraveAdblockCollapseBlockedElements,
             base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, Brave will enable "Easylist-Cookie List" by default unless
// overridden by a locally set preference.
BASE_FEATURE(kBraveAdblockCookieListDefault, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kBraveAdblockCosmeticFiltering, base::FEATURE_ENABLED_BY_DEFAULT);
// Brave will apply cosmetic filters with procedural operators like
// `:has-text(...)` and `:upward(...)`.
BASE_FEATURE(kBraveAdblockProceduralFiltering,
             base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kBraveAdblockScriptletDebugLogs,
             base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kBraveAdblockCspRules, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kBraveAdblockReplaceRules, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kBraveAdblockShowHiddenComponents,
             base::FEATURE_DISABLED_BY_DEFAULT);
// When enabled, Brave will enable "Fanboy's Mobile Notifications List" by
// default unless overridden by a locally set preference.
BASE_FEATURE(kBraveAdblockMobileNotificationsListDefault,
             base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, Brave will enable "Brave Experimental Adblock Rules" list by
// default unless overridden by a locally set preference.
// NOTE: this should only be turned on by default in Nightly and Beta.
BASE_FEATURE(kBraveAdblockExperimentalListDefault,
             base::FEATURE_DISABLED_BY_DEFAULT);
// When enabled, Brave will block domains listed in the user's selected adblock
// filters and present a security interstitial with choice to proceed and
// optionally whitelist the domain.
// Domain block filters look like this:
// ||ads.example.com^
BASE_FEATURE(kBraveDomainBlock, base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, Brave will attempt to enable 1PES mode in a standard blocking
// mode when a user visists a domain that is present in currently active adblock
// filters. 1PES will be enabled only if neither cookies nor localStorage data
// is stored for the website.
BASE_FEATURE(kBraveDomainBlock1PES, base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, network requests initiated by extensions will be checked and
// potentially blocked by Brave Shields.
BASE_FEATURE(kBraveExtensionNetworkBlocking, base::FEATURE_DISABLED_BY_DEFAULT);
// Enables Brave farbling (randomization of fingerprinting-susceptible WebAPIs).
BASE_FEATURE(kBraveFarbling, base::FEATURE_ENABLED_BY_DEFAULT);
// Enables different farbling token across browser restarts.
BASE_FEATURE(kBraveFarblingTokenReset, base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, language headers and APIs may be altered by Brave Shields.
BASE_FEATURE(kBraveReduceLanguage, base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, brave shred feature will be available
BASE_FEATURE(kBraveShredFeature,
#if BUILDFLAG(IS_IOS) || BUILDFLAG(IS_ANDROID)
             base::FEATURE_ENABLED_BY_DEFAULT);
#else
             base::FEATURE_DISABLED_BY_DEFAULT);
#endif
// When enabled, brave shred will clear all cache data when shredding.
BASE_FEATURE(kBraveShredCacheData,
#if BUILDFLAG(IS_IOS)
             base::FEATURE_ENABLED_BY_DEFAULT);
#else
             base::FEATURE_DISABLED_BY_DEFAULT);
#endif
// When enabled, will display debug menu for adblock features in the Shields
// panel.
BASE_FEATURE(kBraveIOSDebugAdblock, base::FEATURE_DISABLED_BY_DEFAULT);
// When enabled, will farble navigator.plugins.
BASE_FEATURE(kBraveIOSEnableFarblingPlugins, base::FEATURE_ENABLED_BY_DEFAULT);
// When enabled, show Strict (aggressive) fingerprinting mode in Brave Shields.
BASE_FEATURE(kBraveShowStrictFingerprintingMode,
             base::FEATURE_DISABLED_BY_DEFAULT);
// load the cosmetic filter rules using sync ipc
BASE_FEATURE(kCosmeticFilteringSyncLoad,
             "CosmeticFilterSyncLoad",
             base::FEATURE_ENABLED_BY_DEFAULT);
// If the feature flag is on, we show the Block all Cookies toggle
BASE_FEATURE(kBlockAllCookiesToggle,
#if BUILDFLAG(IS_IOS)
             base::FEATURE_ENABLED_BY_DEFAULT);
#else
             base::FEATURE_DISABLED_BY_DEFAULT);
#endif
// when enabled, allow to select and block HTML elements
BASE_FEATURE(kBraveShieldsElementPicker, base::FEATURE_ENABLED_BY_DEFAULT);

BASE_FEATURE(kAdblockOnlyMode,
#if BUILDFLAG(IS_IOS) || BUILDFLAG(IS_ANDROID)
             base::FEATURE_DISABLED_BY_DEFAULT);
#else
             base::FEATURE_ENABLED_BY_DEFAULT);
#endif  // BUILDFLAG(IS_IOS) || BUILDFLAG(IS_ANDROID)

// Enables extra TRACE_EVENTs in content filter js. The feature is
// primary designed for local debugging.
BASE_FEATURE(kCosmeticFilteringExtraPerfMetrics,
             base::FEATURE_DISABLED_BY_DEFAULT);

BASE_FEATURE(kCosmeticFilteringJsPerformance, base::FEATURE_ENABLED_BY_DEFAULT);

BASE_FEATURE(kWebKitAdvancedPrivacyProtections,
             base::FEATURE_DISABLED_BY_DEFAULT);

// When enabled, WebKit attaches the Global Privacy Control signal to iOS
// navigation requests.
BASE_FEATURE(kWebKitGlobalPrivacyControl, base::FEATURE_ENABLED_BY_DEFAULT);

// Use upstream's HTTPS upgrade implementation instead of Brave's own.
BASE_FEATURE(kTransitionToUpstreamHttpsUpgrades,
             base::FEATURE_DISABLED_BY_DEFAULT);

constexpr base::FeatureParam<int> kComponentUpdateCheckIntervalMins{
    &kAdBlockDefaultResourceUpdateInterval, "update_interval_mins", 100};

constexpr base::FeatureParam<std::string>
    kCosmeticFilteringSubFrameFirstSelectorsPollingDelayMs{
        &kCosmeticFilteringJsPerformance, "subframes_first_query_delay_ms",
        "1000"};

constexpr base::FeatureParam<std::string>
    kCosmeticFilteringswitchToSelectorsPollingThreshold{
        &kCosmeticFilteringJsPerformance, "switch_to_polling_threshold",
        "1000"};

constexpr base::FeatureParam<std::string>
    kCosmeticFilteringFetchNewClassIdRulesThrottlingMs{
        &kCosmeticFilteringJsPerformance, "fetch_throttling_ms", "100"};

BASE_FEATURE(kAdblockOverrideRegexDiscardPolicy,
             base::FEATURE_DISABLED_BY_DEFAULT);

constexpr base::FeatureParam<int>
    kAdblockOverrideRegexDiscardPolicyCleanupIntervalSec{
        &kAdblockOverrideRegexDiscardPolicy, "cleanup_interval_sec", 0};

constexpr base::FeatureParam<int>
    kAdblockOverrideRegexDiscardPolicyDiscardUnusedSec{
        &kAdblockOverrideRegexDiscardPolicy, "discard_unused_sec", 180};

BASE_FEATURE(kShowUpdatedShieldsPanel, base::FEATURE_ENABLED_BY_DEFAULT);

// When enabled, adblock engines are serialized to DAT files on disk after
// filter set loading. On subsequent startups, the cached DAT is loaded
// instead of reprocessing filter lists, improving startup time.
BASE_FEATURE(kAdblockDATCache,
#if BUILDFLAG(IS_IOS)
             base::FEATURE_DISABLED_BY_DEFAULT);
#else
             base::FEATURE_ENABLED_BY_DEFAULT);
#endif

}  // namespace brave_shields::features
