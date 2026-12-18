/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/extensions/android/brave_extension_management.h"

#include <memory>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/location.h"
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
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_features.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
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
#include "url/url_constants.h"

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

class BraveWebStoreUserAgentBrowserTest : public ExtensionBrowserTest {
 public:
  explicit BraveWebStoreUserAgentBrowserTest(bool extensions_enabled = true) {
    feature_list_.InitWithFeatureState(features::kBraveAndroidExtensions,
                                       extensions_enabled);
    UseHttpsTestServer();
    net::EmbeddedTestServer::ServerCertificateConfig cert_config;
    cert_config.dns_names = {kWebStoreHost, kLegacyWebStoreHost, "example.com"};
    embedded_test_server()->SetSSLConfig(cert_config);
    embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
        &BraveWebStoreUserAgentBrowserTest::RedirectLegacyWebStore,
        base::Unretained(this)));
    embedded_test_server()->RegisterRequestHandler(
        base::BindRepeating(&BraveWebStoreUserAgentBrowserTest::ServeButtons));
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
  static constexpr char kButtonsPath[] = "/buttons";
  static constexpr char kOtherUrl[] =
      "https://example.com/echoheader?User-Agent";

  // Portless, so the origin matches the real store; the host resolver rule
  // routes it to the test server.
  static GURL WebStoreUrl() {
    return GURL(base::StrCat({url::kHttpsScheme, url::kStandardSchemeSeparator,
                              kWebStoreHost, "/echoheader?User-Agent"}));
  }

  std::unique_ptr<net::test_server::HttpResponse> RedirectLegacyWebStore(
      const net::test_server::HttpRequest& request) {
    if (!request.relative_url.starts_with("/webstore")) {
      return nullptr;
    }
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_code(net::HTTP_MOVED_PERMANENTLY);
    response->AddCustomHeader("Location", WebStoreUrl().spec());
    return response;
  }

  static GURL WebStoreButtonsUrl() {
    return GURL(base::StrCat({url::kHttpsScheme, url::kStandardSchemeSeparator,
                              kWebStoreHost, kButtonsPath}));
  }

  // Mirrors the store's markup for its install and uninstall buttons.
  static std::unique_ptr<net::test_server::HttpResponse> ServeButtons(
      const net::test_server::HttpRequest& request) {
    if (request.relative_url != kButtonsPath) {
      return nullptr;
    }
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_content_type("text/html");
    response->set_content(
        "<button><span jsname=\"add\">Add to Chrome</span></button>"
        "<button><span jsname=\"remove\">Remove from Chrome</span></button>");
    return response;
  }

  static std::string ButtonLabels(content::WebContents* web_contents) {
    return content::EvalJs(web_contents,
                           "[...document.querySelectorAll('span')]"
                           ".map(span => span.textContent).join(',')")
        .ExtractString();
  }

  // The tab's override is the "Desktop site" User-Agent.
  static std::string DesktopUserAgent(content::WebContents* web_contents) {
    return web_contents->GetUserAgentOverride().ua_string_override;
  }

  // Returns the User-Agent the server received, which JS must agree with.
  std::string GetUserAgent(
      content::WebContents* web_contents,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    const std::string header =
        content::EvalJs(web_contents, "document.body.textContent")
            .ExtractString();
    EXPECT_EQ(header, content::EvalJs(web_contents, "navigator.userAgent"));
    return header;
  }

  void RequestDesktopSite(const GURL& url) {
    HostContentSettingsMapFactory::GetForProfile(profile())
        ->SetContentSettingDefaultScope(
            url, url, ContentSettingsType::REQUEST_DESKTOP_SITE,
            CONTENT_SETTING_ALLOW);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(BraveWebStoreUserAgentBrowserTest,
                       DesktopUserAgentForWebStore) {
  content::WebContents* web_contents = GetActiveWebContents();
  const blink::UserAgentOverride tab_override =
      web_contents->GetUserAgentOverride();
  ASSERT_FALSE(tab_override.ua_string_override.empty());

  ASSERT_TRUE(NavigateToURL(web_contents, WebStoreUrl()));
  EXPECT_EQ(tab_override.ua_string_override, GetUserAgent(web_contents));
  EXPECT_EQ(tab_override, web_contents->GetUserAgentOverride());
  // Unlike desktop mode, the page keeps its mobile viewport, also after a
  // full preference recompute.
  EXPECT_TRUE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);
  web_contents->NotifyPreferencesChanged();
  EXPECT_TRUE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);

  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(web_contents, GURL(kOtherUrl)));
  EXPECT_NE(tab_override.ua_string_override, GetUserAgent(web_contents));
}

