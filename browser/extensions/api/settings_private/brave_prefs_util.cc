/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/extensions/api/settings_private/brave_prefs_util.h"

#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/common/pref_names.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wayback_machine/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "brave/components/de_amp/common/pref_names.h"
#include "brave/components/debounce/core/common/pref_names.h"
#include "brave/components/decentralized_dns/core/pref_names.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/components/gestures/core/browser/pref_names.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/ntp_background_images/common/pref_names.h"
#include "brave/components/omnibox/browser/brave_omnibox_prefs.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "brave/components/request_otr/common/pref_names.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "brave/components/traffic_control/buildflags/buildflags.h"
#include "brave/components/web_discovery/buildflags/buildflags.h"
#include "brave/components/webcompat_reporter/common/pref_names.h"
#include "chrome/browser/extensions/api/settings_private/prefs_util.h"
#include "chrome/common/extensions/api/settings_private.h"
#include "chrome/common/pref_names.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/browsing_data/core/pref_names.h"
#include "components/gcm_driver/gcm_buildflags.h"
#include "components/history/core/common/pref_names.h"
#include "components/omnibox/browser/omnibox_prefs.h"
#include "extensions/buildflags/buildflags.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

#if BUILDFLAG(ENABLE_BRAVE_WAYBACK_MACHINE)
#include "brave/components/brave_wayback_machine/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/components/containers/core/browser/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/components/local_ai/core/pref_names.h"
#endif

#if defined(TOOLKIT_VIEWS)
#include "brave/components/sidebar/browser/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_SPEEDREADER)
#include "brave/components/speedreader/speedreader_pref_names.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/components/tor/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/components/brave_vpn/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/components/playlist/core/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_PSST)
#include "brave/components/psst/core/browser/pref_names.h"
#endif

#if BUILDFLAG(IS_WIN)
#include "brave/components/windows_recall/windows_recall.h"
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/components/email_aliases/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_TRAFFIC_CONTROL)
#include "brave/components/traffic_control/core/browser/pref_names.h"
#endif

namespace extensions {

using ntp_background_images::prefs::kNewTabPageShowBackgroundImage;

namespace settings_api = api::settings_private;

const PrefsUtil::TypedPrefMap& BravePrefsUtil::GetAllowlistedKeys() {
  // Static cache, similar to parent class
  static PrefsUtil::TypedPrefMap* s_brave_allowlist = nullptr;
  if (s_brave_allowlist) {
    return *s_brave_allowlist;
  }
  s_brave_allowlist = new PrefsUtil::TypedPrefMap();
  // Start with parent class allowlist
  const auto chromium_prefs = PrefsUtil::GetAllowlistedKeys();
  s_brave_allowlist->insert(chromium_prefs.begin(), chromium_prefs.end());
  // Add Brave values to the allowlist
  // import data
  (*s_brave_allowlist)[kImportDialogExtensions] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kImportDialogPayments] =
      settings_api::PrefType::kBoolean;
  // Default Brave shields
  (*s_brave_allowlist)[kShieldsAdvancedViewEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kShieldsStatsBadgeVisible] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kAdControlType] = settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kGoogleLoginControlType] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_shields::prefs::kFBEmbedControlType] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_shields::prefs::kTwitterEmbedControlType] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_shields::prefs::kLinkedInEmbedControlType] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_shields::prefs::kReduceLanguageEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_shields::prefs::kAdBlockDeveloperMode] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_shields::prefs::kAdBlockOnlyModeEnabled] =
      settings_api::PrefType::kBoolean;

  // Webcompat Reporter
  (*s_brave_allowlist)[webcompat_reporter::prefs::kContactInfoSaveFlagPrefs] =
      settings_api::PrefType::kBoolean;

  // Rewards/Ads prefs
  (*s_brave_allowlist)[brave_rewards::prefs::kEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_rewards::prefs::kShowLocationBarButton] =
      settings_api::PrefType::kBoolean;

  // autofill prefs
  (*s_brave_allowlist)[kBraveAutofillPrivateWindows] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kBravePasswordManagerFillEnabled] =
      settings_api::PrefType::kBoolean;

  // appearance prefs
  (*s_brave_allowlist)[kShowBookmarksButton] = settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kShowSidePanelButton] = settings_api::PrefType::kBoolean;
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
  (*s_brave_allowlist)[brave_news::prefs::kShouldShowToolbarButton] =
      settings_api::PrefType::kBoolean;
