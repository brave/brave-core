/*  Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/content_settings/core/browser/brave_content_settings_pref_provider.h"

#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/json/values_util.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/run_until.h"
#include "base/values.h"
#include "brave/components/brave_shields/core/common/brave_shield_constants.h"
#include "brave/components/brave_shields/core/common/brave_shields_settings_values.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom-data-view.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/content_settings/core/browser/brave_content_settings_utils.h"
#include "brave/components/content_settings/core/common/content_settings_util.h"
#include "chrome/test/base/testing_profile.h"
#include "components/content_settings/core/browser/content_settings_pref.h"
#include "components/content_settings/core/browser/content_settings_registry.h"
#include "components/content_settings/core/browser/website_settings_registry.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/content_settings/core/common/content_settings_utils.h"
#include "components/content_settings/core/test/content_settings_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace content_settings {

namespace {

constexpr char kUserProfilePluginsPath[] =
    "profile.content_settings.exceptions.plugins";

constexpr char kExpirationPath[] = "expiration";
constexpr char kLastModifiedPath[] = "last_modified";
constexpr char kSessionModelPath[] = "model";
constexpr char kSettingPath[] = "setting";
constexpr char kPerResourcePath[] = "per_resource";

using GURLSourcePair = std::pair<GURL, ContentSettingsType>;

ContentSettingsPattern SecondaryUrlToPattern(const GURL& gurl) {
  CHECK(gurl == GURL() || gurl == GURL("https://firstParty/*"));
  if (gurl == GURL()) {
    return ContentSettingsPattern::Wildcard();
  } else {
    return ContentSettingsPattern::FromString("https://firstParty/*");
  }
}

base::DictValue* InitializeCommonSettingsAndGetPerResourceDictionary(
    base::DictValue* dict,
    const base::Time& last_modified_time) {
  const uint64_t last_modified_time_in_ms =
      last_modified_time.ToDeltaSinceWindowsEpoch().InMicroseconds();

  dict->SetByDottedPath(kExpirationPath, 0);
  dict->SetByDottedPath(kLastModifiedPath,
                        base::NumberToString(last_modified_time_in_ms));
  dict->SetByDottedPath(
      kSessionModelPath,
      static_cast<int>(content_settings::mojom::SessionModel::DURABLE));

  return dict->EnsureDict(kPerResourcePath);
}

void InitializeAllShieldSettingsInDictionary(
    base::DictValue* dict,
    const base::Time& last_modified_time,
    int value) {
  base::DictValue* per_resource_dict =
      InitializeCommonSettingsAndGetPerResourceDictionary(dict,
                                                          last_modified_time);
  per_resource_dict->Set(brave_shields::kAds, value);
  per_resource_dict->Set(brave_shields::kCookies, value);
  // The old name for such an old profile.
  per_resource_dict->Set(brave_shields::kObsoleteCosmeticFiltering, value);
  per_resource_dict->Set(brave_shields::kFingerprintingV2, value);
  per_resource_dict->Set(brave_shields::kHTTPUpgradableResources, value);
  per_resource_dict->Set(brave_shields::kJavaScript, value);
  per_resource_dict->Set(brave_shields::kReferrers, value);
  per_resource_dict->Set(brave_shields::kTrackers, value);
}

void InitializeBraveShieldsSettingInDictionary(
    base::DictValue* dict,
    const base::Time& last_modified_time,
    int value) {
  base::DictValue* per_resource_dict =
      InitializeCommonSettingsAndGetPerResourceDictionary(dict,
                                                          last_modified_time);
  per_resource_dict->Set(brave_shields::kBraveShields, value);
}

void InitializeUnsupportedShieldSettingInDictionary(
    base::DictValue* dict,
    const base::Time& last_modified_time) {
  base::DictValue* per_resource_dict =
      InitializeCommonSettingsAndGetPerResourceDictionary(dict,
                                                          last_modified_time);
  per_resource_dict->Set("unknown_setting", 1);
}

void CheckMigrationFromResourceIdentifierForDictionary(
    const base::DictValue& dict,
    std::string_view patterns_string,
    const std::optional<base::Time> expected_last_modified,
    std::optional<int> expected_setting_value) {
  SCOPED_TRACE(patterns_string);
  const base::DictValue* settings_dict = dict.FindDict(patterns_string);
  ASSERT_NE(settings_dict, nullptr);

  auto actual_value = settings_dict->FindInt(kSettingPath);
  EXPECT_EQ(base::ValueToTime(settings_dict->Find(kLastModifiedPath)),
            expected_last_modified);
  EXPECT_EQ(GetSessionModelFromDictionary(*settings_dict, kSessionModelPath),
            content_settings::mojom::SessionModel::DURABLE);
  EXPECT_EQ(actual_value, expected_setting_value);
}

class ShieldsSetting {
 public:
  ShieldsSetting(BravePrefProvider* provider,
                 const std::vector<GURLSourcePair> urls)
      : provider_(provider), urls_(urls) {}
  virtual ~ShieldsSetting() = default;

  virtual void SetPreMigrationSettings(const ContentSettingsPattern& pattern,
                                       ContentSetting setting) {
    for (const auto& url_source : urls_) {
      provider_->SetWebsiteSetting(
          pattern, SecondaryUrlToPattern(url_source.first), url_source.second,
          ContentSettingToValue(setting), {});
    }
  }

  void CheckSettingsAreDefault(const GURL& url) const {
    CheckSettings(url, CONTENT_SETTING_DEFAULT);
  }

  void CheckSettingsWouldBlock(const GURL& url) const {
    CheckSettings(url, CONTENT_SETTING_BLOCK);
  }

  void CheckSettingsWouldAllow(const GURL& url) const {
    CheckSettings(url, CONTENT_SETTING_ALLOW);
  }

  void CheckSettingsWouldAsk(const GURL& url) const {
    CheckSettings(url, CONTENT_SETTING_ASK);
  }

 protected:
  virtual void CheckSettings(const GURL& url, ContentSetting setting) const {
    for (const auto& url_source : urls_) {
      EXPECT_EQ(setting,
                TestUtils::GetContentSetting(provider_, url, url_source.first,
                                             url_source.second, false));
    }
  }

  raw_ptr<BravePrefProvider> provider_ = nullptr;
  const std::vector<GURLSourcePair> urls_;
};

class ShieldsCookieSetting : public ShieldsSetting {
 public:
  ShieldsCookieSetting(BravePrefProvider* provider, PrefService* prefs)
      : ShieldsSetting(
            provider,
            {{GURL(), ContentSettingsType::BRAVE_COOKIES},
             {GURL("https://firstParty/*"), ContentSettingsType::BRAVE_COOKIES},
             {GURL(), ContentSettingsType::BRAVE_REFERRERS}}),
        prefs_(prefs) {}

  void RollbackShieldsCookiesVersion() {
    base::DictValue shieldsCookies =
        prefs_->GetDict("profile.content_settings.exceptions.shieldsCookiesV3")
            .Clone();
    prefs_->Set("profile.content_settings.exceptions.shieldsCookies",
                base::Value(std::move(shieldsCookies)));
    prefs_->ClearPref("profile.content_settings.exceptions.shieldsCookiesV3");
  }

 private:
  void CheckSettings(const GURL& url, ContentSetting setting) const override {
    if (prefs_->GetInteger(kBraveShieldsSettingsVersion) < 3) {
      return ShieldsSetting::CheckSettings(url, setting);
    }
    // We need this because if version below than 3 brave cookies patterns
    // are reversed.
    for (const auto& url_source : urls_) {
      if (url_source.second == ContentSettingsType::BRAVE_COOKIES) {
        EXPECT_EQ(setting,
                  TestUtils::GetContentSetting(provider_, url_source.first, url,
                                               url_source.second, false));
      } else {
        EXPECT_EQ(setting,
                  TestUtils::GetContentSetting(provider_, url, url_source.first,
                                               url_source.second, false));
      }
    }
  }

  raw_ptr<PrefService> prefs_ = nullptr;
};

class CookieSettings : public ShieldsSetting {
 public:
  explicit CookieSettings(BravePrefProvider* provider)
      : ShieldsSetting(provider, {}) {}
};

class ShieldsFingerprintingSetting : public ShieldsSetting {
 public:
  explicit ShieldsFingerprintingSetting(BravePrefProvider* provider)
      : ShieldsSetting(provider, {}) {}

  void SetPreMigrationSettings(const ContentSettingsPattern& pattern,
                               ContentSetting setting) override {
    provider_->SetWebsiteSettingForTest(
        pattern, ContentSettingsPattern::Wildcard(),
        ContentSettingsType::BRAVE_FINGERPRINTING_V2,
        ContentSettingToValue(setting), {});
  }

  void SetPreMigrationSettingsWithSecondary(
      const ContentSettingsPattern& pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSetting setting) {
    provider_->SetWebsiteSettingForTest(
        pattern, secondary_pattern,
        ContentSettingsType::BRAVE_FINGERPRINTING_V2,
        ContentSettingToValue(setting), {});
  }
};

class ShieldsHTTPSESetting : public ShieldsSetting {
 public:
  explicit ShieldsHTTPSESetting(BravePrefProvider* provider)
      : ShieldsSetting(
            provider,
            {{GURL(), ContentSettingsType::BRAVE_HTTP_UPGRADABLE_RESOURCES}}) {}
};

class ShieldsAdsSetting : public ShieldsSetting {
 public:
  explicit ShieldsAdsSetting(BravePrefProvider* provider)
      : ShieldsSetting(provider,
                       {{GURL(), ContentSettingsType::BRAVE_ADS},
                        {GURL(), ContentSettingsType::BRAVE_TRACKERS}}) {}
};

class ShieldsEnabledSetting : public ShieldsSetting {
 public:
  explicit ShieldsEnabledSetting(BravePrefProvider* provider)
      : ShieldsSetting(provider,
                       {{GURL(), ContentSettingsType::BRAVE_SHIELDS}}) {}
};

class ShieldsScriptSetting : public ShieldsSetting {
 public:
  explicit ShieldsScriptSetting(BravePrefProvider* provider)
      : ShieldsSetting(provider, {}) {}

  void SetPreMigrationSettings(const ContentSettingsPattern& pattern,
                               ContentSetting setting) override {
    // Shields historically wrote per-site JS rules through
    // SetNoScriptControlType(), which stores a host pattern of the form
    // "*://host/*" (see content_settings::CreateHostPattern). Model that exact
    // shape here so the V4->V5 migration recognizes the rule as
    // Shields-authored; a port/scheme-specific pattern would not migrate.
    const ContentSettingsPattern shields_pattern =
        content_settings::CreateHostPattern(
            GURL(base::StrCat({"https://", pattern.GetHost(), "/"})));
    provider_->SetWebsiteSetting(
        shields_pattern, ContentSettingsPattern::Wildcard(),
        ContentSettingsType::JAVASCRIPT, ContentSettingToValue(setting), {});
  }

 private:
  void CheckSettings(const GURL& url, ContentSetting setting) const override {
    EXPECT_EQ(setting, TestUtils::GetContentSetting(
                           provider_, url, GURL(),
                           ContentSettingsType::JAVASCRIPT, false));
  }
};

class DirectAccessContentSettings {
 public:
  explicit DirectAccessContentSettings(PrefService* prefs,
                                       ContentSettingsType content_type,
                                       const std::string& pref_name = {})
      : prefs_(prefs),
        content_type_(content_type),
        pref_name_(pref_name),
        info_(WebsiteSettingsRegistry::GetInstance()->Get(content_type_)) {
    Refresh();
  }

  void Refresh() { prefs_value_ = prefs_->GetDict(GetPrefName()).Clone(); }

  void AddRule(const ContentSettingsPattern& primary,
               const ContentSettingsPattern& secondary,
               ContentSetting setting) {
    AddRule(primary.ToString(), secondary.ToString(), setting);
  }

  void AddRule(const std::string& primary,
               const std::string& secondary,
               ContentSetting setting) {
    base::DictValue value;
    value.Set("setting", setting);

    prefs_value_.Set(primary + "," + secondary, std::move(value));
  }

  void AddRule(const std::string& primary,
               const std::string& secondary,
               base::DictValue setting) {
    prefs_value_.Set(primary + "," + secondary,
                     base::DictValue().Set("setting", std::move(setting)));
  }

  void AddRuleWithoutSettingValue(const std::string& primary,
                                  const std::string& secondary) {
    prefs_value_.Set(primary + "," + secondary, base::DictValue());
  }

  void Write() { prefs_->SetDict(GetPrefName(), prefs_value_.Clone()); }

  size_t GetRulesCount() const { return prefs_value_.size(); }

  base::Value GetSettingDirectly(const std::string& primary_pattern,
                                 const std::string& secondary_pattern = "*") {
    const auto* v =
        prefs_value_.Find(primary_pattern + "," + secondary_pattern);
    if (!v) {
      return base::Value();
    }
    return v->GetDict().Find("setting")->Clone();
  }

  base::Value GetContentSetting(const ProviderInterface* provider,
                                const GURL& primary_url,
                                const GURL& secondary_url = GURL::EmptyGURL()) {
    return TestUtils::GetContentSettingValue(
        provider, primary_url, secondary_url, content_type_, false);
  }

 private:
  const std::string& GetPrefName() const {
    return pref_name_.empty() ? info_->pref_name() : pref_name_;
  }
  const raw_ptr<PrefService> prefs_ = nullptr;
  const ContentSettingsType content_type_;
  const std::string pref_name_;
  const raw_ptr<const WebsiteSettingsInfo> info_ = nullptr;
  base::DictValue prefs_value_;
};

}  // namespace

class BravePrefProviderTest : public testing::Test {
 public:
  BravePrefProviderTest() {
    // Ensure all content settings are initialized.
    ContentSettingsRegistry::GetInstance();
  }

  void SetUp() override {
    testing::Test::SetUp();
    testing_profile_ = TestingProfile::Builder().Build();
  }

  void TearDown() override { testing_profile_.reset(); }

  TestingProfile* testing_profile() { return testing_profile_.get(); }

 private:
  content::BrowserTaskEnvironment task_environment_;
  std::unique_ptr<TestingProfile> testing_profile_;
};

TEST_F(BravePrefProviderTest, TestShieldsSettingsMigration) {
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  ShieldsCookieSetting cookie_settings(&provider,
                                       testing_profile()->GetPrefs());
  ShieldsFingerprintingSetting fp_settings(&provider);
  ShieldsHTTPSESetting httpse_settings(&provider);
  ShieldsAdsSetting ads_settings(&provider);
  ShieldsEnabledSetting enabled_settings(&provider);
  ShieldsScriptSetting script_settings(&provider);

  GURL url("http://brave.com:8080/");
  GURL url2("http://allowed.brave.com:3030");
  // Check that the settings for the url are default values.
  cookie_settings.CheckSettingsAreDefault(url);
  cookie_settings.CheckSettingsAreDefault(url2);
  fp_settings.CheckSettingsAreDefault(url);
  httpse_settings.CheckSettingsAreDefault(url);
  ads_settings.CheckSettingsAreDefault(url);
  enabled_settings.CheckSettingsAreDefault(url);
  script_settings.CheckSettingsAreDefault(url);

  // Set pre-migrtion patterns different from defaults.
  // ------------------------------------------------------
  testing_profile()->GetPrefs()->SetInteger(kBraveShieldsSettingsVersion, 1);

  ContentSettingsPattern pattern = ContentSettingsPattern::FromURL(url);
  ContentSettingsPattern pattern2 = ContentSettingsPattern::FromURL(url2);
  // Cookies.
  cookie_settings.SetPreMigrationSettings(pattern, CONTENT_SETTING_BLOCK);
  cookie_settings.SetPreMigrationSettings(pattern2, CONTENT_SETTING_ALLOW);
  // Pattern that doesn't need to be migrated.
  cookie_settings.SetPreMigrationSettings(
      ContentSettingsPattern::FromString("*://help.brave.com/*"),
      CONTENT_SETTING_BLOCK);
  // Check that settings would block brave.com:8080, but not brave.com:5555.
  cookie_settings.CheckSettingsWouldBlock(url);
  cookie_settings.CheckSettingsWouldAllow(url2);
  cookie_settings.CheckSettingsAreDefault(GURL("http://brave.com:5555"));

  // Finterprinting.
  fp_settings.SetPreMigrationSettings(pattern, CONTENT_SETTING_ALLOW);
  // Check that settings would allow brave.com:8080, but not brave.com:5555.
  fp_settings.CheckSettingsWouldAllow(url);
  fp_settings.CheckSettingsAreDefault(GURL("http://brave.com:5555"));

  // HTTPSE.
  httpse_settings.SetPreMigrationSettings(pattern, CONTENT_SETTING_BLOCK);
  // Check that settings would block brave.com:8080, but not brave.com:5555.
  httpse_settings.CheckSettingsWouldBlock(url);
  httpse_settings.CheckSettingsAreDefault(GURL("http://brave.com:5555"));

  // Ads.
  ads_settings.SetPreMigrationSettings(pattern, CONTENT_SETTING_ALLOW);
  // Check that settings would allow brave.com:8080, but not brave.com:5555.
  ads_settings.CheckSettingsWouldAllow(url);
  ads_settings.CheckSettingsAreDefault(GURL("http://brave.com:5555"));

  // Enabled.
  enabled_settings.SetPreMigrationSettings(pattern, CONTENT_SETTING_BLOCK);
  // Check that settings would block brave.com:8080, but not brave.com:5555.
  httpse_settings.CheckSettingsWouldBlock(url);
  httpse_settings.CheckSettingsAreDefault(GURL("http://brave.com:5555"));

  // Scripts. Shields writes a host-wide JS rule, so every port/scheme of the
  // host is blocked (unlike the port-specific pre-migration patterns above).
  script_settings.SetPreMigrationSettings(pattern, CONTENT_SETTING_BLOCK);
  script_settings.CheckSettingsWouldBlock(url);
  script_settings.CheckSettingsWouldBlock(GURL("http://brave.com:5555"));
  script_settings.CheckSettingsAreDefault(GURL("http://brave2.com"));

  // Migrate settings.
  // ------------------------------------------------------
  cookie_settings.RollbackShieldsCookiesVersion();
  provider.MigrateShieldsSettings(/*incognito*/ false);

  // Check post-migration settings.
  // ------------------------------------------------------
  // Cookies.
  // Check that settings would block brave.com with any protocol and port.
  cookie_settings.CheckSettingsWouldBlock(url);
  cookie_settings.CheckSettingsWouldBlock(GURL("http://brave.com:5555"));
  cookie_settings.CheckSettingsWouldBlock(GURL("https://brave.com"));
  // Check that settings would allow allow.brave.com with any protocol and port.
  cookie_settings.CheckSettingsWouldAllow(url2);
  cookie_settings.CheckSettingsWouldAllow(GURL("https://allowed.brave.com"));
  // Check the pattern that didn't need to be migrated.
  cookie_settings.CheckSettingsWouldBlock(
      GURL("https://help.brave.com/article1.html"));
  // Would not block a different domain.
  cookie_settings.CheckSettingsAreDefault(GURL("http://brave2.com"));

  // Fingerprinting.
  // Check that settings would allow brave.com with any protocol and port.
  fp_settings.CheckSettingsWouldAllow(url);
  fp_settings.CheckSettingsWouldAllow(GURL("http://brave.com:5555"));
  fp_settings.CheckSettingsWouldAllow(GURL("https://brave.com"));
  // Would not allow a different domain.
  fp_settings.CheckSettingsAreDefault(GURL("http://brave2.com"));

  // HTTPSE.
  // Check that settings would block brave.com with any protocol and port.
  httpse_settings.CheckSettingsWouldBlock(url);
  httpse_settings.CheckSettingsWouldBlock(GURL("http://brave.com:5555"));
  // Would not block a different domain.
  httpse_settings.CheckSettingsAreDefault(GURL("http://brave2.com"));

  // Ads.
  // Check that settings would allow brave.com with any protocol and port.
  ads_settings.CheckSettingsWouldAllow(url);
  ads_settings.CheckSettingsWouldAllow(GURL("http://brave.com:5555"));
  ads_settings.CheckSettingsWouldAllow(GURL("https://brave.com"));
  // Would not allow a different domain.
  ads_settings.CheckSettingsAreDefault(GURL("http://brave2.com"));

  // Enabled.
  // Check that settings would block brave.com with any protocol and port.
  httpse_settings.CheckSettingsWouldBlock(url);
  httpse_settings.CheckSettingsWouldBlock(GURL("http://brave.com:5555"));
  httpse_settings.CheckSettingsWouldBlock(GURL("https://brave.com"));
  // Would not block a different domain.
  httpse_settings.CheckSettingsAreDefault(GURL("http://brave2.com"));

  // Scripts. Shields were disabled for brave.com above (BRAVE_SHIELDS blocked),
  // and the effective JavaScript setting now folds in Shields state: with
  // Shields down the migrated JavaScript block must not apply, so the effective
  // JAVASCRIPT setting stays at its default for every brave.com URL.
  script_settings.CheckSettingsAreDefault(url);
  script_settings.CheckSettingsAreDefault(GURL("http://brave.com:5555"));
  script_settings.CheckSettingsAreDefault(GURL("https://brave.com"));
  script_settings.CheckSettingsAreDefault(GURL("http://brave2.com"));

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, TestShieldsSettingsMigrationVersion) {
  PrefService* prefs = testing_profile()->GetPrefs();
  BravePrefProvider provider(prefs, false /* incognito */,
                             true /* store_last_modified */,
                             false /* restore_session */);

  // Should have migrated when constructed (with profile).
  EXPECT_EQ(5, prefs->GetInteger(kBraveShieldsSettingsVersion));

  // Reset and check that migration runs.
  prefs->SetInteger(kBraveShieldsSettingsVersion, 1);
  provider.MigrateShieldsSettings(/*incognito*/ false);
  EXPECT_EQ(5, prefs->GetInteger(kBraveShieldsSettingsVersion));

  // Test that migration doesn't run for another version.
  prefs->SetInteger(kBraveShieldsSettingsVersion, 6);
  provider.MigrateShieldsSettings(/*incognito*/ false);
  EXPECT_EQ(6, prefs->GetInteger(kBraveShieldsSettingsVersion));

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, EffectiveJavaScriptHonorsShieldsState) {
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  const GURL url("https://brave.com");
  const auto pattern = ContentSettingsPattern::FromString("*://brave.com/*");

  provider.SetWebsiteSetting(pattern, ContentSettingsPattern::Wildcard(),
                             ContentSettingsType::BRAVE_JAVASCRIPT,
                             ContentSettingToValue(CONTENT_SETTING_BLOCK), {});
  EXPECT_EQ(CONTENT_SETTING_BLOCK, TestUtils::GetContentSetting(
                                       &provider, url, GURL(),
                                       ContentSettingsType::JAVASCRIPT, false));

  provider.SetWebsiteSetting(pattern, ContentSettingsPattern::Wildcard(),
                             ContentSettingsType::BRAVE_SHIELDS,
                             ContentSettingToValue(CONTENT_SETTING_BLOCK), {});
  EXPECT_EQ(
      CONTENT_SETTING_DEFAULT,
      TestUtils::GetContentSetting(&provider, url, GURL(),
                                   ContentSettingsType::JAVASCRIPT, false));

  // Ordinary JAVASCRIPT settings still apply through normal provider priority
  // when Shields is down.
  provider.SetWebsiteSetting(pattern, ContentSettingsPattern::Wildcard(),
                             ContentSettingsType::JAVASCRIPT,
                             ContentSettingToValue(CONTENT_SETTING_BLOCK), {});
  EXPECT_EQ(CONTENT_SETTING_BLOCK, TestUtils::GetContentSetting(
                                       &provider, url, GURL(),
                                       ContentSettingsType::JAVASCRIPT, false));
  EXPECT_EQ(CONTENT_SETTING_BLOCK,
            TestUtils::GetContentSetting(&provider, url, GURL(),
                                         ContentSettingsType::BRAVE_JAVASCRIPT,
                                         false));

  provider.SetWebsiteSetting(pattern, ContentSettingsPattern::Wildcard(),
                             ContentSettingsType::BRAVE_SHIELDS,
                             ContentSettingToValue(CONTENT_SETTING_ALLOW), {});
  provider.SetWebsiteSetting(pattern, ContentSettingsPattern::Wildcard(),
                             ContentSettingsType::BRAVE_JAVASCRIPT,
                             ContentSettingToValue(CONTENT_SETTING_ALLOW), {});
  EXPECT_EQ(CONTENT_SETTING_ALLOW, TestUtils::GetContentSetting(
                                       &provider, url, GURL(),
                                       ContentSettingsType::JAVASCRIPT, false));

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, MigrateShieldsJavaScriptToBraveJavaScript) {
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  const auto shields_pattern =
      ContentSettingsPattern::FromString("*://brave.com/*");
  const auto user_pattern =
      ContentSettingsPattern::FromString("https://user.brave.com/*");

  provider.SetWebsiteSetting(shields_pattern,
                             ContentSettingsPattern::Wildcard(),
                             ContentSettingsType::JAVASCRIPT,
                             ContentSettingToValue(CONTENT_SETTING_BLOCK), {});
  provider.SetWebsiteSetting(user_pattern, ContentSettingsPattern::Wildcard(),
                             ContentSettingsType::JAVASCRIPT,
                             ContentSettingToValue(CONTENT_SETTING_BLOCK), {});

  testing_profile()->GetPrefs()->SetInteger(kBraveShieldsSettingsVersion, 4);
  provider.MigrateShieldsSettings(/*incognito*/ false);

  EXPECT_EQ(5, testing_profile()->GetPrefs()->GetInteger(
                   kBraveShieldsSettingsVersion));
  EXPECT_EQ(CONTENT_SETTING_BLOCK,
            TestUtils::GetContentSetting(
                &provider, GURL("https://brave.com"), GURL(),
                ContentSettingsType::BRAVE_JAVASCRIPT, false));
  EXPECT_EQ(
      CONTENT_SETTING_BLOCK,
      TestUtils::GetContentSetting(&provider, GURL("https://brave.com"), GURL(),
                                   ContentSettingsType::JAVASCRIPT, false));

  DirectAccessContentSettings javascript_settings(
      testing_profile()->GetPrefs(), ContentSettingsType::JAVASCRIPT);
  DirectAccessContentSettings brave_javascript_settings(
      testing_profile()->GetPrefs(), ContentSettingsType::BRAVE_JAVASCRIPT);
  // Patterns are stored under their canonical form; "*://brave.com/*"
  // canonicalizes to "brave.com".
  const std::string canonical_shields_pattern = shields_pattern.ToString();
  EXPECT_TRUE(javascript_settings.GetSettingDirectly(canonical_shields_pattern)
                  .is_none());
  EXPECT_EQ(
      base::Value(CONTENT_SETTING_BLOCK),
      brave_javascript_settings.GetSettingDirectly(canonical_shields_pattern));

  EXPECT_EQ(CONTENT_SETTING_BLOCK,
            TestUtils::GetContentSetting(
                &provider, GURL("https://user.brave.com"), GURL(),
                ContentSettingsType::JAVASCRIPT, false));
  EXPECT_EQ(CONTENT_SETTING_DEFAULT,
            TestUtils::GetContentSetting(
                &provider, GURL("https://user.brave.com"), GURL(),
                ContentSettingsType::BRAVE_JAVASCRIPT, false));

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, MigrateFPShieldsSettings) {
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  ShieldsFingerprintingSetting fp_settings(&provider);

  GURL url("http://brave.com:8080/");
  ContentSettingsPattern pattern = ContentSettingsPattern::FromURL(url);
  fp_settings.SetPreMigrationSettings(pattern, CONTENT_SETTING_BLOCK);

  GURL url2("http://brave.com:3030");
  ContentSettingsPattern pattern2 = ContentSettingsPattern::FromURL(url2);
  fp_settings.SetPreMigrationSettingsWithSecondary(
      pattern2, ContentSettingsPattern::FromString("https://balanced/*"),
      CONTENT_SETTING_BLOCK);

  GURL url3("http://brave.com:8181/");
  ContentSettingsPattern pattern3 = ContentSettingsPattern::FromURL(url3);
  fp_settings.SetPreMigrationSettings(pattern3, CONTENT_SETTING_ALLOW);

  GURL url4("http://brave.com:8282/");
  ContentSettingsPattern pattern4 = ContentSettingsPattern::FromURL(url4);
  fp_settings.SetPreMigrationSettings(pattern4, CONTENT_SETTING_ASK);

  provider.MigrateFingerprintingSettings();
  provider.MigrateFingerprintingSetingsToOriginScoped();
#if BUILDFLAG(IS_ANDROID)
  fp_settings.CheckSettingsWouldAsk(url);
#else
  fp_settings.CheckSettingsWouldBlock(url);
#endif
  fp_settings.CheckSettingsWouldAsk(url2);

  // ignore attempts to set balanced settings
  provider.SetWebsiteSetting(
      pattern2, ContentSettingsPattern::FromString("https://balanced/*"),
      ContentSettingsType::BRAVE_FINGERPRINTING_V2,
      ContentSettingToValue(CONTENT_SETTING_BLOCK), {});
  std::vector<Rule> rules;
  auto rule_iterator = provider.GetRuleIterator(
      ContentSettingsType::BRAVE_FINGERPRINTING_V2, false);
  while (rule_iterator && rule_iterator->HasNext()) {
    auto rule = rule_iterator->Next();
    EXPECT_NE(
        rule->secondary_pattern.ToString(),
        ContentSettingsPattern::FromString("https://balanced/*").ToString());
  }
  rule_iterator.reset();

  fp_settings.SetPreMigrationSettingsWithSecondary(
      pattern2, ContentSettingsPattern::FromString("https://balanced/*"),
      CONTENT_SETTING_BLOCK);
  // should ignore any balanced setting set after the migration
  fp_settings.CheckSettingsWouldAsk(url2);

  fp_settings.CheckSettingsWouldAllow(url3);
  fp_settings.CheckSettingsWouldAsk(url4);

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, TestShieldsSettingsMigrationFromResourceIDs) {
  PrefService* pref_service = testing_profile()->GetPrefs();
  BravePrefProvider provider(pref_service, false /* incognito */,
                             true /* store_last_modified */,
                             false /* restore_session */);

  // Manually write settings under the PLUGINS type using the no longer existing
  // ResourceIdentifier names, and then perform the migration.
  std::optional<ScopedDictPrefUpdate> plugins(std::in_place, pref_service,
                                              kUserProfilePluginsPath);

  base::Time expected_last_modified = base::Time::Now();

  // Seed global shield settings with non-default values.
  base::DictValue* global_settings = plugins.value()->EnsureDict("*,*");

  const int expected_global_settings_value = 1;
  InitializeAllShieldSettingsInDictionary(
      global_settings, expected_last_modified, expected_global_settings_value);

  // Change all of those global settings for www.example.com.
  base::DictValue* example_settings =
      plugins.value()->EnsureDict("www.example.com,*");

  const int expected_example_com_settings_value = 1;
  InitializeAllShieldSettingsInDictionary(example_settings,
                                          expected_last_modified,
                                          expected_example_com_settings_value);

  // Disable Brave Shields for www.brave.com.
  base::DictValue* brave_settings =
      plugins.value()->EnsureDict("www.brave.com,*");

  const int expected_brave_com_settings_value = 1;
  InitializeBraveShieldsSettingInDictionary(brave_settings,
                                            expected_last_modified,
                                            expected_brave_com_settings_value);

  // Destroying `plugins` at this point, as otherwise it will be holding a
  // dangling pointer, after `MigrateShieldsSettingsFromResourceIds()`.
  plugins = std::nullopt;

  provider.MigrateShieldsSettingsFromResourceIds();

  // Check migration for all the settings has been properly done.
  for (auto content_type : GetShieldsContentSettingsTypes()) {
    auto content_type_name = GetShieldsContentTypeName(content_type);
    if (content_type_name == brave_shields::kCosmeticFiltering) {
      // CosmeticFiltering migrated to the obsolete pref for the futher
      // migration.
      content_type_name = brave_shields::kObsoleteCosmeticFiltering;
    }
    const auto& brave_shields_dict = pref_service->GetDict(
        GetShieldsSettingUserPrefsPath(content_type_name));

    SCOPED_TRACE(content_type_name);
    if (content_type == ContentSettingsType::BRAVE_SHIELDS) {
      // We only changed the value of BRAVE_SHIELDS in www.brave.com.
      ASSERT_NO_FATAL_FAILURE(CheckMigrationFromResourceIdentifierForDictionary(
          brave_shields_dict, "www.brave.com,*", expected_last_modified,
          expected_brave_com_settings_value));
    } else if (content_type == ContentSettingsType::BRAVE_AUTO_SHRED ||
               content_type == ContentSettingsType::BRAVE_JAVASCRIPT) {
      // BRAVE_AUTO_SHRED and BRAVE_JAVASCRIPT were added after the
      // ResourceIdentifier migration and never existed in that old format, so
      // we can skip validating them.
      EXPECT_TRUE(brave_shields_dict.empty());
    } else {
      // All the other settings we changed them globally and in www.example.com.
      ASSERT_NO_FATAL_FAILURE(CheckMigrationFromResourceIdentifierForDictionary(
          brave_shields_dict, "*,*", expected_last_modified,
          expected_global_settings_value));
      ASSERT_NO_FATAL_FAILURE(CheckMigrationFromResourceIdentifierForDictionary(
          brave_shields_dict, "www.example.com,*", expected_last_modified,
          expected_example_com_settings_value));
    }
  }

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, TestShieldsSettingsMigrationFromUnknownSettings) {
  PrefService* pref_service = testing_profile()->GetPrefs();
  BravePrefProvider provider(pref_service, false /* incognito */,
                             true /* store_last_modified */,
                             false /* restore_session */);

  // Manually write invalid settings under the PLUGINS type using the no longer
  // existing ResourceIdentifier names, to attempt the migration.
  std::optional<ScopedDictPrefUpdate> plugins(std::in_place, pref_service,
                                              kUserProfilePluginsPath);

  // Seed both global and per-site shield settings preferences using unsupported
  // names, so that we can test that Brave doesn't crash while attempting the
  // migration and simply ignore those unsupported names instead.
  //
  // For a list of supported names, see |kBraveContentSettingstypes| inside the
  // components/content_settings/core/browser/content_settings_registry.cc
  // override, in the chromium_src/ directory.
  base::DictValue* global_settings = plugins.value()->EnsureDict("*,*");
  InitializeUnsupportedShieldSettingInDictionary(global_settings,
                                                 base::Time::Now());
  base::DictValue* example_settings =
      plugins.value()->EnsureDict("www.example.com,*");
  InitializeUnsupportedShieldSettingInDictionary(example_settings,
                                                 base::Time::Now());

  // Destroying `plugins` at this point, as otherwise it will be holding a
  // dangling pointer, after `MigrateShieldsSettingsFromResourceIds()`.
  plugins = std::nullopt;

  // Doing the migration below should NOT get a crash due to invalid settings.
  provider.MigrateShieldsSettingsFromResourceIds();

  // New Shields-specific content settings types should have been created due to
  // the migration, but all should be empty since only invalid data was fed.
  for (auto content_type : GetShieldsContentSettingsTypes()) {
    const auto& brave_shields_dict =
        pref_service->GetDict(GetShieldsSettingUserPrefsPath(
            GetShieldsContentTypeName(content_type)));
    EXPECT_TRUE(brave_shields_dict.empty());
  }

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, TestShieldsSettingsMigrationV2toV4) {
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  ShieldsCookieSetting shields_cookie_settings(&provider,
                                               testing_profile()->GetPrefs());
  CookieSettings cookie_settings(&provider);
  ShieldsEnabledSetting shields_enabled_settings(&provider);

  GURL blocked("http://brave.com:8080/");
  GURL allowed("http://allowed.brave.com:3030");

  ContentSettingsPattern allowed_pattern =
      ContentSettingsPattern::FromURL(blocked);
  ContentSettingsPattern blocked_pattern =
      ContentSettingsPattern::FromURL(allowed);
  // ShieldsCookies.
  shields_cookie_settings.SetPreMigrationSettings(allowed_pattern,
                                                  CONTENT_SETTING_BLOCK);
  shields_cookie_settings.SetPreMigrationSettings(blocked_pattern,
                                                  CONTENT_SETTING_ALLOW);

  // Disable shields -> cookies should be allowed.
  shields_enabled_settings.SetPreMigrationSettings(blocked_pattern,
                                                   CONTENT_SETTING_BLOCK);

  shields_cookie_settings.RollbackShieldsCookiesVersion();
  testing_profile()->GetPrefs()->SetInteger(kBraveShieldsSettingsVersion, 2);
  provider.MigrateShieldsSettings(/*incognito*/ false);

  shields_cookie_settings.CheckSettingsWouldAllow(allowed);

  // BRAVE_COOKIES blocked but COOKIES allowed.
  shields_cookie_settings.CheckSettingsWouldBlock(blocked);
  cookie_settings.CheckSettingsWouldAllow(blocked);

  // Enable shields -> cookies should be blocked according to settings.
  shields_enabled_settings.SetPreMigrationSettings(blocked_pattern,
                                                   CONTENT_SETTING_ALLOW);
  shields_cookie_settings.CheckSettingsWouldBlock(blocked);
  cookie_settings.CheckSettingsWouldBlock(blocked);

  // V3 to V4
  testing_profile()->GetPrefs()->SetInteger(kBraveShieldsSettingsVersion, 3);
  provider.MigrateShieldsSettings(/*incognito*/ false);

  shields_cookie_settings.CheckSettingsWouldBlock(blocked);
  cookie_settings.CheckSettingsWouldBlock(blocked);

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, EnsureNoWildcardEntries) {
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);
  ShieldsEnabledSetting shields_enabled_settings(&provider);
  GURL example_url("https://example.com");
  shields_enabled_settings.CheckSettingsAreDefault(example_url);
  // Set wildcard entry
  auto pattern = ContentSettingsPattern::Wildcard();
  provider.SetWebsiteSetting(pattern, pattern,
                             ContentSettingsType::BRAVE_SHIELDS,
                             base::Value(CONTENT_SETTING_ALLOW), {});
  // Verify global has changed
  shields_enabled_settings.CheckSettingsWouldAllow(example_url);
  // Remove wildcards
  provider.EnsureNoWildcardEntries(ContentSettingsType::BRAVE_SHIELDS);
  // Verify global has reset
  shields_enabled_settings.CheckSettingsAreDefault(example_url);

  // Simulate sync updates pref directly.
  DirectAccessContentSettings update(testing_profile()->GetPrefs(),
                                     ContentSettingsType::BRAVE_SHIELDS);

  update.AddRule(ContentSettingsPattern::Wildcard(),
                 ContentSettingsPattern::Wildcard(), CONTENT_SETTING_BLOCK);
  update.Write();

  // The provider resets the wildcard entry in a posted task.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return TestUtils::GetContentSetting(&provider, example_url, GURL(),
                                        ContentSettingsType::BRAVE_SHIELDS,
                                        false) == CONTENT_SETTING_DEFAULT;
  }));
  // Verify global has reset
  shields_enabled_settings.CheckSettingsAreDefault(example_url);
  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, CosmeticFilteringMigration) {
  constexpr char kFirstParty[] = "https://firstparty";

  DirectAccessContentSettings cosmetic_filtering_v1(
      testing_profile()->GetPrefs(),
      brave_shields::CosmeticFilteringSetting::kContentSettingsType,
      "profile.content_settings.exceptions.cosmeticFiltering");

  // BLOCK_THIRD_PARTY
  cosmetic_filtering_v1.AddRule("brave.b3p", "*", CONTENT_SETTING_BLOCK);
  cosmetic_filtering_v1.AddRule("brave.b3p", kFirstParty,
                                CONTENT_SETTING_ALLOW);

  // ALLOW
  cosmetic_filtering_v1.AddRule("brave.allow", "*", CONTENT_SETTING_ALLOW);
  cosmetic_filtering_v1.AddRule("brave.allow", kFirstParty,
                                CONTENT_SETTING_ALLOW);

  // BLOCK
  cosmetic_filtering_v1.AddRule("brave.block", "*", CONTENT_SETTING_BLOCK);
  cosmetic_filtering_v1.AddRule("brave.block", kFirstParty,
                                CONTENT_SETTING_BLOCK);

  // Missing setting value https://github.com/brave/brave-browser/issues/49861
  cosmetic_filtering_v1.AddRuleWithoutSettingValue("brave.missing", "*");
  cosmetic_filtering_v1.AddRuleWithoutSettingValue("brave.missing",
                                                   kFirstParty);

  EXPECT_EQ(8u, cosmetic_filtering_v1.GetRulesCount());
  cosmetic_filtering_v1.Write();

  testing_profile()->GetPrefs()->ClearPref(
      "brave.cosmetic_filtering_migration");
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  DirectAccessContentSettings cosmetic_filtering_v2(
      testing_profile()->GetPrefs(),
      brave_shields::CosmeticFilteringSetting::kContentSettingsType);

  EXPECT_EQ(3u, cosmetic_filtering_v2.GetRulesCount());

  const auto block3p = brave_shields::CosmeticFilteringSetting::ToValue(
      brave_shields::ControlType::BLOCK_THIRD_PARTY);
  const auto allow = brave_shields::CosmeticFilteringSetting::ToValue(
      brave_shields::ControlType::ALLOW);
  const auto block = brave_shields::CosmeticFilteringSetting::ToValue(
      brave_shields::ControlType::BLOCK);

  // Check there is no first-party rule anymore.
  EXPECT_EQ(base::Value(),
            cosmetic_filtering_v2.GetSettingDirectly("brave.b3p", kFirstParty));
  EXPECT_EQ(block3p,
            cosmetic_filtering_v2.GetSettingDirectly("brave.b3p", "*"));
  EXPECT_EQ(block3p, cosmetic_filtering_v2.GetContentSetting(
                         &provider, GURL("https://brave.b3p")));

  // Check there is no first-party rule anymore.
  EXPECT_EQ(base::Value(), cosmetic_filtering_v2.GetSettingDirectly(
                               "brave.allow", kFirstParty));
  EXPECT_EQ(allow,
            cosmetic_filtering_v2.GetSettingDirectly("brave.allow", "*"));
  EXPECT_EQ(allow, cosmetic_filtering_v2.GetContentSetting(
                       &provider, GURL("https://brave.allow")));

  // Check there is no first-party rule anymore.
  EXPECT_EQ(base::Value(), cosmetic_filtering_v2.GetSettingDirectly(
                               "brave.block", kFirstParty));
  EXPECT_EQ(block,
            cosmetic_filtering_v2.GetSettingDirectly("brave.block", "*"));
  EXPECT_EQ(block, cosmetic_filtering_v2.GetContentSetting(
                       &provider, GURL("https://brave.block")));

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, ObsoleteBraveLocalhostPermission) {
  constexpr const char kBraveLocalhostPermission[] = "brave_localhost_access";

  DirectAccessContentSettings brave_localhost_access(
      testing_profile()->GetPrefs(), ContentSettingsType::DEFAULT,
      GetShieldsSettingUserPrefsPath(kBraveLocalhostPermission));
  brave_localhost_access.AddRule("brave.block", "*", CONTENT_SETTING_BLOCK);
  brave_localhost_access.Write();

  testing_profile()->GetPrefs()->SetDict(
      GetShieldsSettingUserPrefsPath(kBraveLocalhostPermission),
      base::DictValue().Set("test", "value"));

  DirectAccessContentSettings unused_site_permissions(
      testing_profile()->GetPrefs(),
      ContentSettingsType::REVOKED_UNUSED_SITE_PERMISSIONS);

  base::DictValue value;
  value.Set("string", "string");
  value.Set("int", 10);
  value.Set("dict", base::DictValue().Set("test", "test"));
  value.Set("revoked", base::ListValue()
                           .Append(kBraveLocalhostPermission)
                           .Append(kBraveLocalhostPermission)
                           .Append("other"));
  value.Set("revoked-chooser-permissions",
            base::ListValue().Append(1).Append(kBraveLocalhostPermission));
  value.Set("list",
            base::ListValue().Append(2).Append(kBraveLocalhostPermission));

  unused_site_permissions.AddRule("brave.block", "*", value.Clone());
  unused_site_permissions.Write();

  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  // Obsolete settings have been removed.
  EXPECT_FALSE(testing_profile()->GetPrefs()->HasPrefPath(
      GetShieldsSettingUserPrefsPath(kBraveLocalhostPermission)));

  unused_site_permissions.Refresh();
  const auto changed_value =
      unused_site_permissions.GetSettingDirectly("brave.block");
  EXPECT_EQ(*value.Find("string"), *changed_value.GetDict().Find("string"));
  EXPECT_EQ(*value.Find("int"), *changed_value.GetDict().Find("int"));
  EXPECT_EQ(*value.Find("dict"), *changed_value.GetDict().Find("dict"));
  EXPECT_EQ(base::ListValue().Append("other"),
            *changed_value.GetDict().FindList("revoked"));
  EXPECT_EQ(base::ListValue().Append(1),
            *changed_value.GetDict().FindList("revoked-chooser-permissions"));
  EXPECT_EQ(base::ListValue().Append(2),
            *changed_value.GetDict().FindList("list"));

  provider.ShutdownOnUIThread();
}