// Renderer-initiated navigations are where Chrome's desktop site observer sets
// the flag too.
IN_PROC_BROWSER_TEST_F(BraveWebStoreUserAgentBrowserTest,
                       DesktopUserAgentForWebStoreLink) {
  content::WebContents* web_contents = GetActiveWebContents();

  ASSERT_TRUE(NavigateToURL(web_contents, GURL(kOtherUrl)));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(web_contents, WebStoreUrl()));
  EXPECT_EQ(DesktopUserAgent(web_contents), GetUserAgent(web_contents));
  EXPECT_TRUE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);
}

IN_PROC_BROWSER_TEST_F(BraveWebStoreUserAgentBrowserTest,
                       DesktopUserAgentForLegacyWebStoreUrl) {
  content::WebContents* web_contents = GetActiveWebContents();

  const GURL legacy_url(
      base::StrCat({url::kHttpsScheme, url::kStandardSchemeSeparator,
                    kLegacyWebStoreHost, "/webstore/category"}));
  ASSERT_TRUE(content::NavigateToURL(web_contents, legacy_url, WebStoreUrl()));
  EXPECT_EQ(DesktopUserAgent(web_contents), GetUserAgent(web_contents));
  EXPECT_TRUE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);
}

// The UA override flag stays on, but the viewport must switch to desktop.
IN_PROC_BROWSER_TEST_F(BraveWebStoreUserAgentBrowserTest,
                       DesktopSiteSettingAppliesAfterWebStore) {
  const GURL desktop_site_url(kOtherUrl);
  RequestDesktopSite(desktop_site_url);
  content::WebContents* web_contents = GetActiveWebContents();
  const blink::UserAgentOverride tab_override =
      web_contents->GetUserAgentOverride();
  ASSERT_TRUE(tab_override.ua_metadata_override);

  ASSERT_TRUE(NavigateToURL(web_contents, WebStoreUrl()));
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(web_contents, desktop_site_url));

  EXPECT_EQ(tab_override.ua_string_override, GetUserAgent(web_contents));
  EXPECT_EQ(tab_override.ua_metadata_override->platform,
            content::EvalJs(web_contents, "navigator.userAgentData.platform"));
  EXPECT_FALSE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);
}

IN_PROC_BROWSER_TEST_F(BraveWebStoreUserAgentBrowserTest,
                       RelabelsWebStoreButtons) {
  content::WebContents* web_contents = GetActiveWebContents();
  ASSERT_TRUE(NavigateToURL(web_contents, WebStoreButtonsUrl()));
  EXPECT_EQ("Add to Brave,Remove from Brave", ButtonLabels(web_contents));
}

class BraveWebStoreUserAgentDisabledBrowserTest
    : public BraveWebStoreUserAgentBrowserTest {
 public:
  BraveWebStoreUserAgentDisabledBrowserTest()
      : BraveWebStoreUserAgentBrowserTest(/*extensions_enabled=*/false) {}
};

// The store gets the UA and viewport of any other site.
IN_PROC_BROWSER_TEST_F(BraveWebStoreUserAgentDisabledBrowserTest,
                       WebStoreFollowsDesktopSiteSetting) {
  content::WebContents* web_contents = GetActiveWebContents();

  ASSERT_TRUE(NavigateToURL(web_contents, GURL(kOtherUrl)));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(web_contents, WebStoreUrl()));
  EXPECT_NE(DesktopUserAgent(web_contents), GetUserAgent(web_contents));
  EXPECT_TRUE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);

  RequestDesktopSite(WebStoreUrl());
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(web_contents, GURL(kOtherUrl)));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(web_contents, WebStoreUrl()));
  EXPECT_EQ(DesktopUserAgent(web_contents), GetUserAgent(web_contents));
  EXPECT_FALSE(web_contents->GetOrCreateWebPreferences().viewport_meta_enabled);
}

IN_PROC_BROWSER_TEST_F(BraveWebStoreUserAgentDisabledBrowserTest,
                       KeepsWebStoreButtonLabels) {
  content::WebContents* web_contents = GetActiveWebContents();
  ASSERT_TRUE(NavigateToURL(web_contents, WebStoreButtonsUrl()));
  EXPECT_EQ("Add to Chrome,Remove from Chrome", ButtonLabels(web_contents));
}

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
