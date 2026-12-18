/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_P3A_METRIC_NAMES_H_
#define BRAVE_COMPONENTS_P3A_METRIC_NAMES_H_

#include <string_view>

#include "base/containers/fixed_flat_map.h"
#include "brave/components/p3a/metric_config.h"

namespace p3a {

// Allowlist for histograms that we collect.
// A metric must be listed here to be reported.
//
// Please keep them properly sorted within their categories.
//
// Could be replaced with something built dynamically,
// although so far we've found it a useful review point.
//
// TODO(iefremov) Clean up obsolete metrics.
//
// clang-format off
inline constexpr auto kCollectedTypicalHistograms =
  base::MakeFixedFlatMap<std::string_view, std::optional<MetricConfig>>({
    {"Brave.AIChat.AcquisitionSource", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.AvgPromptCount", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.ChatCount", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.ChatCount.Nebula", MetricConfig{.ephemeral = true,.nebula = true}},
    {"Brave.AIChat.ChatHistoryUsage", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.ContextLimits", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.ContextMenu.FreeUsages", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.ContextMenu.MostUsedAction", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.ContextMenu.PremiumUsages", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.ConversationCount", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.Enabled.2", {}},
    {"Brave.AIChat.FirstChatPrompts", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.FullPageSwitches", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.MaxChatDuration", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.MostUsedContextSource", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.MostUsedEntryPoint", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kCustomAttribute, MetricAttribute::kAnswerIndex, MetricAttribute::kYoi, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode, MetricAttribute::kWoi},
      .custom_attributes = {"day_zero"},
    }},
    {"Brave.AIChat.NewUserReturning", {}},
    {"Brave.AIChat.OmniboxOpens", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.OmniboxWeekCompare", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.PercentChatsWithSkill", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.RateLimitStops", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.SessionDurationWithSkill", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.SkillAvgPrompts", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.SkillMonthlyPrompts", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.SkillsCount", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.SkillsEntryPoint", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.SkillsLastEngagementTime", {}},
    {"Brave.AIChat.SkillsUsed", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.SkillsWeeklySessions", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.TabFocus.AvgTabCount", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.TabFocus.Enabled", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.TabFocus.MaxTabCount", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.TabFocus.SessionCount", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.TabFocus.LastUsageTime", MetricConfig{.ephemeral = true,.nebula = true}},
    {"Brave.AIChat.UsageWeekly", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.UsedConversationStarter", {}},
    {"Brave.Ads.ClearData", MetricConfig{.ephemeral = true}},
    {"Brave.Core.BookmarkCount", {}},
    {"Brave.Core.CrashReportsEnabled", {}},
    {"Brave.Core.DomainsLoaded.Default", {}},
    {"Brave.Core.DomainsLoaded.NonDefault", {}},
    {"Brave.Core.FailedHTTPSUpgrades.2", MetricConfig{.ephemeral = true}},
    {"Brave.Core.FirstPageLoadTime", MetricConfig{.ephemeral = true}},
    {"Brave.Core.IsDefault", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kChannel, MetricAttribute::kGeneralPlatform, MetricAttribute::kYoi, MetricAttribute::kSubregion, MetricAttribute::kVersion, MetricAttribute::kWoi},
    }},
    {"Brave.Core.MediaSessionUsage.2", MetricConfig{.ephemeral = true, .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi}}},
    {"Brave.Core.NumberOfExtensions", {}},
    {"Brave.Core.PagesLoaded.NonRewards", {}},
    {"Brave.Core.PagesLoaded.Rewards", {}},
    {"Brave.Core.PagesLoaded.RewardsWallet", {}},
    {"Brave.Core.PagesReloaded", {}},
    {"Brave.Core.TabCount", {}},
    {"Brave.Core.WeeklyUsage", {}},
    {"Brave.Core.WeeklyUsage.Nebula", MetricConfig{.nebula = true}},
    {"Brave.Core.WidevineEnabled", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kWoi, MetricAttribute::kWeekOfActivation, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .record_activation_date = true,
    }},
    {"Brave.Core.WindowCount.2", {}},
    {"Brave.DNS.AutoSecureRequests.2", MetricConfig{.ephemeral = true}},
    {"Brave.DNS.AutoSecureRequests.Cloudflare.2", MetricConfig{.ephemeral = true}},
    {"Brave.DNS.AutoSecureRequests.Quad9.2", MetricConfig{.ephemeral = true}},
    {"Brave.DNS.AutoSecureRequests.Wikimedia.2", MetricConfig{.ephemeral = true}},
    {"Brave.DNS.SecureSetting", {}},
    {"Brave.EmailAliases.ClipboardCopyCount", MetricConfig{.ephemeral = true}},
    {"Brave.EmailAliases.NotesCount", MetricConfig{.ephemeral = true}},
    {"Brave.EmailAliases.SettingsPageMethod", MetricConfig{.ephemeral = true}},
    {"Brave.Extensions.AdBlock", {}},
    {"Brave.Extensions.SelectManifestV2", {}},
    {"Brave.IOS.IsLikelyDefault", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kChannel, MetricAttribute::kYoi, MetricAttribute::kWoi, MetricAttribute::kWeekOfActivation, MetricAttribute::kSubregion, MetricAttribute::kVersion},
      .record_activation_date = true,
    }},
    {"Brave.Importer.ImporterSource.2", {}},
    {"Brave.NTP.CustomizeUsageStatus.2", {}},
    {"Brave.NTP.DefaultPage", {}},
    {"Brave.NTP.OpeningScreenSwitch", MetricConfig{.ephemeral = true}},
    {"Brave.NTP.SponsoredMediaType", {}},
    {"Brave.Omnibox.SearchCount.NonRewards", {}},
    {"Brave.Omnibox.SearchCount.Rewards", {}},
    {"Brave.Omnibox.SearchCount.RewardsWallet", {}},
    {"Brave.PermissionLifetime.7Days", MetricConfig{.ephemeral = true}},
    {"Brave.P3A.SentAnswersCount", {}},
    {"Brave.Playlist.FirstTimeOffset", MetricConfig{.ephemeral = true}},
    {"Brave.Playlist.NewUserReturning", {}},
    {"Brave.Playlist.UsageDaysInWeek", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.AdTypesEnabled", {}},
    {"Brave.Rewards.DesktopPanelCount.2", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.EnabledSource", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.MobileConversion", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.MobilePanelCount.2", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.NonBraveSearchWalletConnected", {}},
    {"Brave.Rewards.OfferClicks", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.OffersViewed", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.TipsState.2", {}},
    {"Brave.Rewards.ToolbarButtonTrigger", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.WalletBalance.3", {}},
    {"Brave.Rewards.WalletState", {}},
    {"Brave.Search.DefaultEngine.NonRewards", {}},
    {"Brave.Search.DefaultEngine.Rewards", {}},
    {"Brave.Search.GoogleWidgetUsage", MetricConfig{.ephemeral = true}},
    {"Brave.Search.Promo.BannerB", {}},
    {"Brave.Search.Promo.BannerC", {}},
    {"Brave.Search.Promo.BannerD", {}},
    {"Brave.Search.Promo.Button", {}},
    {"Brave.Search.Promo.DDGBannerA", {}},
    {"Brave.Search.Promo.DDGBannerB", {}},
    {"Brave.Search.Promo.DDGBannerC", {}},
    {"Brave.Search.Promo.DDGBannerD", {}},
    {"Brave.Search.Promo.NewTabPage", {}},
    {"Brave.Search.QueriesBeforeChurn", MetricConfig{.ephemeral = true}},
    {"Brave.Search.QuickMostUsedAction", {}},
    {"Brave.Search.WebDiscoveryAndAds", {}},
    {"Brave.Search.WebDiscoveryDefaultEngine", {}},
    {"Brave.Search.WidgetDefault", {}},
    {"Brave.Search.WidgetUsage", MetricConfig{.ephemeral = true}},
    {"Brave.Shields.AdBlockSetting", {}},
    {"Brave.Shields.AutoShredSettings", {}},
    {"Brave.Shields.DevModeEnabled", {}},
    {"Brave.Shields.DomainAdsSettingsAboveGlobal", {}},
    {"Brave.Shields.DomainAdsSettingsBelowGlobal", {}},
    // Keep the image metadata metrics in sync with components/misc_metrics/image_metadata_stripper_metrics.h.
    {"Brave.Shields.DownloadFBMDStripped", MetricConfig{.ephemeral=true}},
    {"Brave.Shields.FPInput.Canvas.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.Combined.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.DeviceMemory.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.DevicePixelRatio.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.Fonts.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.HardwareConcurrency.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.Languages.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.ScreenAvailSize.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.ScreenPixelDepth.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.ScreenSize.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.Timezone.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.UserAgent.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.WebAudio.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.WebGLExtensions.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.WebGLRenderer.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FPInput.WebGLVendor.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform, MetricAttribute::kRegion, MetricAttribute::kSubregion, MetricAttribute::kCountryCode},
    }},
    {"Brave.Shields.FilterLists.2", {}},
    {"Brave.Shields.FingerprintBlockSetting", {}},
    {"Brave.Shields.ManualShred", {}},
    // Keep the image metadata metrics in sync with components/misc_metrics/image_metadata_stripper_metrics.h.
    {"Brave.Shields.UploadFBMDStripped", MetricConfig{.ephemeral=true}},
    {"Brave.Shields.UpgradeHTTPSGlobal", {}},
    {"Brave.Shields.UpgradeHTTPSPerSite.2", {}},
    {"Brave.Shields.UsageStatus", {}},
    {"Brave.Sidebar.Enabled", {}},
    {"Brave.Sync.JoinType", MetricConfig{.ephemeral = true}},
    {"Brave.Sync.Status.2", {}},
    {"Brave.Today.ClickCardDepth", MetricConfig{.ephemeral = true}},
    {"Brave.Today.LastUsageTime", {}},
    {"Brave.Today.NewUserReturning", {}},
    {"Brave.Today.SidebarFilterUsages", MetricConfig{.ephemeral = true}},
    {"Brave.Today.WeeklySessionCount", {}},
    {"Brave.Today.WeeklyTotalCardClicks", MetricConfig{.ephemeral = true}},
    {"Brave.Today.WeeklyTotalCardViews", {}},
    {"Brave.Update.Status", {}},
    {"Brave.VPN.ConnectedDuration", MetricConfig{.ephemeral = true}},
    {"Brave.VPN.HideWidget", MetricConfig{.ephemeral = true}},
    {"Brave.VPN.LastUsageTime", MetricConfig{.record_activation_date = true}},
    {"Brave.VPN.NewUserReturning", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kDateOfActivation, MetricAttribute::kDateOfInstall, MetricAttribute::kVersion, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .activation_metric_name = "Brave.VPN.LastUsageTime"
    }},
    {"Brave.VPN.WidgetUsage", MetricConfig{.ephemeral = true}},
    {"Brave.VPN.SystemServicesInstalled", MetricConfig{.ephemeral = true}},
    {"Brave.VerticalTabs.GroupTabs", MetricConfig{.ephemeral = true}},
    {"Brave.VerticalTabs.OpenTabs", MetricConfig{.ephemeral = true}},
    {"Brave.VerticalTabs.PinnedTabs", MetricConfig{.ephemeral = true}},
    {"Brave.Wallet.UsageWeekly", MetricConfig{.ephemeral = true}},
    {"Brave.Web3.DappVisited", MetricConfig{.ephemeral = true}},
});

