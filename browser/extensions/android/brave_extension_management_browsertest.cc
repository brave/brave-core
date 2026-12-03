/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/extensions/android/brave_extension_management.h"

#include <memory>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/strings/strcat.h"
#include "base/test/scoped_feature_list.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/extensions/extension_browsertest.h"
#include "chrome/browser/flags/android/chrome_feature_list.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_features.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "services/network/public/cpp/network_switches.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "url/gurl.h"

namespace extensions {

namespace {

base::FilePath GetTestExtensionPath() {
  base::ScopedAllowBlockingForTesting allow_blocking;
  return base::PathService::CheckedGet(brave::DIR_TEST_DATA)
      .AppendASCII("extensions")
      .AppendASCII("trivial_extension");
}

}  // namespace

// Only the Brave flag is enabled; the companion features must come from the
// startup overrides.
class BraveExtensionManagementAndroidEnabledBrowserTest
    : public ExtensionBrowserTest {
 public:
  BraveExtensionManagementAndroidEnabledBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kBraveAndroidExtensions);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(BraveExtensionManagementAndroidEnabledBrowserTest,
                       StartupOverridesEnableCompanionFeatures) {
  EXPECT_TRUE(base::FeatureList::IsEnabled(features::kWebContentsDiscard));
  EXPECT_TRUE(
      base::FeatureList::IsEnabled(features::kLazyBrowserInterfaceBroker));
  EXPECT_TRUE(
      base::FeatureList::IsEnabled(chrome::android::kLoadAllTabsAtStartup));
  EXPECT_TRUE(AreAndroidExtensionsAllowed());
}

IN_PROC_BROWSER_TEST_F(BraveExtensionManagementAndroidEnabledBrowserTest,
                       LoadsUnpackedExtension) {
  const Extension* extension = LoadExtension(GetTestExtensionPath());
  ASSERT_TRUE(extension);
  EXPECT_TRUE(ExtensionRegistry::Get(profile())->enabled_extensions().Contains(
      extension->id()));
}

class BraveExtensionManagementAndroidDisabledBrowserTest
    : public ExtensionBrowserTest {
 public:
  BraveExtensionManagementAndroidDisabledBrowserTest() {
    feature_list_.InitAndDisableFeature(features::kBraveAndroidExtensions);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(BraveExtensionManagementAndroidDisabledBrowserTest,
                       NotAllowed) {
  EXPECT_FALSE(AreAndroidExtensionsAllowed());
}

// Param: whether Android extensions are enabled.
class BraveWebStoreUserAgentBrowserTest
    : public ExtensionBrowserTest,
      public testing::WithParamInterface<bool> {
 public:
  BraveWebStoreUserAgentBrowserTest() {
    feature_list_.InitWithFeatureState(features::kBraveAndroidExtensions,
                                       GetParam());
    UseHttpsTestServer();
    net::EmbeddedTestServer::ServerCertificateConfig cert_config;
    cert_config.dns_names = {kWebStoreHost, kLegacyWebStoreHost, "example.com"};
    embedded_test_server()->SetSSLConfig(cert_config);
    embedded_test_server()->RegisterRequestHandler(
        base::BindRepeating(&BraveWebStoreUserAgentBrowserTest::HandleRequest));
    EXPECT_TRUE(embedded_test_server()->Start());
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        "MAP * " + embedded_test_server()->host_port_pair().ToString());
    ExtensionBrowserTest::SetUpCommandLine(command_line);
  }

 protected:
  static constexpr char kWebStoreHost[] = "chromewebstore.google.com";
  static constexpr char kLegacyWebStoreHost[] = "chrome.google.com";
  static constexpr char kDesktopPlatform[] = "X11; Linux x86_64";

  static std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
      const net::test_server::HttpRequest& request) {
    const GURL url = request.GetURL();
    // Like the real legacy store, redirect to the new store host.
    if (url.path().starts_with("/webstore/")) {
      auto response = std::make_unique<net::test_server::BasicHttpResponse>();
      response->set_code(net::HTTP_MOVED_PERMANENTLY);
      response->AddCustomHeader(
          "Location",
          base::StrCat({"https://", kWebStoreHost, "/echoheader?User-Agent"}));
      return response;
    }
    // Forces a desktop width the way the real store does.
    if (url.path() == "/wide") {
      auto response = std::make_unique<net::test_server::BasicHttpResponse>();
      response->set_content_type("text/html");
      response->set_content(
          "<meta name=\"viewport\" content=\"width=device-width\">"
          "<style>body { min-width: 1280px !important; }</style><body></body>");
      return response;
    }
    return nullptr;
  }

  std::string GetBodyMinWidth(content::WebContents* web_contents) {
    return content::EvalJs(web_contents,
                           "getComputedStyle(document.body).minWidth")
        .ExtractString();
  }

  bool HasDesktopUserAgent(content::WebContents* web_contents) {
    const std::string header =
        content::EvalJs(web_contents, "document.body.textContent")
            .ExtractString();
    const std::string js =
        content::EvalJs(web_contents, "navigator.userAgent").ExtractString();
    EXPECT_EQ(header, js);
    return header.find(kDesktopPlatform) != std::string::npos;
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_P(BraveWebStoreUserAgentBrowserTest,
                       DesktopUserAgentOnlyForWebStore) {
  content::WebContents* web_contents = GetActiveWebContents();

  ASSERT_TRUE(NavigateToURL(web_contents,
                            GURL(base::StrCat({"https://", kWebStoreHost,
                                               "/echoheader?User-Agent"}))));
  EXPECT_EQ(GetParam(), HasDesktopUserAgent(web_contents));
  // Unlike desktop mode, the page keeps its mobile viewport.
  EXPECT_TRUE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);

  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      web_contents, GURL("https://example.com/echoheader?User-Agent")));
  EXPECT_FALSE(HasDesktopUserAgent(web_contents));
}

