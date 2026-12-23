/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/settings/brave_settings_localized_strings_provider.h"

#include <string_view>

#include "base/feature_list.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/browser/shell_integrations/buildflags/buildflags.h"
#include "brave/browser/ui/webui/brave_settings_ui.h"
#include "brave/browser/ui/webui/settings/brave_privacy_handler.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_account/features.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_shields/core/browser/brave_shields_locale_utils.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wayback_machine/buildflags/buildflags.h"
#include "brave/components/brave_wayback_machine/pref_names.h"
#include "brave/components/commander/common/features.h"
#include "brave/components/commands/common/features.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/constants/url_constants.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/components/extension_malware_blocklist/common/features.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "brave/components/request_otr/common/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "brave/components/traffic_control/buildflags/buildflags.h"
#include "brave/components/version_info/version_info.h"
#include "brave/components/web_discovery/buildflags/buildflags.h"
#include "brave/grit/brave_generated_resources.h"
#include "brave/grit/brave_generated_resources_webui_strings.h"
#include "brave/ui/webui/custom_profile_image/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/media/router/media_router_feature.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/url_constants.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/branded_strings.h"
#include "chrome/grit/generated_resources.h"
#include "components/google/core/common/google_util.h"
#include "components/grit/brave_components_strings.h"
#include "components/grit/brave_components_webui_strings.h"
#include "components/prefs/pref_service.h"
#include "components/signin/public/base/signin_pref_names.h"
#include "content/public/browser/web_ui_data_source.h"
#include "extensions/buildflags/buildflags.h"
#include "extensions/common/extension_urls.h"
#include "net/base/features.h"
#include "ui/base/l10n/l10n_util.h"

#if BUILDFLAG(ENABLE_CUSTOM_PROFILE_IMAGE)
#include "brave/browser/ui/webui/custom_profile_image/features.h"
#endif  // BUILDFLAG(ENABLE_CUSTOM_PROFILE_IMAGE)

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/browser/model_validator.h"
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
#include "brave/browser/history_embeddings/brave_history_embeddings_status.h"
#include "brave/browser/history_embeddings/history_embeddings_utils.h"
#include "brave/components/local_ai/core/on_device_speech_recognition.mojom-shared.h"
#include "brave/components/local_ai/core/utils.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_service_factory.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WAYBACK_MACHINE)
#include "brave/components/brave_wayback_machine/features.h"
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/components/email_aliases/features.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/components/playlist/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_PSST)
#include "brave/components/psst/core/common/constants.h"
#endif

