/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "brave/browser/brave_local_state_prefs.h"
#include "brave/browser/brave_profile_prefs.h"
#include "brave/browser/brave_stats/buildflags.h"
#include "brave/browser/misc_metrics/fingerprint_frequency_metrics.h"
#include "brave/browser/misc_metrics/uptime_monitor_impl.h"
#include "brave/browser/translate/brave_translate_prefs_migration.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_account/prefs.h"
#include "brave/components/brave_adaptive_captcha/prefs_util.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_search/browser/backup_results_metrics.h"
#include "brave/components/brave_search_conversion/p3a.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_p3a.h"
#include "brave/components/brave_sync/brave_sync_prefs.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/ipfs/ipfs_prefs.h"
#include "brave/components/l10n/common/prefs.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_service.h"
#include "brave/components/ntp_background_images/buildflags/buildflags.h"
#include "brave/components/ntp_background_images/common/view_counter_pref_registry.h"
#include "brave/components/omnibox/browser/brave_omnibox_prefs.h"
#include "brave/components/p3a/metric_log_store.h"
#include "brave/components/p3a/rotation_scheduler.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "chrome/browser/browser_process.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/pref_names.h"
#include "components/gcm_driver/gcm_buildflags.h"
#include "components/prefs/pref_service.h"
#include "extensions/buildflags/buildflags.h"

#if BUILDFLAG(ENABLE_BRAVE_STATS_UPDATER)
#include "brave/browser/brave_stats/brave_stats_updater.h"
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/browser/model_service.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_ads/core/public/prefs/obsolete_pref_util.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/browser/brave_news_p3a.h"
#include "brave/components/brave_news/common/p3a_pref_names.h"
#include "brave/components/brave_news/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/browser/brave_rewards/rewards_prefs_util.h"
#endif

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/bookmark/bookmark_helper.h"
#include "brave/browser/ui/webui/brave_new_tab_page_refresh/new_tab_page_initializer.h"
#include "brave/browser/ui/webui/brave_welcome_page/brave_welcome_page_prefs.h"

// Defined in //brave/browser/ui:brave_tab_prefs, linked through
// //brave/browser:core.
namespace brave_tabs {
void MigrateBraveProfilePrefs(PrefService* prefs);
void MaybeApplyVerticalTabMigrationTestingOverride(PrefService* prefs);
}  // namespace brave_tabs
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/components/brave_vpn/common/brave_vpn_utils.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/decentralized_dns/core/utils.h"
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/components/local_ai/core/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/components/tor/pref_names.h"
#include "brave/components/tor/tor_profile_service.h"
#include "brave/components/tor/tor_utils.h"
#endif

#if !BUILDFLAG(USE_GCM_FROM_PLATFORM)
#include "brave/browser/gcm_driver/brave_gcm_utils.h"
#endif

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
#include "brave/browser/ntp_background/ntp_background_prefs.h"
#endif

#if defined(TOOLKIT_VIEWS)
#include "brave/components/sidebar/browser/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_SPEEDREADER)
#include "brave/components/speedreader/speedreader_pref_migration.h"
#endif

#if BUILDFLAG(ENABLE_PSST)
#include "brave/components/psst/core/browser/pref_names.h"
#endif

#if !BUILDFLAG(ENABLE_EXTENSIONS)
// CHROMIUM_SRC_NOLINT
#define CHROME_BROWSER_WEB_APPLICATIONS_WEB_APP_PROVIDER_H_
#endif  // !BUILDFLAG(ENABLE_EXTENSIONS)

namespace {

// Matches how `ProfileImpl` determines whether a profile is a regular one.
// The user data dir is read from `PathService` rather than `ProfileManager`,
// since tests may create profiles without a `ProfileManager`.
bool IsRegularProfilePath(const base::FilePath& profile_path) {
  const base::FilePath user_data_dir =
      base::PathService::CheckedGet(chrome::DIR_USER_DATA);
  if (profile_path == user_data_dir.Append(chrome::kGuestProfileDir)) {
    return false;
  }
#if !BUILDFLAG(IS_CHROMEOS) && !BUILDFLAG(IS_ANDROID)
  if (profile_path == user_data_dir.Append(chrome::kSystemProfileDir)) {
    return false;
  }
#endif  // !BUILDFLAG(IS_CHROMEOS) && !BUILDFLAG(IS_ANDROID)
  return true;
}

// Runs before the upstream body of MigrateObsoleteProfilePrefs().
// BEGIN_MIGRATE_OBSOLETE_PROFILE_PREFS
void MigrateObsoleteBraveProfilePrefsBeforeChromium(
    PrefService* profile_prefs) {
  DCHECK(profile_prefs);

#if !BUILDFLAG(USE_GCM_FROM_PLATFORM)
  // Added 02/2020.
  // Must run before Chromium's migration: it moves a Chromium pref into a
  // Brave one.
  gcm::MigrateGCMPrefs(profile_prefs);
#endif

#if !BUILDFLAG(IS_ANDROID)
  // Added 06/2025.
  // Must run before Chromium's migration: it moves a Chromium pref into a
  // Brave one.
  brave_welcome_page::prefs::MigratePrefs(profile_prefs);
#endif  // !BUILDFLAG(IS_ANDROID)
}

// Runs after the upstream body of MigrateObsoleteProfilePrefs().
void MigrateObsoleteBraveProfilePrefsAfterChromium(
    PrefService* profile_prefs,
    const base::FilePath& profile_path) {
  brave_sync::MigrateBraveSyncPrefs(profile_prefs);

#if !BUILDFLAG(IS_ANDROID)
  // Added 10/2022
  profile_prefs->ClearPref(kDefaultBrowserLaunchingCount);
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS)
  profile_prefs->ClearPref(kBraveSearchVisitCount);
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  brave_wallet::MigrateObsoleteProfilePrefs(profile_prefs);
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
  // Added 05/2021
  profile_prefs->ClearPref(brave_news::prefs::kBraveNewsIntroDismissed);
#endif
  // Added 07/2021
  profile_prefs->ClearPref(prefs::kNetworkPredictionOptions);

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  // Added 01/2022
  brave_rewards::MigrateObsoleteProfilePrefs(profile_prefs);
#endif

