// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/ui/webui/brave_web_ui_controller_factory.h"

#include <memory>

#include "base/feature_list.h"
#include "base/memory/ptr_util.h"
#include "base/no_destructor.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_account/features.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_recap/common/features.h"
#include "brave/components/brave_recap/common/webui_constants.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/constants/url_constants.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/ios/browser/ui/webui/brave_account/brave_account_ui_ios.h"
#include "brave/ios/browser/ui/webui/brave_recap/brave_recap_ui_ios.h"
#include "brave/ios/browser/ui/webui/skus/skus_internals_ui.h"
#include "build/build_config.h"
#include "components/prefs/pref_service.h"
#include "ios/chrome/browser/shared/model/profile/profile_ios.h"
#include "ios/chrome/browser/shared/model/url/chrome_url_constants.h"
#include "ios/components/webui/web_ui_url_constants.h"
#include "ios/web/public/browser_state.h"
#include "ios/web/public/web_state.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/ios/browser/ui/webui/ads/ads_internals_ui.h"
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/components/email_aliases/constants.h"
#include "brave/components/email_aliases/features.h"
#include "brave/ios/browser/ui/webui/email_aliases/email_aliases_settings_ui_ios.h"
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/ios/browser/ui/webui/ai_chat/ai_chat_ui.h"
#include "brave/ios/browser/ui/webui/ai_chat/ai_chat_untrusted_conversation_ui.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/ios/browser/ui/webui/brave_wallet/line_chart_ui.h"
#include "brave/ios/browser/ui/webui/brave_wallet/market_ui.h"
#include "brave/ios/browser/ui/webui/brave_wallet/nft_ui.h"
#include "brave/ios/browser/ui/webui/brave_wallet/wallet_page_ui.h"
#endif

using web::WebUIIOS;
using web::WebUIIOSController;

