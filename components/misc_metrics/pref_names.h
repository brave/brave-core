/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_MISC_METRICS_PREF_NAMES_H_
#define BRAVE_COMPONENTS_MISC_METRICS_PREF_NAMES_H_

namespace misc_metrics {
inline constexpr char kMiscMetricsBrowserUsageList[] =
    "brave.misc_metrics.browser_usage";
inline constexpr char kMiscMetricsMenuDismissStorage[] =
    "brave.misc_metrics.menu_dismiss_storage";
inline constexpr char kMiscMetricsMenuGroupActionCounts[] =
    "brave.misc_metrics.menu_group_actions";
inline constexpr char kMiscMetricsMenuShownStorage[] =
    "brave.misc_metrics.menu_shown_storage";
inline constexpr char kMiscMetricsPagesLoadedCount[] =
    "brave.core_metrics.pages_loaded";
inline constexpr char kMiscMetricsPagesReloadedCount[] =
    "brave.core_metrics.pages_reloaded";
inline constexpr char kMiscMetricsInterstitialAllowDecisionCount[] =
    "brave.misc_metrics.interstitial_allow_decisions";
inline constexpr char kMiscMetricsFailedHTTPSUpgradeCount[] =
    "brave.misc_metrics.failed_https_upgrades";
inline constexpr char kMiscMetricsFailedHTTPSUpgradeMetricAddedTime[] =
    "brave.misc_metrics.failed_https_upgrade_metric_added_time";
inline constexpr char kMiscMetricsPrivacyHubViews[] =
    "brave.misc_metrics.privacy_hub_views";
inline constexpr char kMiscMetricsOpenTabsStorage[] =
    "brave.misc_metrics.open_tabs_storage";
inline constexpr char kMiscMetricsGroupTabsStorage[] =
    "brave.misc_metrics.group_tabs_storage";
inline constexpr char kMiscMetricsPinnedTabsStorage[] =
    "brave.misc_metrics.pinned_tabs_storage";

inline constexpr char kMiscMetricsSearchSwitchedAwayFromBrave[] =
    "brave.misc_metrics.search_switched_from_brave";
inline constexpr char kMiscMetricsSearchBraveQueryCount[] =
    "brave.misc_metrics.search_brave_query_count";
inline constexpr char kMiscMetricsBraveSearchReportFrameStartTime[] =
    "brave.misc_metrics.brave_search_report_frame_start_time";
inline constexpr char kMiscMetricsBraveSearchQueryCounts[] =
    "brave.misc_metrics.brave_search_query_counts";

inline constexpr char kMiscMetricsTotalDnsRequestStorage[] =
    "brave.misc_metrics.total_dns_requests";
inline constexpr char kMiscMetricsUpgradedDnsRequestStorage[] =
    "brave.misc_metrics.upgraded_dns_requests";
inline constexpr char kMiscMetricsLastDohFallback[] =
    "brave.misc_metrics.last_doh_fallback";

inline constexpr char kDailyUptimesListPrefName[] =
    "daily_uptimes";  // DEPRECATED
inline constexpr char kDailyUptimeSumPrefName[] =
    "brave.misc_metrics.uptime_sum";
inline constexpr char kDailyUptimeFrameStartTimePrefName[] =
    "brave.misc_metrics.uptime_frame_start_time_v2";
inline constexpr char kWeeklyUptimeStoragePrefName[] =
    "brave.misc_metrics.weekly_uptime_storage";

inline constexpr char kMiscMetricsTabSwitcherNewTabsStorage[] =
    "brave.misc_metrics.tab_switcher_new_tabs_storage";
inline constexpr char kMiscMetricsTotalNewTabsStorage[] =
    "brave.misc_metrics.total_new_tabs_storage";
inline constexpr char kMiscMetricsNewTabLocationBarEntriesStorage[] =
    "brave.misc_metrics.new_tab_location_bar_entries_storage";
inline constexpr char kMiscMetricsTotalLocationBarEntriesStorage[] =
    "brave.misc_metrics.total_location_bar_entries_storage";

inline constexpr char kMiscMetricsDayZeroVariantAtInstall[] =
    "brave.misc_metrics.day_zero_variant_at_install";
inline constexpr char kMiscMetricsLastDayZeroReport[] =
    "brave.misc_metrics.last_day_zero_report";

inline constexpr char kMiscMetricsNTPWidgetUsageStorage[] =
    "brave.misc_metrics.ntp_widget_usage";

inline constexpr char kMiscMetricsSplitViewUsageStorage[] =
    "brave.misc_metrics.split_view_usage";

inline constexpr char kMiscMetricsMediaSessionPlayingTime[] =
    "brave.misc_metrics.media_session_playing_time";
inline constexpr char kMiscMetricsMediaSessionActiveProcessTime[] =
    "brave.misc_metrics.media_session_active_process_time";
inline constexpr char kMiscMetricsMediaSessionFrameStartTime[] =
    "brave.misc_metrics.media_session_frame_start_time";
inline constexpr char kMiscMetricsNavSourceReportFrameStartTime[] =
    "brave.misc_metrics.nav_source_report_frame_start_time";
inline constexpr char kMiscMetricsNavSourceCounts[] =
    "brave.misc_metrics.nav_source_counts";

inline constexpr char kMiscMetricsQuickSearchActionStorage[] =
    "brave.misc_metrics.quick_search_actions";
inline constexpr char kMiscMetricsQuickSearchLastClickTime[] =
    "brave.misc_metrics.quick_search_last_click_time";

inline constexpr char kMiscMetricsCombinedSearchStudyFrameStartTime[] =
    "brave.misc_metrics.combined_search_study_frame_start_time";
inline constexpr char kMiscMetricsCombinedSearchStudySearchMade[] =
    "brave.misc_metrics.combined_search_study_search_made";
inline constexpr char kMiscMetricsCombinedSearchStudyMediaTime[] =
    "brave.misc_metrics.combined_search_study_media_time";

inline constexpr char kMiscMetricsFingerprintHashes[] =
    "brave.misc_metrics.fp_hashes";
inline constexpr char kMiscMetricsFingerprintChangeCounts[] =
    "brave.misc_metrics.fp_change_counts";  // DEPRECATED
inline constexpr char kMiscMetricsFingerprintReportFrameStartTime[] =
    "brave.misc_metrics.fp_report_frame_start_time";
inline constexpr char kMiscMetricsFingerprintLastExecutionTime[] =
    "brave.misc_metrics.fp_last_execution_time";

// Recorded in page_load_metrics_initialize.cc via captcha_metrics.cc
inline constexpr char kMiscMetricsCaptchaDictionaryPref[] =
    "brave.misc_metrics.captcha_dict";
// This helps in respecting the 24 hours boundary from the last time the
// metrics was recorded. Metrics are recorded from inside the browser
// process which keeps track of a 24 hour timer in-memory. So, if the
// process dies and restarted again within the 24h mark, we wouldn't want to
// emit the histogram again. So, keeping this last track timer helps to keep
// that window tight across process restarts. See captcha_metrics.cc for
// implementation details.
inline constexpr char kMiscMetricsCaptchaLastRecordTime[] =
    "brave.misc_metrics.captcha_last_record_time";
// Recorded in captcha_rate_metrics.cc. Stores weekly interactive-captcha rates
// keyed by browsing configuration. Baseline is the first key.
inline constexpr char kMiscMetricsCaptchaRatesDictionaryPref[] =
    "brave.misc_metrics.captcha_rates";
// Similar to kMiscMetricsCaptchaLastRecordTime but for the 7-day
// interactive-rate window.
inline constexpr char kMiscMetricsCaptchaRatesLastRecordTime[] =
    "brave.misc_metrics.captcha_rates_last_record_time";

}  // namespace misc_metrics

#endif  // BRAVE_COMPONENTS_MISC_METRICS_PREF_NAMES_H_
