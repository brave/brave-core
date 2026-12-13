// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_PREF_NAMES_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_PREF_NAMES_H_

namespace brave_shields {
namespace prefs {

inline constexpr char kAdBlockCheckedDefaultRegion[] =
    "brave.ad_block.checked_default_region";
inline constexpr char kAdBlockCheckedAllDefaultRegions[] =
    "brave.ad_block.checked_all_default_regions";
inline constexpr char kAdBlockCookieListOptInShown[] =
    "brave.ad_block.cookie_list_opt_in_shown";
inline constexpr char kAdBlockCookieListSettingTouched[] =
    "brave.ad_block.cookie_list_setting_touched";
inline constexpr char kAdBlockMobileNotificationsListSettingTouched[] =
    "brave.ad_block.mobile_notifications_list_setting_touched";

inline constexpr char kAdBlockCustomFilters[] = "brave.ad_block.custom_filters";
inline constexpr char kAdBlockRegionalFilters[] =
    "brave.ad_block.regional_filters";
inline constexpr char kAdBlockListSubscriptions[] =
    "brave.ad_block.list_subscriptions";
inline constexpr char kAdBlockDebugMode[] = "brave.ad_block.debug_mode";
inline constexpr char kAdBlockDeveloperMode[] = "brave.ad_block.developer_mode";

inline constexpr char kMigratedAdblockSocialMediaBlockingSettings[] =
    "brave.migrated_adblock_social_media_blocking_settings";
inline constexpr char kFBEmbedControlType[] = "brave.shields.fb_embed_default";
inline constexpr char kTwitterEmbedControlType[] =
    "brave.shields.twitter_embed_default";
inline constexpr char kLinkedInEmbedControlType[] =
    "brave.shields.linkedin_embed_default";

inline constexpr char kReduceLanguageEnabled[] = "brave.reduce_language";
inline constexpr char kHttpsUpgradeSettingsMigrated[] =
    "brave.https_upgrade_settings_migrated";

inline constexpr char kAdBlockOnlyModeEnabled[] =
    "brave.shields.adblock_only_mode_enabled";
inline constexpr char kAdBlockOnlyModeWasEnabledForSupportedLocale[] =
    "brave.shields.adblock_only_mode_was_enabled_for_supported_locale";
inline constexpr char kShieldsDisabledCount[] = "brave.shields.disabled_count";
inline constexpr char kAdBlockOnlyModePromptDismissed[] =
    "brave.shields.adblock_only_mode_prompt_dismissed";
inline constexpr char kAllowElementBlockerInPrivateMode[] =
    "brave.allow_element_blocker_in_private_mode";
inline constexpr char kShredBrowsingHistoryEnabled[] =
    "brave.shields.shred_browsing_history";
inline constexpr char kSameDomainNavigationOnlyEnabled[] =
    "brave.shields.same_domain_navigation_only";

inline constexpr char kAdsBlocked[] = "brave.stats.ads_blocked";
// We no longer update this pref, but we keep it around for now because it's
// added to kAdsBlocked when being displayed.
inline constexpr char kTrackersBlocked[] = "brave.stats.trackers_blocked";
inline constexpr char kJavascriptBlocked[] = "brave.stats.javascript_blocked";
inline constexpr char kHttpsUpgradesStat[] = "brave.stats.https_upgrades";
inline constexpr char kFingerprintingBlocked[] =
    "brave.stats.fingerprinting_blocked";

}  // namespace prefs
}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CORE_COMMON_PREF_NAMES_H_