TEST_F(BravePrefProviderTest, Remember1pStorageMigration) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(
      brave_shields::features::kBraveShredFeature);

  constexpr char kAllowPattern[] = "brave.allow";
  constexpr char kBlockPattern[] = "brave.block";

  DirectAccessContentSettings remember_1p_storage(
      testing_profile()->GetPrefs(),
      ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE);

  remember_1p_storage.AddRule(kAllowPattern, "*", CONTENT_SETTING_ALLOW);
  remember_1p_storage.AddRule(kBlockPattern, "*", CONTENT_SETTING_BLOCK);

  EXPECT_EQ(2u, remember_1p_storage.GetRulesCount());
  remember_1p_storage.Write();

  testing_profile()->GetPrefs()->SetInteger(
      WebsiteSettingsRegistry::GetInstance()
          ->Get(ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE)
          ->default_value_pref_name(),
      CONTENT_SETTING_BLOCK);

  testing_profile()->GetPrefs()->ClearPref(
      content_settings::kBraveRemember1PStorageMigration);
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  DirectAccessContentSettings auto_shred_settings(
      testing_profile()->GetPrefs(),
      brave_shields::AutoShredSetting::kContentSettingsType);

  // Check that migration happened.
  EXPECT_EQ(3u, auto_shred_settings.GetRulesCount());

  const auto last_tab_closed = brave_shields::AutoShredSetting::ToValue(
      brave_shields::mojom::AutoShredMode::LAST_TAB_CLOSED);
  EXPECT_EQ(last_tab_closed,
            auto_shred_settings.GetSettingDirectly(kBlockPattern, "*"));

  EXPECT_EQ(last_tab_closed, auto_shred_settings.GetSettingDirectly("*", "*"));

  const auto never = brave_shields::AutoShredSetting::ToValue(
      brave_shields::mojom::AutoShredMode::NEVER);
  EXPECT_EQ(never, auto_shred_settings.GetSettingDirectly(kAllowPattern, "*"));
  EXPECT_TRUE(testing_profile()->GetPrefs()->GetBoolean(
      content_settings::kBraveRemember1PStorageMigration));

  provider.ShutdownOnUIThread();
}

