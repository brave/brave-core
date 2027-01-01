// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// This file is included into //ios/chrome/browser/flags/about_flags.mm

#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_component_updater/browser/features.h"
#include "brave/components/brave_origin/features.h"
#include "brave/components/brave_recap/common/features.h"
#include "brave/components/brave_rewards/core/features.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_sync/features.h"
#include "brave/components/brave_user_agent/common/features.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/de_amp/common/features.h"
#include "brave/components/debounce/core/common/features.h"
#include "brave/components/playlist/core/common/features.h"
#include "brave/components/skus/common/features.h"
#include "brave/ios/browser/api/translate/features.h"
#include "brave/ios/browser/flags/sync_server_url.h"
#include "brave/ios/browser/most_visited_sites/features.h"
#include "brave/ios/browser/playlist/features.h"
#include "brave/ios/browser/saved_tab_groups/features.h"
#include "brave/ios/browser/search_engines/features.h"
#include "brave/ios/browser/toolbar/features.h"
#include "brave/ios/browser/ui/quick_search/features.h"
#include "brave/ios/browser/ui/quick_view/features.h"
#include "brave/ios/browser/ui/web_view/features.h"
#include "build/build_config.h"
#include "components/webui/flags/feature_entry.h"
#include "components/webui/flags/feature_entry_macros.h"
#include "components/webui/flags/flags_state.h"
#include "net/base/features.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_ads/core/public/ads_internals/ads_internals_verbose_mode_feature.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/common/features.h"
#include "brave/ios/browser/brave_wallet/features.h"
#endif

#define EXPAND_FEATURE_ENTRIES(...) __VA_ARGS__,

constexpr const char* kBraveSyncServerRepository[] = {
    "https://github.com/brave/go-sync"};

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
const flags_ui::FeatureEntry::FeatureParam
    kZCashShieldedTransactionsDisabled[] = {
        {"zcash_shielded_transactions_enabled", "false"}};
const flags_ui::FeatureEntry::FeatureParam kZCashShieldedTransactionsEnabled[] =
    {{"zcash_shielded_transactions_enabled", "true"}};
const flags_ui::FeatureEntry::FeatureParam kZCashIronwoodEnabled[] = {
    {"zcash_ironwood_enabled", "true"},
    {"zcash_shielded_transactions_enabled", "true"}};
const flags_ui::FeatureEntry::FeatureVariation kZCashFeatureVariations[] = {
    {"- Shielded support disabled", kZCashShieldedTransactionsDisabled,
     nullptr},
    {"- Shielded support enabled (WebUI Only)",
     kZCashShieldedTransactionsEnabled, nullptr},
    {"- Ironwood support enabled", kZCashIronwoodEnabled, nullptr}};
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

const flags_ui::FeatureEntry::FeatureParam kBraveIOSUserAgentVersion[] = {
    {"default_user_agent", "1"}};
const flags_ui::FeatureEntry::FeatureParam kBraveIOSUserAgentSuffix[] = {
    {"default_user_agent", "2"}};
const flags_ui::FeatureEntry::FeatureParam kBraveIOSUserAgentSuffixComment[] = {
    {"default_user_agent", "3"}};
const flags_ui::FeatureEntry::FeatureVariation
    kBraveIOSUserAgentFeatureVariations[] = {
        {"- Version", kBraveIOSUserAgentVersion, nullptr},
        {"- Suffix", kBraveIOSUserAgentSuffix, nullptr},
        {"- Suffix Comment", kBraveIOSUserAgentSuffixComment, nullptr}};

