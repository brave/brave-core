/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/settings/default_brave_shields_handler.h"

#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/functional/bind.h"
#include "base/values.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/webcompat_reporter/webcompat_reporter_service_factory.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/common/brave_shields_settings_values.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/webcompat_reporter/browser/webcompat_reporter_service.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/cookie_settings_factory.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "content/public/browser/web_ui.h"
#include "url/gurl.h"

using brave_shields::ControlType;
using brave_shields::ControlTypeFromString;
using brave_shields::ControlTypeToString;

DefaultBraveShieldsHandler::DefaultBraveShieldsHandler() = default;
DefaultBraveShieldsHandler::~DefaultBraveShieldsHandler() = default;

void DefaultBraveShieldsHandler::RegisterMessages() {
  profile_ = Profile::FromWebUI(web_ui());
  brave_shields_settings_ =
      BraveShieldsSettingsServiceFactory::GetForProfile(profile_);
  web_ui()->RegisterMessageCallback(
      "isAdControlEnabled",
      base::BindRepeating(&DefaultBraveShieldsHandler::IsAdControlEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setAdControlType",
      base::BindRepeating(&DefaultBraveShieldsHandler::SetAdControlType,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "isFirstPartyCosmeticFilteringEnabled",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::IsFirstPartyCosmeticFilteringEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setCosmeticFilteringControlType",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::SetCosmeticFilteringControlType,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getCookieControlType",
      base::BindRepeating(&DefaultBraveShieldsHandler::GetCookieControlType,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setCookieControlType",
      base::BindRepeating(&DefaultBraveShieldsHandler::SetCookieControlType,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getFingerprintingControlType",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::GetFingerprintingControlType,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setFingerprintingControlType",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::SetFingerprintingControlType,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getFingerprintingBlockEnabled",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::GetFingerprintingBlockEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setFingerprintingBlockEnabled",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::SetFingerprintingBlockEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getHttpsUpgradeControlType",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::GetHttpsUpgradeControlType,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setHttpsUpgradeControlType",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::SetHttpsUpgradeControlType,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getNoScriptControlType",
      base::BindRepeating(&DefaultBraveShieldsHandler::GetNoScriptControlType,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setNoScriptControlType",
      base::BindRepeating(&DefaultBraveShieldsHandler::SetNoScriptControlType,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getForgetFirstPartyStorageEnabled",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::GetForgetFirstPartyStorageEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setForgetFirstPartyStorageEnabled",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::SetForgetFirstPartyStorageEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getSameDomainNavigationOnlyEnabled",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::GetSameDomainNavigationOnlyEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setSameDomainNavigationOnlyEnabled",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::SetSameDomainNavigationOnlyEnabled,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setContactInfoSaveFlag",
      base::BindRepeating(&DefaultBraveShieldsHandler::SetContactInfoSaveFlag,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getContactInfo",
      base::BindRepeating(&DefaultBraveShieldsHandler::GetContactInfo,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getHideBlockAllCookieTogle",
      base::BindRepeating(
          &DefaultBraveShieldsHandler::GetHideBlockAllCookieFlag,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getAllowElementBlockerInPrivateModeEnabled",
      base::BindRepeating(&DefaultBraveShieldsHandler::
                              GetAllowElementBlockerInPrivateModeEnabled,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setAllowElementBlockerInPrivateModeEnabled",
      base::BindRepeating(&DefaultBraveShieldsHandler::
                              SetAllowElementBlockerInPrivateModeEnabled,
                          base::Unretained(this)));

  content_settings_observation_.Observe(
      HostContentSettingsMapFactory::GetForProfile(profile_));
  cookie_settings_observation_.Observe(
      CookieSettingsFactory::GetForProfile(profile_).get());
}

void DefaultBraveShieldsHandler::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (!content_type_set.Contains(ContentSettingsType::COOKIES) &&
      !content_type_set.Contains(
          ContentSettingsType::BRAVE_COSMETIC_FILTERING) &&
      !content_type_set.Contains(ContentSettingsType::BRAVE_TRACKERS) &&
      !content_type_set.Contains(
          ContentSettingsType::BRAVE_HTTP_UPGRADABLE_RESOURCES) &&
      !content_type_set.Contains(
          ContentSettingsType::BRAVE_FINGERPRINTING_V2) &&
      !content_type_set.Contains(ContentSettingsType::BRAVE_SHIELDS) &&
      !content_type_set.Contains(ContentSettingsType::BRAVE_HTTPS_UPGRADE) &&
      !content_type_set.Contains(
          ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE) &&
      !content_type_set.Contains(
          ContentSettingsType::BRAVE_SAME_DOMAIN_NAVIGATION)) {
    return;
  }

  if (primary_pattern != ContentSettingsPattern::Wildcard() &&
      secondary_pattern != ContentSettingsPattern::Wildcard()) {
    return;
  }

  if (!IsJavascriptAllowed()) {
    return;
  }
  FireWebUIListener("brave-shields-settings-changed");
}

void DefaultBraveShieldsHandler::OnThirdPartyCookieBlockingChanged(
    bool block_third_party_cookies) {
  if (!IsJavascriptAllowed()) {
    return;
  }
  FireWebUIListener("brave-shields-settings-changed");
}

void DefaultBraveShieldsHandler::IsAdControlEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);

  ControlType setting = brave_shields::GetAdControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_), GURL());

  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(setting == ControlType::BLOCK));
}

void DefaultBraveShieldsHandler::SetAdControlType(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  bool value = args[0].GetBool();

  brave_shields::SetAdControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      value ? ControlType::BLOCK : ControlType::ALLOW, GURL(),
      g_browser_process->local_state());
}

void DefaultBraveShieldsHandler::IsFirstPartyCosmeticFilteringEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  bool enabled = brave_shields::IsFirstPartyCosmeticFilteringEnabled(
      HostContentSettingsMapFactory::GetForProfile(profile_), GURL());

  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(enabled));
}

void DefaultBraveShieldsHandler::SetCosmeticFilteringControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  std::string value = args[0].GetString();

  brave_shields::SetCosmeticFilteringControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      ControlTypeFromString(value), GURL(), g_browser_process->local_state(),
      profile_->GetPrefs());
}