class BravePrefProviderDisabledShredFeatureTest : public BravePrefProviderTest {
 public:
  BravePrefProviderDisabledShredFeatureTest() {
    feature_list_.InitAndDisableFeature(
        brave_shields::features::kBraveShredFeature);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

TEST_F(BravePrefProviderDisabledShredFeatureTest,
       SkipRemember1pStorageMigration) {
  constexpr char kAllowPattern[] = "brave.allow";
  constexpr char kBlockPattern[] = "brave.block";

  DirectAccessContentSettings remember_1p_storage(
      testing_profile()->GetPrefs(),
      ContentSettingsType::BRAVE_REMEMBER_1P_STORAGE);

  remember_1p_storage.AddRule(kAllowPattern, "*", CONTENT_SETTING_ALLOW);
  remember_1p_storage.AddRule(kBlockPattern, "*", CONTENT_SETTING_BLOCK);

  EXPECT_EQ(2u, remember_1p_storage.GetRulesCount());
  remember_1p_storage.Write();

  testing_profile()->GetPrefs()->ClearPref(
      content_settings::kBraveRemember1PStorageMigration);
  BravePrefProvider provider(
      testing_profile()->GetPrefs(), false /* incognito */,
      true /* store_last_modified */, false /* restore_session */);

  DirectAccessContentSettings auto_shred_settings(
      testing_profile()->GetPrefs(),
      brave_shields::AutoShredSetting::kContentSettingsType);

  // Make sure that no migration happened.
  EXPECT_EQ(0u, auto_shred_settings.GetRulesCount());
  provider.ShutdownOnUIThread();
}

}  //  namespace content_settings