#endif
  (*s_brave_allowlist)[kLocationBarIsWide] = settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[omnibox::kAutocompleteEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[omnibox::kOnDeviceSuggestionsEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[omnibox::kHistorySuggestionsEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[omnibox::kBookmarkSuggestionsEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[omnibox::kCommanderSuggestionsEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kAskEnableWidvine] = settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kTabHoverMode] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[brave_tabs::kTabMinWidthMode] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[kTabMuteIndicatorNotClickable] =
      settings_api::PrefType::kBoolean;
#if BUILDFLAG(IS_MAC)
  (*s_brave_allowlist)[prefs::kShowFullscreenToolbar] =
      settings_api::PrefType::kBoolean;
#endif
#if BUILDFLAG(ENABLE_BRAVE_VPN)
  (*s_brave_allowlist)[brave_vpn::prefs::kBraveVPNShowButton] =
      settings_api::PrefType::kBoolean;
#if BUILDFLAG(ENABLE_BRAVE_VPN_WIREGUARD)
  (*s_brave_allowlist)[brave_vpn::prefs::kBraveVPNWireguardEnabled] =
      settings_api::PrefType::kBoolean;
#endif
#endif
#if defined(TOOLKIT_VIEWS)
  (*s_brave_allowlist)[sidebar::kSidebarShowOption] =
      settings_api::PrefType::kNumber;
#endif
#if BUILDFLAG(ENABLE_SPEEDREADER)
  (*s_brave_allowlist)[speedreader::kSpeedreaderEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[speedreader::kSpeedreaderAllowedForAllReadableSites] =
      settings_api::PrefType::kBoolean;
#endif
  // De-AMP feature
  (*s_brave_allowlist)[de_amp::kDeAmpPrefEnabled] =
      settings_api::PrefType::kBoolean;
  // Debounce feature
  (*s_brave_allowlist)[debounce::prefs::kDebounceEnabled] =
      settings_api::PrefType::kBoolean;
  // new tab prefs
#if BUILDFLAG(ENABLE_BRAVE_ADS)
  (*s_brave_allowlist)[brave_ads::prefs::kSponsoredEnabled] =
      settings_api::PrefType::kBoolean;
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
  (*s_brave_allowlist)[kNewTabPageShowBackgroundImage] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kNewTabPageShowClock] = settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kNewTabPageShowStats] = settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kNewTabPageShowRewards] =
      settings_api::PrefType::kBoolean;
#if BUILDFLAG(ENABLE_BRAVE_TALK)
  (*s_brave_allowlist)[brave_talk::prefs::kNewTabPageShowBraveTalk] =
      settings_api::PrefType::kBoolean;
#endif
#if BUILDFLAG(ENABLE_BRAVE_VPN)
  (*s_brave_allowlist)[brave_vpn::prefs::kNewTabPageShowBraveVPN] =
      settings_api::PrefType::kBoolean;
#endif
  (*s_brave_allowlist)[kNewTabPageShowsOptions] =
      settings_api::PrefType::kNumber;
#if BUILDFLAG(ENABLE_WEB_DISCOVERY)
  // Web discovery prefs
  (*s_brave_allowlist)[kWebDiscoveryEnabled] = settings_api::PrefType::kBoolean;
#endif
  // Clear browsing data on exit prefs.
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteBrowsingHistoryOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteDownloadHistoryOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteCacheOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteCookiesOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeletePasswordsOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteFormDataOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteSiteSettingsOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteHostedAppsDataOnExit] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteBraveLeoHistory] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[browsing_data::prefs::kDeleteBraveLeoHistoryOnExit] =
      settings_api::PrefType::kBoolean;
#if BUILDFLAG(ENABLE_BRAVE_WAYBACK_MACHINE)
  (*s_brave_allowlist)[kBraveWaybackMachineEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kBraveWaybackMachineAutoCheckEnabled] =
      settings_api::PrefType::kBoolean;