namespace settings {

namespace {

constexpr char16_t kWebRTCLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/"
    u"360017989132-How-do-I-change-my-Privacy-Settings-#webrtc";
constexpr char16_t kBraveBuildInstructionsUrl[] =
    u"https://github.com/brave/brave-browser/wiki";
constexpr char16_t kBraveLicenseUrl[] = u"https://mozilla.org/MPL/2.0/";
constexpr char16_t kBraveReleaseTagPrefix[] =
    u"https://github.com/brave/brave-browser/releases/tag/v";
#if BUILDFLAG(ENABLE_CONTAINERS)
constexpr char16_t kContainersLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/39077103885325";
#endif
#if BUILDFLAG(ENABLE_TRAFFIC_CONTROL)
constexpr char16_t kTrafficControlLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/48295270280333";
#endif
constexpr char16_t kGoogleLoginLearnMoreURL[] =
    u"https://github.com/brave/brave-browser/wiki/"
    u"Allow-Google-login---Third-Parties-and-Extensions";
constexpr char16_t kUnstoppableDomainsLearnMoreURL[] =
    u"https://github.com/brave/brave-browser/wiki/"
    u"Resolve-Methods-for-Unstoppable-Domains";
constexpr char16_t kEnsOffchainLookupLearnMoreURL[] =
    u"https://github.com/brave/brave-browser/wiki/ENS-offchain-lookup";
constexpr char16_t kBraveSyncGuideUrl[] =
    u"https://support.brave.app/hc/en-us/articles/360047642371-Sync-FAQ";
constexpr char16_t kDeAmpLearnMoreUrl[] =
    u"https://support.brave.app/hc/en-us/articles/8611298579981";
constexpr char16_t kDebounceLearnMoreUrl[] =
    u"https://brave.com/privacy-updates/11-debouncing/";
constexpr char16_t kEnableNftDiscoveryLearnMoreUrl[] =
    u"https://github.com/brave/brave-browser/wiki/"
    u"NFT-Discovery";
constexpr char16_t kBlockAllCookiesLearnMoreUrl[] =
    u"https://github.com/brave/brave-browser/wiki/"
    u"Block-all-cookies-global-Shields-setting";

#if BUILDFLAG(ENABLE_AI_CHAT)
constexpr char16_t kLeoCustomModelsLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/"
    u"34070140231821-How-do-I-use-the-Bring-Your-Own-Model-BYOM-with-Brave-Leo";

constexpr char16_t kTabOrganizationLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/"
    u"35200007195917-How-to-use-Tab-Focus-Mode";

// The Semantic history search toggle lives in brave://settings/privacy.
constexpr char16_t kSemanticHistorySearchSettingURL[] =
    u"chrome://settings/privacy";

constexpr char16_t kLeoMemoryLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/38441287509261";

constexpr char16_t kLeoPrivacyPolicyURL[] =
    u"https://brave.com/privacy/browser/#brave-leo";
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
constexpr char kSemanticHistorySearchLearnMoreURL[] =
    "https://support.brave.app/hc/en-us/articles/49008428284301";
#endif

constexpr char16_t kAdBlockOnlyModeLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/38076796692109";

constexpr char16_t kSponsoredAdsLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/48376231110413";

constexpr char16_t kExtensionsV2LearnMoreURL[] =
    u"https://brave.com/blog/brave-shields-manifest-v3/";

constexpr char16_t kBraveAccountLearnMoreURL[] =
    u"https://support.brave.app/hc/en-us/articles/45530506862349";

void BraveAddCommonStrings(content::WebUIDataSource* html_source,
                           Profile* profile) {
  webui::LocalizedString localized_strings[] = {
      {"importExtensions", IDS_SETTINGS_IMPORT_EXTENSIONS_CHECKBOX},
      {"importPayments", IDS_SETTINGS_IMPORT_PAYMENTS_CHECKBOX},
      {"siteSettingsAutoplay", IDS_SETTINGS_SITE_SETTINGS_AUTOPLAY},
      {"siteSettingsCategoryAutoplay", IDS_SETTINGS_SITE_SETTINGS_AUTOPLAY},
      {"siteSettingsAutoplayAllow", IDS_SETTINGS_SITE_SETTINGS_AUTOPLAY_ALLOW},
      {"siteSettingsAutoplayBlock", IDS_SETTINGS_SITE_SETTINGS_AUTOPLAY_BLOCK},

      {"siteSettingsEthereum", IDS_SETTINGS_SITE_SETTINGS_ETHEREUM},
      {"siteSettingsCategoryEthereum", IDS_SETTINGS_SITE_SETTINGS_ETHEREUM},
      {"siteSettingsEthereumAsk", IDS_SETTINGS_SITE_SETTINGS_ETHEREUM_ASK},
      {"siteSettingsEthereumBlock", IDS_SETTINGS_SITE_SETTINGS_ETHEREUM_BLOCK},
      {"siteSettingsSolana", IDS_SETTINGS_SITE_SETTINGS_SOLANA},
      {"siteSettingsCategorySolana", IDS_SETTINGS_SITE_SETTINGS_SOLANA},
      {"siteSettingsSolanaAsk", IDS_SETTINGS_SITE_SETTINGS_SOLANA_ASK},
      {"siteSettingsSolanaBlock", IDS_SETTINGS_SITE_SETTINGS_SOLANA_BLOCK},
      {"siteSettingsCardano", IDS_SETTINGS_SITE_SETTINGS_CARDANO},
      {"siteSettingsCardanoAsk", IDS_SETTINGS_SITE_SETTINGS_CARDANO_ASK},
      {"siteSettingsCardanoBlock", IDS_SETTINGS_SITE_SETTINGS_CARDANO_BLOCK},

      {"siteSettingsGoogleSignIn", IDS_SETTINGS_SITE_SETTINGS_GOOGLE_SIGN_IN},
      {"siteSettingsCategoryGoogleSignIn",
       IDS_SETTINGS_SITE_SETTINGS_GOOGLE_SIGN_IN},
      {"siteSettingsGoogleSignInAsk",
       IDS_SETTINGS_SITE_SETTINGS_GOOGLE_SIGN_IN_ASK},
      {"siteSettingsGoogleSignInBlock",
       IDS_SETTINGS_SITE_SETTINGS_GOOGLE_SIGN_IN_BLOCK},
      {"siteSettingsGoogleSignInBlockExceptions",
       IDS_SETTINGS_SITE_SETTINGS_GOOGLE_SIGN_IN_BLOCK_EXCEPTIONS},
      {"siteSettingsGoogleSignInAllowExceptions",
       IDS_SETTINGS_SITE_SETTINGS_GOOGLE_SIGN_IN_ALLOW_EXCEPTIONS},

      {"siteSettingsBraveOpenAIChat",
       IDS_SETTINGS_SITE_SETTINGS_BRAVE_OPEN_AI_CHAT},
      {"siteSettingsBraveOpenAIChatAsk",
       IDS_SETTINGS_SITE_SETTINGS_BRAVE_OPEN_AI_CHAT_ASK},
      {"siteSettingsBraveOpenAIChatBlock",
       IDS_SETTINGS_SITE_SETTINGS_BRAVE_OPEN_AI_CHAT_BLOCK},

      {"braveGetStartedTitle", IDS_SETTINGS_BRAVE_GET_STARTED_TITLE},
      {"braveCustomizeBraveTitle", IDS_SETTINGS_BRAVE_CUSTOMIZE_BRAVE_TITLE},
      {"braveOriginTitle", IDS_SETTINGS_BRAVE_ORIGIN_TITLE},
      {"braveOriginSectionAdsTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_ADS_SECTION_TITLE},
      {"braveOriginRewardsToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_REWARDS_TOGGLE_TITLE},
      {"braveOriginSectionAnalyticsTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_ANALYTICS_SECTION_TITLE},
      {"braveOriginSectionFeaturesTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_FEATURES_SECTION_TITLE},
      {"braveOriginLeoAiToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_LEO_AI_TOGGLE_TITLE},
      {"braveOriginLocalAiToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_LOCAL_AI_TOGGLE_TITLE},
      {"braveOriginNewsToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_NEWS_TOGGLE_TITLE},
      {"braveOriginTalkToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_TALK_TOGGLE_TITLE},
      {"braveOriginWaybackMachineToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_WAYBACK_MACHINE_TOGGLE_TITLE},
      {"braveOriginSpeedReaderToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_SPEED_READER_TOGGLE_TITLE},
      {"braveOriginPlaylistToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_PLAYLIST_TOGGLE_TITLE},
      {"braveEmailAliasesToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_EMAIL_ALIASES_TOGGLE_TITLE},
#if BUILDFLAG(ENABLE_PSST)
      {"bravePsstToggleTitle", IDS_SETTINGS_BRAVE_ORIGIN_PSST_TOGGLE_TITLE},
      {"bravePsstToggleSubLabel", IDS_SETTINGS_PSST_SUB_LABEL},
#endif
      {"braveOriginWebDiscoveryProjectToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_WEB_DISCOVERY_PROJECT_TOGGLE_TITLE},
      {"braveOriginP3AToggleTitle", IDS_SETTINGS_BRAVE_ORIGIN_P3A_TOGGLE_TITLE},
      {"braveOriginStatsReportingToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_STATS_REPORTING_TOGGLE_TITLE},
      {"braveOriginTorWindowsToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_TOR_WINDOWS_TOGGLE_TITLE},
      {"braveOriginVpnToggleTitle", IDS_SETTINGS_BRAVE_ORIGIN_VPN_TOGGLE_TITLE},
      {"braveOriginWalletToggleTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_WALLET_TOGGLE_TITLE},
      {"braveOriginCrossProfileSubLabel",
       IDS_SETTINGS_BRAVE_ORIGIN_CROSS_PROFILE_SUB_LABEL},
      {"braveOriginResetToDefaultsTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_RESET_TO_DEFAULTS_TITLE},
      {"braveOriginRestartNotice", IDS_SETTINGS_BRAVE_ORIGIN_RESTART_NOTICE},
      {"braveOriginOnboardingTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_ONBOARDING_TITLE},
      {"braveOriginOnboardingHeadingTitle",
       IDS_SETTINGS_BRAVE_ORIGIN_ONBOARDING_HEADING_TITLE},
      {"braveOriginOnboardingDescription",
       IDS_SETTINGS_BRAVE_ORIGIN_ONBOARDING_DESCRIPTION},
      {"braveOriginOnboardingBuyNow",
       IDS_SETTINGS_BRAVE_ORIGIN_ONBOARDING_BUY_NOW},
      {"braveOriginOnboardingRestorePurchase",
       IDS_SETTINGS_BRAVE_ORIGIN_ONBOARDING_RESTORE_PURCHASE},
      {"braveOriginOnboardingLearnMore",
       IDS_SETTINGS_BRAVE_ORIGIN_ONBOARDING_LEARN_MORE},
#if BUILDFLAG(IS_LINUX)
      {"braveOriginOnboardingProceedFree",
       IDS_BRAVE_ORIGIN_STARTUP_LINUX_FREE_BUTTON},
#endif
      {"siteSettingsShields", IDS_SETTINGS_SITE_SETTINGS_SHIELDS},
      {"siteSettingsShieldsStatus", IDS_SETTINGS_SITE_SETTINGS_SHIELDS_STATUS},
      {"siteSettingsShieldsUp", IDS_SETTINGS_SITE_SETTINGS_SHIELDS_UP},
      {"siteSettingsShieldsDown", IDS_SETTINGS_SITE_SETTINGS_SHIELDS_DOWN},
      {"siteSettingsShieldsDescription",
       IDS_SETTINGS_SITE_SETTINGS_SHIELDS_DESCRIPTION},
      {"appearanceSettingsBraveTheme",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_THEMES},
      {"forceDarkModeLabel", IDS_SETTINGS_BRAVE_FORCE_DARK_MODE_LABEL},
      {"forceDarkModeSubLabel", IDS_SETTINGS_BRAVE_FORCE_DARK_MODE_SUB_LABEL},
      {"appearanceSettingsThemesGalleryUrl",
       IDS_SETTINGS_APPEARANCE_SETTINGS_THEMES_GALLERY_URL},
      {"appearanceSettingsOpenWebStore",
       IDS_SETTINGS_APPEARANCE_SETTINGS_OPEN_WEB_STORE},
      {"appearanceSettingsShowBookmarksButton",
       IDS_SETTINGS_APPEARANCE_SETTINGS_SHOW_BOOKMARKS_BUTTON},
      {"appearanceSettingsLocationBarIsWide",
       IDS_SETTINGS_APPEARANCE_SETTINGS_LOCATION_BAR_IS_WIDE},
      {"appearanceSettingsWebViewRoundedCorners",
       IDS_SETTINGS_APPEARANCE_SETTINGS_WEB_VIEW_ROUNDED_CORNERS},
      {"appearanceSettingsSubtleAppMenuLogo",
       IDS_SETTINGS_APPEARANCE_SETTINGS_SUBTLE_APP_MENU_LOGO},
      {"appearanceSettingsShowBraveNewsButtonLabel",
       IDS_SETTINGS_SHOW_BRAVE_NEWS_BUTTON_LABEL},
      {"appearanceSettingsShowLeoButtonLabel",
       IDS_SETTINGS_SHOW_LEO_BUTTON_LABEL},
      {"appearanceSettingsShowAutocompleteInAddressBar",
       IDS_SETTINGS_APPEARANCE_SETTINGS_SHOW_AUTOCOMPLETE_IN_ADDRESS_BAR},
      {"appearanceSettingsUseOnDeviceSuggestions",
       IDS_SETTINGS_APPEARANCE_SETTINGS_USE_AUTOCOMPLETE_ON_DEVICE},
      {"appearanceSettingsUseHistorySuggestions",
       IDS_SETTINGS_APPEARANCE_SETTINGS_USE_AUTOCOMPLETE_HISTORY},
      {"appearanceSettingsUseBookmarkSuggestions",
       IDS_SETTINGS_APPEARANCE_SETTINGS_USE_AUTOCOMPLETE_BOOKMARKS},
      {"appearanceSettingsUseCommanderSuggestions",
       IDS_SETTINGS_APPEARANCE_SETTINGS_USE_AUTOCOMPLETE_COMMANDER},
      {"appearanceSettingsUseLeoSuggestions",
       IDS_SETTINGS_APPEARANCE_SETTINGS_USE_AUTOCOMPLETE_LEO},
      {"appearanceSettingsGetMoreThemes",
       IDS_SETTINGS_APPEARANCE_SETTINGS_GET_MORE_THEMES},
      {"appearanceBraveDefaultImagesOptionLabel",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_DEFAULT_IMAGES_OPTION_LABEL},
#if defined(TOOLKIT_VIEWS)
      {"appearanceSettingsToolbarSection",
       IDS_SETTINGS_APPEARANCE_SETTINGS_TOOLBAR_SECTION},
      {"appearanceSettingsTabsSection",
       IDS_SETTINGS_APPEARANCE_SETTINGS_TABS_SECTION},
      {"appearanceSettingsTabsUseVerticalTabs",
       IDS_SETTINGS_APPEARANCE_SETTINGS_TABS_SHOW_VERTICAL_TABS},
      {"appearanceSettingsTabsShowWindowTitle",
       IDS_SETTINGS_APPEARANCE_SETTINGS_TABS_SHOW_TITLE_BAR},
      {"appearanceSettingsTabsFloatOnMouseOver",
       IDS_SETTINGS_APPEARANCE_SETTINGS_TABS_USE_FLOATING_VERTICAL_TABS},
      {"appearanceSettingsTabHoverMode",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_HOVER_MODE},
      {"appearanceSettingsTabsVerticalTabPosition",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_VERTICAL_TAB_POSITION},
      {"appearanceSettingsTabsVerticalTabExpandedStatePerWindow",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_VERTICAL_TAB_EXPANDED_STATE_PER_WINDOW},
      {"appearanceSettingsTabsVerticalTabShowScrollbar",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_VERTICAL_TAB_SHOW_SCROLLBAR},
      {"appearanceSettingsTabsHorizontalScrollButtons",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_HORIZONTAL_SCROLL_BUTTONS},
      {"appearanceSettingsTabsVerticalTabOnRight",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_VERTICAL_TAB_ON_RIGHT},
      {"appearanceSettingsTabsVerticalTabOnLeft",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_VERTICAL_TAB_ON_LEFT},
      {"appearanceSettingsTabHoverModeCard",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_HOVER_MODE_CARD},
      {"appearanceSettingsTabHoverModeCardWithPreview",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_HOVER_MODE_CARD_WITH_PREVIEW},
      {"appearanceSettingsTabHoverModeTooltip",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_HOVER_MODE_TOOLTIP},
      {"appearanceSettingsTabMinWidthMode",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_MIN_WIDTH_MODE},
      {"appearanceSettingsTabMinWidthMinimum",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_MIN_WIDTH_MINIMUM},
      {"appearanceSettingsTabMinWidthMedium",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_MIN_WIDTH_MEDIUM},
      {"appearanceSettingsTabMinWidthLarge",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_MIN_WIDTH_LARGE},
      {"appearanceSettingsTabMinWidthFull",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_TAB_MIN_WIDTH_FULL},
      {"appearanceSettingsScrollableHorizontalTabStrip",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_SCROLLABLE_HORIZONTAL_TAB_STRIP},
      {"appearanceSettingsSharedPinnedTab",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_SHARED_PINNED_TAB},
      {"appearanceSettingsSharedPinnedTabSubLabel",
       IDS_SETTINGS_APPEARANCE_SETTINGS_BRAVE_SHARED_PINNED_TAB_SUBLABEL},
      {"sideBar", IDS_SETTINGS_APPEARNCE_SETTINGS_SIDEBAR_PART_TITLE},
      {"appearanceSettingsShowOptionTitle",
       IDS_SETTINGS_SIDEBAR_SHOW_OPTION_TITLE},
      {"appearanceSettingsShowSidebarButton",
       IDS_SETTINGS_APPEARANCE_SETTINGS_SHOW_SIDEBAR_BUTTON},
      {"appearanceSettingsShowOptionAlways", IDS_SIDEBAR_SHOW_OPTION_ALWAYS},
      {"appearanceSettingsShowOptionMouseOver",
       IDS_SIDEBAR_SHOW_OPTION_MOUSEOVER},
      {"appearanceSettingsShowOptionNever", IDS_SIDEBAR_SHOW_OPTION_NEVER},
      {"appearanceSettingsSidebarEnabledDesc",
       IDS_SETTINGS_APPEARANCE_SETTINGS_SIDEBAR_ENABLED_DESC},
      {"appearanceSettingsSidebarDisabledDesc",
       IDS_SETTINGS_APPEARANCE_SETTINGS_SIDEBAR_DISABLED_DESC},
      {"contentSettingsContentSection",
       IDS_SETTINGS_APPEARANCE_SETTINGS_CONTENT_SECTION},
#endif  // defined(TOOLKIT_VIEWS)
#if BUILDFLAG(ENABLE_BRAVE_VPN)
      {"showBraveVPNButton", IDS_SETTINGS_SHOW_VPN_BUTTON},
      {"showBraveVPNButtonSubLabel", IDS_SETTINGS_SHOW_VPN_BUTTON_SUB_LABEL},
      {"vpnPageTitle", IDS_SETTINGS_VPN_PAGE_TITLE},
      {"useWireguardLabel", IDS_SETTINGS_VPN_PAGE_USE_WIREGUARD_TITLE},
      {"sublabelVpnConnected", IDS_SETTINGS_VPN_PAGE_SUBLABEL_VPN_CONNECTED},
      {"showInSystemTrayWindows",
       IDS_SETTINGS_VPN_PAGE_SHOW_IN_SYSTEM_TRAY_WINDOWS},
      {"showInSystemTrayWindowsSubLabel",
       IDS_SETTINGS_VPN_PAGE_SHOW_IN_SYSTEM_TRAY_WINDOWS_SUBLABEL},
#endif
#if BUILDFLAG(IS_MAC)
      {"showToolbarInFullScreen", IDS_SHOW_TOOLBAR_IN_FULL_SCREEN},
#endif
  // Search settings
#if BUILDFLAG(ENABLE_WEB_DISCOVERY)
      {"braveWebDiscoveryLabel", IDS_SETTINGS_WEB_DISCOVERY_LABEL},
      {"braveWebDiscoverySubLabel", IDS_SETTINGS_WEB_DISCOVERY_SUBLABEL},
#endif
      {"autofillInPrivateSettingLabel",
       IDS_SETTINGS_BRAVE_AUTOFILL_PRIVATE_WINDOWS_LABEL},
      {"autofillInPrivateSettingDesc",
       IDS_SETTINGS_BRAVE_AUTOFILL_PRIVATE_WINDOWS_DESC},
      {"mruCyclingSettingLabel", IDS_SETTINGS_BRAVE_MRU_CYCLING_LABEL},
      {"speedreaderSettingLabel", IDS_SETTINGS_SPEEDREADER_SETTING_LABEL},
      {"speedreaderFeatureLabel", IDS_SETTINGS_SPEEDREADER_FEATURE_LABEL},
      {"speedreaderFeatureSubLabel",
       IDS_SETTINGS_SPEEDREADER_FEATURE_SUB_LABEL},
      {"speedreaderEnabledForAllReadableSitesLabel",
       IDS_SETTINGS_SPEEDREADER_ALLOWED_FOR_ALL_READABLE_SITES_LABEL},
      {"speedreaderEnabledForAllReadableSitesSubLabel",
       IDS_SETTINGS_SPEEDREADER_ALLOWED_FOR_ALL_READABLE_SITES_SUB_LABEL},
      {"deAmpSettingLabel", IDS_SETTINGS_DE_AMP_LABEL},
      {"deAmpSettingSubLabel", IDS_SETTINGS_DE_AMP_SUB_LABEL},
      {"debounceSettingLabel", IDS_SETTINGS_DEBOUNCE_LABEL},
      {"debounceSettingSubLabel", IDS_SETTINGS_DEBOUNCE_SUB_LABEL},
      {"braveShieldsTitle", IDS_SETTINGS_BRAVE_SHIELDS_TITLE},
      {"braveShieldsDefaultsSectionTitle",
       IDS_SETTINGS_BRAVE_SHIELDS_DEFAULTS_TITLE},
      {"braveShieldsDefaultsSectionDescription1",
       IDS_SETTINGS_BRAVE_SHIELDS_DEFAULTS_DESCRIPTION_1},
      {"braveShieldsDefaultsSectionDescription2",
       IDS_SETTINGS_BRAVE_SHIELDS_DEFAULTS_DESCRIPTION_2},
      {"adBlockOnlyModeAlertDesc", IDS_SETTINGS_AD_BLOCK_ONLY_MODE_ALERT_DESC},
      {"adBlockOnlyModeAlertTitle",
       IDS_SETTINGS_AD_BLOCK_ONLY_MODE_ALERT_TITLE},
      {"adBlockOnlyMode", IDS_SETTINGS_AD_BLOCK_ONLY_MODE},
      {"adBlockOnlyModeLabel", IDS_SETTINGS_AD_BLOCK_ONLY_MODE_LABEL},
      {"adBlockOnlyModeDesc", IDS_SETTINGS_AD_BLOCK_ONLY_MODE_DESC},
      {"adBlockOnlyModeAlertTurnOffButton",
       IDS_SETTINGS_AD_BLOCK_ONLY_MODE_ALERT_TURN_OFF_BUTTON},
      {"socialBlocking", IDS_SETTINGS_SOCIAL_BLOCKING_DEFAULTS_TITLE},
      {"defaultView", IDS_SETTINGS_BRAVE_SHIELDS_DEFAULTS_DEFAULT_VIEW_LABEL},
      {"simpleView", IDS_SETTINGS_BRAVE_SHIELDS_DEFAULTS_SIMPLE_VIEW_LABEL},
      {"advancedView", IDS_SETTINGS_BRAVE_SHIELDS_DEFAULTS_ADVANCED_VIEW_LABEL},
      {"adControlLabel", IDS_SETTINGS_BRAVE_SHIELDS_AD_CONTROL_LABEL},
      {"cookieControlLabel", IDS_SETTINGS_BRAVE_SHIELDS_COOKIE_CONTROL_LABEL},
      {"fingerprintingControlLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_FINGERPRINTING_CONTROL_LABEL},
      {"httpsUpgradeControlLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_HTTPS_UPGRADE_CONTROL_LABEL},
      {"reduceLanguageControlLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_REDUCE_LANGUAGE_CONTROL_LABEL},
      {"reduceLanguageDesc",
       IDS_SETTINGS_BRAVE_SHIELDS_REDUCE_LANGUAGE_SUBITEM},
      {"noScriptControlLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_NO_SCRIPT_CONTROL_LABEL},
      {"showStatsBlockedBadgeLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_SHOW_STATS_BLOCKED_BADGE_LABEL},
      {"googleLoginControlLabel", IDS_GOOGLE_SIGN_IN_PERMISSION_FRAGMENT},
      {"fbEmbedControlLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_FACEBOOK_EMBEDDED_POSTS_LABEL},
      {"twitterEmbedControlLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_TWITTER_EMBEDDED_TWEETS_LABEL},
      {"linkedInEmbedControlLabel",
       IDS_SETTINGS_BRAVE_SHIELDS_LINKEDIN_EMBEDDED_POSTS_LABEL},
      {"searchSuggestLabel",
       IDS_SETTINGS_BRAVE_SEARCH_ENGINES_SEARCH_SUGGEST_LABEL},
      {"searchSuggestDesc",
       IDS_SETTINGS_BRAVE_SEARCH_ENGINES_SEARCH_SUGGEST_DESC},
      {"normalSearchEnginesSiteSearchEngineHeading",
       IDS_SETTINGS_NORMAL_PROFILE_SEARCH_ENGINE_HEADING},
      {"privateSearchEnginesSiteSearchEngineHeading",
       IDS_SETTINGS_PRIVATE_PROFILE_SEARCH_ENGINE_HEADING},
      {"privateSearchEngineSearchExplanation",
       IDS_SETTINGS_PRIVATE_PROFILE_SEARCH_EXPLANATION},
      {"privateSearchEngineTitle",
       IDS_SETTINGS_PRIVATE_PROFILE_SEARCH_ENGINE_TITLE},
      {"privateSearchEnginesConfirmationToastLabel",
       IDS_SETTINGS_PRIVATE_PROFILE_SEARCH_ENGINE_CHOICE_SETTINGS_CONFIRMATION_TOAST_LABEL},
      {"searchEngineListBraveSearchDescription",
       IDS_SETTINGS_SEARCH_ENGINE_LIST_BRAVE_SEARCH_DESCRIPTION},
      {"searchEngineListBraveSearchRecommended",
       IDS_SETTINGS_SEARCH_ENGINE_LIST_BRAVE_SEARCH_RECOMMENDED},
      {"blockAdsTrackersAggressive",
       IDS_SETTINGS_BLOCK_ADS_TRACKERS_AGGRESSIVE},
      {"blockAdsTrackersStandard", IDS_SETTINGS_BLOCK_ADS_TRACKERS_STANDARD},
      {"allowAdsTrackers", IDS_SETTINGS_ALLOW_ADS_TRACKERS},
      {"block3rdPartyCookies", IDS_SETTINGS_BLOCK_3RD_PARTY_COOKIES},
      {"allowAllCookies", IDS_SETTINGS_ALLOW_ALL_COOKIES},
      {"blockAllCookies", IDS_SETTINGS_BLOCK_ALL_COOKIES},
      {"forgetFirstPartyStorageLabel",
       IDS_BRAVE_SHIELDS_FORGET_FIRST_PARTY_STORAGE_LABEL},
      {"forgetFirstPartyStorageSubLabel",
       IDS_BRAVE_SHIELDS_FORGET_FIRST_PARTY_STORAGE_SUBLABEL},
      {"allowElementBlockerInPrivateModeLabel",
       IDS_BRAVE_SHIELDS_ALLOW_ELEMENT_BLOCKER_IN_PRIVATE_LABEL},
      {"allowElementBlockerInPrivateModeSubLabel",
       IDS_BRAVE_SHIELDS_ALLOW_ELEMENT_BLOCKER_IN_PRIVATE_LABEL_SUBLABEL},
      {"standardFingerprinting", IDS_SETTINGS_STANDARD_FINGERPRINTING},
      {"allowAllFingerprinting", IDS_SETTINGS_ALLOW_ALL_FINGERPRINTING},
      {"strictFingerprinting", IDS_SETTINGS_STRICT_FINGERPRINTING},
      {"standardHttpsUpgrade", IDS_SETTINGS_STANDARD_HTTPS_UPGRADE},
      {"disabledHttpsUpgrade", IDS_SETTINGS_DISABLED_HTTPS_UPGRADE},
      {"strictHttpsUpgrade", IDS_SETTINGS_STRICT_HTTPS_UPGRADE},
      {"braveSafeBrowsingExtensionMalwareBlocklistDesc",
       IDS_SETTINGS_BRAVE_SAFEBROWSING_STANDARD_EXTENSION_MALWARE_BLOCKLIST_DESC},
      {"webRTCPolicyLabel", IDS_SETTINGS_WEBRTC_POLICY_LABEL},
      {"webRTCPolicySubLabel", IDS_SETTINGS_WEBRTC_POLICY_SUB_LABEL},
      {"webRTCDefault", IDS_SETTINGS_WEBRTC_POLICY_DEFAULT},
      {"pushMessagingLabel", IDS_SETTINGS_PUSH_MESSAGING},
#if BUILDFLAG(ENABLE_LOCAL_AI)
      {"semanticHistorySearchLabel",
       IDS_SETTINGS_SEMANTIC_HISTORY_SEARCH_LABEL},
      {"semanticHistorySearchSubLabel",
       IDS_SETTINGS_SEMANTIC_HISTORY_SEARCH_SUB_LABEL},
      {"onDeviceSpeechModelLabel", IDS_SETTINGS_ON_DEVICE_SPEECH_MODEL_LABEL},
      {"onDeviceSpeechModelSubLabel",
       IDS_SETTINGS_ON_DEVICE_SPEECH_MODEL_SUB_LABEL},
      {"onDeviceSpeechModelOff", IDS_SETTINGS_ON_DEVICE_SPEECH_MODEL_OFF},
      {"onDeviceSpeechModelEnglish",
       IDS_SETTINGS_ON_DEVICE_SPEECH_MODEL_ENGLISH},
      {"onDeviceSpeechModelMultilingual",
       IDS_SETTINGS_ON_DEVICE_SPEECH_MODEL_MULTILINGUAL},
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)
      {"historyRetentionLabel", IDS_SETTINGS_HISTORY_RETENTION_LABEL},
      {"historyRetentionSubLabel", IDS_SETTINGS_HISTORY_RETENTION_SUB_LABEL},
      {"historyRetentionOneDay", IDS_SETTINGS_HISTORY_RETENTION_ONE_DAY},
      {"historyRetentionOneWeek", IDS_SETTINGS_HISTORY_RETENTION_ONE_WEEK},
      {"historyRetentionOneMonth", IDS_SETTINGS_HISTORY_RETENTION_ONE_MONTH},
      {"historyRetentionThreeMonths",
       IDS_SETTINGS_HISTORY_RETENTION_THREE_MONTHS},
      {"historyRetentionSixMonths", IDS_SETTINGS_HISTORY_RETENTION_SIX_MONTHS},
      {"historyRetentionOneYear", IDS_SETTINGS_HISTORY_RETENTION_ONE_YEAR},
      {"historyRetentionFiveYears", IDS_SETTINGS_HISTORY_RETENTION_FIVE_YEARS},
      {"historyRetentionForever", IDS_SETTINGS_HISTORY_RETENTION_FOREVER},
      {"defaultPublicAndPrivateInterfaces",
       IDS_SETTINGS_WEBRTC_POLICY_DEFAULT_PUBLIC_AND_PRIVATE_INTERFACES},
      {"defaultPublicInterfaceOnly",
       IDS_SETTINGS_WEBRTC_POLICY_DEFAULT_PUBLIC_INTERFACE_ONLY},
      {"disableNonProxiedUdp",
       IDS_SETTINGS_WEBRTC_POLICY_DISABLE_NON_PROXIED_UDP},
#if BUILDFLAG(ENABLE_REQUEST_OTR)
      {"requestOTRLabel", IDS_SETTINGS_REQUEST_OTR_LABEL},
      {"requestOTRSubLabel", IDS_SETTINGS_REQUEST_OTR_SUB_LABEL},
      {"requestOTRDefault", IDS_SETTINGS_REQUEST_OTR_DEFAULT},
      {"requestOTRAlways", IDS_SETTINGS_REQUEST_OTR_ALWAYS},
      {"requestOTRNever", IDS_SETTINGS_REQUEST_OTR_NEVER},
#endif
#if BUILDFLAG(IS_WIN)
      {"windowsRecallDisabledLabel",
       IDS_SETTINGS_WINDOWS_RECALL_DISABLED_LABEL},
      {"windowsRecallDisabledSubLabel",
       IDS_SETTINGS_WINDOWS_RECALL_DISABLED_SUBLABEL},
#endif
      {"braveSync", IDS_SETTINGS_BRAVE_SYNC_TITLE},
      {"braveSyncSetupActionLabel", IDS_SETTINGS_BRAVE_SYNC_SETUP_ACTION_LABEL},
      {"braveSyncSetupTitle", IDS_SETTINGS_BRAVE_SYNC_SETUP_TITLE},
      {"braveSyncSetupSubtitle", IDS_SETTINGS_BRAVE_SYNC_SETUP_SUBTITLE},
      {"braveSyncManageActionLabel",
       IDS_SETTINGS_BRAVE_SYNC_MANAGE_ACTION_LABEL},
      {"braveSyncCouldNotSyncActionLabel",
       IDS_SETTINGS_BRAVE_SYNC_COULD_NOT_SYNC_ACTION_LABEL},
      {"braveSyncWordCount", IDS_SETTINGS_BRAVE_SYNC_WORD_COUNT},
      {"braveSyncCopied", IDS_SETTINGS_BRAVE_SYNC_COPIED_TEXT},
      {"braveSyncQRCodeAlt", IDS_SETTINGS_BRAVE_SYNC_QR_IMAGE_ALT},
      {"braveSyncQRError", IDS_SETTINGS_BRAVE_SYNC_QR_ERROR},
      {"braveSyncManagerTitle", IDS_SETTINGS_BRAVE_SYNC_MANAGER_TITLE},
      {"braveSyncSettingsTitle", IDS_SETTINGS_BRAVE_SYNC_SETTINGS_TITLE},
      {"braveSyncSettingsSubtitle", IDS_SETTINGS_BRAVE_SYNC_SETTINGS_SUBTITLE},
      {"braveSyncDeviceListTitle", IDS_SETTINGS_BRAVE_SYNC_DEVICE_LIST_TITLE},
      {"braveSyncDeviceListSubtitle",
       IDS_SETTINGS_BRAVE_SYNC_DEVICE_LIST_SUBTITLE},
      {"braveSyncDeviceListNameColumn",
       IDS_SETTINGS_BRAVE_SYNC_DEVICE_LIST_NAME_COLUMN},
      {"braveSyncDeviceListNameThisDevice",
       IDS_SETTINGS_BRAVE_SYNC_DEVICE_LIST_NAME_THIS_DEVICE},
      {"braveSyncDeviceListLastActiveColumn",
       IDS_SETTINGS_BRAVE_SYNC_DEVICE_LIST_LAST_ACTIVE_COLUMN},
      {"braveSyncDeviceListRemoveColumn",
       IDS_SETTINGS_BRAVE_SYNC_DEVICE_LIST_REMOVE_COLUMN},
      {"braveSyncSetupTitle", IDS_BRAVE_SYNC_SETUP_TITLE},
      {"braveSyncSetupDesc", IDS_BRAVE_SYNC_SETUP_DESCRIPTION},
      {"braveSyncStartNewChain", IDS_BRAVE_SYNC_START_NEW_CHAIN_BUTTON},
      {"braveSyncEnterCode", IDS_BRAVE_SYNC_ENTER_CODE_BUTTON},
      {"braveSyncChooseDeviceMobileTitle",
       IDS_BRAVE_SYNC_CHOOSE_DEVICE_MOBILE_TITLE},
      {"braveSyncChooseDeviceComputerTitle",
       IDS_BRAVE_SYNC_CHOOSE_DEVICE_COMPUTER_TITLE},
      {"braveSyncScanCodeTitle", IDS_BRAVE_SYNC_SCAN_CODE_TITLE},
      {"braveSyncScanCodeDesc1",
       IDS_BRAVE_SYNC_SCAN_CODE_DESCRIPTION_PARTIAL_1},
      {"braveSyncScanCodeDesc2",
       IDS_BRAVE_SYNC_SCAN_CODE_DESCRIPTION_PARTIAL_2},
      {"braveSyncScanCodeDesc3",
       IDS_BRAVE_SYNC_SCAN_CODE_DESCRIPTION_PARTIAL_3},
      {"braveSyncViewCodeTitle", IDS_BRAVE_SYNC_VIEW_CODE_TITLE},
      {"braveSyncViewCodeDesc1",
       IDS_BRAVE_SYNC_VIEW_CODE_DESCRIPTION_PARTIAL_1},
      {"braveSyncViewCodeDesc2",
       IDS_BRAVE_SYNC_VIEW_CODE_DESCRIPTION_PARTIAL_2},
      {"braveSyncViewCodeDesc3",
       IDS_BRAVE_SYNC_VIEW_CODE_DESCRIPTION_PARTIAL_3},
      {"braveSyncCodeWarning", IDS_BRAVE_SYNC_CODE_WARNING},
      {"braveSyncViewCodeQRCodeButton",
       IDS_BRAVE_SYNC_VIEW_CODE_QR_CODE_BUTTON},
      {"braveSyncEnterCodeTitle", IDS_BRAVE_SYNC_ENTER_CODE_TITLE},
      {"braveSyncEnterCodeDesc", IDS_BRAVE_SYNC_ENTER_CODE_DESCRIPTION},
      {"braveSyncViewCodeButton", IDS_BRAVE_SYNC_VIEW_CODE_BUTTON},
      {"braveSyncAddDevice", IDS_BRAVE_SYNC_ADD_DEVICE_BUTTON},
      {"braveSyncChooseDeviceTitle", IDS_BRAVE_SYNC_CHOOSE_DEVICE_TITLE},
      {"braveSyncChooseDeviceDesc", IDS_BRAVE_SYNC_CHOOSE_DEVICE_DESCRIPTION},
      {"braveSyncInvalidSyncCodeTitle", IDS_BRAVE_SYNC_INVALID_SYNC_CODE_TITLE},
      {"braveSyncResetButton", IDS_BRAVE_SYNC_RESET_BUTTON},
      {"braveSyncResetConfirmation", IDS_BRAVE_SYNC_RESET_CONFIRMATION},
      {"braveSyncDeleteAccountButtonAndDialogTitle",
       IDS_BRAVE_DELETE_SYNC_ACCOUNT_BUTTON_AND_DIALOG_TITLE},
      {"braveSyncPermanentlyDeleteAccountButton",
       IDS_BRAVE_SYNC_PERMANENTLY_DELETE_ACCOUNT_BUTTON},
      {"braveSyncDeleteDeviceConfirmation",
       IDS_BRAVE_SYNC_DELETE_DEVICE_CONFIRMATION},
      {"braveSyncPermanentlyDeleteAccountInProgress",
       IDS_BRAVE_SYNC_PERMANENTLY_DELETE_ACCOUNT_IN_PROGRESS},
      {"braveSyncDeleteAccountDesc1",
       IDS_BRAVE_SYNC_DELETE_ACCOUNT_DESCRIPTION_PARTIAL_1},
      {"braveSyncDeleteAccountDesc2",
       IDS_BRAVE_SYNC_DELETE_ACCOUNT_DESCRIPTION_PARTIAL_2},
      {"braveSyncDeleteAccountDesc3",
       IDS_BRAVE_SYNC_DELETE_ACCOUNT_DESCRIPTION_PARTIAL_3},
      {"braveSyncFinalSecurityWarning",
       IDS_BRAVE_SYNC_FINAL_SECURITY_WARNING_TEXT},
      {"braveSyncPassphraseDecryptionErrorUnlockedSsMessage",
       IDS_BRAVE_SYNC_PASSPHRASE_DECRYPTION_SS_UNLOCKED_ERROR_MESSAGE},
      {"braveSyncLeaveAndRejoinTheChainButton",
       IDS_BRAVE_SYNC_LEAVE_AND_REJOIN_THE_CHAIN_BUTTON},
      {"braveDataCollection", IDS_BRAVE_DATA_COLLECTION_SETTINGS_SECTION},
      {"braveWeb3", IDS_BRAVE_WEB3_SETTINGS_SECTION},
      {"braveWeb3Domains", IDS_BRAVE_WEB3_DOMAINS_SETTINGS_SECTION},
      {"braveTor", IDS_BRAVE_TOR_SETTINGS_SECTION},
      {"braveWallet", IDS_BRAVE_WALLET_SETTINGS_SECTION},
      {"braveWaybackMachineLabel",
       IDS_SETTINGS_SHOW_BRAVE_WAYBACK_MACHINE_PROMPT},
      {"braveWaybackMachineAutoCheckLabel",
       IDS_SETTINGS_BRAVE_WAYBACK_MACHINE_AUTO_CHECK},
      {"braveWaybackMachineAutoCheckSubLabel",
       IDS_SETTINGS_BRAVE_WAYBACK_MACHINE_AUTO_CHECK_SUB_LABEL},
      {"braveWarnBeforeClosingWindow",
       IDS_SETTINGS_WINDOW_CLOSING_CONFIRM_OPTION_LABEL},
      {"braveClosingLastTab", IDS_SETTINGS_CLOSING_LAST_TAB_OPTION_LABEL},
      {"braveDisableClickableMuteIndicators",
       IDS_SETTINGS_DISABLE_CLICKABLE_MUTE_INDICATORS},
      {"braveShowFullscreenReminder",
       IDS_SETTINGS_SHOW_FULLSCREEN_REMINDER_OPTION_LABEL},

      // Referenced by the settings menu template in every build, thus added
      // outside of the BUILDFLAG(ENABLE_AI_CHAT)
      {"leoAssistant", IDS_SETTINGS_LEO_ASSISTANT},

#if BUILDFLAG(ENABLE_AI_CHAT)
      // Leo Assistant Page
      {"braveLeoAssistantShowIconOnToolbarLabel",
       IDS_SETTINGS_LEO_ASSISTANT_SHOW_ICON_ON_TOOLBAR_LABEL},
      {"braveLeoAssistantShowInContextMenuLabel",
       IDS_SETTINGS_LEO_ASSISTANT_SHOW_IN_CONTEXT_MENU_LABEL},
      {"braveLeoAssistantShowInContextMenuDesc",
       IDS_SETTINGS_LEO_ASSISTANT_SHOW_IN_CONTEXT_MENU_DESC},
      {"braveLeoAssistantWorkspaceCreationLabel",
       IDS_SETTINGS_LEO_ASSISTANT_WORKSPACE_CREATION_LABEL},
      {"braveLeoAssistantTabOrganizationLabel",
       IDS_SETTINGS_LEO_ASSISTANT_TAB_ORGANIZATION_LABEL},
      {"braveLeoAssistantTabOrganizationSendPageContentLabel",
       IDS_SETTINGS_LEO_ASSISTANT_TAB_ORGANIZATION_SEND_PAGE_CONTENT_LABEL},
      {"braveLeoAssistantTabOrganizationModelLabel",
       IDS_SETTINGS_LEO_ASSISTANT_TAB_ORGANIZATION_MODEL_LABEL},
      {"braveLeoAssistantHistoryPreferenceLabel",
       IDS_SETTINGS_LEO_ASSISTANT_HISTORY_PREFERENCE_LABEL},
      {"braveLeoAssistantHistoryPreferenceConfirm",
       IDS_SETTINGS_LEO_ASSISTANT_HISTORY_PREFERENCE_CONFIRM},
      {"braveLeoAssistantResetAndClearDataLabel",
       IDS_SETTINGS_LEO_ASSISTANT_RESET_AND_CLEAR_DATA_LABEL},
      {"braveLeoAssistantResetAndClearDataConfirmationText",
       IDS_SETTINGS_LEO_ASSISTANT_RESET_AND_CLEAR_DATA_CONFIRMATION_LABEL},
      {"braveLeoAssistantAutocompleteLink",
       IDS_SETTINGS_LEO_ASSISTANT_AUTOCOMPLETE_LINK},
      {"aiChatCheckboxLabel", IDS_SETTINGS_AI_CHAT_CHECKBOX_LABEL},
      {"aiChatClearHistoryData", IDS_SETTINGS_AI_CHAT_CLEAR_HISTORY_DATA_LABEL},
      {"aiChatClearHistoryDataSubLabel",
       IDS_SETTINGS_AI_CHAT_CLEAR_HISTORY_DATA_SUBLABEL},
      {"braveLeoPremiumLabelNonPremium",
       IDS_CHAT_UI_MODEL_PREMIUM_LABEL_NON_PREMIUM},
      {"braveLeoAssistantModelSelectionLabel",
       IDS_SETTINGS_LEO_ASSISTANT_MODEL_SELECTION_LABEL},
      {"braveLeoAssistantPersonalizationLabel",
       IDS_SETTINGS_LEO_ASSISTANT_PERSONALIZATION_LABEL},
      {"braveLeoAssistantCustomizationLinkLabel",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_LINK_LABEL},
      {"braveLeoModelSubtitle-chat-claude-instant",
       IDS_CHAT_UI_CHAT_CLAUDE_INSTANT_SUBTITLE},
      {"braveLeoModelSubtitle-chat-claude-sonnet",
       IDS_CHAT_UI_CHAT_CLAUDE_SONNET_SUBTITLE},
      {"braveLeoModelSubtitle-chat-qwen", IDS_CHAT_UI_CHAT_QWEN_SUBTITLE},
      {"braveLeoModelSubtitle-chat-near-glm-5-1",
       IDS_CHAT_UI_CHAT_NEAR_GLM_5_1_SUBTITLE},
      {"braveLeoModelSubtitle-chat-glm-4-7-flash",
       IDS_CHAT_UI_CHAT_GLM_4_7_FLASH_SUBTITLE},
      {"braveLeoModelSubtitle-chat-gpt-5-6-luna-bedrock",
       IDS_CHAT_UI_CHAT_GPT_5_6_LUNA_BEDROCK_SUBTITLE},
      {"braveLeoModelSubtitle-chat-gpt-5-6-terra-bedrock",
       IDS_CHAT_UI_CHAT_GPT_5_6_TERRA_BEDROCK_SUBTITLE},
      {"braveLeoModelSubtitle-chat-grok-4-6-bedrock",
       IDS_CHAT_UI_CHAT_GROK_4_6_BEDROCK_SUBTITLE},
      {"braveLeoModelSubtitle-chat-claude-3-haiku",
       IDS_CHAT_UI_CHAT_CLAUDE_3_HAIKU_SUBTITLE},
      {"braveLeoModelSubtitle-chat-kimi-k2-5",
       IDS_CHAT_UI_CHAT_KIMI_K2_5_SUBTITLE},
      {"braveLeoModelSubtitle-chat-qwen-3-8-flash-next",
       IDS_CHAT_UI_CHAT_QWEN_3_8_FLASH_NEXT_SUBTITLE},
      {"braveLeoModelSubtitle-chat-glm-5-3", IDS_CHAT_UI_CHAT_GLM_5_3_SUBTITLE},
      {"braveLeoModelSubtitle-chat-claude-opus",
       IDS_CHAT_UI_CHAT_CLAUDE_OPUS_SUBTITLE},
      {"braveLeoModelSubtitle-chat-brave-summary",
       IDS_CHAT_UI_CHAT_BRAVE_SUMMARY_SUBTITLE},
      {"braveLeoAssistantManageUrlLabel",
       IDS_SETTINGS_LEO_ASSISTANT_MANAGE_URL},
      {"braveLeoAssistantByomLabel", IDS_SETTINGS_LEO_ASSISTANT_BYOM_LABEL},
      {"braveLeoAssistantDeleteModelConfirmation",
       IDS_SETTINGS_LEO_ASSISTANT_DELETE_MODEL_CONFIRMATION},
      {"braveLeoAssistantAddModelLabel",
       IDS_SETTINGS_LEO_ASSISTANT_ADD_MODEL_LABEL},
      {"braveLeoAssistantEditModelLabel",
       IDS_SETTINGS_LEO_ASSISTANT_EDIT_MODEL_LABEL},
      {"braveLeoAssistantRequiredLabel",
       IDS_SETTINGS_LEO_ASSISTANT_REQUIRED_LABEL},
      {"braveLeoAssistantInputModelLabel",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_LABEL},
      {"braveLeoAssistantInputModelRequestName",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_REQUEST_NAME},
      {"braveLeoAssistantInputModelServerEndpoint",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_SERVER_ENDPOINT},
      {"braveLeoAssistantInputModelApiKey",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_API_KEY},
      {"braveLeoAssistantInputModelLabelTooltipInfo",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_LABEL_TOOLTIP_INFO},
      {"braveLeoAssistantInputModelVisionSupport",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_VISION_SUPPORT},
      {"braveLeoAssistantInputModelVisionSupportTooltipInfo",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_VISION_SUPPORT_TOOLTIP_INFO},
      {"braveLeoAssistantInputModelToolSupport",
       IDS_SETTINGS_LEO_ASSISTANT_MODEL_TOOL_SUPPORT_TOGGLE},
      {"braveLeoAssistantInputModelToolSupportTooltipInfo",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_TOOL_SUPPORT_TOOLTIP_INFO},
      {"braveLeoAssistantInputContextSizeLabel",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_CONTEXT_SIZE},
      {"braveLeoAssistantInputContextSizeTooltipInfo",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_CONTEXT_SIZE_TOOLTIP_INFO},
      {"braveLeoAssistantInputModelRequestNameTooltipInfo",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_REQUEST_NAME_TOOLTIP_INFO},
      {"braveLeoAssistantInputModelServerEndpointTooltipInfo",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_SERVER_ENDPOINT_TOOLTIP_INFO},
      {"braveLeoAssistantInputModelApiKeyTooltipInfo",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_MODEL_API_KEY_TOOLTIP_INFO},
      {"braveLeoAssistantProxyNote", IDS_SETTINGS_LEO_ASSISTANT_PROXY_NOTE},
      {"braveLeoAssistantEndpointError",
       IDS_SETTINGS_LEO_ASSISTANT_ENDPOINT_ERROR},
      {"braveLeoAssistantAddNewModelButtonLabel",
       IDS_SETTINGS_LEO_ASSISTANT_ADD_NEW_BUTTON_LABEL},
      {"braveLeoAssistantModelListEmptyLabel",
       IDS_SETTINGS_LEO_ASSISTANT_MODEL_LIST_EMPTY_LABEL},
      {"braveLeoAssistantYourModelsTitle",
       IDS_SETTINGS_LEO_ASSISTANT_YOUR_MODELS_TITLE},
      {"braveLeoAssistantYourModelsDesc1",
       IDS_SETTINGS_LEO_ASSISTANT_YOUR_MODELS_DESC_1},
      {"braveLeoAssistantAboutLeoLabel",
       IDS_SETTINGS_LEO_ASSISTANT_ABOUT_LEO_LABEL},
      {"braveLeoAssistantAboutLeoDesc1",
       IDS_SETTINGS_LEO_ASSISTANT_ABOUT_LEO_DESC_1},
      {"braveLeoModelSectionTitle", IDS_CHAT_UI_MENU_TITLE_MODELS},
      {"braveLeoAssistantEndpointInvalidError",
       IDS_SETTINGS_LEO_ASSISTANT_ENDPOINT_INVALID_ERROR},
      {"braveLeoAssistantEndpointPotentiallyUnsafeError",
       IDS_SETTINGS_LEO_ASSISTANT_ENDPOINT_POTENTIALLY_UNSAFE_ERROR},
      {"braveLeoAssistantEndpointValidAsPrivateIp_Title",
       IDS_SETTINGS_LEO_ASSISTANT_PRIVATE_IP_NOT_ALLOWED_TITLE},
      {"braveLeoAssistantEndpointValidAsPrivateIp_Body",
       IDS_SETTINGS_LEO_ASSISTANT_PRIVATE_IP_NOT_ALLOWED_BODY},
      {"braveLeoAssistantEndpointValidAsPrivateIp_Instructions",
       IDS_SETTINGS_LEO_ASSISTANT_PRIVATE_IP_NOT_ALLOWED_INSTRUCTIONS},
      {"braveLeoAssistantAddModelButtonLabel",
       IDS_SETTINGS_LEO_ASSISTANT_ADD_MODEL_BUTTON_LABEL},
      {"braveLeoAssistantSaveModelButtonLabel",
       IDS_SETTINGS_LEO_ASSISTANT_SAVE_MODEL_BUTTON_LABEL},
      {"braveLeoAssistantModelSystemPromptTitle",
       IDS_SETTINGS_LEO_ASSISTANT_MODEL_SYSTEM_PROMPT_TITLE},
      {"braveLeoAssistantModelSystemPromptDesc",
       IDS_SETTINGS_LEO_ASSISTANT_MODEL_SYSTEM_PROMPT_DESC},
      {"braveLeoAssistantTokensCount", IDS_SETTINGS_LEO_ASSISTANT_TOKENS_COUNT},

      // Leo Customization
      {"braveLeoAssistantCustomizationTitle",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_TITLE},
      {"braveLeoAssistantCustomizationPageTitle",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_PAGE_TITLE},
      {"braveLeoAssistantCustomizationEnabledLabel",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_ENABLED_LABEL},
      {"braveLeoAssistantUserMemoryEnabledLabel",
       IDS_SETTINGS_LEO_ASSISTANT_USER_MEMORY_ENABLED_LABEL},
      {"braveLeoAssistantCustomizationNameLabel",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_NAME_LABEL},
      {"braveLeoAssistantCustomizationNamePlaceholder",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_NAME_PLACEHOLDER},
      {"braveLeoAssistantCustomizationJobLabel",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_JOB_LABEL},
      {"braveLeoAssistantCustomizationJobPlaceholder",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_JOB_PLACEHOLDER},
      {"braveLeoAssistantCustomizationToneLabel",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_TONE_LABEL},
      {"braveLeoAssistantCustomizationTonePlaceholder",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_TONE_PLACEHOLDER},
      {"braveLeoAssistantCustomizationOtherLabel",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_OTHER_LABEL},
      {"braveLeoAssistantCustomizationOtherPlaceholder",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_OTHER_PLACEHOLDER},
      {"braveLeoAssistantCustomizationSaveButton",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_SAVE_BUTTON},
      {"braveLeoAssistantCustomizationChangesSaved",
       IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_CHANGES_SAVED},
      {"braveLeoAssistantInputLengthError",
       IDS_SETTINGS_LEO_ASSISTANT_INPUT_LENGTH_ERROR},

      // Leo Assistant Memory Section
      {"braveLeoAssistantYourMemoriesTitle",
       IDS_SETTINGS_LEO_ASSISTANT_YOUR_MEMORIES_TITLE},
      {"braveLeoAssistantYourMemoriesDesc",
       IDS_SETTINGS_LEO_ASSISTANT_YOUR_MEMORIES_DESC},
      {"braveLeoAssistantMemoryListEmptyTitle",
       IDS_SETTINGS_LEO_ASSISTANT_MEMORY_LIST_EMPTY_TITLE},
      {"braveLeoAssistantMemoryListEmptyDescription",
       IDS_SETTINGS_LEO_ASSISTANT_MEMORY_LIST_EMPTY_DESCRIPTION},
      {"braveLeoAssistantAddNewMemoryButtonLabel",
       IDS_SETTINGS_LEO_ASSISTANT_ADD_NEW_MEMORY_BUTTON_LABEL},
      {"braveLeoAssistantEditMemoryDialogTitle",
       IDS_SETTINGS_LEO_ASSISTANT_EDIT_MEMORY_DIALOG_TITLE},
      {"braveLeoAssistantCreateMemoryDialogTitle",
       IDS_SETTINGS_LEO_ASSISTANT_CREATE_MEMORY_DIALOG_TITLE},
      {"braveLeoAssistantMemoryInputPlaceholder",
       IDS_SETTINGS_LEO_ASSISTANT_MEMORY_INPUT_PLACEHOLDER},
      {"braveLeoAssistantDeleteMemoryConfirmation",
       IDS_SETTINGS_LEO_ASSISTANT_DELETE_MEMORY_CONFIRMATION},
      {"braveLeoAssistantDeleteMemoryConfirmationTitle",
       IDS_SETTINGS_LEO_ASSISTANT_DELETE_MEMORY_CONFIRMATION_TITLE},
      {"braveLeoAssistantDeleteAllMemoriesConfirmation",
       IDS_SETTINGS_LEO_ASSISTANT_DELETE_ALL_MEMORIES_CONFIRMATION},
      {"braveLeoAssistantDeleteAllMemoriesConfirmationTitle",
       IDS_SETTINGS_LEO_ASSISTANT_DELETE_ALL_MEMORIES_CONFIRMATION_TITLE},
      {"braveLeoAssistantNoSearchResultsFound",
       IDS_SETTINGS_LEO_ASSISTANT_NO_SEARCH_RESULTS_FOUND},
      {"braveLeoAssistantClearSearch", IDS_SETTINGS_LEO_ASSISTANT_CLEAR_SEARCH},
      {"braveLeoAssistantSearchMemoriesPlaceholder",
       IDS_SETTINGS_LEO_ASSISTANT_SEARCH_MEMORIES_PLACEHOLDER},
      {"braveLeoAssistantOllamaSyncLabel",
       IDS_SETTINGS_LEO_ASSISTANT_OLLAMA_SYNC_LABEL},
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

      // New Tab Page
      {"braveNewTab", IDS_SETTINGS_NEW_TAB},
      {"braveNewTabBraveRewards", IDS_SETTINGS_NEW_TAB_BRAVE_REWARDS},
      {"braveNewTabNewTabPageShows", IDS_SETTINGS_NEW_TAB_NEW_TAB_PAGE_SHOWS},
      {"braveNewTabNewTabCustomizeWidgets",
       IDS_SETTINGS_NEW_TAB_NEW_TAB_CUSTOMIZE_WIDGETS},
  // Pin shortcut page
#if BUILDFLAG(ENABLE_PIN_SHORTCUT)
      {"canPinShortcut", IDS_SETTINGS_CAN_PIN_SHORTCUT},
      {"pinShortcut", IDS_SETTINGS_PIN_SHORTCUT},
#if BUILDFLAG(IS_WIN)
      {"pinShortcutSublabel", IDS_SETTINGS_PIN_SHORTCUT_SUBLABEL},
#endif
      {"shortcutPinned", IDS_SETTINGS_SHORTCUT_PINNED},
#endif
      // Rewards page
      {"braveRewards", IDS_SETTINGS_BRAVE_REWARDS_TITLE},
      {"braveRewardsDisabledLabel", IDS_SETTINGS_BRAVE_REWARDS_DISABLED_LABEL},
      {"braveRewardsDisabledSubLabel",
       IDS_SETTINGS_BRAVE_REWARDS_DISABLED_SUB_LABEL},
      {"braveRewardsPageLabel", IDS_SETTINGS_BRAVE_REWARDS_PAGE_LABEL},
      {"braveRewardsShowBraveRewardsButtonLabel",
       IDS_SETTINGS_BRAVE_REWARDS_SHOW_BRAVE_REWARDS_BUTTON_LABEL},

      // Delete browsing data settings
      {"clearBraveAdsData", IDS_SETTINGS_CLEAR_BRAVE_ADS_DATA},
      {"clearBraveAdsDataToastLabel",
       IDS_SETTINGS_CLEAR_BRAVE_ADS_DATA_TOAST_LABEL},
      {"clearBraveAdsDataErrorToastLabel",
       IDS_SETTINGS_CLEAR_BRAVE_ADS_DATA_ERROR_TOAST_LABEL},
      {"resetRewardsData", IDS_SETTINGS_RESET_REWARDS_DATA},

      // Misc (TODO: Organize this)
      {"showSearchTabsBtn", IDS_SETTINGS_TABS_SEARCH_SHOW},
      {"onExitPageTitle", IDS_SETTINGS_BRAVE_ON_EXIT},
      {"braveDefaultExtensions", IDS_SETTINGS_BRAVE_DEFAULT_EXTENSIONS_TITLE},
      {"defaultEthereumWalletDesc", IDS_SETTINGS_DEFAULT_ETHEREUM_WALLET_DESC},
      {"defaultSolanaWalletDesc", IDS_SETTINGS_DEFAULT_SOLANA_WALLET_DESC},
      {"defaultCardanoWalletDesc", IDS_SETTINGS_DEFAULT_CARDANO_WALLET_DESC},
      {"defaultBaseCurrencyDesc", IDS_SETTINGS_DEFAULT_BASE_CURRENCY_DESC},
      {"showBravewalletIconOnToolbar",
       IDS_SETTINGS_SHOW_BRAVE_WALLET_ICON_ON_TOOLBAR},
      {"enableNftDiscoveryLabel", IDS_SETTINGS_ENABLE_NFT_DISCOVERY_LABEL},
      {"enableNftDiscoveryDesc", IDS_SETTINGS_ENABLE_NFT_DISCOVERY_DESC},
      {"enablePrivateWindowsLabel",
       IDS_SETTINGS_ENABLE_BRAVE_WALLET_IN_PRIVATE_WINDOWS_LABEL},
      {"enablePrivateWindowsDesc",
       IDS_SETTINGS_ENABLE_BRAVE_WALLET_IN_PRIVATE_WINDOWS_DESC},
      {"showBravewalletTestNetworks",
       IDS_SETTINGS_SHOW_BRAVE_WALLET_TEST_NETWORKS},
      {"autoLockMinutes", IDS_SETTINGS_AUTO_LOCK_MINUTES},
      {"autoLockMinutesDesc", IDS_SETTINGS_AUTO_LOCK_MINUTES_DESC},
      {"googleLoginForExtensionsDesc",
       IDS_SETTINGS_GOOGLE_LOGIN_FOR_EXTENSIONS},
      {"mediaRouterEnabledDesc", IDS_SETTINGS_MEDIA_ROUTER_ENABLED_DESC},
      {"resolveUnstoppableDomainsDesc",
       IDS_SETTINGS_RESOLVE_UNSTOPPABLE_DOMAINS_DESC},
      {"resolveENSDesc", IDS_SETTINGS_RESOLVE_ENS_DESC},
      {"ensOffchainLookupTitle", IDS_SETTINGS_ENABLE_ENS_OFFCHAIN_LOOKUP_TITLE},
      {"resolveSnsDesc", IDS_SETTINGS_RESOLVE_SNS_DESC},
      {"torEnabledLabel", IDS_SETTINGS_ENABLE_TOR_TITLE},
      {"torEnabledDesc", IDS_SETTINGS_ENABLE_TOR_DESC},
      {"torConnectionSettingsTitle",
       IDS_SETTINGS_TOR_CONNECTION_SETTINGS_TITLE},
      {"torConnectionSettingsDesc", IDS_SETTINGS_TOR_CONNECTION_SETTINGS_DESC},
      {"torSnowflakeExtensionLabel",
       IDS_SETTINGS_TOR_SNOWFLAKE_EXTENSION_TITLE},
      {"torSnowflakeExtensionDesc", IDS_SETTINGS_TOR_SNOWFLAKE_EXTENSION_DESC},
      {"torSnowflakeInstallFailed", IDS_SETTINGS_TOR_SNOWFLAKE_INSTALL_FAILED},
      {"torUseBridgesTitle", IDS_SETTINGS_TOR_USE_BRIDGES_TITLE},
      {"torUseBridgesDesc", IDS_SETTINGS_TOR_USE_BRIDGES_DESC},
      {"torSelectBuiltInRadio", IDS_SETTINGS_TOR_SELECT_BUILT_IN_RADIO},
      {"torRequestBridgesRadio", IDS_SETTINGS_TOR_REQUEST_BRIDGES_RADIO},
      {"torRequestNewBridgeButton", IDS_SETTINGS_TOR_REQUEST_NEW_BRIDGE_BUTTON},
      {"torProvideBridgesRadio", IDS_SETTINGS_TOR_PROVIDE_BRIDGES_RADIO},
      {"torEnterBridgeInfoLabel", IDS_SETTINGS_TOR_ENTER_BRIDGE_INFO_LABEL},
      {"torApplyChangesButton", IDS_SETTINGS_TOR_APPLY_CHANGES_BUTTON},
      {"torRequestedBridgesPlaceholder",
       IDS_SETTINGS_TOR_REQUESTED_BRIDGES_PLACEHOLDER},
      {"torProvidedBridgesPlaceholder",
       IDS_SETTINGS_TOR_PROVIDED_BRIDGES_PLACEHOLDER},
      {"torInvalidBridgeError", IDS_SETTINGS_TOR_INVALID_BRIDGE_ERROR},
      {"torRequestBridgeDialogTitle",
       IDS_SETTINGS_TOR_REQUEST_BRIDGE_DIALOG_TITLE},
      {"torRequestBridgeDialogWaiting",
       IDS_SETTINGS_TOR_REQUEST_BRIDGE_DIALOG_WAITING},
      {"torRequestBridgeDialogSolve",
       IDS_SETTINGS_TOR_REQUEST_BRIDGE_DIALOG_SOLVE},
      {"torRequestBridgeDialogError",
       IDS_SETTINGS_TOR_REQUEST_BRIDGE_DIALOG_ERROR},
      {"torSubmitDialogButton", IDS_SETTINGS_TOR_SUBMIT_DIALOG_BUTTON},
      {"torCancelDialogButton", IDS_SETTINGS_TOR_CANCEL_DIALOG_BUTTON},
      {"widevineEnabledDesc", IDS_SETTINGS_ENABLE_WIDEVINE_DESC},
      {"restartNotice", IDS_SETTINGS_RESTART_NOTICE},
      {"relaunchButtonLabel", IDS_SETTINGS_RELAUNCH_BUTTON_LABEL},
      {"manageExtensionsV2Label", IDS_SETTINGS_MANAGE_EXTENSIONS_V2_LABEL},
      {"manageExtensionsV2SubLabel",
       IDS_SETTINGS_MANAGE_EXTENSIONS_V2_SUBLABEL},
      {"extensionsV2ToastConfirmButtonLabel",
       IDS_SETTINGS_MANAGE_EXTENSIONS_V2_TOAST_CONFIRM},
      {"extensionsV2RemoveButtonLabel",
       IDS_SETTINGS_MANAGE_EXTENSIONS_V2_REMOVE_BUTTON},
      {"manageExtensionsLabel", IDS_SETTINGS_MANAGE_EXTENSIONS_LABEL},
      {"keyboardShortcuts", IDS_EXTENSIONS_SIDEBAR_KEYBOARD_SHORTCUTS},
      {"getMoreExtensionsLabel", IDS_BRAVE_SETTINGS_GET_MORE_EXTENSIONS_LABEL},
      {"getMoreExtensionsSubLabel",
       IDS_BRAVE_SETTINGS_GET_MORE_EXTENSIONS_SUBLABEL},
      {"statsUsagePingEnabledTitle", IDS_BRAVE_STATS_USAGE_PING_SETTING},
      {"statsUsagePingEnabledDesc", IDS_BRAVE_STATS_USAGE_PING_SETTING_SUBITEM},
      {"p3aEnableTitle", IDS_BRAVE_P3A_ENABLE_SETTING},
      {"p3aEnabledDesc", IDS_BRAVE_P3A_ENABLE_SETTING_SUBITEM},
      {"sponsoredAdsEnabledTitle",
       IDS_BRAVE_SETTINGS_SPONSORED_ADS_ENABLED_TITLE},
      {"sponsoredAdsEnabledDesc",
       IDS_BRAVE_SETTINGS_SPONSORED_ADS_ENABLED_DESC},
      {"siteSettings", IDS_SETTINGS_SITE_AND_SHIELDS_SETTINGS},
      {"showFullUrls", IDS_SETTINGS_ALWAYS_SHOW_FULL_URLS},
      {"resetZCashSyncStateInfo",
       IDS_SETTINGS_WALLET_RESET_ZCASH_SYNC_STATE_INFO},
      {"resetZCashSyncStateDesc",
       IDS_SETTINGS_WALLET_RESET_ZCASH_SYNC_STATE_DESC},
      {"resetZCashSyncStateConfirmation",
       IDS_SETTINGS_WALLET_RESET_ZCASH_SYNC_STATE_CONFIRMATION},
      {"resetZCashSyncStateConfirmed",
       IDS_SETTINGS_WALLET_RESET_ZCASH_SYNC_STATE_CONFIRMED},
      {"resetWallet", IDS_SETTINGS_WALLET_RESET},
      {"resetTransactionInfo", IDS_SETTINGS_WALLET_RESET_TRANSACTION_INFO},
      {"resetTransactionInfoDesc",
       IDS_SETTINGS_WALLET_RESET_TRANSACTION_INFO_DESC},
      {"walletResetConfirmation", IDS_SETTINGS_WALLET_RESET_CONFIRMATION},
      {"walletResetTransactionInfoConfirmation",
       IDS_SETTINGS_WALLET_RESET_TRANSACTION_INFO_CONFIRMATION},
      {"walletResetConfirmed", IDS_SETTINGS_WALLET_RESET_CONFIRMED},
      {"walletResetTransactionInfoConfirmed",
       IDS_SETTINGS_WALLET_RESET_TRANSACTION_INFO_CONFIRMED},
      {"walletNetworksLinkTitle", IDS_SETTINGS_WALLET_NETWORKS_ITEM},
      {"walletAddNetworkDialogTitle", IDS_SETTINGS_WALLET_ADD_NETWORK_TITLE},
      {"walletAddNetworkInvalidURLInput",
       IDS_SETTINGS_WALLET_ADD_NETWORK_INVALID_ADDRESS_ERROR},
      {"walletNetworkAdd", IDS_SETTINGS_WALLET_ADD_NETWORK},
      {"walletEthNetworksListTitle",
       IDS_SETTINGS_WALLET_ETH_NETWORK_LIST_TITLE},
      {"walletFilNetworksListTitle",
       IDS_SETTINGS_WALLET_FIL_NETWORK_LIST_TITLE},
      {"walletSolNetworksListTitle",
       IDS_SETTINGS_WALLET_SOL_NETWORK_LIST_TITLE},
      {"walletBtcNetworksListTitle",
       IDS_SETTINGS_WALLET_BTC_NETWORK_LIST_TITLE},
      {"walletZecNetworksListTitle",
       IDS_SETTINGS_WALLET_ZEC_NETWORK_LIST_TITLE},
      {"walletCardanoNetworksListTitle",
       IDS_SETTINGS_WALLET_CARDANO_NETWORK_LIST_TITLE},
      {"walletPolkadotNetworksListTitle",
       IDS_SETTINGS_WALLET_POLKADOT_NETWORK_LIST_TITLE},
      {"walletNetworksItemDesc", IDS_SETTINGS_WALLET_NETWORKS_ITEM_DESC},
      {"walletNetworksError", IDS_SETTINGS_WALLET_NETWORKS_ERROR},
      {"walletDeleteNetworkConfirmation",
       IDS_SETTINGS_WALLET_DELETE_NETWORK_CONFIRMATION},
      {"walletDefaultNetworkIsAlwaysVisible",
       IDS_SETTINGS_WALLET_DEFAULT_NETWORK_IS_ALWAYS_VISIBLE},
      {"walletShowHideNetwork", IDS_SETTINGS_WALLET_SHOW_HIDE_NETWORK},
      {"walletResetNetworkConfirmation",
       IDS_SETTINGS_WALLET_RESET_NETWORK_CONFIRMATION},
      {"walletAddNetworkDialogChainIdTitle",
       IDS_SETTINGS_WALLET_NETWORKS_CHAIN_ID_TITLE},
      {"walletAddNetworkDialogChainIdPlaceholder",
       IDS_SETTINGS_WALLET_NETWORKS_CHAIN_ID_PLACEHOLDER},
      {"walletAddNetworkDialogSearchForNetworkLabel",
       IDS_SETTINGS_WALLET_NETWORKS_SEARCH_FOR_NETWORK_LABEL},
      {"walletAddNetworkDialogSearchForNetworkPlaceholder",
       IDS_SETTINGS_WALLET_NETWORKS_SEARCH_FOR_NETWORK_PLACEHOLDER},
      {"walletAddNetworkDialogChainNameTitle",
       IDS_SETTINGS_WALLET_NETWORKS_CHAIN_NAME_TITLE},
      {"walletAddNetworkDialogChainNamePlaceholder",
       IDS_SETTINGS_WALLET_NETWORKS_CHAIN_NAME_PLACEHOLDER},
      {"walletAddNetworkDialogCurrencyNameTitle",
       IDS_SETTINGS_WALLET_NETWORKS_CURRENCY_NAME_TITLE},
      {"walletAddNetworkDialogCurrencyNamePlaceholder",
       IDS_SETTINGS_WALLET_NETWORKS_CURRENCY_NAME_PLACEHOLDER},
      {"walletAddNetworkDialogCurrencySymbolTitle",
       IDS_SETTINGS_WALLET_NETWORKS_CURRENCY_SYMBOL_TITLE},
      {"walletAddNetworkDialogCurrencySymbolPlaceholder",
       IDS_SETTINGS_WALLET_NETWORKS_CURRENCY_SYMBOL_PLACEHOLDER},
      {"walletAddNetworkDialogCurrencyDecimalsTitle",
       IDS_SETTINGS_WALLET_NETWORKS_CURRENCY_DECIMALS_TITLE},
      {"walletAddNetworkDialogCurrencyDecimalsPlaceholder",
       IDS_SETTINGS_WALLET_NETWORKS_CURRENCY_DECIMALS_PLACEHOLDER},
      {"walletAddNetworkDialogRpcTitle",
       IDS_SETTINGS_WALLET_NETWORKS_RPC_TITLE},
      {"walletAddNetworkDialogUrlPlaceholder",
       IDS_SETTINGS_WALLET_NETWORKS_URL_PLACEHOLDER},
      {"walletAddNetworkDialogIconsTitle",
       IDS_SETTINGS_WALLET_NETWORKS_ICONS_TITLE},
      {"walletAddNetworkDialogBlocksTitle",
       IDS_SETTINGS_WALLET_NETWORKS_BLOCKS_TITLE},
      {"walletAddNetworkMandarotyFieldError",
       IDS_SETTINGS_WALLET_NETWORKS_MANDATORY_ERROR},
      {"walletAddNetworkInvalidChainId",
       IDS_SETTINGS_WALLET_NETWORKS_CHAID_ID_ERROR},
      {"walletAddNetworkDialogFillNativeCurrencyInfo",
       IDS_SETTINGS_WALLET_NETWORKS_NATIVE_CURRENCY_ERROR},
      {"walletAddNetworkDialogReplaceNetwork",
       IDS_SETTINGS_WALLET_NETWORKS_REPLACE},
      {"walletNetworkEdit", IDS_BRAVE_WALLET_NETWORK_EDIT},
      {"walletNetworkRemove", IDS_BRAVE_WALLET_NETWORK_REMOVE},
      {"walletNetworkReset", IDS_BRAVE_WALLET_NETWORK_RESET},
      {"walletNetworkSetAsDefault", IDS_BRAVE_WALLET_NETWORK_SET_AS_DEFAULT},
      {"adblockContentFilteringLabel",
       IDS_BRAVE_ADBLOCK_CONTENT_FILTERING_LABEL},
      {"adblockAddCustomFiltersListsLabel",
       IDS_BRAVE_ADBLOCK_ADD_CUSTOM_FILTERS_LISTS_LABEL},
      {"adblockContentFilterLabelDesc",
       IDS_BRAVE_ADBLOCK_CONTENT_FILTER_LABEL_DESCRIPTION},
      {"adblockAddCustomFiltersListsDesc",
       IDS_BRAVE_ADBLOCK_ADD_CUSTOM_FILTERS_LISTS_DESC},
      {"adblockAddCustomFiltersListsNote",
       IDS_BRAVE_ADBLOCK_ADD_CUSTOM_FILTERS_LISTS_NOTE},
      {"adblockCustomFiltersLabel", IDS_BRAVE_ADBLOCK_CUSTOM_FILTERS_LABEL},
      {"adblockCustomFiltersDesc", IDS_BRAVE_ADBLOCK_CUSTOM_FILTERS_DESC},
      {"adblockAddListsButtonLabel", IDS_BRAVE_ADBLOCK_ADD_LISTS_BUTTON_LABEL},
      {"adblockShowFullListsButtonLabel",
       IDS_BRAVE_ADBLOCK_SHOW_FULL_LISTS_BUTTON_LABEL},
      {"adblockUpdateListsButtonLabel",
       IDS_BRAVE_ADBLOCK_UPDATE_LISTS_BUTTON_LABEL},
      {"adblockUpdateListsRetryButtonLabel",
       IDS_BRAVE_ADBLOCK_UPDATE_LISTS_RETRY_BUTTON_LABEL},
      {"adblockUpdateListsUpdatedButtonLabel",
       IDS_BRAVE_ADBLOCK_UPDATE_LISTS_UPDATED_BUTTON_LABEL},
      {"adblockUpdateListsUpdatingButtonLabel",
       IDS_BRAVE_ADBLOCK_UPDATE_LISTS_UPDATING_BUTTON_LABEL},
      {"adblockFilterListsInputURLPlaceholder",
       IDS_BRAVE_ADBLOCK_CUSTOM_FILTER_LISTS_INPUT_PLACEHOLDER},
      {"adblockContentFiltersLabel", IDS_BRAVE_ADBLOCK_CONTENT_FILTERS},
      {"adblockFilterListsInputPlaceHolder",
       IDS_BRAVE_ADBLOCK_FILTER_LISTS_INPUT_PLACEHOLDER},
      {"adblockFilterListsTableTitleHeader",
       IDS_BRAVE_ADBLOCK_FILTER_LISTS_TABLE_TITLE_HEADER},
      {"adblockFilterListsTableUpdatedHeader",
       IDS_BRAVE_ADBLOCK_FILTER_LISTS_TABLE_UPDATED_HEADER},
      {"adblockUpdateNowButtonLabel",
       IDS_BRAVE_ADBLOCK_UPDATE_NOW_BUTTON_LABEL},
      {"adblockViewSourceButtonLabel",
       IDS_BRAVE_ADBLOCK_VIEW_SOURCE_BUTTON_LABEL},
      {"adblockUnsubscribeButtonLabel",
       IDS_BRAVE_ADBLOCK_UNSUBSCRIBE_BUTTON_LABEL},
      {"adblockSaveChangesButtonLabel", IDS_BRAVE_ADBLOCK_SAVE_BUTTON_LABEL},
      {"adblockTrackingFiltersLabel", IDS_BRAVE_ADBLOCK_TRACKING_FILTERS_LABEL},
      {"adblockTrackingFiltersDesc", IDS_BRAVE_ADBLOCK_TRACKING_FILTERS_DESC},
      {"adblockSubscribeUrlDownloadFailed",
       IDS_BRAVE_ADBLOCK_SUBSCRIBE_URL_DOWNLOAD_FAILED},
      {"adblockSubscribeUrlUpdateFailed",
       IDS_BRAVE_ADBLOCK_SUBSCRIBE_URL_UPDATE_FAILED},
      {"adblockCustomListsLabel", IDS_BRAVE_ADBLOCK_CUSTOM_LISTS_LABEL},
      {"adblockDeveloperModeLabel", IDS_BRAVE_ADBLOCK_DEVELOPER_MODE_LABEL},
      {"adblockDeveloperModeDesc", IDS_BRAVE_ADBLOCK_DEVELOPER_MODE_DESC},
      {"adblockCustomSciptletsListLabel",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLETS_LIST_LABEL},
      {"adblockAddCustomScriptletButton",
       IDS_BRAVE_ADBLOCK_ADD_CUSTOM_SCRIPTLET_BUTTON},
      {"adblockAddCustomScriptletDialogTitle",
       IDS_BRAVE_ADBLOCK_ADD_CUSTOM_SCRIPTLET_DIALOG_TITLE},
      {"adblockEditCustomScriptletDialogTitle",
       IDS_BRAVE_ADBLOCK_EDIT_CUSTOM_SCRIPTLET_DIALOG_TITLE},
      {"adblockCustomSciptletDialogNameLabel",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_DIALOG_NAME_LABEL},
      {"adblockCustomScriptletDialogContentLabel",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_DIALOG_CONTENT_LABEL},
      {"adblockCustomScriptletDialogCancelButton",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_DIALOG_CANCEL_BUTTON},
      {"adblockCustomScriptletDialogSaveButton",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_DIALOG_SAVE_BUTTON},
      {"adblockCustomScriptletDeleteConfirmation",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_DELETE_CONFIRMATION},
      {"adblockCustomScriptletAlreadyExistsError",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_ALREADY_EXISTS_ERROR},
      {"adblockCustomScriptletInvalidNameError",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_INVALID_NAME_ERROR},
      {"adblockCustomScriptletNotFoundError",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_NOT_FOUND_ERROR},
      {"adblockCustomScriptletWarning",
       IDS_BRAVE_ADBLOCK_CUSTOM_SCRIPTLET_WARNING},

      {"braveShortcutsPage", IDS_SETTINGS_BRAVE_SHORTCUTS_TITLE},
      {"braveGesturesPage", IDS_SETTINGS_BRAVE_GESTURES_TITLE},
      {"braveGesturesAboutDesc", IDS_SETTINGS_BRAVE_GESTURES_ABOUT_DESC},
      {"braveGesturesEnable", IDS_SETTINGS_BRAVE_GESTURES_ENABLE_LABEL},
      {"braveGesturesShowTrail", IDS_SETTINGS_BRAVE_GESTURES_SHOW_TRAIL_LABEL},
      {"braveGesturesShowTrailDesc",
       IDS_SETTINGS_BRAVE_GESTURES_SHOW_TRAIL_DESC},
      {"braveGesturesShowMatchedGesture",
       IDS_SETTINGS_BRAVE_GESTURES_SHOW_MATCHED_GESTURE_LABEL},
      {"braveGesturesShowMatchedGestureDesc",
       IDS_SETTINGS_BRAVE_GESTURES_SHOW_MATCHED_GESTURE_DESC},
      {"braveGesturesSensitivity",
       IDS_SETTINGS_BRAVE_GESTURES_SENSITIVITY_LABEL},
      {"braveGesturesSensitivityDesc",
       IDS_SETTINGS_BRAVE_GESTURES_SENSITIVITY_DESC},
      {"braveGesturesMappings", IDS_SETTINGS_BRAVE_GESTURES_MAPPINGS_LABEL},
      {"braveGesturesMappingsHelp", IDS_SETTINGS_BRAVE_GESTURES_MAPPINGS_HELP},
      {"braveGesturesSmartGestures",
       IDS_SETTINGS_BRAVE_GESTURES_SMART_GESTURES_LABEL},
      {"braveGesturesSmartGesturesHelp",
       IDS_SETTINGS_BRAVE_GESTURES_SMART_GESTURES_HELP},
      {"braveGesturesSmartGesturesLink",
       IDS_SETTINGS_BRAVE_GESTURES_SMART_GESTURES_LINK_LABEL},
      {"braveGesturesSmartGesturesSelectedText",
       IDS_SETTINGS_BRAVE_GESTURES_SMART_GESTURES_SELECTED_TEXT_LABEL},
      {"braveGesturesSmartGesturesImage",
       IDS_SETTINGS_BRAVE_GESTURES_SMART_GESTURES_IMAGE_LABEL},
      {"braveGesturesOpenTargetNewBackgroundTab",
       IDS_SETTINGS_BRAVE_GESTURES_OPEN_TARGET_NEW_BACKGROUND_TAB},
      {"braveGesturesOpenTargetNewForegroundTab",
       IDS_SETTINGS_BRAVE_GESTURES_OPEN_TARGET_NEW_FOREGROUND_TAB},
      {"braveGesturesOpenTargetNewWindow",
       IDS_SETTINGS_BRAVE_GESTURES_OPEN_TARGET_NEW_WINDOW},
      {"braveGesturesSearchTargetBraveSearch",
       IDS_SETTINGS_BRAVE_GESTURES_SEARCH_TARGET_BRAVE_SEARCH},
      {"braveGesturesSearchTargetAskBrave",
       IDS_SETTINGS_BRAVE_GESTURES_SEARCH_TARGET_ASK_BRAVE},
      {"braveGesturesChainedActionsHelpDragPrefix",
       IDS_SETTINGS_BRAVE_GESTURES_CHAINED_ACTIONS_HELP_DRAG_PREFIX},
      {"braveGesturesChainedActionsHelpDragSuffix",
       IDS_SETTINGS_BRAVE_GESTURES_CHAINED_ACTIONS_HELP_DRAG_SUFFIX},
      {"braveGesturesChainedActionsHelpAddPrefix",
       IDS_SETTINGS_BRAVE_GESTURES_CHAINED_ACTIONS_HELP_ADD_PREFIX},
      {"braveGesturesChainedActionsHelpAddSuffix",
       IDS_SETTINGS_BRAVE_GESTURES_CHAINED_ACTIONS_HELP_ADD_SUFFIX},
      {"braveGesturesChainedActionsHelpRemovePrefix",
       IDS_SETTINGS_BRAVE_GESTURES_CHAINED_ACTIONS_HELP_REMOVE_PREFIX},
      {"braveGesturesChainedActionsHelpRemoveSuffix",
       IDS_SETTINGS_BRAVE_GESTURES_CHAINED_ACTIONS_HELP_REMOVE_SUFFIX},
      {"braveGesturesCustomGestureHelpRemovePrefix",
       IDS_SETTINGS_BRAVE_GESTURES_CUSTOM_GESTURE_HELP_REMOVE_PREFIX},
      {"braveGesturesCustomGestureHelpRemoveSuffix",
       IDS_SETTINGS_BRAVE_GESTURES_CUSTOM_GESTURE_HELP_REMOVE_SUFFIX},
      {"braveGesturesReset", IDS_SETTINGS_BRAVE_GESTURES_RESET_LABEL},
      {"braveGesturesResetConfirm", IDS_SETTINGS_BRAVE_GESTURES_RESET_CONFIRM},
      {"braveGesturesSmartGesturesResetConfirm",
       IDS_SETTINGS_BRAVE_GESTURES_SMART_GESTURES_RESET_CONFIRM},
      {"braveGesturesDisallowedSites",
       IDS_SETTINGS_BRAVE_GESTURES_DISALLOWED_SITES_LABEL},
      {"braveGesturesDisallowedSitesDesc",
       IDS_SETTINGS_BRAVE_GESTURES_DISALLOWED_SITES_DESC},
      {"braveGesturesAddSite", IDS_SETTINGS_BRAVE_GESTURES_ADD_SITE_LABEL},
      {"braveGesturesAddSitePrompt",
       IDS_SETTINGS_BRAVE_GESTURES_ADD_SITE_PROMPT},
      {"braveGesturesEditSite", IDS_SETTINGS_BRAVE_GESTURES_EDIT_SITE_LABEL},
      {"braveGesturesNavigateToUrlPlaceholder",
       IDS_SETTINGS_BRAVE_GESTURES_NAVIGATE_TO_URL_PLACEHOLDER},
      {"braveGesturesSetUrl", IDS_SETTINGS_BRAVE_GESTURES_SET_URL_LABEL},
      {"braveGesturesSwitchToTabPlaceholder",
       IDS_SETTINGS_BRAVE_GESTURES_SWITCH_TO_TAB_PLACEHOLDER},
      {"braveGesturesSetPattern",
       IDS_SETTINGS_BRAVE_GESTURES_SET_PATTERN_LABEL},
      {"braveGesturesCustomGestures",
       IDS_SETTINGS_BRAVE_GESTURES_CUSTOM_GESTURES_LABEL},
      {"braveGesturesAddCustomGesture",
       IDS_SETTINGS_BRAVE_GESTURES_ADD_CUSTOM_GESTURE_LABEL},
      {"braveGesturesCustomGesturesHelp",
       IDS_SETTINGS_BRAVE_GESTURES_CUSTOM_GESTURES_HELP},
      {"braveGesturesClosedShapeHelp",
       IDS_SETTINGS_BRAVE_GESTURES_CLOSED_SHAPE_HELP},
      {"braveGesturesDrawCustomGestureHelp",
       IDS_SETTINGS_BRAVE_GESTURES_DRAW_CUSTOM_GESTURE_HELP},
      {"braveGesturesSaveCustomGesture",
       IDS_SETTINGS_BRAVE_GESTURES_SAVE_CUSTOM_GESTURE_LABEL},
      {"braveGesturesClearCustomGesture",
       IDS_SETTINGS_BRAVE_GESTURES_CLEAR_CUSTOM_GESTURE_LABEL},
      {"braveGesturesClearCustomGestureConfirm",
       IDS_SETTINGS_BRAVE_GESTURES_CLEAR_CUSTOM_GESTURE_CONFIRM},
      {"braveGesturesRemoveCustomGesture",
       IDS_SETTINGS_BRAVE_GESTURES_REMOVE_CUSTOM_GESTURE_LABEL},
      {"braveGesturesRemoveCustomGestureConfirm",
       IDS_SETTINGS_BRAVE_GESTURES_REMOVE_CUSTOM_GESTURE_CONFIRM},
      {"braveGesturesCommandConflictSublabel",
       IDS_SETTINGS_BRAVE_GESTURES_COMMAND_CONFLICT_SUBLABEL},
      {"braveGesturesConflictCustomGestureSingular",
       IDS_SETTINGS_BRAVE_GESTURES_CONFLICT_CUSTOM_GESTURE_SINGULAR},
      {"braveGesturesConflictCustomGesturePlural",
       IDS_SETTINGS_BRAVE_GESTURES_CONFLICT_CUSTOM_GESTURE_PLURAL},
      {"braveGesturesConflictMouseRockerSingular",
       IDS_SETTINGS_BRAVE_GESTURES_CONFLICT_MOUSE_ROCKER_SINGULAR},
      {"braveGesturesConflictMouseRockerPlural",
       IDS_SETTINGS_BRAVE_GESTURES_CONFLICT_MOUSE_ROCKER_PLURAL},
      {"braveGesturesConflictMouseWheelSingular",
       IDS_SETTINGS_BRAVE_GESTURES_CONFLICT_MOUSE_WHEEL_SINGULAR},
      {"braveGesturesConflictMouseWheelPlural",
       IDS_SETTINGS_BRAVE_GESTURES_CONFLICT_MOUSE_WHEEL_PLURAL},
      {"braveGesturesShapeConflictSublabel",
       IDS_SETTINGS_BRAVE_GESTURES_SHAPE_CONFLICT_SUBLABEL},
      {"braveGesturesShapeConflictDirectionalSublabel",
       IDS_SETTINGS_BRAVE_GESTURES_SHAPE_CONFLICT_DIRECTIONAL_SUBLABEL},
      {"braveGesturesShapeConflictCustomSublabel",
       IDS_SETTINGS_BRAVE_GESTURES_SHAPE_CONFLICT_CUSTOM_SUBLABEL},
      {"braveGesturesSpecialCommandUnassigned",
       IDS_BRAVE_GESTURES_COMMAND_UNASSIGNED},
      {"braveGesturesSpecialCommandNavigateToUrl",
       IDS_BRAVE_GESTURES_COMMAND_NAVIGATE_TO_URL},
      {"braveGesturesSpecialCommandSwitchToTab",
       IDS_BRAVE_GESTURES_COMMAND_SWITCH_TO_TAB},
      {"braveGesturesSpecialCommandSearchSelectedText",
       IDS_BRAVE_GESTURES_COMMAND_SEARCH_SELECTED_TEXT},
      {"braveGesturesSpecialCommandOpenLinkIn",
       IDS_BRAVE_GESTURES_COMMAND_OPEN_LINK_IN},
      {"braveGesturesSpecialCommandCopyLinkAddress",
       IDS_BRAVE_GESTURES_COMMAND_COPY_LINK_ADDRESS},
      {"braveGesturesSpecialCommandCopySelectedText",
       IDS_BRAVE_GESTURES_COMMAND_COPY_SELECTED_TEXT},
      {"braveGesturesSpecialCommandOpenImageIn",
       IDS_BRAVE_GESTURES_COMMAND_OPEN_IMAGE_IN},
      {"braveGesturesSpecialCommandSaveImage",
       IDS_BRAVE_GESTURES_COMMAND_SAVE_IMAGE},
      {"braveGesturesSpecialCommandCopyImage",
       IDS_BRAVE_GESTURES_COMMAND_COPY_IMAGE},
      {"braveGesturesOpenSettingsPageCommand",
       IDS_BRAVE_GESTURES_COMMAND_OPEN_SETTINGS_PAGE},
      {"braveGesturesRocker", IDS_SETTINGS_BRAVE_GESTURES_ROCKER_LABEL},
      {"braveGesturesRockerEnable",
       IDS_SETTINGS_BRAVE_GESTURES_ROCKER_ENABLE_LABEL},
      {"braveGesturesRockerAboutDesc",
       IDS_SETTINGS_BRAVE_GESTURES_ROCKER_ABOUT_DESC},
      {"braveGesturesRockLeft", IDS_SETTINGS_BRAVE_GESTURES_ROCK_LEFT_LABEL},
      {"braveGesturesRockRight", IDS_SETTINGS_BRAVE_GESTURES_ROCK_RIGHT_LABEL},
      {"braveGesturesWheel", IDS_SETTINGS_BRAVE_GESTURES_WHEEL_LABEL},
      {"braveGesturesWheelEnable",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_ENABLE_LABEL},
      {"braveGesturesWheelAboutDesc",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_ABOUT_DESC},
      {"braveGesturesWheelModifierButton",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_MODIFIER_BUTTON_LABEL},
      {"braveGesturesWheelModifierLeft",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_MODIFIER_LEFT_LABEL},
      {"braveGesturesWheelModifierMiddle",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_MODIFIER_MIDDLE_LABEL},
      {"braveGesturesWheelModifierRight",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_MODIFIER_RIGHT_LABEL},
      {"braveGesturesWheelSensitivity",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_SENSITIVITY_LABEL},
      {"braveGesturesWheelSensitivityDesc",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_SENSITIVITY_DESC},
      {"braveGesturesWheelUp", IDS_SETTINGS_BRAVE_GESTURES_WHEEL_UP_LABEL},
      {"braveGesturesWheelDown", IDS_SETTINGS_BRAVE_GESTURES_WHEEL_DOWN_LABEL},
      {"braveGesturesRockerResetConfirm",
       IDS_SETTINGS_BRAVE_GESTURES_ROCKER_RESET_CONFIRM},
      {"braveGesturesWheelResetConfirm",
       IDS_SETTINGS_BRAVE_GESTURES_WHEEL_RESET_CONFIRM},
      {"settingsSelectValueYes", IDS_SETTINGS_SELECT_VALUE_YES},
      {"settingsSelectValueNo", IDS_SETTINGS_SELECT_VALUE_NO},
      {"settingsSelectValueAsk", IDS_SETTINGS_SELECT_VALUE_ASK},
      {"braveShieldsSaveContactInfo",
       IDS_BRAVE_SHIELDS_SAVE_CONTACT_INFO_LABEL},
      {"braveShieldsSaveContactInfoSublabel",
       IDS_BRAVE_SHIELDS_SAVE_CONTACT_INFO_LABEL_SUBLABEL},
      {"cookieControlledByShieldsHeader",
       IDS_SETTINGS_COOKIE_CONTROLLED_BY_SHIELDS_HEADER_TEXT},
      {"cookieControlledByShieldsTooltip",
       IDS_SETTINGS_COOKIE_CONTROLLED_BY_SHIELDS_TOOLTIP_TEXT},
      {"cookieControlledByGoogleSigninTooltip",
       IDS_SETTINGS_COOKIE_CONTROLLED_BY_GOOGLE_SIGN_IN_TOOLTIP_TEXT},
#if BUILDFLAG(ENABLE_PSST)
      {"psstSettingsToggleLabel", IDS_SETTINGS_PSST_LABEL},
      {"psstSettingsToggleSubLabel", IDS_SETTINGS_PSST_SUB_LABEL},
#endif  // BUILDFLAG(ENABLE_PSST)
  };

  html_source->AddLocalizedStrings(localized_strings);
  html_source->AddString("braveShieldsExampleTemplate", "example.com");
  html_source->AddString("webRTCLearnMoreURL", kWebRTCLearnMoreURL);
  html_source->AddString("googleLoginLearnMoreURL", kGoogleLoginLearnMoreURL);
  html_source->AddString("deAmpLearnMoreURL", kDeAmpLearnMoreUrl);
  html_source->AddString("debounceLearnMoreURL", kDebounceLearnMoreUrl);
  html_source->AddString("braveSafeBrowsingLearnMoreURL",
                         chrome::kSafeBrowsingHelpCenterURL);
  html_source->AddString("enableNftDiscoveryLearnMoreURL",
                         kEnableNftDiscoveryLearnMoreUrl);
#if BUILDFLAG(ENABLE_AI_CHAT)
  html_source->AddString(
      "braveLeoAssistantModelSystemPromptPlaceholder",
      base::ReplaceStringPlaceholders(
          l10n_util::GetStringUTF8(
              IDS_AI_CHAT_DEFAULT_CUSTOM_MODEL_SYSTEM_PROMPT),
          {"%datetime%"}, nullptr));
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
  auto confirmation_phrase =
      l10n_util::GetStringUTF16(IDS_SETTINGS_WALLET_RESET_CONFIRMATION_PHRASE);
  html_source->AddString("walletResetConfirmationPhrase", confirmation_phrase);
  auto confirmation_text = l10n_util::GetStringFUTF16(
      IDS_SETTINGS_WALLET_RESET_CONFIRMATION, confirmation_phrase);
  html_source->AddString("walletResetConfirmation", confirmation_text);
  auto reset_tx_confirmation_text = l10n_util::GetStringFUTF16(
      IDS_SETTINGS_WALLET_RESET_TRANSACTION_INFO_CONFIRMATION,
      confirmation_phrase);
  html_source->AddString("walletResetTransactionInfoConfirmation",
                         reset_tx_confirmation_text);
  html_source->AddString(
      "resetZCashSyncStateConfirmation",
      l10n_util::GetStringFUTF16(
          IDS_SETTINGS_WALLET_RESET_ZCASH_SYNC_STATE_CONFIRMATION,
          confirmation_phrase));
#if BUILDFLAG(ENABLE_AI_CHAT)
  html_source->AddString(
      "braveLeoAssistantInputDefaultContextSize",
      base::NumberToString16(ai_chat::kDefaultCustomModelContextSize));

  html_source->AddString(
      "braveLeoAssistantTabOrganizationSendPageContentDesc",
      l10n_util::GetStringFUTF16(
          IDS_SETTINGS_LEO_ASSISTANT_TAB_ORGANIZATION_SEND_PAGE_CONTENT_DESC,
          kSemanticHistorySearchSettingURL,
          l10n_util::GetStringUTF16(
              IDS_SETTINGS_SEMANTIC_HISTORY_SEARCH_LABEL)));

  // The Local AI master switch lives in local state and only takes effect on
  // relaunch, so the page reads it once here rather than binding a pref.
#if BUILDFLAG(ENABLE_LOCAL_AI)
  html_source->AddBoolean(
      "isHistoryEmbeddingsFeatureEnabled",
      history_embeddings::IsHistoryEmbeddingsFeatureEnabled());
#else
  html_source->AddBoolean("isHistoryEmbeddingsFeatureEnabled", false);
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

  html_source->AddString("braveLeoAssistantTabOrganizationDesc",
                         l10n_util::GetStringFUTF16(
                             IDS_SETTINGS_LEO_ASSISTANT_TAB_ORGANIZATION_DESC,
                             kTabOrganizationLearnMoreURL));

  html_source->AddString(
      "braveLeoAssistantTabOrganizationModelDesc",
      l10n_util::GetStringFUTF16(
          IDS_SETTINGS_LEO_ASSISTANT_TAB_ORGANIZATION_MODEL_DESC,
          kTabOrganizationLearnMoreURL));

  html_source->AddString("braveLeoAssistantTabOrganizationLearnMoreURL",
                         kTabOrganizationLearnMoreURL);

  html_source->AddBoolean("isTabOrganizationFeatureEnabled",
                          ai_chat::features::IsTabOrganizationEnabled());
  html_source->AddBoolean("isBraveSyncAIChatEnabled",
                          ai_chat::features::IsBraveSyncAIChatEnabled());
  html_source->AddBoolean(
      "isWorkspaceToolsFeatureEnabled",
      base::FeatureList::IsEnabled(ai_chat::features::kAIChatWorkspaceTools));
#endif

#if BUILDFLAG(ENABLE_LOCAL_AI)
  html_source->AddString("semanticHistorySearchLearnMoreURL",
                         kSemanticHistorySearchLearnMoreURL);

  html_source->AddBoolean(
      "isSemanticHistorySearchAvailable",
      history_embeddings::IsHistoryEmbeddingsFeatureEnabled());

  // The value the embedding services were built with, so the page can tell
  // whether the toggle is waiting on a relaunch.
  html_source->AddBoolean(
      "semanticHistorySearchEnabledAtStartup",
      history_embeddings::BraveHistoryEmbeddingsStatus::GetForProfile(profile)
          ->IsEnabled());

  html_source->AddBoolean(
      "isOnDeviceSpeechModelAvailable",
      local_ai::CanOfferOnDeviceSpeech(g_browser_process->local_state()));
  html_source->AddBoolean("isOnDeviceSpeechMultilingualModelAvailable",
                          local_ai::CanOfferOnDeviceSpeechModel(
                              g_browser_process->local_state(),
                              local_ai::OnDeviceSpeechModel::kMultilingual));
#if BUILDFLAG(ENABLE_AI_CHAT)
  // The Voice dictation row of Leo settings. It links to the on-device speech
  // model setting (isOnDeviceSpeechModelAvailable), which dictation in Leo
  // needs.
  html_source->AddLocalizedString("braveLeoAssistantDictationLabel",
                                  IDS_SETTINGS_LEO_ASSISTANT_DICTATION_LABEL);
  html_source->AddString("braveLeoAssistantDictationDesc",
                         l10n_util::GetStringFUTF16(
                             IDS_SETTINGS_LEO_ASSISTANT_DICTATION_DESC,
                             l10n_util::GetStringUTF16(
                                 IDS_SETTINGS_ON_DEVICE_SPEECH_MODEL_LABEL)));
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
#endif  // BUILDFLAG(ENABLE_LOCAL_AI)

#if BUILDFLAG(ENABLE_WEB_DISCOVERY)
  html_source->AddString("webDiscoveryLearnMoreURL", kWebDiscoveryLearnMoreUrl);
#endif
  html_source->AddString("speedreaderLearnMoreURL", kSpeedreaderLearnMoreUrl);
  html_source->AddString(
      "getMoreExtensionsUrl",
      base::ASCIIToUTF16(
          google_util::AppendGoogleLocaleParam(
              GURL(extension_urls::GetWebstoreExtensionsCategoryURL()),
              g_browser_process->GetApplicationLocale())
              .spec()));

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  html_source->AddString("autoLockMinutesValue",
                         base::NumberToString(profile->GetPrefs()->GetInteger(
                             brave_wallet::kBraveWalletAutoLockMinutes)));

  html_source->AddString(
      "transactionSimulationDesc",
      l10n_util::GetStringFUTF16(IDS_BRAVE_WALLET_TRANSACTION_SIMULATIONS_DESC,
                                 kTransactionSimulationLearnMoreURL));
#endif

  html_source->AddString("resolveUnstoppableDomainsSubDesc",
                         l10n_util::GetStringFUTF16(
                             IDS_SETTINGS_RESOLVE_UNSTOPPABLE_DOMAINS_SUB_DESC,
                             kUnstoppableDomainsLearnMoreURL));

#if BUILDFLAG(ENABLE_CONTAINERS)
  html_source->AddLocalizedStrings(webui::kContainersStrings);
  html_source->AddString("containersLearnMoreURL", kContainersLearnMoreURL);
#endif  // BUILDFLAG(ENABLE_CONTAINERS)
#if BUILDFLAG(ENABLE_TRAFFIC_CONTROL)
  html_source->AddLocalizedStrings(webui::kTrafficControlStrings);
  html_source->AddString("trafficControlLearnMoreURL",
                         kTrafficControlLearnMoreURL);
#endif  // BUILDFLAG(ENABLE_TRAFFIC_CONTROL)
  html_source->AddString(
      "ensOffchainLookupDesc",
      l10n_util::GetStringFUTF16(IDS_SETTINGS_ENABLE_ENS_OFFCHAIN_LOOKUP_DESC,
                                 kEnsOffchainLookupLearnMoreURL));

  html_source->AddString(
      "blockAllCookiesDeprecatedLabel",
      l10n_util::GetStringFUTF16(
          IDS_SETTINGS_BRAVE_SHIELDS_COOKIE_CONTROL_BLOCK_ALL_DEPRECATED_LABEL,
          kBlockAllCookiesLearnMoreUrl));

  html_source->AddString(
      "adBlockOnlyModeDesc",
      l10n_util::GetStringFUTF16(IDS_SETTINGS_AD_BLOCK_ONLY_MODE_DESC,
                                 kAdBlockOnlyModeLearnMoreURL));

#if BUILDFLAG(ENABLE_AI_CHAT)
  html_source->AddString(
      "braveLeoAssistantYourModelsDesc2",
      l10n_util::GetStringFUTF16(IDS_SETTINGS_LEO_ASSISTANT_YOUR_MODELS_DESC_2,
                                 kLeoCustomModelsLearnMoreURL));

  html_source->AddString(
      "braveLeoAssistantAboutLeoDesc2",
      l10n_util::GetStringFUTF16(IDS_SETTINGS_LEO_ASSISTANT_ABOUT_LEO_DESC_2,
                                 kLeoPrivacyPolicyURL));

  html_source->AddString(
      "braveLeoAssistantCustomizationDescription",
      l10n_util::GetStringFUTF16(
          IDS_SETTINGS_LEO_ASSISTANT_CUSTOMIZATION_DESCRIPTION,
          kLeoMemoryLearnMoreURL));

  html_source->AddString(
      "braveLeoAssistantYourMemoriesDesc",
      l10n_util::GetStringFUTF16(IDS_SETTINGS_LEO_ASSISTANT_YOUR_MEMORIES_DESC,
                                 kLeoMemoryLearnMoreURL));
#endif

  html_source->AddString("sponsoredAdsLearnMoreURL", kSponsoredAdsLearnMoreURL);

  html_source->AddString(
      "extensionsV2Warn",
      l10n_util::GetStringFUTF16(IDS_SETTINGS_MANAGE_EXTENSIONS_V2_WARN,
                                 kExtensionsV2LearnMoreURL));

#if BUILDFLAG(ENABLE_PSST)
  html_source->AddString("psstLearnMoreURL",
                         psst::kPsstReportDialogLearnMoreUrl);
#endif
}  // NOLINT(readability/fn_size)

void BraveAddResources(content::WebUIDataSource* html_source,
                       Profile* profile) {
  BraveSettingsUI::AddResources(html_source, profile);
}

void BraveAddAboutStrings(content::WebUIDataSource* html_source,
                          Profile* profile) {
  std::u16string license = l10n_util::GetStringFUTF16(
      IDS_BRAVE_VERSION_UI_LICENSE, kBraveLicenseUrl,
      chrome::kChromeUICreditsURL16, kBraveBuildInstructionsUrl,
      kBraveReleaseTagPrefix +
          base::UTF8ToUTF16(
              version_info::GetBraveVersionWithoutChromiumMajorVersion()));
  html_source->AddString("aboutProductLicense", license);
}

void BraveAddSyncStrings(content::WebUIDataSource* html_source) {
  std::u16string passphraseDecryptionErrorMessage = l10n_util::GetStringFUTF16(
      IDS_BRAVE_SYNC_PASSPHRASE_DECRYPTION_ERROR_MESSAGE, kBraveSyncGuideUrl);
  html_source->AddString("braveSyncPassphraseDecryptionErrorMessage",
                         passphraseDecryptionErrorMessage);
}

void BraveAddEmailAliasesStrings(content::WebUIDataSource* html_source) {
#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
  if (!email_aliases::features::IsEmailAliasesEnabled()) {
    return;
  }
  html_source->AddLocalizedStrings(webui::kEmailAliasesStrings);
  html_source->AddBoolean("isEmailAliasesOnMobile", false);
#endif
}

void BraveAddBraveAccountStrings(content::WebUIDataSource* html_source) {
  if (brave_account::features::IsBraveAccountEnabled()) {
    html_source->AddLocalizedStrings(webui::kBraveAccountSettingsStrings);
    html_source->AddLocalizedStrings(webui::kBraveAccountSharedStrings);
    html_source->AddString("braveAccountLearnMoreURL",
                           kBraveAccountLearnMoreURL);
  }
}

}  // namespace

void BraveAddLocalizedStrings(content::WebUIDataSource* html_source,
                              Profile* profile) {
  BraveAddCommonStrings(html_source, profile);
  BraveAddResources(html_source, profile);
  BraveAddAboutStrings(html_source, profile);
  BravePrivacyHandler::AddLoadTimeData(html_source, profile);
  BraveAddSyncStrings(html_source);
  BraveAddEmailAliasesStrings(html_source);
  BraveAddBraveAccountStrings(html_source);

  // Load time data for brave://settings/extensions
  html_source->AddBoolean(
      "signInAllowedOnNextStartupInitialValue",
      profile->GetPrefs()->GetBoolean(prefs::kSigninAllowedOnNextStartup));

  html_source->AddBoolean("isMediaRouterEnabled",
                          media_router::MediaRouterEnabled(profile));

  html_source->AddBoolean(
      "isHttpsByDefaultEnabled",
      base::FeatureList::IsEnabled(net::features::kBraveHttpsByDefault));

  html_source->AddBoolean(
      "isExtensionMalwareBlocklistEnabled",
      base::FeatureList::IsEnabled(
          extension_malware_blocklist::features::kExtensionMalwareBlocklist));

  html_source->AddBoolean(
      "showStrictFingerprintingMode",
      base::FeatureList::IsEnabled(
          brave_shields::features::kBraveShowStrictFingerprintingMode));

#if BUILDFLAG(ENABLE_BRAVE_WAYBACK_MACHINE)
  html_source->AddBoolean(
      "isWaybackMachineAutoCheckFeatureEnabled",
      base::FeatureList::IsEnabled(
          brave_wayback_machine::features::kWaybackMachineAutoCheck));
#else
  html_source->AddBoolean("isWaybackMachineAutoCheckFeatureEnabled", false);
#endif

#if BUILDFLAG(ENABLE_TOR)
  html_source->AddBoolean("braveTorDisabledByPolicy",
                          TorProfileServiceFactory::IsTorDisabled(profile) &&
                              TorProfileServiceFactory::IsTorManaged(profile));
#endif

  if (base::FeatureList::IsEnabled(
          net::features::kBraveFirstPartyEphemeralStorage)) {
    const webui::LocalizedString kSessionOnlyToEphemeralStrings[] = {
        {"cookiePageSessionOnlyExceptions",
         IDS_SETTINGS_COOKIES_USE_EPHEMERAL_STORAGE_EXCEPTIONS},
        {"siteSettingsSessionOnly",
         IDS_SETTINGS_SITE_SETTINGS_USE_EPHEMERAL_STORAGE},
        {"siteSettingsActionSessionOnly",
         IDS_SETTINGS_SITE_SETTINGS_USE_EPHEMERAL_STORAGE},
    };
    html_source->AddLocalizedStrings(kSessionOnlyToEphemeralStrings);
  }

  if (base::FeatureList::IsEnabled(commands::features::kBraveCommands)) {
    html_source->AddLocalizedStrings(webui::kShortcutsStrings);
  }

  html_source->AddBoolean(
      "isAdBlockOnlyModeSupportedAndFeatureEnabled",
      base::FeatureList::IsEnabled(brave_shields::features::kAdblockOnlyMode) &&
          brave_shields::IsAdblockOnlyModeSupportedForLocale(
              g_browser_process->GetApplicationLocale()));

  // Always disable upstream's side panel align option.
  // We add our customized option at preferred position.
  html_source->AddBoolean("showSidePanelOptions", false);

  // We're reinstating these cookie-related settings that were deleted upstream
  html_source->AddString(
      "cacheStorageLastModified",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_LOCAL_STORAGE_LAST_MODIFIED_LABEL));
  html_source->AddString("cacheStorageOrigin",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_COOKIES_LOCAL_STORAGE_ORIGIN_LABEL));
  html_source->AddString(
      "cacheStorageSize",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_LOCAL_STORAGE_SIZE_ON_DISK_LABEL));
  html_source->AddString(
      "cookieAccessibleToScript",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_COOKIE_ACCESSIBLE_TO_SCRIPT_LABEL));
  html_source->AddString(
      "cookieCacheStorage",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_CACHE_STORAGE));
  html_source->AddString(
      "cookieContent",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_COOKIE_CONTENT_LABEL));
  html_source->AddString(
      "cookieCreated",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_COOKIE_CREATED_LABEL));
  html_source->AddString(
      "cookieDatabaseStorage",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_DATABASE_STORAGE));
  html_source->AddString(
      "cookieDomain",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_COOKIE_DOMAIN_LABEL));
  html_source->AddString(
      "cookieExpires",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_COOKIE_EXPIRES_LABEL));
  html_source->AddString(
      "cookieFileSystem",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_FILE_SYSTEM));
  html_source->AddString("cookieFlashLso", l10n_util::GetStringUTF16(
                                               IDS_SETTINGS_COOKIES_FLASH_LSO));
  html_source->AddString(
      "cookieLocalStorage",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_LOCAL_STORAGE));
  html_source->AddString(
      "cookieName",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_COOKIE_NAME_LABEL));
  html_source->AddString(
      "cookiePath",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_COOKIE_PATH_LABEL));
  html_source->AddString(
      "cookieSendFor",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_COOKIE_SENDFOR_LABEL));
  html_source->AddString(
      "cookieServiceWorker",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_SERVICE_WORKER));
  html_source->AddString(
      "cookieSharedWorker",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_SHARED_WORKER));
  html_source->AddString(
      "cookieQuotaStorage",
      l10n_util::GetStringUTF16(IDS_SETTINGS_COOKIES_QUOTA_STORAGE));
  html_source->AddString("databaseOrigin",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_COOKIES_LOCAL_STORAGE_ORIGIN_LABEL));
  html_source->AddString("fileSystemOrigin",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_COOKIES_LOCAL_STORAGE_ORIGIN_LABEL));
  html_source->AddString(
      "fileSystemPersistentUsage",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_FILE_SYSTEM_PERSISTENT_USAGE_LABEL));
  html_source->AddString(
      "fileSystemTemporaryUsage",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_FILE_SYSTEM_TEMPORARY_USAGE_LABEL));
  html_source->AddString(
      "indexedDbSize",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_LOCAL_STORAGE_SIZE_ON_DISK_LABEL));
  html_source->AddString(
      "indexedDbLastModified",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_LOCAL_STORAGE_LAST_MODIFIED_LABEL));
  html_source->AddString("indexedDbOrigin",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_COOKIES_LOCAL_STORAGE_ORIGIN_LABEL));
  html_source->AddString(
      "localStorageLastModified",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_LOCAL_STORAGE_LAST_MODIFIED_LABEL));
  html_source->AddString("localStorageOrigin",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_COOKIES_LOCAL_STORAGE_ORIGIN_LABEL));
  html_source->AddString(
      "localStorageSize",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_LOCAL_STORAGE_SIZE_ON_DISK_LABEL));
  html_source->AddString("quotaOrigin",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_COOKIES_LOCAL_STORAGE_ORIGIN_LABEL));
  html_source->AddString(
      "quotaSize", l10n_util::GetStringUTF16(
                       IDS_SETTINGS_COOKIES_LOCAL_STORAGE_SIZE_ON_DISK_LABEL));
  html_source->AddString("serviceWorkerOrigin",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_COOKIES_LOCAL_STORAGE_ORIGIN_LABEL));
  html_source->AddString(
      "serviceWorkerSize",
      l10n_util::GetStringUTF16(
          IDS_SETTINGS_COOKIES_LOCAL_STORAGE_SIZE_ON_DISK_LABEL));
  html_source->AddLocalizedStrings(webui::kBraveSettingsStrings);
  html_source->AddLocalizedStrings(webui::kCustomProfileImageStrings);

  html_source->AddBoolean(
      "customProfileImageEnabled",
#if BUILDFLAG(ENABLE_CUSTOM_PROFILE_IMAGE)
      base::FeatureList::IsEnabled(
          custom_profile_image::features::kBraveCustomProfileImage)
#else
      false
#endif  // BUILDFLAG(ENABLE_CUSTOM_PROFILE_IMAGE)
  );

  // We add strings regardless of the FeatureFlag state to prevent crash

  // At this moment, the feature name is DNT.
  html_source->AddString("playlist", "Playlist");

  html_source->AddString(
      "bravePlaylistEnablePlaylistLabel",
      l10n_util::GetStringUTF16(IDS_SETTINGS_PLAYLIST_ENABLE_PLAYLIST_LABEL));
  html_source->AddString(
      "bravePlaylistCacheByDefaultLabel",
      l10n_util::GetStringUTF16(IDS_SETTINGS_PLAYLIST_CACHE_BY_DEFAULT_LABEL));
  html_source->AddString("bravePlaylistCacheByDefaultSubLabel",
                         l10n_util::GetStringUTF16(
                             IDS_SETTINGS_PLAYLIST_CACHE_BY_DEFAULT_SUB_LABEL));
}

}  // namespace settings