void DefaultBraveShieldsHandler::GetCookieControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  const ControlType setting = brave_shields::GetCookieControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      CookieSettingsFactory::GetForProfile(profile_).get(), GURL());

  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(ControlTypeToString(setting)));
}

void DefaultBraveShieldsHandler::GetHideBlockAllCookieFlag(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  const ControlType setting = brave_shields::GetCookieControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      CookieSettingsFactory::GetForProfile(profile_).get(), GURL());

  const bool block_all_cookies_feature_enabled = base::FeatureList::IsEnabled(
      brave_shields::features::kBlockAllCookiesToggle);

  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(setting != ControlType::BLOCK &&
                                        !block_all_cookies_feature_enabled));
}

void DefaultBraveShieldsHandler::SetCookieControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  std::string value = args[0].GetString();

  brave_shields::SetCookieControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      profile_->GetPrefs(), ControlTypeFromString(value), GURL(),
      g_browser_process->local_state());
}

void DefaultBraveShieldsHandler::GetFingerprintingControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  ControlType setting = brave_shields::GetFingerprintingControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_), GURL());

  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(ControlTypeToString(setting)));
}

void DefaultBraveShieldsHandler::SetFingerprintingControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  std::string value = args[0].GetString();

  brave_shields::SetFingerprintingControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      ControlTypeFromString(value), GURL(), g_browser_process->local_state(),
      profile_->GetPrefs());
}

void DefaultBraveShieldsHandler::GetFingerprintingBlockEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  ControlType setting = brave_shields::GetFingerprintingControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_), GURL());
  bool result = setting != ControlType::ALLOW;
  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(result));
}

void DefaultBraveShieldsHandler::SetFingerprintingBlockEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  bool value = args[0].GetBool();

  brave_shields::SetFingerprintingControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      value ? ControlType::DEFAULT : ControlType::ALLOW, GURL(),
      g_browser_process->local_state());
}

void DefaultBraveShieldsHandler::GetHttpsUpgradeControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  ControlType setting = brave_shields::GetHttpsUpgradeControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_), GURL());

  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(ControlTypeToString(setting)));
}