  // Added 05/2022
  translate::ClearMigrationBraveProfilePrefs(profile_prefs);

  // Added 06/2022
#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
  NTPBackgroundPrefs(profile_prefs).MigrateOldPref();
#endif

  // Added 24/11/2022: https://github.com/brave/brave-core/pull/16027
#if !BUILDFLAG(IS_IOS) && !BUILDFLAG(IS_ANDROID)
  profile_prefs->ClearPref(kFTXAccessToken);
  profile_prefs->ClearPref(kFTXOauthHost);
  profile_prefs->ClearPref(kFTXNewTabPageShowFTX);
  profile_prefs->ClearPref(kCryptoDotComNewTabPageShowCryptoDotCom);
  profile_prefs->ClearPref(kCryptoDotComHasBoughtCrypto);
  profile_prefs->ClearPref(kCryptoDotComHasInteracted);
  profile_prefs->ClearPref(kGeminiAccessToken);
  profile_prefs->ClearPref(kGeminiRefreshToken);
  profile_prefs->ClearPref(kNewTabPageShowGemini);
#endif

  // Added 24/11/2022: https://github.com/brave/brave-core/pull/16027
#if !BUILDFLAG(IS_IOS)
  profile_prefs->ClearPref(kBinanceAccessToken);
  profile_prefs->ClearPref(kBinanceRefreshToken);
  profile_prefs->ClearPref(kNewTabPageShowBinance);
  profile_prefs->ClearPref(kBraveSuggestedSiteSuggestionsEnabled);
#endif

  // Added 03/2024
#if BUILDFLAG(ENABLE_TOR)
  profile_prefs->ClearPref(tor::prefs::kAutoOnionRedirect);

  tor::TorProfileService::MigrateObsoleteProfilePrefs(profile_prefs);
#endif

#if defined(TOOLKIT_VIEWS)
  // Added May 2023
  if (profile_prefs->GetBoolean(sidebar::kSidebarAlignmentChangedTemporarily)) {
    // If temporarily changed, it means sidebar is set to right.
    // Just clear alignment prefs as default alignment is changed to right.
    profile_prefs->ClearPref(prefs::kSidePanelHorizontalAlignment);
  }

  profile_prefs->ClearPref(sidebar::kSidebarAlignmentChangedTemporarily);

  // Added 2026-06
  profile_prefs->ClearPref(sidebar::kSidePanelWidth);
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
  brave_news::p3a::prefs::MigrateObsoleteProfileNewsMetricsPrefs(profile_prefs);
  // Added 2026-11
  brave_news::prefs::MigrateProfilePrefs(profile_prefs);
#endif

  // Added 2023-09
  ntp_background_images::MigrateObsoleteProfilePrefs(profile_prefs);

#if BUILDFLAG(ENABLE_BRAVE_ADS)
  // Added 2023-11
  brave_ads::MigrateObsoleteProfilePrefs(profile_prefs);
#endif

  brave_shields::MigrateObsoleteProfilePrefs(profile_prefs);

#if !BUILDFLAG(IS_ANDROID)
  // Added 2024-01
  brave_tabs::MigrateBraveProfilePrefs(profile_prefs);
  // Dev/QA override for vertical tab migration testing
  brave_tabs::MaybeApplyVerticalTabMigrationTestingOverride(profile_prefs);
#endif  // !BUILDFLAG(IS_ANDROID)

  // Added 2024-04
#if BUILDFLAG(ENABLE_AI_CHAT)
  ai_chat::ModelService::MigrateProfilePrefs(profile_prefs);
#endif

  // Added 2024-05
  ipfs::ClearDeprecatedIpfsPrefs(profile_prefs);

  // Added 2024-07
  profile_prefs->ClearPref(kHangoutsEnabled);

