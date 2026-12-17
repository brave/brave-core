// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/night_mode/night_mode_utils.h"

#include <optional>
#include <string>
#include <vector>

#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/testing_profile.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/native_theme/mock_os_settings_provider.h"
#include "ui/native_theme/native_theme.h"
#include "url/gurl.h"

namespace night_mode {

class NightModeUtilsTest : public testing::Test {
 protected:
  HostContentSettingsMap& map() {
    return *HostContentSettingsMapFactory::GetForProfile(&profile_);
  }
  HostContentSettingsMap& otr_map() {
    return *HostContentSettingsMapFactory::GetForProfile(
        profile_.GetPrimaryOTRProfile(/*create_if_needed=*/true));
  }
  PrefService& prefs() { return *profile_.GetPrefs(); }
  TestingProfile& profile() { return profile_; }
  ui::MockOsSettingsProvider& os_settings_provider() {
    return os_settings_provider_;
  }

 private:
  content::BrowserTaskEnvironment task_environment_;
  ui::MockOsSettingsProvider os_settings_provider_;
  TestingProfile profile_;
};

TEST_F(NightModeUtilsTest, BrowserUsesDarkTheme) {
  ThemeService* theme_service = ThemeServiceFactory::GetForProfile(&profile());
  Profile* private_profile =
      profile().GetPrimaryOTRProfile(/*create_if_needed=*/true);

  theme_service->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  EXPECT_TRUE(BrowserUsesDarkTheme(profile()));
  EXPECT_TRUE(BrowserUsesDarkTheme(*private_profile));

  // Private windows always use a dark theme.
  theme_service->SetBrowserColorScheme(
      ThemeService::BrowserColorScheme::kLight);
  EXPECT_FALSE(BrowserUsesDarkTheme(profile()));
  EXPECT_TRUE(BrowserUsesDarkTheme(*private_profile));

  theme_service->SetBrowserColorScheme(
      ThemeService::BrowserColorScheme::kSystem);
  os_settings_provider().SetPreferredColorScheme(
      ui::NativeTheme::PreferredColorScheme::kLight);
  EXPECT_FALSE(BrowserUsesDarkTheme(profile()));
  EXPECT_TRUE(BrowserUsesDarkTheme(*private_profile));
  os_settings_provider().SetPreferredColorScheme(
      ui::NativeTheme::PreferredColorScheme::kDark);
  EXPECT_TRUE(BrowserUsesDarkTheme(profile()));
  EXPECT_TRUE(BrowserUsesDarkTheme(*private_profile));
}

// Tor windows are covered by
// BraveContentBrowserClientNightModeTest.DoesNotApplyInTorWindows.
TEST_F(NightModeUtilsTest, IsSupportedForProfile) {
  EXPECT_TRUE(IsSupportedForProfile(profile()));
  EXPECT_TRUE(IsSupportedForProfile(
      *profile().GetPrimaryOTRProfile(/*create_if_needed=*/true)));
}

TEST_F(NightModeUtilsTest, CanExcludeURL) {
  EXPECT_TRUE(CanExcludeURL(GURL("https://example.com/page")));
  EXPECT_TRUE(CanExcludeURL(GURL("http://127.0.0.1:8080/")));
  EXPECT_FALSE(CanExcludeURL(GURL()));
  EXPECT_FALSE(CanExcludeURL(GURL("chrome://settings")));
  EXPECT_FALSE(CanExcludeURL(GURL("file:///tmp/a.html")));
  EXPECT_FALSE(CanExcludeURL(GURL("about:blank")));
}

TEST_F(NightModeUtilsTest, ExclusionAppliesToExactHost) {
  SetExcludedForURL(map(), GURL("https://mail.example.com/inbox?x=1"), true);

  EXPECT_TRUE(IsExcludedForURL(map(), GURL("https://mail.example.com/")));
  EXPECT_TRUE(IsExcludedForURL(map(), GURL("http://mail.example.com/other")));
  EXPECT_FALSE(IsExcludedForURL(map(), GURL("https://example.com/")));
  EXPECT_FALSE(IsExcludedForURL(map(), GURL("https://docs.example.com/")));
  EXPECT_EQ(GetExcludedHosts(map()),
            std::vector<std::string>{"mail.example.com"});

  SetExcludedForURL(map(), GURL("https://mail.example.com/"), false);
  EXPECT_FALSE(IsExcludedForURL(map(), GURL("https://mail.example.com/")));
  EXPECT_TRUE(GetExcludedHosts(map()).empty());
}

TEST_F(NightModeUtilsTest, GetExcludedHostsIsSorted) {
  SetExcludedForURL(map(), GURL("https://b.com"), true);
  SetExcludedForURL(map(), GURL("https://a.com"), true);
  SetExcludedForURL(map(), GURL("chrome://settings"), true);
  EXPECT_EQ(GetExcludedHosts(map()),
            (std::vector<std::string>{"a.com", "b.com"}));
}

// A private profile inherits its regular profile's exclusions, and removing one
// there only overrides it in the private profile.
TEST_F(NightModeUtilsTest, PrivateProfileExclusions) {
  const GURL url("https://example.com/");
  SetExcludedForURL(map(), url, true);
  HostContentSettingsMap& private_map = otr_map();
  EXPECT_TRUE(IsExcludedForURL(private_map, url));
  EXPECT_EQ(GetExcludedHosts(private_map),
            std::vector<std::string>{"example.com"});

  SetExcludedForURL(private_map, url, false);
  EXPECT_FALSE(IsExcludedForURL(private_map, url));
  EXPECT_TRUE(GetExcludedHosts(private_map).empty());
  EXPECT_TRUE(IsExcludedForURL(map(), url));
  EXPECT_EQ(GetExcludedHosts(map()), std::vector<std::string>{"example.com"});

  SetExcludedForURL(private_map, url, true);
  EXPECT_TRUE(IsExcludedForURL(private_map, url));
  EXPECT_EQ(GetExcludedHosts(private_map),
            std::vector<std::string>{"example.com"});
}

TEST_F(NightModeUtilsTest, ToggleForURL) {
  const GURL url("https://example.com/");
  prefs().SetBoolean(prefs::kWebKitForceDarkModeEnabled, true);
  EXPECT_TRUE(IsActiveForURL(prefs(), map(), url));

  ToggleForURL(prefs(), map(), url);
  EXPECT_TRUE(IsEnabled(prefs()));
  EXPECT_TRUE(IsExcludedForURL(map(), url));
  EXPECT_FALSE(IsActiveForURL(prefs(), map(), url));

  ToggleForURL(prefs(), map(), url);
  EXPECT_FALSE(IsExcludedForURL(map(), url));
  EXPECT_TRUE(IsActiveForURL(prefs(), map(), url));
}

TEST_F(NightModeUtilsTest, ToggleForURLTurnsOnNightMode) {
  const GURL url("https://example.com/");
  prefs().SetBoolean(prefs::kWebKitForceDarkModeEnabled, false);
  SetExcludedForURL(map(), url, true);
  EXPECT_FALSE(IsActiveForURL(prefs(), map(), url));

  ToggleForURL(prefs(), map(), url);
  EXPECT_TRUE(IsEnabled(prefs()));
  EXPECT_FALSE(IsExcludedForURL(map(), url));
  EXPECT_TRUE(IsActiveForURL(prefs(), map(), url));
}

TEST_F(NightModeUtilsTest, ParseSiteInput) {
  std::optional<GURL> result = ParseSiteInput("example.com");
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->host(), "example.com");

  result = ParseSiteInput("  https://mail.example.com/inbox  ");
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->host(), "mail.example.com");

  result = ParseSiteInput("http://192.168.0.1:8080");
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(result->host(), "192.168.0.1");

  EXPECT_FALSE(ParseSiteInput(""));
  EXPECT_FALSE(ParseSiteInput("   "));
  EXPECT_FALSE(ParseSiteInput("chrome://settings"));
  EXPECT_FALSE(ParseSiteInput("file:///tmp/a.html"));
}

}  // namespace night_mode