void DefaultBraveShieldsHandler::SetHttpsUpgradeControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  std::string value = args[0].GetString();

  brave_shields::SetHttpsUpgradeControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      ControlTypeFromString(value), GURL(), g_browser_process->local_state());
}

void DefaultBraveShieldsHandler::GetNoScriptControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  ControlType setting = brave_shields::GetNoScriptControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_), GURL());

  AllowJavascript();
  ResolveJavascriptCallback(args[0],
                            base::Value(setting != ControlType::ALLOW));
}

void DefaultBraveShieldsHandler::SetNoScriptControlType(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  bool value = args[0].GetBool();

  brave_shields::SetNoScriptControlType(
      HostContentSettingsMapFactory::GetForProfile(profile_),
      value ? ControlType::BLOCK : ControlType::ALLOW, GURL(),
      g_browser_process->local_state());
}

void DefaultBraveShieldsHandler::SetContactInfoSaveFlag(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  if (!args[0].is_bool()) {
    return;
  }
  bool value = args[0].GetBool();

  auto* webcompat_reporter_service =
      webcompat_reporter::WebcompatReporterServiceFactory::GetServiceForContext(
          profile_);
  if (webcompat_reporter_service) {
    webcompat_reporter_service->SetContactInfoSaveFlag(value);
  }
}

void DefaultBraveShieldsHandler::GetContactInfo(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  AllowJavascript();

  auto* webcompat_reporter_service =
      webcompat_reporter::WebcompatReporterServiceFactory::GetServiceForContext(
          profile_);
  if (!webcompat_reporter_service) {
    base::DictValue params_dict;
    params_dict.Set("contactInfo", "");
    params_dict.Set("contactInfoSaveFlag", false);
    ResolveJavascriptCallback(args[0], std::move(params_dict));
    return;
  }

  webcompat_reporter_service->GetBrowserParams(
      base::BindOnce(&DefaultBraveShieldsHandler::OnGetContactInfo,
                     weak_ptr_factory_.GetWeakPtr(), args[0].Clone()));
}
void DefaultBraveShieldsHandler::OnGetContactInfo(
    base::Value javascript_callback,
    const std::optional<std::string>& contact_info,
    const bool contact_info_save_flag,
    const std::vector<std::string>& components) {
  base::DictValue params_dict;
  params_dict.Set("contactInfo", contact_info.value_or(""));
  params_dict.Set("contactInfoSaveFlag", contact_info_save_flag);
  ResolveJavascriptCallback(javascript_callback, std::move(params_dict));
}

void DefaultBraveShieldsHandler::SetForgetFirstPartyStorageEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  bool value = args[0].GetBool();

  brave_shields_settings_->SetForgetFirstPartyStorageEnabled(value, GURL());
}

void DefaultBraveShieldsHandler::GetForgetFirstPartyStorageEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  const bool result =
      brave_shields_settings_->GetForgetFirstPartyStorageEnabled(GURL());

  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(result));
}

void DefaultBraveShieldsHandler::SetSameDomainNavigationOnlyEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  bool value = args[0].GetBool();

  brave_shields_settings_->SetSameDomainNavigationOnlyEnabledByDefault(value);
}

void DefaultBraveShieldsHandler::GetSameDomainNavigationOnlyEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  const bool result =
      brave_shields_settings_->IsSameDomainNavigationOnlyEnabledByDefault();

  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(result));
}

void DefaultBraveShieldsHandler::GetAllowElementBlockerInPrivateModeEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);

  bool result = brave_shields::GetAllowElementBlockerInPrivateModeEnabled(
      g_browser_process->local_state());
  AllowJavascript();
  ResolveJavascriptCallback(args[0], base::Value(result));
}

void DefaultBraveShieldsHandler::SetAllowElementBlockerInPrivateModeEnabled(
    const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  CHECK(profile_);
  if (!args[0].is_bool()) {
    return;
  }

  brave_shields::SetAllowElementBlockerInPrivateModeEnabled(
      g_browser_process->local_state(), args[0].GetBool());
}
