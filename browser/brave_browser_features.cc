/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_browser_features.h"

#include "brave/components/v8/buildflags/buildflags.h"
#include "build/build_config.h"

namespace features {

BASE_FEATURE(kBraveNewTabPageRefreshEnabled,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Cleanup Session Cookies on browser restart if Session Restore is enabled.
BASE_FEATURE(kBraveCleanupSessionCookiesOnSessionRestore,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Sanitize url before copying, replaces default ctrl+c hotkey for urls.
BASE_FEATURE(kBraveCopyCleanLinkByDefault,
             "brave-copy-clean-link-by-default",
#if BUILDFLAG(IS_MAC)
             base::FEATURE_DISABLED_BY_DEFAULT
#else
             base::FEATURE_ENABLED_BY_DEFAULT
#endif
);

BASE_FEATURE(kBraveCopyCleanLinkFromJs, base::FEATURE_ENABLED_BY_DEFAULT);

// Enables rounded corners on the main content areas by default (when the user
// has not explicitly set the pref).
BASE_FEATURE(kBraveRoundedCornersByDefault,
             "brave-web-view-rounded-corners",
             base::FEATURE_DISABLED_BY_DEFAULT);

// Disable download warnings for dangerous files when Safe Browsing is
// disabled.
BASE_FEATURE(kBraveOverrideDownloadDangerLevel,
             "brave-override-download-danger-level",
             base::FEATURE_DISABLED_BY_DEFAULT);

// Enable "day zero" experiment modifications, for potential user
// retention improvements.
BASE_FEATURE(kBraveDayZeroExperiment,
             base::FEATURE_DISABLED_BY_DEFAULT);

// Allows Brave shields to intercept WebSocket requests coming from
// Shared/Service workers.
BASE_FEATURE(kBraveEnableShieldsForWebSocketsFromWorkers,
             base::FEATURE_ENABLED_BY_DEFAULT);

#if BUILDFLAG(BRAVE_V8_ENABLE_DRUMBRAKE)
// Run WebAssembly code in the DrumBrake interpreter instead of the optimizing
// compiler. Automatically enabled when V8 is in jitless mode.
BASE_FEATURE(kBraveWebAssemblyJitless,
             base::FEATURE_DISABLED_BY_DEFAULT);
#endif  // BUILDFLAG(BRAVE_V8_ENABLE_DRUMBRAKE)

// Controls V8 jitless mode. When enabled, V8 runs in jitless
// mode, which reduces performance but improves security.
BASE_FEATURE(kBraveV8JitlessMode,
             base::FEATURE_DISABLED_BY_DEFAULT);

#if BUILDFLAG(IS_ANDROID)
// Controls the dynamic colors preference default when the user has not made a
// choice. Dynamic colors are available on Android 12 and above.
BASE_FEATURE(kBraveAndroidDynamicColorsByDefault,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Enable fresh NTP display after idle expiration on Android.
// This feature allows showing a refreshed NTP when the app has been idle
// for a specified duration.
BASE_FEATURE(kBraveFreshNtpAfterIdleExperiment,
             base::FEATURE_ENABLED_BY_DEFAULT);

// Enable custom search engines on Android, allowing users to add, edit, and
// remove their own search engine entries from the search engine settings.
BASE_FEATURE(kBraveCustomSearchEngines, base::FEATURE_ENABLED_BY_DEFAULT);

// Expose Brave's replacement "Tabs and tab groups" settings screen on Android.
BASE_FEATURE(kBraveAndroidTabGroupsSettings, base::FEATURE_ENABLED_BY_DEFAULT);

// Merge the "Install" and "Create shortcut" app menu options into a single
// "Add to Home screen" action on Android.
BASE_FEATURE(kBraveAndroidMergeInstallPwaAndCreateShortcut,
             base::FEATURE_DISABLED_BY_DEFAULT);

// Enable browser extensions on Android.
BASE_FEATURE(kBraveAndroidExtensions, base::FEATURE_DISABLED_BY_DEFAULT);

// Shows a quick search engine selection during first run, and tags quick
// searches as the test group.
BASE_FEATURE(kQuickSearchLite, base::FEATURE_DISABLED_BY_DEFAULT);

// Tags quick searches as the control group of the quick search engines study.
BASE_FEATURE(kQuickSearchControlParam, base::FEATURE_DISABLED_BY_DEFAULT);

// Adds a Customize step to onboarding, with the Customize button on the left
// or the right.
BASE_FEATURE(kOnboardingCustomizeStepLeft, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kOnboardingCustomizeStepRight, base::FEATURE_DISABLED_BY_DEFAULT);
#endif  // BUILDFLAG(IS_ANDROID)

// The variant of the "day zero" experiment. i.e. A, B, C, D, etc.
const base::FeatureParam<std::string> kBraveDayZeroExperimentVariant{
    &kBraveDayZeroExperiment,
    /*name=*/"variant",
    /*default_value=*/""};

#if BUILDFLAG(IS_ANDROID)
// The variant of the fresh NTP experiment: B (the default) or A for the control
// arm.
const base::FeatureParam<std::string> kBraveFreshNtpAfterIdleExperimentVariant{
    &kBraveFreshNtpAfterIdleExperiment,
    /*name=*/"variant",
    /*default_value=*/"B"};

const base::FeatureParam<bool> kQuickSearchLiteNewUserOnly{
    &kQuickSearchLite, "new_user_only", true};
const base::FeatureParam<bool> kOnboardingCustomizeStepLeftNewUserOnly{
    &kOnboardingCustomizeStepLeft, "new_user_only", true};
const base::FeatureParam<bool> kOnboardingCustomizeStepRightNewUserOnly{
    &kOnboardingCustomizeStepRight, "new_user_only", true};
#endif  // BUILDFLAG(IS_ANDROID)

}  // namespace features