#define BRAVE_SKU_SDK_FEATURE_ENTRIES                   \
  EXPAND_FEATURE_ENTRIES({                              \
      "skus-sdk",                                       \
      "Enable experimental SKU SDK",                    \
      "Experimental SKU SDK support",                   \
      flags_ui::kOsIos,                                 \
      FEATURE_VALUE_TYPE(skus::features::kSkusFeature), \
  })

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#define BRAVE_NATIVE_WALLET_FEATURE_ENTRIES                                   \
  EXPAND_FEATURE_ENTRIES(                                                     \
      {                                                                       \
          "brave-wallet-zcash",                                               \
          "Enable BraveWallet ZCash support by option",                       \
          "Zcash support for Brave Wallet",                                   \
          flags_ui::kOsIos,                                                   \
          FEATURE_WITH_PARAMS_VALUE_TYPE(                                     \
              brave_wallet::features::kBraveWalletZCashFeature,               \
              kZCashFeatureVariations, "BraveWalletZCash"),                   \
      },                                                                      \
      {                                                                       \
          "brave-wallet-bitcoin",                                             \
          "Enable Brave Wallet Bitcoin support",                              \
          "Bitcoin support for native Brave Wallet",                          \
          flags_ui::kOsIos,                                                   \
          FEATURE_VALUE_TYPE(                                                 \
              brave_wallet::features::kBraveWalletBitcoinFeature),            \
      },                                                                      \
      {                                                                       \
          "brave-wallet-enable-ankr-balances",                                \
          "Enable Ankr balances",                                             \
          "Enable usage of Ankr Advanced API for fetching balances in Brave " \
          "Wallet",                                                           \
          flags_ui::kOsIos,                                                   \
          FEATURE_VALUE_TYPE(                                                 \
              brave_wallet::features::kBraveWalletAnkrBalancesFeature),       \
      },                                                                      \
      {                                                                       \
          "brave-wallet-enable-transaction-simulations",                      \
          "Enable transaction simulations",                                   \
          "Enable usage of Blowfish API for running transaction simulations " \
          "in Brave Wallet",                                                  \
          flags_ui::kOsIos,                                                   \
          FEATURE_VALUE_TYPE(brave_wallet::features::                         \
                                 kBraveWalletTransactionSimulationsFeature),  \
      },                                                                      \
      {                                                                       \
          "brave-wallet-enable-cardano",                                      \
          "Enable Brave Wallet(WebUI) Cardano support",                       \
          "Cardano support for Brave Wallet(WebUI)",                          \
          flags_ui::kOsIos,                                                   \
          FEATURE_VALUE_TYPE(                                                 \
              brave_wallet::features::kBraveWalletCardanoFeature),            \
      })

#define BRAVE_SHIELDS_FEATURE_ENTRIES                                          \
  EXPAND_FEATURE_ENTRIES(                                                      \
      {                                                                        \
          "brave-shred",                                                       \
          "Enable Brave 'Shred' Feature",                                      \
          "Enable the Brave 'Shred' feature which will allow a user to "       \
          "easily delete all site data on demand or automatically when "       \
          "closing a site or terminating the application.",                    \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_shields::features::kBraveShredFeature),     \
      },                                                                       \
      {                                                                        \
          "brave-shred-cache-data",                                            \
          "Shred Clears All Cache Data",                                       \
          "Shred feature will also remove all cache data, in addition to the " \
          "data associated with the site being shred.",                        \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_shields::features::kBraveShredCacheData),   \
      },                                                                       \
      {                                                                        \
          "brave-show-updated-shields-panel",                                  \
          "Show updated shields panel",                                        \
          "Shows an updated design for the Brave Shields panel.",              \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave_shields::features::kShowUpdatedShieldsPanel),              \
      },                                                                       \
      {                                                                        \
          "https-by-default",                                                  \
          "Use HTTPS by Default",                                              \
          "Attempt to connect to all websites using HTTPS before falling "     \
          "back to HTTP.",                                                     \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(net::features::kBraveHttpsByDefault),             \
      },                                                                       \
      {                                                                        \
          "block-all-cookies-toggle",                                          \
          "If the feature flag is on, we show the Block all Cookies toggle",   \
          "If the feature flag is on, we show the Block all Cookies toggle",   \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_shields::features::kBlockAllCookiesToggle), \
      },                                                                       \
      {                                                                        \
          "block-element-feature",                                             \
          "Enable Block Element feature",                                      \
          "Allows to block selected HTML element on the page",                 \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave_shields::features::kBraveShieldsElementPicker),            \
      },                                                                       \
      {                                                                        \
          "ios-debug-adblock",                                                 \
          "Enable Debug Adblock views",                                        \
          "Enable debug view for adblock features in Shields panel",           \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_shields::features::kBraveIOSDebugAdblock),  \
      },                                                                       \
      {                                                                        \
          "ios-farble-plugins",                                                \
          "Enable Farbling Plugins",                                           \
          "Enable Farbling plugins when enabled globally / per-domain",        \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave_shields::features::kBraveIOSEnableFarblingPlugins),        \
      },                                                                       \
      {                                                                        \
          "ios-webkit-advanced-privacy-protections",                           \
          "Enable WebKit's Advanced Privacy Protections",                      \
          "Enable's WebKit's Advanced Privacy Protections on all sites",       \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave_shields::features::kWebKitAdvancedPrivacyProtections),     \
      },                                                                       \
      {                                                                        \
          "ios-webkit-global-privacy-control",                                 \
          "Enable WebKit Global Privacy Control",                              \
          "Attach the Global Privacy Control signal to navigation request "    \
          "headers",                                                           \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave_shields::features::kWebKitGlobalPrivacyControl),           \
      },                                                                       \
      {                                                                        \
          "transition-to-upstream-https-upgrades",                             \
          "Transition to use upstream HTTPS upgrades",                         \
          "Transition to upstream HTTPS upgrade implementation instead of "    \
          "Brave's own.",                                                      \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave_shields::features::kTransitionToUpstreamHttpsUpgrades),    \
      })