#endif
  (*s_brave_allowlist)[prefs::kWebKitForceDarkModeEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kEnableWindowClosingConfirm] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kEnableClosingLastTab] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kShowFullscreenReminder] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kWebViewRoundedCorners] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[kBraveSubtleAppMenuLogo] =
      settings_api::PrefType::kBoolean;

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  // Brave Wallet pref
  (*s_brave_allowlist)[brave_wallet::kBraveWalletSelectedNetworks] =
      settings_api::PrefType::kDictionary;
  (*s_brave_allowlist)[brave_wallet::kDefaultEthereumWallet] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[brave_wallet::kDefaultSolanaWallet] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[brave_wallet::kDefaultCardanoWallet] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[brave_wallet::kDefaultBaseCurrency] =
      settings_api::PrefType::kString;
  (*s_brave_allowlist)[brave_wallet::kShowWalletIconOnToolbar] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_wallet::kBraveWalletAutoLockMinutes] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)
      [brave_wallet::kBraveWalletTransactionSimulationOptInStatus] =
          settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[brave_wallet::kBraveWalletNftDiscoveryEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_wallet::kBraveWalletPrivateWindowsEnabled] =
      settings_api::PrefType::kBoolean;
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

  // Leo Assistant pref
  (*s_brave_allowlist)[ai_chat::prefs::kBraveChatStorageEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveChatAutocompleteProviderEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatContextMenuEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatShowToolbarButton] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatTabOrganizationEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)
      [ai_chat::prefs::kBraveAIChatTabOrganizationSendPageContent] =
          settings_api::PrefType::kBoolean;
#if BUILDFLAG(ENABLE_LOCAL_AI)
  // Owned by the chrome://history toggle; the Leo settings page reads it to
  // disable the send-page-content sub-option.
  (*s_brave_allowlist)[local_ai::prefs::kBraveHistoryEmbeddingsEnabled] =
      settings_api::PrefType::kBoolean;
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatTabOrganizationModelKey] =
      settings_api::PrefType::kString;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatUserCustomizationEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatUserMemoryEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatOllamaFetchEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[ai_chat::prefs::kBraveAIChatWorkspaceCreationEnabled] =
      settings_api::PrefType::kBoolean;

#if BUILDFLAG(ENABLE_LOCAL_AI)
  // On-device AI pref
  (*s_brave_allowlist)[local_ai::prefs::kBraveHistoryEmbeddingsEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[local_ai::prefs::kOnDeviceSpeechModel] =
      settings_api::PrefType::kNumber;
#endif

#if !BUILDFLAG(USE_GCM_FROM_PLATFORM)
  // Push Messaging Pref
  (*s_brave_allowlist)[kBraveGCMChannelStatus] =
      settings_api::PrefType::kBoolean;
#endif
  // Omnibox pref
  (*s_brave_allowlist)[omnibox::kPreventUrlElisionsInOmnibox] =
      settings_api::PrefType::kBoolean;
#if BUILDFLAG(ENABLE_TOR)
  (*s_brave_allowlist)[tor::prefs::kBridgesConfig] =
      settings_api::PrefType::kDictionary;
#endif
  (*s_brave_allowlist)[prefs::kWebRTCIPHandlingPolicy] =
      settings_api::PrefType::kString;
  (*s_brave_allowlist)[prefs::kBraveHistoryRetentionDays] =
      settings_api::PrefType::kNumber;
  // Request OTR feature
  (*s_brave_allowlist)[request_otr::kRequestOTRActionOption] =
      settings_api::PrefType::kNumber;

  (*s_brave_allowlist)[decentralized_dns::kUnstoppableDomainsResolveMethod] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[decentralized_dns::kENSResolveMethod] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[decentralized_dns::kEnsOffchainResolveMethod] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[decentralized_dns::kSnsResolveMethod] =
      settings_api::PrefType::kNumber;

  // Media router pref
  (*s_brave_allowlist)[kEnableMediaRouterOnRestart] =
      settings_api::PrefType::kBoolean;

#if defined(TOOLKIT_VIEWS)
  // Vertical tab strip prefs
  (*s_brave_allowlist)[prefs::kBraveVerticalTabsEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[prefs::kVerticalTabsFloatingEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[prefs::kVerticalTabsShowTitleOnWindow] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[prefs::kVerticalTabsOnRight] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[prefs::kVerticalTabsShowScrollbar] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kShowHorizontalTabScrollButtons] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[prefs::kVerticalTabsExpandedStatePerWindow] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[prefs::kVerticalTabsHideCompletelyWhenCollapsed] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[prefs::kVerticalTabsShowToggleButton] =
      settings_api::PrefType::kBoolean;

  // Horizontal tabs settings
  (*s_brave_allowlist)[brave_tabs::kCompactHorizontalTabs] =
      settings_api::PrefType::kBoolean;
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
  (*s_brave_allowlist)[playlist::kPlaylistEnabledPref] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[playlist::kPlaylistCacheByDefault] =
      settings_api::PrefType::kBoolean;
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if !BUILDFLAG(IS_ANDROID)
  (*s_brave_allowlist)[brave_tabs::kSharedPinnedTab] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kTreeTabsEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kAlwaysHideTabCloseButton] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kMiddleClickCloseTabEnabled] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kScrollableHorizontalTabStrip] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[brave_tabs::kAlwaysUseMiniAccentIcon] =
      settings_api::PrefType::kBoolean;