IN_PROC_BROWSER_TEST_P(BraveWebStoreUserAgentBrowserTest,
                       DesktopSiteAfterWebStoreUsesTabOverride) {
  content::WebContents* web_contents = GetActiveWebContents();
  const blink::UserAgentOverride tab_override =
      web_contents->GetUserAgentOverride();
  ASSERT_TRUE(tab_override.ua_metadata_override);

  ASSERT_TRUE(NavigateToURL(web_contents,
                            GURL(base::StrCat({"https://", kWebStoreHost,
                                               "/echoheader?User-Agent"}))));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      web_contents, GURL("https://example.com/echoheader?User-Agent")));
  EXPECT_EQ(tab_override, web_contents->GetUserAgentOverride());

  // Turn on "Desktop site" the way NavigationControllerAndroid does.
  content::NavigationController& controller = web_contents->GetController();
  controller.GetLastCommittedEntry()->SetIsOverridingUserAgent(true);
  web_contents->NotifyPreferencesChanged();
  content::TestNavigationObserver observer(web_contents);
  controller.LoadOriginalRequestURL();
  observer.Wait();

  EXPECT_TRUE(HasDesktopUserAgent(web_contents));
  EXPECT_EQ(tab_override.ua_metadata_override->platform,
            content::EvalJs(web_contents, "navigator.userAgentData.platform"));
  EXPECT_FALSE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);
}

IN_PROC_BROWSER_TEST_P(BraveWebStoreUserAgentBrowserTest,
                       DesktopSiteSettingAppliesAfterWebStore) {
  const GURL desktop_site_url("https://example.com/echoheader?User-Agent");
  HostContentSettingsMapFactory::GetForProfile(profile())
      ->SetContentSettingDefaultScope(desktop_site_url, desktop_site_url,
                                      ContentSettingsType::REQUEST_DESKTOP_SITE,
                                      CONTENT_SETTING_ALLOW);
  content::WebContents* web_contents = GetActiveWebContents();

  ASSERT_TRUE(NavigateToURL(web_contents,
                            GURL(base::StrCat({"https://", kWebStoreHost,
                                               "/echoheader?User-Agent"}))));
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(web_contents, desktop_site_url));

  EXPECT_TRUE(HasDesktopUserAgent(web_contents));
  EXPECT_FALSE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);
}

// The legacy URL redirects to the store, too late to change the UA, so it has
// to be matched at navigation start.
IN_PROC_BROWSER_TEST_P(BraveWebStoreUserAgentBrowserTest,
                       DesktopUserAgentForLegacyWebStoreUrl) {
  content::WebContents* web_contents = GetActiveWebContents();

  ASSERT_TRUE(content::NavigateToURL(
      web_contents,
      GURL(base::StrCat(
          {"https://", kLegacyWebStoreHost, "/webstore/category/extensions"})),
      GURL(base::StrCat(
          {"https://", kWebStoreHost, "/echoheader?User-Agent"}))));
  EXPECT_EQ(GetParam(), HasDesktopUserAgent(web_contents));
}

IN_PROC_BROWSER_TEST_P(BraveWebStoreUserAgentBrowserTest,
                       MobileLayoutOnlyForWebStore) {
  content::WebContents* web_contents = GetActiveWebContents();

  ASSERT_TRUE(NavigateToURL(
      web_contents, GURL(base::StrCat({"https://", kWebStoreHost, "/wide"}))));
  if (!content::EvalJs(web_contents, "matchMedia('(max-width: 700px)').matches")
           .ExtractBool()) {
    GTEST_SKIP() << "The mobile layout only applies to narrow screens.";
  }
  EXPECT_EQ(GetParam() ? "0px" : "1280px", GetBodyMinWidth(web_contents));

  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      web_contents, GURL("https://example.com/wide")));
  EXPECT_EQ("1280px", GetBodyMinWidth(web_contents));
}

INSTANTIATE_TEST_SUITE_P(,
                         BraveWebStoreUserAgentBrowserTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return info.param ? "ExtensionsEnabled"
                                             : "ExtensionsDisabled";
                         });

IN_PROC_BROWSER_TEST_F(BraveExtensionManagementAndroidDisabledBrowserTest,
                       UnpackedExtensionInstallIsBlocked) {
  ChromeTestExtensionLoader loader(profile());
  loader.set_should_fail(true);
  EXPECT_FALSE(loader.LoadExtension(GetTestExtensionPath()));
}

IN_PROC_BROWSER_TEST_F(BraveExtensionManagementAndroidDisabledBrowserTest,
                       ComponentExtensionStillLoads) {
  const Extension* extension = LoadExtensionAsComponent(GetTestExtensionPath());
  ASSERT_TRUE(extension);
  EXPECT_TRUE(ExtensionRegistry::Get(profile())->enabled_extensions().Contains(
      extension->id()));
}

}  // namespace extensions
