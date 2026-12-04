/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/extensions/android/web_store_desktop_mode_tab_helper.h"

#include <optional>

#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "chrome/browser/flags/android/chrome_feature_list.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_features.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "url/gurl.h"

namespace extensions {

namespace {

constexpr char kWebStoreUrl[] = "https://chromewebstore.google.com/";
constexpr char kOtherUrl[] = "https://example.com/";

}  // namespace

// Param: whether Android extensions are enabled.
class WebStoreViewportMetaTest : public ChromeRenderViewHostTestHarness,
                                 public testing::WithParamInterface<bool> {
 public:
  WebStoreViewportMetaTest() {
    if (GetParam()) {
      feature_list_.InitWithFeatures(
          {features::kBraveAndroidExtensions, features::kWebContentsDiscard,
           features::kLazyBrowserInterfaceBroker,
           chrome::android::kLoadAllTabsAtStartup},
          {});
    } else {
      feature_list_.InitAndDisableFeature(features::kBraveAndroidExtensions);
    }
  }

 protected:
  // Mirrors "Desktop site": the entry overrides the UA, and the tab's override
  // carries client hints metadata with `mobile`.
  void SetUserAgent(bool is_overriding, std::optional<bool> mobile) {
    web_contents()
        ->GetController()
        .GetLastCommittedEntry()
        ->SetIsOverridingUserAgent(is_overriding);
    blink::UserAgentOverride ua_override;
    ua_override.ua_string_override = "test";
    if (mobile) {
      ua_override.ua_metadata_override.emplace();
      ua_override.ua_metadata_override->mobile = *mobile;
    }
    web_contents()->SetUserAgentOverride(ua_override,
                                         /*override_in_new_tabs=*/false);
  }

  bool IsViewportMetaEnabled() {
    blink::web_pref::WebPreferences prefs;
    UpdateViewportMetaForWebStore(web_contents(), &prefs);
    return prefs.viewport_meta_enabled;
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

TEST_P(WebStoreViewportMetaTest, WebStoreInDesktopMode) {
  NavigateAndCommit(GURL(kWebStoreUrl));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/false);
  EXPECT_EQ(GetParam(), IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, LegacyWebStoreInDesktopMode) {
  NavigateAndCommit(GURL("https://chrome.google.com/webstore"));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/false);
  EXPECT_EQ(GetParam(), IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, WebStoreOverHttp) {
  NavigateAndCommit(GURL("http://chromewebstore.google.com/"));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/false);
  EXPECT_EQ(GetParam(), IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, WebStoreLookalikeHost) {
  NavigateAndCommit(GURL("https://chromewebstore.google.com.example.com/"));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/false);
  EXPECT_FALSE(IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, DesktopMode) {
  NavigateAndCommit(GURL(kOtherUrl));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/false);
  EXPECT_FALSE(IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, NotOverridingUserAgent) {
  NavigateAndCommit(GURL(kOtherUrl));
  SetUserAgent(/*is_overriding=*/false, /*mobile=*/false);
  EXPECT_TRUE(IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, OverridingWithoutMetadata) {
  NavigateAndCommit(GURL(kOtherUrl));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/std::nullopt);
  EXPECT_TRUE(IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, OverridingWithMobileMetadata) {
  NavigateAndCommit(GURL(kOtherUrl));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/true);
  EXPECT_TRUE(IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, NoNavigation) {
  EXPECT_TRUE(IsViewportMetaEnabled());
}

TEST_P(WebStoreViewportMetaTest, ReturnsWhetherChanged) {
  NavigateAndCommit(GURL(kOtherUrl));
  SetUserAgent(/*is_overriding=*/true, /*mobile=*/false);
  blink::web_pref::WebPreferences prefs;
  prefs.viewport_meta_enabled = true;
  EXPECT_TRUE(UpdateViewportMetaForWebStore(web_contents(), &prefs));
  EXPECT_FALSE(prefs.viewport_meta_enabled);
  EXPECT_FALSE(UpdateViewportMetaForWebStore(web_contents(), &prefs));
  EXPECT_FALSE(prefs.viewport_meta_enabled);
}

INSTANTIATE_TEST_SUITE_P(,
                         WebStoreViewportMetaTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return info.param ? "ExtensionsEnabled"
                                             : "ExtensionsDisabled";
                         });

}  // namespace extensions
