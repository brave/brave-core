/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/webui/chrome_web_ui_configs.h"

#include "base/strings/strcat.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_account/features.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_education/buildflags.h"
#include "brave/components/brave_origin/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/webui_config_map.h"
#include "content/public/common/url_constants.h"
#include "url/gurl.h"
#include "url/url_constants.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/browser/ui/webui/ai_chat/ai_chat_ui.h"
#include "brave/components/ai_chat/core/common/features.h"
#endif

#include "brave/browser/ui/webui/brave_recap/brave_recap_ui.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/browser/ui/webui/brave_wallet/wallet_page/wallet_page_ui.h"
#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/webui/brave_wallet/wallet_panel/wallet_panel_ui.h"
#endif
#if BUILDFLAG(ENABLE_SNAP)
#include "brave/browser/ui/webui/brave_wallet/snaps_container/snaps_container_ui.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#endif
#endif

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/webui/brave_account/brave_account_ui_desktop.h"
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/browser/ui/webui/brave_rewards/rewards_page_top_ui.h"
#endif
#include "brave/browser/ui/webui/brave_settings_ui.h"
#include "brave/browser/ui/webui/brave_shields/shields_panel_ui.h"
#include "brave/browser/ui/webui/brave_welcome_page/brave_welcome_page_ui.h"
#include "brave/browser/ui/webui/private_new_tab_page/brave_private_new_tab_ui.h"
#include "brave/browser/ui/webui/webcompat_reporter/webcompat_reporter_ui.h"

#if BUILDFLAG(ENABLE_SPEEDREADER)
#include "brave/browser/ui/webui/speedreader/speedreader_toolbar_ui.h"
#endif

#else  // !BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/webui/brave_account/brave_account_ui_android.h"
#include "brave/browser/ui/webui/new_tab_takeover/android/new_tab_takeover_ui_config.h"
#endif  // !BUILDFLAG(IS_ANDROID)

#include "brave/browser/ui/webui/brave_adblock_internals_ui.h"
#include "brave/browser/ui/webui/brave_adblock_ui.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/browser/ui/webui/ads_internals/ads_internals_ui.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_EDUCATION)
#include "brave/browser/ui/webui/brave_education/brave_education_page_ui.h"
#endif

#if BUILDFLAG(IS_BRAVE_ORIGIN_BRANDED)
#include "brave/browser/ui/webui/brave_origin_startup/brave_origin_startup_ui.h"
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/browser/ui/webui/email_aliases/email_aliases_panel_ui.h"
#include "brave/browser/ui/webui/email_aliases/email_aliases_promo_ui.h"
#include "brave/components/email_aliases/features.h"

#if BUILDFLAG(IS_ANDROID)
#include "brave/browser/ui/webui/email_aliases/email_aliases_settings_ui_android.h"
#endif
#endif

#if BUILDFLAG(ENABLE_PSST)
#include "brave/browser/ui/webui/psst/brave_psst_dialog_ui.h"
#include "brave/browser/ui/webui/psst/psst_internals_ui.h"
#include "brave/components/psst/core/common/features.h"
#endif