namespace brave {

// A function for creating a new WebUIIOS.
using WebUIIOSFactoryFunction =
    std::unique_ptr<WebUIIOSController> (*)(WebUIIOS* web_ui, const GURL& url);

// Template for defining WebUIIOSFactoryFunction.
template <class T>
std::unique_ptr<WebUIIOSController> NewWebUIIOS(WebUIIOS* web_ui,
                                                const GURL& url) {
  return std::make_unique<T>(web_ui, url);
}

#if BUILDFLAG(ENABLE_BRAVE_ADS)
template <>
std::unique_ptr<WebUIIOSController> NewWebUIIOS<AdsInternalsUI>(
    WebUIIOS* web_ui,
    const GURL& url) {
  ProfileIOS* profile = ProfileIOS::FromWebUIIOS(web_ui);
  if (profile->GetPrefs()->GetBoolean(
          brave_rewards::prefs::kDisabledByPolicy)) {
    return nullptr;
  }
  return std::make_unique<AdsInternalsUI>(web_ui, url);
}
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
template <>
std::unique_ptr<WebUIIOSController> NewWebUIIOS<EmailAliasesSettingsUIIOS>(
    WebUIIOS* web_ui,
    const GURL& url) {
  ProfileIOS* profile = ProfileIOS::FromWebUIIOS(web_ui);
  if (profile->IsOffTheRecord() ||
      !email_aliases::features::IsEmailAliasesEnabledForProfile(
          *profile->GetPrefs())) {
    return nullptr;
  }
  return std::make_unique<EmailAliasesSettingsUIIOS>(web_ui, url);
}
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
template <>
std::unique_ptr<WebUIIOSController> NewWebUIIOS<AIChatUI>(WebUIIOS* web_ui,
                                                          const GURL& url) {
  ProfileIOS* profile = ProfileIOS::FromWebUIIOS(web_ui);
  if (profile->IsOffTheRecord() ||
      !ai_chat::IsAIChatEnabled(profile->GetPrefs())) {
    return nullptr;
  }
  return std::make_unique<AIChatUI>(web_ui, url);
}
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
template <>
std::unique_ptr<WebUIIOSController> NewWebUIIOS<WalletPageUI>(WebUIIOS* web_ui,
                                                              const GURL& url) {
  ProfileIOS* profile = ProfileIOS::FromWebUIIOS(web_ui);
  if (profile->IsOffTheRecord() ||
      !brave_wallet::IsAllowed(profile->GetPrefs())) {
    return nullptr;
  }
  return std::make_unique<WalletPageUI>(web_ui, url);
}
#endif

template <class T>
std::unique_ptr<WebUIIOSController> NewRegularProfileOnlyWebUIIOS(
    WebUIIOS* web_ui,
    const GURL& url) {
  if (web_ui->GetWebState()->GetBrowserState()->IsOffTheRecord()) {
    return nullptr;
  }
  return std::make_unique<T>(web_ui, url);
}

WebUIIOSFactoryFunction GetUntrustedWebUIIOSFactoryFunction(const GURL& url) {
  DCHECK(url.SchemeIs(kChromeUIUntrustedScheme));
  [[maybe_unused]] const std::string_view url_host = url.host();

#if BUILDFLAG(ENABLE_AI_CHAT)
  if (url_host == kAIChatUntrustedConversationUIHost) {
    return &NewRegularProfileOnlyWebUIIOS<AIChatUntrustedConversationUI>;
  }
#endif

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  if (url_host == kUntrustedNftHost) {
    return &NewRegularProfileOnlyWebUIIOS<nft::UntrustedNftUI>;
  } else if (url_host == kUntrustedMarketHost) {
    return &NewRegularProfileOnlyWebUIIOS<market::UntrustedMarketUI>;
  } else if (url_host == kUntrustedLineChartHost) {
    return &NewRegularProfileOnlyWebUIIOS<line_chart::UntrustedLineChartUI>;
  }
#endif

  return nullptr;
}

// Returns a function that can be used to create the right type of WebUIIOS for
// a tab, based on its URL. Returns nullptr if the URL doesn't have WebUIIOS
// associated with it.
WebUIIOSFactoryFunction GetWebUIIOSFactoryFunction(const GURL& url) {
  if (!url.SchemeIs(kChromeUIScheme) &&
      !url.SchemeIs(kChromeUIUntrustedScheme)) {
    return nullptr;
  }

  if (url.SchemeIs(kChromeUIUntrustedScheme)) {
    return GetUntrustedWebUIIOSFactoryFunction(url);
  }

  std::string_view url_host = url.host();

#if BUILDFLAG(ENABLE_BRAVE_ADS)
  if (url_host == kAdsInternalsHost) {
    return &NewWebUIIOS<AdsInternalsUI>;
  }
#endif
#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
  // Email Aliases is a Brave Account dependent service.
  if (url_host == email_aliases::kEmailAliasesSettingsHost &&
      brave_account::features::IsBraveAccountEnabled() &&
      email_aliases::features::IsEmailAliasesEnabled()) {
    return &NewWebUIIOS<EmailAliasesSettingsUIIOS>;
  }
#endif
  if (url_host == kBraveAccountHost &&
      brave_account::features::IsBraveAccountEnabled()) {
    return &NewWebUIIOS<BraveAccountUIIOS>;
  } else if (url_host == kSkusInternalsHost) {
    return &NewWebUIIOS<SkusInternalsUI>;
  } else if (url_host == kBraveRecapHost &&
             base::FeatureList::IsEnabled(brave_recap::features::kBraveRecap)) {
    return &NewRegularProfileOnlyWebUIIOS<BraveRecapUIIOS>;
#if BUILDFLAG(ENABLE_AI_CHAT)
  } else if (url_host == kAIChatUIHost) {
    return &NewWebUIIOS<AIChatUI>;
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  } else if (url_host == kWalletPageHost) {
    return &NewWebUIIOS<WalletPageUI>;
#endif
  }
  return nullptr;
}

}  // namespace brave

NSInteger BraveWebUIControllerFactory::GetErrorCodeForWebUIURL(
    const GURL& url) const {
  if (url.host() == kChromeUIDinoHost) {
    return NSURLErrorNotConnectedToInternet;
  }

  if (brave::GetWebUIIOSFactoryFunction(url)) {
    return 0;
  }

  return ChromeWebUIIOSControllerFactory::GetErrorCodeForWebUIURL(url);
}

std::unique_ptr<WebUIIOSController>
BraveWebUIControllerFactory::CreateWebUIIOSControllerForURL(
    WebUIIOS* web_ui,
    const GURL& url) const {
  brave::WebUIIOSFactoryFunction function =
      brave::GetWebUIIOSFactoryFunction(url);
  if (!function) {
    return ChromeWebUIIOSControllerFactory::CreateWebUIIOSControllerForURL(
        web_ui, url);
  }

  return (*function)(web_ui, url);
}

// static
BraveWebUIControllerFactory* BraveWebUIControllerFactory::GetInstance() {
  static base::NoDestructor<BraveWebUIControllerFactory> instance;
  return instance.get();
}

BraveWebUIControllerFactory::BraveWebUIControllerFactory() = default;

BraveWebUIControllerFactory::~BraveWebUIControllerFactory() = default;