#define BRAVE_AI_CHAT_FEATURE_ENTRIES                                       \
  EXPAND_FEATURE_ENTRIES(                                                   \
      {                                                                     \
          "brave-ai-chat",                                                  \
          "Brave AI Chat",                                                  \
          "Summarize articles and engage in conversation with AI",          \
          flags_ui::kOsIos,                                                 \
          FEATURE_VALUE_TYPE(ai_chat::features::kAIChat),                   \
      },                                                                    \
      {                                                                     \
          "brave-ai-chat-history",                                          \
          "Brave AI Chat History",                                          \
          "Enables AI Chat History persistence and management",             \
          flags_ui::kOsIos,                                                 \
          FEATURE_VALUE_TYPE(ai_chat::features::kAIChatHistory),            \
      },                                                                    \
      {                                                                     \
          "brave-ai-chat-allow-private-ips",                                \
          "Private IP Addresses for Custom Model Endpoints",                \
          "Permits the use of private IP addresses as model endpoint URLs", \
          flags_ui::kOsIos,                                                 \
          FEATURE_VALUE_TYPE(ai_chat::features::kAllowPrivateIPs),          \
      },                                                                    \
      {                                                                     \
          "brave-ai-chat-rich-search-widgets",                              \
          "Brave AI Chat Rich Search Widgets",                              \
          "Enables AI Chat Rich Search Widgets",                            \
          flags_ui::kOsIos,                                                 \
          FEATURE_VALUE_TYPE(ai_chat::features::kRichSearchWidgets),        \
      },                                                                    \
      {                                                                     \
          "brave-ai-chat-user-choice-tool",                                 \
          "Brave AI Chat User Choice Tool",                                 \
          "AI can offer a multiple choice question to the user during a "   \
          "conversation.",                                                  \
          flags_ui::kOsIos,                                                 \
          FEATURE_VALUE_TYPE(ai_chat::features::kAIChatUserChoiceTool),     \
      })

#define BRAVE_WALLET_FEATURE_ENTRIES                                      \
  EXPAND_FEATURE_ENTRIES(                                                 \
      {                                                                   \
          "brave-wallet-cardano-dapp-support-ios",                        \
          "Enable Cardano dApp Support for Brave Wallet(WebUI) iOS",      \
          "Enables Cardano dApp Support for Brave Wallet(WebUI)",         \
          flags_ui::kOsIos,                                               \
          FEATURE_VALUE_TYPE(                                             \
              brave_wallet::features::kBraveWalletCardanoDAppSupportIOS), \
      })
#else
#define BRAVE_NATIVE_WALLET_FEATURE_ENTRIES
#define BRAVE_WALLET_FEATURE_ENTRIES
#endif

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#define ADS_INTERNALS_VERBOSE_MODE_FEATURE_ENTRIES                      \
  EXPAND_FEATURE_ENTRIES({                                              \
      "ads-internals-verbose-mode",                                     \
      "Enable brave://ads-internals verbose mode",                      \
      "Shows extra debugging tabs and tools on brave://ads-internals.", \
      flags_ui::kOsIos,                                                 \
      FEATURE_VALUE_TYPE(brave_ads::kAdsInternalsVerboseModeFeature),   \
  })