namespace {

// Remove configs for Chromium WebUIs that we replace with our own WebUIs.
// The map doesn't allow for multiple entries for the same origin, so the
// upstream configs must be removed before we can add our own configs. This is
// called from RegisterChromeWebUIConfigs() via the rewrite/ plaster.
#if !BUILDFLAG(IS_ANDROID)
const GURL GetWebUIConfigURL(const char* scheme, const char* host) {
  return GURL(base::StrCat({scheme, url::kStandardSchemeSeparator, host}));
}
#endif  // !BUILDFLAG(IS_ANDROID)

void RemoveOverridenWebUIs(content::WebUIConfigMap& map) {
#if !BUILDFLAG(IS_ANDROID)
  // Remove NewTabUIConfig. It will be replaced with BravePrivateNewTabUIConfig.
  // Note that this only handles new tab for private profiles (Private, Tor,
  // Guest). For regular profile the handling is still done in
  // BraveWebUIControllerFactory. We will need to follow up on transitioning
  // BraveNewTabUI to using WebUIConfig. Currently, we can't add both
  // BravePrivateNewTabUI and BraveNewTabUI configs to the map because they
  // use the same origin (content::kChromeUIScheme +
  // chrome::kChromeUINewTabHost).
  map.RemoveConfig(
      GetWebUIConfigURL(content::kChromeUIScheme, chrome::kChromeUINewTabHost));
  // Remove SettingsUIConfig. It will be replaced with BraveSettingsUIConfig.
  map.RemoveConfig(GetWebUIConfigURL(content::kChromeUIScheme,
                                     chrome::kChromeUISettingsHost));
#endif  // !BUILDFLAG(IS_ANDROID)
}

// Called at the end of RegisterChromeWebUIConfigs() via the rewrite/ plaster.
void RegisterBraveWebUIConfigs() {
  auto& map = content::WebUIConfigMap::GetInstance();
  RemoveOverridenWebUIs(map);

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  map.AddWebUIConfig(std::make_unique<brave_wallet::WalletPageUIConfig>());
#if !BUILDFLAG(IS_ANDROID)
  map.AddWebUIConfig(std::make_unique<WalletPanelUIConfig>());
#endif
#if BUILDFLAG(ENABLE_SNAP)
  if (brave_wallet::IsSnapFeatureEnabled()) {
    map.AddWebUIConfig(
        std::make_unique<brave_wallet::SnapsContainerUIConfig>());
  }
#endif
#endif

#if !BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  map.AddWebUIConfig(std::make_unique<brave_rewards::RewardsPageTopUIConfig>());
#endif
  map.AddWebUIConfig(std::make_unique<BravePrivateNewTabUIConfig>());
  map.AddWebUIConfig(std::make_unique<BraveSettingsUIConfig>());
  map.AddWebUIConfig(std::make_unique<BraveWelcomePageUIConfig>());
  map.AddWebUIConfig(std::make_unique<ShieldsPanelUIConfig>());
#if BUILDFLAG(ENABLE_SPEEDREADER)
  map.AddWebUIConfig(std::make_unique<SpeedreaderToolbarUIConfig>());
#endif
  map.AddWebUIConfig(
      std::make_unique<webcompat_reporter::WebcompatReporterUIConfig>());
  if (brave_account::features::IsBraveAccountEnabled()) {
    map.AddWebUIConfig(std::make_unique<BraveAccountUIDesktopConfig>());
  }
#else   // !BUILDFLAG(IS_ANDROID)
  map.AddWebUIConfig(std::make_unique<NewTabTakeoverUIConfig>());
  if (brave_account::features::IsBraveAccountEnabled()) {
    map.AddWebUIConfig(std::make_unique<BraveAccountUIAndroidConfig>());
  }
#endif  // !BUILDFLAG(IS_ANDROID)
  map.AddWebUIConfig(std::make_unique<BraveAdblockUIConfig>());
  map.AddWebUIConfig(std::make_unique<BraveRecapUIConfig>());
  map.AddWebUIConfig(std::make_unique<BraveAdblockInternalsUIConfig>());
#if BUILDFLAG(ENABLE_BRAVE_ADS)
  map.AddWebUIConfig(std::make_unique<AdsInternalsUIConfig>());
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
  if (ai_chat::features::IsAIChatEnabled()) {
    map.AddWebUIConfig(std::make_unique<AIChatUIConfig>());
  }
#endif

#if BUILDFLAG(ENABLE_BRAVE_EDUCATION)
  map.AddWebUIConfig(std::make_unique<BraveEducationPageUIConfig>());
#endif

#if BUILDFLAG(IS_BRAVE_ORIGIN_BRANDED)
  map.AddWebUIConfig(std::make_unique<BraveOriginStartupUIConfig>());
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
  if (email_aliases::features::IsEmailAliasesEnabled()) {
    map.AddWebUIConfig(std::make_unique<EmailAliasesPanelUIConfig>());
    map.AddWebUIConfig(std::make_unique<EmailAliasesPromoUIConfig>());
#if BUILDFLAG(IS_ANDROID)
    map.AddWebUIConfig(std::make_unique<EmailAliasesSettingsUIAndroidConfig>());
#endif
  }
#endif

#if BUILDFLAG(ENABLE_PSST)
  if (psst::features::IsPsstEnabled()) {
    map.AddWebUIConfig(std::make_unique<psst::BravePsstDialogUIConfig>());
    map.AddWebUIConfig(std::make_unique<psst::PsstInternalsUIConfig>());
  }
#endif
}

}  // namespace

#include <chrome/browser/ui/webui/chrome_web_ui_configs.cc>