  // Added 2024-10
  brave_adaptive_captcha::MigrateObsoleteProfilePrefs(profile_prefs);

#if BUILDFLAG(IS_ANDROID)
  // Added 27/11/2024: https://github.com/brave/brave-core/pull/26719
  profile_prefs->ClearPref(kSafetynetCheckFailed);
  profile_prefs->ClearPref(kSafetynetStatus);
#endif  // BUILDFLAG(IS_ANDROID)

  // Added 2025-05
#if !BUILDFLAG(IS_IOS) && !BUILDFLAG(IS_ANDROID)
  profile_prefs->ClearPref(kWebTorrentEnabled);
#endif

  // Added 2025-08 - Speedreader preference migration
#if BUILDFLAG(ENABLE_SPEEDREADER)
  speedreader::MigrateObsoleteProfilePrefs(profile_prefs);
#endif

  // Added 2026-03
#if !BUILDFLAG(IS_ANDROID)
  brave_new_tab_page_refresh::NewTabPageInitializer::MigrateProfilePrefs(
      profile_prefs);
#endif

  // Added 2026-05
  // Migration of social media blocking preferences to local state. Only
  // regular profiles are migrated, so that the System or Guest profile can't
  // mark the migration as done without the user's settings.
  if (IsRegularProfilePath(profile_path)) {
    brave_shields::MigrateObsoleteProfilePrefsForAdBlockService(
        profile_prefs, g_browser_process->local_state());
  }

  // Added 2026-06
  brave_account::prefs::MigrateObsoleteProfilePrefs(profile_prefs);

  // Added 2026-06
  profile_prefs->ClearPref(kTabsSearchShow);

  // Added 2026-09
#if !BUILDFLAG(IS_ANDROID)
  brave::MigrateBookmarkState(profile_prefs);
#endif

  // Added 2026-11
#if BUILDFLAG(ENABLE_PSST)
  profile_prefs->ClearPref(psst::prefs::kPsstInfobarShownCounter);
  profile_prefs->ClearPref(psst::prefs::kPsstInfobarDeclineCounter);
  profile_prefs->ClearPref(psst::prefs::kPsstInfobarEnabled);
#endif

  // END_MIGRATE_OBSOLETE_PROFILE_PREFS
}

// Runs after the upstream body of MigrateObsoleteLocalStatePrefs().
// BEGIN_MIGRATE_OBSOLETE_LOCAL_STATE_PREFS
void MigrateObsoleteBraveLocalStatePrefsAfterChromium(
    PrefService* local_state) {
#if BUILDFLAG(ENABLE_TOR)
  // Added 4/2021.
  tor::MigrateLastUsedProfileFromLocalStatePrefs(local_state);
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  decentralized_dns::MigrateObsoleteLocalStatePrefs(local_state);
#endif

#if !BUILDFLAG(IS_ANDROID)
  // Added 10/2022
  local_state->ClearPref(kDefaultBrowserPromptEnabled);
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  // Added 09/2024
  brave_vpn::MigrateLocalStatePrefs(local_state);
#endif

  misc_metrics::UptimeMonitorImpl::MigrateObsoletePrefs(local_state);
  misc_metrics::FingerprintFrequencyMetrics::MigrateObsoletePrefs(local_state);
  brave_search::BackupResultsMetrics::MigrateObsoleteLocalStatePrefs(
      local_state);
  brave_search_conversion::p3a::MigrateObsoleteLocalStatePrefs(local_state);
  brave_shields::MigrateObsoletePrefsForAdBlockService(local_state);
#if BUILDFLAG(ENABLE_BRAVE_STATS_UPDATER)
  brave_stats::MigrateObsoleteLocalStatePrefs(local_state);
#endif
  brave_l10n::MigrateObsoleteLocalStatePrefs(local_state);
  p3a::MetricLogStore::MigrateObsoleteLocalStatePrefs(local_state);
  p3a::RotationScheduler::MigrateObsoleteLocalStatePrefs(local_state);
#if BUILDFLAG(ENABLE_BRAVE_ADS)
  brave_ads::MigrateObsoleteLocalStatePrefs(local_state);
#endif
  ntp_background_images::NTPBackgroundImagesService::
      MigrateObsoleteLocalStatePrefs(local_state);
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  brave_wallet::MigrateObsoleteLocalStatePrefs(local_state);
#endif
#if BUILDFLAG(ENABLE_LOCAL_AI)
  // Added 2026-11.
  local_ai::prefs::MigrateObsoleteLocalStatePrefs(local_state);
#endif
  // END_MIGRATE_OBSOLETE_LOCAL_STATE_PREFS
}

}  // namespace

#include <chrome/browser/prefs/browser_prefs.cc>

#if !BUILDFLAG(ENABLE_EXTENSIONS)
#undef CHROME_BROWSER_WEB_APPLICATIONS_WEB_APP_PROVIDER_H_
#endif  // !BUILDFLAG(ENABLE_EXTENSIONS)
