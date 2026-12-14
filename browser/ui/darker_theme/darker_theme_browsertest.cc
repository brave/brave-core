// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/color/brave_color_id.h"
#include "brave/browser/ui/color/color_palette.h"
#include "brave/browser/ui/darker_theme/features.h"
#include "brave/browser/ui/darker_theme/pref_names.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"

using DarkerThemeWithFlagDisabledBrowserTest = InProcessBrowserTest;

IN_PROC_BROWSER_TEST_F(DarkerThemeWithFlagDisabledBrowserTest,
                       FeatureFlagEnabledByDefault) {
  // By default, the darker theme feature flag should be enabled.
  EXPECT_TRUE(
      base::FeatureList::IsEnabled(darker_theme::features::kBraveDarkerTheme));
}

class DarkerThemeBrowserTest : public InProcessBrowserTest {
 public:
  DarkerThemeBrowserTest()
      : scoped_feature_list_(darker_theme::features::kBraveDarkerTheme) {}
  ~DarkerThemeBrowserTest() override = default;

  SkColor GetActiveTabColorForTest(BrowserWindowInterface* browser) {
    return browser->GetTabStripModel()
        ->GetActiveWebContents()
        ->GetColorProvider()
        .GetColor(kColorForTest);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(DarkerThemeBrowserTest, EnableDarkerMode) {
  // By default, the darker theme should be off.
  ASSERT_FALSE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      darker_theme::prefs::kBraveDarkerMode));

  auto* browser_view =
      static_cast<BrowserView*>(BrowserWindow::FromBrowser(browser()));
  auto* browser_widget = browser_view->browser_widget();
  auto* theme_service =
      ThemeServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(theme_service);
  theme_service->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);

  auto color_provider_key = browser_widget->GetColorProviderKeyForTesting();
  ASSERT_FALSE(color_provider_key.scheme_variant.has_value());
  ASSERT_EQ(color_provider_key.color_mode,
            ui::ColorProviderKey::ColorMode::kDark);

  auto* prefs = browser()->GetProfile()->GetPrefs();
  // Enable the darker theme.
  prefs->SetBoolean(darker_theme::prefs::kBraveDarkerMode, true);
  color_provider_key = browser_widget->GetColorProviderKeyForTesting();
  ASSERT_TRUE(color_provider_key.scheme_variant.has_value());
  EXPECT_EQ(*color_provider_key.scheme_variant,
            ui::ColorProviderKey::SchemeVariant::kDarker);

  auto* color_provider = browser_widget->GetColorProvider();
  ASSERT_TRUE(color_provider);
  EXPECT_EQ(color_provider->GetColor(kColorForTest), kDarkerColorForTest);
  // Tab contents get their key from the same widget.
  EXPECT_EQ(GetActiveTabColorForTest(browser()), kDarkerColorForTest);

  // Disable the darker theme.
  prefs->SetBoolean(darker_theme::prefs::kBraveDarkerMode, false);
  color_provider_key = browser_widget->GetColorProviderKeyForTesting();
  EXPECT_FALSE(color_provider_key.scheme_variant.has_value());

  color_provider = browser_widget->GetColorProvider();
  EXPECT_EQ(color_provider->GetColor(kColorForTest), kDarkColorForTest);
  EXPECT_EQ(GetActiveTabColorForTest(browser()), kDarkColorForTest);
}

IN_PROC_BROWSER_TEST_F(DarkerThemeBrowserTest, PrivateWindowIgnoresDarkerMode) {
  ThemeServiceFactory::GetForProfile(browser()->GetProfile())
      ->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      darker_theme::prefs::kBraveDarkerMode, true);

  // Private windows use the private theme supplier, not kDarker, for both the
  // window and its tab contents.
  BrowserWindowInterface* private_browser = CreateIncognitoBrowser();
  auto* private_widget =
      BrowserView::GetBrowserViewForBrowser(private_browser)->browser_widget();
  EXPECT_FALSE(private_widget->GetColorProviderKeyForTesting()
                   .scheme_variant.has_value());
  EXPECT_EQ(private_widget->GetColorProvider()->GetColor(ui::kColorFrameActive),
            kPrivateFrame);
  EXPECT_EQ(private_browser->GetTabStripModel()
                ->GetActiveWebContents()
                ->GetColorProvider()
                .GetColor(ui::kColorFrameActive),
            kPrivateFrame);
  EXPECT_NE(GetActiveTabColorForTest(private_browser), kDarkerColorForTest);
}

class DarkerThemeFeatureToggleOffBrowserTest : public InProcessBrowserTest {
 public:
  DarkerThemeFeatureToggleOffBrowserTest() {
    if (GetTestPreCount()) {
      // If this is a PRE_ test, we want to enable the feature flag.
      scoped_feature_list_.InitAndEnableFeature(
          darker_theme::features::kBraveDarkerTheme);
    } else {
      // When this is a main test that runs after the PRE_ test, disable the
      // feature flag.
      scoped_feature_list_.InitAndDisableFeature(
          darker_theme::features::kBraveDarkerTheme);
    }
  }
  ~DarkerThemeFeatureToggleOffBrowserTest() override = default;

  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(DarkerThemeFeatureToggleOffBrowserTest,
                       PRE_FeatureDisabledByUsers) {
  ASSERT_TRUE(
      base::FeatureList::IsEnabled(darker_theme::features::kBraveDarkerTheme))
      << "Feature flag should be disabled from PRE_FeatureDisabledByUsers.";

  // In this PRE_ test, we turns on Darker theme preference and then turns off
  // the feature flag.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(darker_theme::prefs::kBraveDarkerMode, true);
}

IN_PROC_BROWSER_TEST_F(DarkerThemeFeatureToggleOffBrowserTest,
                       FeatureDisabledByUsers) {
  ASSERT_FALSE(
      base::FeatureList::IsEnabled(darker_theme::features::kBraveDarkerTheme))
      << "Feature flag should be disabled from PRE_FeatureDisabledByUsers.";

  // After the feature flag is turned off, the preference should be removed.
  auto* prefs = browser()->GetProfile()->GetPrefs();
  EXPECT_FALSE(prefs->FindPreference(darker_theme::prefs::kBraveDarkerMode));

  // Even if the preference was previously set to true, the darker theme
  // should not be applied when the feature flag is off.
  auto* browser_view =
      static_cast<BrowserView*>(BrowserWindow::FromBrowser(browser()));
  auto* browser_widget = browser_view->browser_widget();
  auto* theme_service =
      ThemeServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(theme_service);
  theme_service->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);

  auto color_provider_key = browser_widget->GetColorProviderKeyForTesting();
  ASSERT_EQ(color_provider_key.color_mode,
            ui::ColorProviderKey::ColorMode::kDark);
  EXPECT_FALSE(color_provider_key.scheme_variant.has_value())
      << "Scheme variant shouldn't be kDarker when the feature flag is off.";
}