inline constexpr auto kCollectedSlowHistograms =
  base::MakeFixedFlatMap<std::string_view, std::optional<MetricConfig>>({
    {"Brave.AIChat.ContextMenu.LastUsageTime", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.LastUsageTime", MetricConfig{.ephemeral = true}},
    {"Brave.AIChat.UsageMonthly", MetricConfig{.ephemeral = true}},
    {"Brave.Core.PrimaryLang", MetricConfig{}},
    {"Brave.Core.ProfileCount", {}},
    {"Brave.Core.UsageMonthly", {}},
    {"Brave.Extensions.ManifestV2", {}},
    {"Brave.P3A.TestSlowMetric", {}},
    {"Brave.Playlist.LastUsageTime", {}},
    {"Brave.Rewards.PageViewCount", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.RecurringTip", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.TipsSent.2", MetricConfig{.ephemeral = true}},
    {"Brave.Search.SearchSuggest", {}},
    {"Brave.Shields.ForgetFirstParty", {}},
    {"Brave.Speedreader.EnabledSites", {}},
    {"Brave.Speedreader.PageViews", MetricConfig{.ephemeral = true}},
    {"Brave.SplitView.UsageMonthly", {}},
    {"Brave.Sync.EnabledTypes", {}},
    {"Brave.Sync.SyncedObjectsCount.2", {}},
    {"Brave.Today.ChannelCount.2", MetricConfig{.ephemeral = true}},
    {"Brave.Today.DirectFeedsTotal.3", MetricConfig{.ephemeral = true}},
    {"Brave.Today.PublisherCount.2", MetricConfig{.ephemeral = true}},
    {"Brave.Today.UsageMonthly", MetricConfig{.ephemeral = true}},
    {"Brave.Wallet.UsageMonthly", MetricConfig{.ephemeral = true}},
});

inline constexpr auto kCollectedExpressHistograms =
  base::MakeFixedFlatMap<std::string_view, std::optional<MetricConfig>>({
    {"Brave.Ads.SponsoredEnabled", {}},
    {"Brave.AIChat.UsageDaily.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kDateOfActivation, MetricAttribute::kVersion, MetricAttribute::kYoi, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode, MetricAttribute::kWoi},
      .record_activation_date = true,
    }},
    // Please keep the names consistent with captcha_rate_metrics.h
    {"Brave.Captcha.InteractiveRate.Baseline", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
     // Please keep the names consistent with captcha_metrics.h
    {"Brave.CaptchaCount.Cloudflare", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
    {"Brave.CaptchaCount.Cloudflare.UserActivated", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
    {"Brave.CaptchaCount.Google", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
    {"Brave.CaptchaCount.Google.UserActivated", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
    {"Brave.CaptchaCount.Total", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
    {"Brave.CaptchaCount.Total.UserActivated", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
    {"Brave.CaptchaCount.hCaptcha", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},
    {"Brave.CaptchaCount.hCaptcha.UserActivated", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .custom_attributes = {"likely_bot"},
    }},

    {"Brave.Core.IsDefaultDaily.2", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kChannel, MetricAttribute::kDateOfInstall, MetricAttribute::kDateOfActivation, MetricAttribute::kGeneralPlatform, MetricAttribute::kSubregion, MetricAttribute::kVersion},
      .record_activation_date = true,
    }},
    {"Brave.Core.BookmarksSourcePercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.CombinedSearchStudy", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kIsBrowserDefault, MetricAttribute::kCustomAttribute, MetricAttribute::kCustomAttribute, MetricAttribute::kCustomAttribute, MetricAttribute::kCustomAttribute, MetricAttribute::kCountryCode, MetricAttribute::kPlatform},
      .custom_attributes = {"search_query", "media_usage_min", "unique_pages", "search_default"},
    }},
    {"Brave.Core.CustomTopSitesSourcePercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.DirectURLSourcePercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.ExternalNavigationSourcePercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.FrequentTopSitesSourcePercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.HistorySourcePercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.Navigated", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.PWASourcePercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Core.PrivateWindowUsed", MetricConfig{.ephemeral = true}},
    {"Brave.Core.TorWindowUsed", MetricConfig{.ephemeral = true}},
    {"Brave.Core.UsageDaily", {}},
    {"Brave.DayZero.Variant", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kDateOfInstall, MetricAttribute::kVersion, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode, MetricAttribute::kRef}
    }},
    {"Brave.NTP.NewTabsCreatedDaily", MetricConfig{.ephemeral = true}},
    {"Brave.PermissionLifetime.24Hours", MetricConfig{.ephemeral = true}},
    {"Brave.Rewards.EnabledInstallationTime", MetricConfig{.ephemeral = true}},
    {"Brave.Search.BackupResultsFailures.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kVersion, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
    }},
    {"Brave.Search.DailyQueries.BraveDefault.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
      .custom_attributes = {"media_session_usage"},
    }},
    {"Brave.Search.DailyQueries.DDGDefault.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
      .custom_attributes = {"media_session_usage"},
    }},
    {"Brave.Search.DailyQueries.GoogleDefault.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
      .custom_attributes = {"media_session_usage"},
    }},
    {"Brave.Search.DailyQueries.OtherDefault.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
      .custom_attributes = {"media_session_usage"},
    }},
    {"Brave.Search.DailyQueries.YahooDefault.2", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCustomAttribute, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
      .custom_attributes = {"media_session_usage"},
    }},
    {"Brave.Search.DefaultEngine.4", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kDateOfInstall, MetricAttribute::kVersion, MetricAttribute::kLocaleCountryCode},
    }},
    {"Brave.Search.NTPSearchPercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Search.OmniboxTypedPercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Search.OmniboxSuggestionPercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Search.QuickSearchPercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Search.SERPBrave", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform},
      .priority = true,
    }},
    {"Brave.Search.SERPGoogle", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform},
      .priority = true,
    }},
    {"Brave.Search.SERPOther", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform},
      .priority = true,
    }},
    {"Brave.Search.SERPStale", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kPlatform},
      .priority = true,
    }},
    {"Brave.Search.SwitchEngine.2", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kDateOfInstall, MetricAttribute::kVersion, MetricAttribute::kLocaleCountryCode},
    }},
    {"Brave.Search.WebDiscoveryEnabled", {}},
    {"Brave.Search.WidgetSearchPercent", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kIsBrowserDefault, MetricAttribute::kAnswerIndex, MetricAttribute::kCountryCode, MetricAttribute::kPlatform, MetricAttribute::kYoi},
    }},
    {"Brave.Shields.AdBlockOnlyModeEnabled", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode, MetricAttribute::kDateOfActivation},
      .record_activation_date = true,
    }},
    {"Brave.Today.EnabledSetting", MetricConfig{.attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kDateOfActivation, MetricAttribute::kDateOfInstall, MetricAttribute::kVersion, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode}}},
    {"Brave.Today.IsEnabled", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kDateOfActivation, MetricAttribute::kDateOfInstall, MetricAttribute::kVersion, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode},
      .activation_metric_name = "Brave.Today.UsageDaily"
    }},
    {"Brave.Today.UsageDaily", MetricConfig{
      .ephemeral = true,
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kDateOfActivation, MetricAttribute::kVersion, MetricAttribute::kYoi, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kCountryCode, MetricAttribute::kWoi},
      .record_activation_date = true
    }},
    {"Brave.Uptime.BrowserOpenTime.2", MetricConfig{.ephemeral = true}},
    {"Brave.Wallet.UsageDaily", MetricConfig{.ephemeral = true}},
    {"Brave.Welcome.InteractionStatus.2", MetricConfig{
      .attributes = MetricAttributes{MetricAttribute::kAnswerIndex, MetricAttribute::kChannel, MetricAttribute::kPlatform, MetricAttribute::kDateOfInstall, MetricAttribute::kSubregion, MetricAttribute::kVersion},
    }},
    {"creativeInstanceId.total.count", {}},
});

}  // namespace p3a

// clang-format on

#endif  // BRAVE_COMPONENTS_P3A_METRIC_NAMES_H_