#else
#define ADS_INTERNALS_VERBOSE_MODE_FEATURE_ENTRIES
#endif

#define BRAVE_PLAYLIST_FEATURE_ENTRIES                   \
  EXPAND_FEATURE_ENTRIES({                               \
      "brave-playlist",                                  \
      "Enable Brave Playlist",                           \
      "Enables the Brave Playlist feature.",             \
      flags_ui::kOsIos,                                  \
      FEATURE_VALUE_TYPE(playlist::features::kPlaylist), \
  })

#define TOPSITES_FEATURE_ENTRIES                                \
  EXPAND_FEATURE_ENTRIES({                                      \
      "topsites",                                               \
      "Enable Top Sites",                                       \
      "Enables Top Sites Feature",                              \
      flags_ui::kOsIos,                                         \
      FEATURE_VALUE_TYPE(topsites::features::kTopsitesEnabled), \
  })
// Keep the last item empty.
#define LAST_BRAVE_FEATURE_ENTRIES_ITEM

#define BRAVE_ABOUT_FLAGS_FEATURE_ENTRIES                                      \
  EXPAND_FEATURE_ENTRIES(                                                      \
      {                                                                        \
          "use-dev-updater-url",                                               \
          "Use dev updater url",                                               \
          "Use the dev url for the component updater. This is "                \
          "for internal "                                                      \
          "testing only.",                                                     \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_component_updater::kUseDevUpdaterUrl),      \
      },                                                                       \
      {                                                                        \
          "brave-sync-default-passwords",                                      \
          "Enable password syncing by default",                                \
          "Turn on password syncing when Sync is enabled.",                    \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave_sync::features::kBraveSyncDefaultPasswords),               \
      },                                                                       \
      {                                                                        \
          brave_sync::kSyncServerUrlFlagName,                                    \
          "Override Brave Sync server URL",                                    \
          "Use a self-hosted Brave Sync server. Enter its base URL, such as "   \
          "https://sync.example.com/v2. Use HTTPS or HTTP on loopback. An "     \
          "empty or invalid URL uses the default server. Leave your Sync "     \
          "chain before switching servers. Close and reopen Brave to apply "   \
          "the change.",                                                       \
          flags_ui::kOsIos,                                                    \
          /* Apply the URL after startup crash keys are recorded. */           \
          STRING_VALUE_TYPE("", ""),                                           \
          kBraveSyncServerRepository,                                          \
      },                                                                       \
      {                                                                        \
          "brave-use-chromium-webviews-autofill",                              \
          "Chromium WebView's Autofill",                                       \
          "Enable Chromium WebView's Autofill",                                \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kUseChromiumWebViewsAutofill),   \
      },                                                                       \
      {                                                                        \
          "brave-translate-enabled",                                           \
          "Use Brave Translate",                                               \
          "Enables page translation",                                          \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kBraveTranslateEnabled),         \
      },                                                                       \
      {                                                                        \
          "brave-translate-apple-enabled",                                     \
          "Use Apple Offline Translate",                                       \
          "Enables page translation using Apple APIs",                         \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kBraveAppleTranslateEnabled),    \
      },                                                                       \
      {                                                                        \
          "use-brave-user-agent",                                              \
          "Use Brave user agent",                                              \
          "Includes Brave version information in the user agent",              \
          flags_ui::kOsIos,                                                    \
          FEATURE_WITH_PARAMS_VALUE_TYPE(                                      \
              brave_user_agent::features::kUseBraveUserAgent,                  \
              kBraveIOSUserAgentFeatureVariations, "BraveIOSUserAgent"),       \
      },                                                                       \
      {                                                                        \
          "should-cancel-requests-for-user-agent-change",                      \
          "Cancel requests for user agent change",                             \
          "Enables cancelling requests when we need to change the user agent " \
          "for the new destination",                                           \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_user_agent::features::                      \
                                 kShouldCancelRequestsForUserAgentChange),     \
      },                                                                       \
      {                                                                        \
          "brave-use-profile-web-views-configuration",                         \
          "Use a single web view configuraton per profile",                    \
          "Replaces per-tab web view configurations with per-profile "         \
          "configurations to match Chromium. Enabling this changes how Brave " \
          "injects JavaScript into pages.",                                    \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(                                                  \
              brave::features::kUseProfileWebViewConfiguration),               \
      },                                                                       \
      {                                                                        \
          "brave-debounce",                                                    \
          "Enable debouncing",                                                 \
          "Enable support for skipping top-level redirect "                    \
          "tracking URLs",                                                     \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(debounce::features::kBraveDebounce),              \
      },                                                                       \
      {                                                                        \
          "brave-de-amp",                                                      \
          "Enable De-AMP",                                                     \
          "Enable De-AMPing feature",                                          \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(de_amp::features::kBraveDeAMP),                   \
      },                                                                       \
      {                                                                        \
          "brave-rewards-verbose-logging",                                     \
          "Enable Brave Rewards verbose logging",                              \
          "Enables detailed logging of Brave Rewards system "                  \
          "events to a log "                                                   \
          "file stored on your device. Please note that this log "             \
          "file could "                                                        \
          "include information such as browsing history and "                  \
          "credentials such "                                                  \
          "as passwords and access tokens depending on your "                  \
          "activity. Please "                                                  \
          "do not share it unless asked to by Brave staff.",                   \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_rewards::features::kVerboseLoggingFeature), \
      },                                                                       \
      {                                                                        \
          "brave-quick-view",                                                  \
          "Enable QuickView",                                                  \
          "Enable QuickView feature",                                          \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kQuickViewEnabled),              \
      },                                                                       \
      {                                                                        \
          "brave-browser-toolbar-refactor",                                    \
          "Enable browser toolbar refactor",                                   \
          "Enables the refactored browser toolbar hierarchy",                  \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kBrowserToolbarRefactorEnabled), \
      },                                                                       \
      {                                                                        \
          "brave-use-chromium-search-engines",                                 \
          "Use Chromium search engines",                                       \
          "Manage search engines using Chromium's TemplateURLService",         \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kUseChromiumSearchEngines),      \
      },                                                                       \
      {                                                                        \
          "brave-tab-groups",                                                  \
          "Enable tab groups",                                                 \
          "Enables organizing tabs into groups in the tab tray",               \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kTabGroupsEnabled),              \
      },                                                                       \
      {                                                                        \
          "brave-search-engines-verticals-in-quick-search",                    \
          "Enable 5 Brave Search Verticals in Quick Search",                   \
          "Enable 5 Brave Search Verticals in Quick Search",                   \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave::features::kBraveSearchVerticalsEnabled),   \
      },                                                                       \
      {                                                                        \
          "brave-origin",                                                      \
          "Enable Brave Origin",                                               \
          "Enables Brave Origin features and settings.",                       \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_origin::features::kBraveOrigin),            \
      },                                                                       \
      {                                                                        \
          "brave-recap",                                                       \
          "Brave Recap",                                                       \
          "Enables brave://recap, a shareable summary of what Shields has "    \
          "blocked over the lifetime of the profile",                          \
          flags_ui::kOsIos,                                                    \
          FEATURE_VALUE_TYPE(brave_recap::features::kBraveRecap),              \
      })                                                                       \
  BRAVE_SHIELDS_FEATURE_ENTRIES                                                \
  ADS_INTERNALS_VERBOSE_MODE_FEATURE_ENTRIES                                   \
  BRAVE_NATIVE_WALLET_FEATURE_ENTRIES                                          \
  BRAVE_SKU_SDK_FEATURE_ENTRIES                                                \
  BRAVE_AI_CHAT_FEATURE_ENTRIES                                                \
  BRAVE_WALLET_FEATURE_ENTRIES                                                 \
  BRAVE_PLAYLIST_FEATURE_ENTRIES                                               \
  TOPSITES_FEATURE_ENTRIES                                                     \
  LAST_BRAVE_FEATURE_ENTRIES_ITEM  // Keep it as the last item.