#endif

#if BUILDFLAG(IS_WIN)
  (*s_brave_allowlist)[windows_recall::prefs::kWindowsRecallDisabled] =
      settings_api::PrefType::kBoolean;
#endif

#if BUILDFLAG(ENABLE_PSST)
  (*s_brave_allowlist)[psst::prefs::kPsstEnabled] =
      settings_api::PrefType::kBoolean;
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
  (*s_brave_allowlist)
      [email_aliases::prefs::kEmailAliasesNewAliasAutofillSuggestionEnabled] =
          settings_api::PrefType::kBoolean;
#endif

#if BUILDFLAG(ENABLE_CONTAINERS)
  (*s_brave_allowlist)[containers::prefs::kContainersEnabled] =
      settings_api::PrefType::kBoolean;
#endif

#if BUILDFLAG(ENABLE_TRAFFIC_CONTROL)
  (*s_brave_allowlist)[traffic_control::prefs::kTrafficControlEnabled] =
      settings_api::PrefType::kBoolean;
#endif

  (*s_brave_allowlist)[std::string(gestures::prefs::kEnabled)] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[std::string(gestures::prefs::kShowTrail)] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[std::string(
      gestures::prefs::kDirectionalGestureSensitivityInPixels)] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[std::string(gestures::prefs::kDirectionalGestures)] =
      settings_api::PrefType::kDictionary;
  (*s_brave_allowlist)[std::string(gestures::prefs::kSmartGestures)] =
      settings_api::PrefType::kDictionary;
  (*s_brave_allowlist)[std::string(gestures::prefs::kDisallowedSites)] =
      settings_api::PrefType::kDictionary;
  (*s_brave_allowlist)[std::string(gestures::prefs::kCustomGestures)] =
      settings_api::PrefType::kList;
  (*s_brave_allowlist)[std::string(gestures::prefs::kShowMatchedGesture)] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[std::string(
      gestures::prefs::kMouseRockerGesturesEnabled)] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[std::string(gestures::prefs::kMouseRockerLeftAction)] =
      settings_api::PrefType::kList;
  (*s_brave_allowlist)[std::string(gestures::prefs::kMouseRockerRightAction)] =
      settings_api::PrefType::kList;
  (*s_brave_allowlist)[std::string(
      gestures::prefs::kMouseWheelGesturesEnabled)] =
      settings_api::PrefType::kBoolean;
  (*s_brave_allowlist)[std::string(
      gestures::prefs::kMouseWheelModifierButton)] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[std::string(
      gestures::prefs::kMouseWheelSensitivityInPixels)] =
      settings_api::PrefType::kNumber;
  (*s_brave_allowlist)[std::string(gestures::prefs::kMouseWheelUpAction)] =
      settings_api::PrefType::kList;
  (*s_brave_allowlist)[std::string(gestures::prefs::kMouseWheelDownAction)] =
      settings_api::PrefType::kList;

  return *s_brave_allowlist;
}

}  // namespace extensions
