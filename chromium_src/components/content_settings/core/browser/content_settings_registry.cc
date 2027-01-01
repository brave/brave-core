/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <components/content_settings/core/browser/content_settings_registry.cc>

#include "base/containers/fixed_flat_map.h"
#include "brave/components/brave_shields/core/common/brave_shield_constants.h"
#include "brave/components/brave_shields/core/common/brave_shields_settings_values.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "components/content_settings/core/browser/website_settings_registry.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings.mojom.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "net/base/features.h"

#if BUILDFLAG(ENABLE_PSST)
#include "brave/components/psst/core/common/constants.h"
#endif  // BUILDFLAG(ENABLE_PSST)

namespace content_settings {

namespace {
using enum ContentSettingsType;
constexpr auto kSettingsNames =
    base::MakeFixedFlatMap<ContentSettingsType, const char*>({
        {BRAVE_WEBCOMPAT_NONE, "brave-webcompat-none"},
        {BRAVE_WEBCOMPAT_AUDIO, "brave-webcompat-audio"},
        {BRAVE_WEBCOMPAT_CANVAS, "brave-webcompat-canvas"},
        {BRAVE_WEBCOMPAT_DEVICE_MEMORY, "brave-webcompat-device-memory"},
        {BRAVE_WEBCOMPAT_EVENT_SOURCE_POOL,
         "brave-webcompat-event-source-pool"},
        {BRAVE_WEBCOMPAT_FONT, "brave-webcompat-font"},
        {BRAVE_WEBCOMPAT_HARDWARE_CONCURRENCY,
         "brave-webcompat-hardware-concurrency"},
        {BRAVE_WEBCOMPAT_KEYBOARD, "brave-webcompat-keyboard"},
        {BRAVE_WEBCOMPAT_LANGUAGE, "brave-webcompat-language"},
        {BRAVE_WEBCOMPAT_MEDIA_DEVICES, "brave-webcompat-media-devices"},
        {BRAVE_WEBCOMPAT_PLUGINS, "brave-webcompat-plugins"},
        {BRAVE_WEBCOMPAT_SCREEN, "brave-webcompat-screen"},
        {BRAVE_WEBCOMPAT_SPEECH_SYNTHESIS, "brave-webcompat-speech-synthesis"},
        {BRAVE_WEBCOMPAT_USB_DEVICE_SERIAL_NUMBER,
         "brave-webcompat-usb-device-serial-number"},
        {BRAVE_WEBCOMPAT_USER_AGENT, "brave-webcompat-user-agent"},
        {BRAVE_WEBCOMPAT_WEBGL, "brave-webcompat-webgl"},
        {BRAVE_WEBCOMPAT_WEBGL2, "brave-webcompat-webgl2"},
        {BRAVE_WEBCOMPAT_WEBGPU, "brave-webcompat-webgpu"},
        {BRAVE_WEBCOMPAT_WEB_SOCKETS_POOL, "brave-webcompat-web-sockets-pool"},
    });
}  // namespace

void ContentSettingsRegistry::BraveInit() {
  Register(ContentSettingsType::BRAVE_ADS, brave_shields::kAds,
           CONTENT_SETTING_BLOCK, WebsiteSettingsInfo::SYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/{CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID |
               WebsiteSettingsRegistry::PLATFORM_IOS,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  Register(ContentSettingsType::BRAVE_TRACKERS, brave_shields::kTrackers,
           CONTENT_SETTING_BLOCK, WebsiteSettingsInfo::SYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/{CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID |
               WebsiteSettingsRegistry::PLATFORM_IOS,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  Register(ContentSettingsType::BRAVE_HTTPS_UPGRADE,
           brave_shields::kHTTPSUpgrades, CONTENT_SETTING_ASK,
           WebsiteSettingsInfo::SYNCABLE, /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_ASK, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  Register(ContentSettingsType::BRAVE_HTTP_UPGRADABLE_RESOURCES,
           brave_shields::kHTTPUpgradableResources, CONTENT_SETTING_BLOCK,
           WebsiteSettingsInfo::SYNCABLE, /*allowlisted_schemes=*/{},
           /*valid_settings=*/{CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  Register(ContentSettingsType::BRAVE_REFERRERS, brave_shields::kReferrers,
           CONTENT_SETTING_BLOCK, WebsiteSettingsInfo::SYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/{CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  /* The default value for BRAVE_COOKIES specified during registration isn't
   * important because the GetCookieControlType function identifies the default
   * by looking for a (*,*) pattern and uses the COOKIES value.
   * BRAVE_COOKIES is registered with CONTENT_SETTING_ALLOW for consistency with
   * the COOKIES type. */
  Register(
      ContentSettingsType::BRAVE_COOKIES, brave_shields::kCookies,
      CONTENT_SETTING_ALLOW, WebsiteSettingsInfo::SYNCABLE,
      /*allowlisted_schemes=*/{kChromeUIScheme, kChromeDevToolsScheme},
      /*valid_settings=*/
      {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
      WebsiteSettingsInfo::REQUESTING_ORIGIN_WITH_TOP_ORIGIN_EXCEPTIONS_SCOPE,
      WebsiteSettingsRegistry::DESKTOP |
          WebsiteSettingsRegistry::PLATFORM_ANDROID,
      ContentSettingsInfo::INHERIT_IN_INCOGNITO,
      PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // BRAVE_JAVASCRIPT is the Shields-owned twin of the upstream JAVASCRIPT
  // content setting: the effective JAVASCRIPT setting is derived from both. To
  // avoid the two definitions drifting apart, derive every property from the
  // already-registered JAVASCRIPT entry rather than restating literals.
  const ContentSettingsInfo* javascript_info =
      Get(ContentSettingsType::JAVASCRIPT);
  CHECK(javascript_info);
  const PermissionSettingsInfo* javascript_permission_info =
      javascript_info->permission_settings_info();
  const WebsiteSettingsInfo* javascript_website_info =
      javascript_info->website_settings_info();
  std::vector<ContentSetting> javascript_valid_settings;
  for (int i = 0; i < CONTENT_SETTING_NUM_SETTINGS; ++i) {
    const auto setting = static_cast<ContentSetting>(i);
    if (setting != CONTENT_SETTING_DEFAULT &&
        javascript_info->IsSettingValid(setting)) {
      javascript_valid_settings.push_back(setting);
    }
  }
  const std::vector<std::string>& javascript_schemes =
      javascript_permission_info->allowlisted_primary_schemes();
  const std::vector<std::string_view> javascript_allowlisted_schemes(
      javascript_schemes.begin(), javascript_schemes.end());
  // The sync status isn't exposed directly, but it is the only input to the
  // SYNCABLE_PREF registration flag, so recover it from there.
  const WebsiteSettingsInfo::SyncStatus javascript_sync_status =
      (javascript_website_info->GetPrefRegistrationFlags() &
       user_prefs::PrefRegistrySyncable::SYNCABLE_PREF)
          ? WebsiteSettingsInfo::SYNCABLE
          : WebsiteSettingsInfo::UNSYNCABLE;
  // The platform set is consumed by WebsiteSettingsRegistry at registration
  // time and not retained on the info, so it is the one value that cannot be
  // read back. Mirror JAVASCRIPT's platforms explicitly.
  Register(ContentSettingsType::BRAVE_JAVASCRIPT,
           brave_shields::kBraveJavaScript,
           javascript_info->GetInitialDefaultSetting(), javascript_sync_status,
           javascript_allowlisted_schemes, javascript_valid_settings,
           javascript_website_info->scoping_type(),
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID |
               WebsiteSettingsRegistry::PLATFORM_IOS,
           javascript_info->incognito_behavior(),
           javascript_permission_info->origin_restriction());

  Register(ContentSettingsType::BRAVE_FINGERPRINTING_V2,
           brave_shields::kFingerprintingV2, CONTENT_SETTING_ASK,
           WebsiteSettingsInfo::SYNCABLE, /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID |
               WebsiteSettingsRegistry::PLATFORM_IOS,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  Register(ContentSettingsType::BRAVE_SHIELDS, brave_shields::kBraveShields,
           CONTENT_SETTING_ALLOW, WebsiteSettingsInfo::SYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/{CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID |
               WebsiteSettingsRegistry::PLATFORM_IOS,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  Register(ContentSettingsType::BRAVE_SPEEDREADER, "braveSpeedreader",
           // CONTENT_SETTING_ASK is used because the default is to defer to
           // the "use when possible" pref which looks at heuristics to
           // determine if the site looks like "readable". This will not
           // actually trigger a permission request
           CONTENT_SETTING_ASK, WebsiteSettingsInfo::SYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // Add CONTENT_SETTING_ASK for autoplay
  // Note ASK has been deprecated, only keeping it for
  // DiscardObsoleteAutoplayAsk test case
  content_settings_info_.erase(ContentSettingsType::AUTOPLAY);
  permission_settings_registry_->Unregister(ContentSettingsType::AUTOPLAY);
  website_settings_registry_->Unregister(ContentSettingsType::AUTOPLAY);
  Register(ContentSettingsType::AUTOPLAY, "autoplay", CONTENT_SETTING_ALLOW,
           WebsiteSettingsInfo::UNSYNCABLE, /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  // Register ethereum default value as Ask.
  Register(ContentSettingsType::BRAVE_ETHEREUM, "brave_ethereum",
           CONTENT_SETTING_ASK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // Register solana default value as Ask.
  Register(ContentSettingsType::BRAVE_SOLANA, "brave_solana",
           CONTENT_SETTING_ASK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // Register cardano default value as Ask.
  Register(ContentSettingsType::BRAVE_CARDANO, "brave_cardano",
           CONTENT_SETTING_ASK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // Register polkadot default value as Ask.
  Register(ContentSettingsType::BRAVE_POLKADOT, "brave_polkadot",
           CONTENT_SETTING_ASK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // Per-site wallet account grants are dict-valued, so this is a website
  // setting rather than a content setting. See
  // BraveWalletAccountPermissionContext.
  website_settings_registry_->Register(
      ContentSettingsType::BRAVE_WALLET_ACCOUNTS, "brave_wallet_accounts",
      base::Value(), WebsiteSettingsInfo::UNSYNCABLE,
      WebsiteSettingsInfo::NOT_LOSSY,
      WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
      WebsiteSettingsRegistry::DESKTOP |
          WebsiteSettingsRegistry::PLATFORM_ANDROID,
      WebsiteSettingsInfo::DONT_INHERIT_IN_INCOGNITO);
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

  // Register google sign in social media permission default value as Ask.
  // This is INHERIT_IN_INCOGNITO because it sets cookie rules, and cookies
  // are INHERIT_IN_INCOGNITO.
  // See https://github.com/brave/brave-core/pull/15330#discussion_r1049643580
  Register(ContentSettingsType::BRAVE_GOOGLE_SIGN_IN, "brave_google_sign_in",
           CONTENT_SETTING_ASK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  Register(ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE,
           "brave_remember_1p_storage",
           net::features::kBraveForgetFirstPartyStorageByDefault.Get()
               ? CONTENT_SETTING_BLOCK
               : CONTENT_SETTING_ALLOW,
           WebsiteSettingsInfo::UNSYNCABLE, {},
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // Register AI chat permission default value as Ask.
  Register(ContentSettingsType::BRAVE_OPEN_AI_CHAT, "brave_open_ai_chat",
           CONTENT_SETTING_ASK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK, CONTENT_SETTING_ASK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_ORIGINS_ONLY);

  // Disable background sync by default (brave/brave-browser#4709)
  content_settings_info_.erase(ContentSettingsType::BACKGROUND_SYNC);
  permission_settings_registry_->Unregister(
      ContentSettingsType::BACKGROUND_SYNC);
  website_settings_registry_->Unregister(ContentSettingsType::BACKGROUND_SYNC);
  Register(ContentSettingsType::BACKGROUND_SYNC, "background-sync",
           CONTENT_SETTING_BLOCK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_schemes=*/{},
           /*valid_settings=*/{CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IN_INCOGNITO,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_ORIGINS_ONLY);

  // Disable WebNFC by default
  content_settings_info_.erase(ContentSettingsType::NFC);
  permission_settings_registry_->Unregister(ContentSettingsType::NFC);
  website_settings_registry_->Unregister(ContentSettingsType::NFC);
  Register(ContentSettingsType::NFC, "nfc-devices", CONTENT_SETTING_BLOCK,
           WebsiteSettingsInfo::UNSYNCABLE, /*allowlisted_primary_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_ASK, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_ORIGINS_ONLY);

  // Disable motion sensors by default (brave/brave-browser#4789)
  content_settings_info_.erase(ContentSettingsType::SENSORS);
  permission_settings_registry_->Unregister(ContentSettingsType::SENSORS);
  website_settings_registry_->Unregister(ContentSettingsType::SENSORS);
  Register(ContentSettingsType::SENSORS, "sensors", CONTENT_SETTING_BLOCK,
           WebsiteSettingsInfo::UNSYNCABLE, /*allowlisted_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_ASK, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::DESKTOP |
               WebsiteSettingsRegistry::PLATFORM_ANDROID,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  // Disable idle detection by default (we used to disable feature flag
  // kIdleDetection, but it went away in cr121).
  content_settings_info_.erase(ContentSettingsType::IDLE_DETECTION);
  permission_settings_registry_->Unregister(
      ContentSettingsType::IDLE_DETECTION);
  website_settings_registry_->Unregister(ContentSettingsType::IDLE_DETECTION);
  Register(ContentSettingsType::IDLE_DETECTION, "idle-detection",
           CONTENT_SETTING_BLOCK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_primary_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_ASK, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
           WebsiteSettingsRegistry::ALL_PLATFORMS,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_ORIGINS_ONLY);

  // Disable storage access by default (we used to disable feature flag
  // kPermissionStorageAccessAPI, but it went away in cr124).
  content_settings_info_.erase(ContentSettingsType::STORAGE_ACCESS);
  permission_settings_registry_->Unregister(
      ContentSettingsType::STORAGE_ACCESS);
  website_settings_registry_->Unregister(ContentSettingsType::STORAGE_ACCESS);
  Register(ContentSettingsType::STORAGE_ACCESS, "storage-access",
           CONTENT_SETTING_BLOCK, WebsiteSettingsInfo::UNSYNCABLE,
           /*allowlisted_primary_schemes=*/{},
           /*valid_settings=*/
           {CONTENT_SETTING_ALLOW, CONTENT_SETTING_ASK, CONTENT_SETTING_BLOCK},
           WebsiteSettingsInfo::REQUESTING_AND_TOP_SCHEMEFUL_SITE_SCOPE,
           WebsiteSettingsRegistry::ALL_PLATFORMS,
           ContentSettingsInfo::INHERIT_IF_LESS_PERMISSIVE,
           PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);

  for (auto settings_type = ContentSettingsType::BRAVE_WEBCOMPAT_NONE;
       settings_type != ContentSettingsType::BRAVE_WEBCOMPAT_ALL;
       settings_type = static_cast<ContentSettingsType>(
           static_cast<int32_t>(settings_type) + 1)) {
    const auto match = kSettingsNames.find(settings_type);
    if (match != kSettingsNames.end()) {
      Register(
          settings_type, match->second, CONTENT_SETTING_BLOCK,
          WebsiteSettingsInfo::UNSYNCABLE, /*allowlisted_schemes=*/{},
          /*valid_settings=*/
          {CONTENT_SETTING_ALLOW, CONTENT_SETTING_BLOCK},
          WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
          WebsiteSettingsRegistry::DESKTOP |
              WebsiteSettingsRegistry::PLATFORM_ANDROID,
          ContentSettingsInfo::INHERIT_IN_INCOGNITO,
          PermissionSettingsInfo::EXCEPTIONS_ON_SECURE_AND_INSECURE_ORIGINS);
    }
  }

  website_settings_registry_->Register(
      ContentSettingsType::BRAVE_SHIELDS_METADATA,
      brave_shields::kBraveShieldsMetadata, base::Value(),
      WebsiteSettingsInfo::UNSYNCABLE, WebsiteSettingsInfo::NOT_LOSSY,
      WebsiteSettingsInfo::REQUESTING_SCHEMEFUL_SITE_ONLY_SCOPE,
      WebsiteSettingsRegistry::DESKTOP |
          WebsiteSettingsRegistry::PLATFORM_ANDROID |
          WebsiteSettingsRegistry::PLATFORM_IOS,
      WebsiteSettingsInfo::DONT_INHERIT_IN_INCOGNITO);

  // Permission embargoes recorded in a regular profile don't apply in its
  // off-the-record profiles, including Tor.
  website_settings_registry_->Unregister(
      ContentSettingsType::PERMISSION_AUTOBLOCKER_DATA);
  website_settings_registry_->Register(
      ContentSettingsType::PERMISSION_AUTOBLOCKER_DATA,
      "permission-autoblocking-data", base::Value(),
      WebsiteSettingsInfo::UNSYNCABLE, WebsiteSettingsInfo::NOT_LOSSY,
      WebsiteSettingsInfo::GENERIC_SINGLE_ORIGIN_SCOPE,
      WebsiteSettingsRegistry::DESKTOP |
          WebsiteSettingsRegistry::PLATFORM_ANDROID,
      WebsiteSettingsInfo::DONT_INHERIT_IN_INCOGNITO);

  website_settings_registry_->Register(
      ContentSettingsType::BRAVE_COSMETIC_FILTERING,
      brave_shields::kCosmeticFiltering,
      brave_shields::CosmeticFilteringSetting::DefaultValue(),
      WebsiteSettingsInfo::SYNCABLE, WebsiteSettingsInfo::NOT_LOSSY,
      WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
      WebsiteSettingsRegistry::DESKTOP |
          WebsiteSettingsRegistry::PLATFORM_ANDROID |
          WebsiteSettingsRegistry::PLATFORM_IOS,
      WebsiteSettingsInfo::INHERIT_IN_INCOGNITO);

  website_settings_registry_->Register(
      ContentSettingsType::BRAVE_AUTO_SHRED, brave_shields::kBraveAutoShred,
      brave_shields::AutoShredSetting::DefaultValue(),
      WebsiteSettingsInfo::UNSYNCABLE, WebsiteSettingsInfo::NOT_LOSSY,
      WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
      WebsiteSettingsRegistry::DESKTOP |
          WebsiteSettingsRegistry::PLATFORM_ANDROID |
          WebsiteSettingsRegistry::PLATFORM_IOS,
      WebsiteSettingsInfo::INHERIT_IN_INCOGNITO);

#if BUILDFLAG(ENABLE_PSST)
  website_settings_registry_->Register(
      ContentSettingsType::BRAVE_PSST, psst::kBravePsst, base::Value(),
      WebsiteSettingsInfo::UNSYNCABLE, WebsiteSettingsInfo::NOT_LOSSY,
      WebsiteSettingsInfo::TOP_ORIGIN_ONLY_SCOPE,
      WebsiteSettingsRegistry::DESKTOP |
          WebsiteSettingsRegistry::PLATFORM_ANDROID,
      WebsiteSettingsInfo::DONT_INHERIT_IN_INCOGNITO);
#endif  // BUILDFLAG(ENABLE_PSST)
}

}  // namespace content_settings
