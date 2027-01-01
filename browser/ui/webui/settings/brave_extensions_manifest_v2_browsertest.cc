// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "base/files/file_util.h"
#include "base/memory/scoped_refptr.h"
#include "base/path_service.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/test/test_timeouts.h"
#include "base/time/time.h"
#include "brave/browser/ui/webui/brave_settings_ui.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/extensions/chrome_content_verifier_delegate.h"
#include "chrome/browser/extensions/extension_service.h"
#include "chrome/browser/extensions/scoped_test_mv2_enabler.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/component_updater/component_updater_switches.h"
#include "components/crx_file/crx_verifier.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/crx_file_info.h"
#include "extensions/browser/crx_installer.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_dialog_auto_confirm.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_util.h"
#include "extensions/browser/install_verifier.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_builder.h"
#include "extensions/common/extension_features.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/cpp/network_switches.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace {

constexpr char kExtensionId[] = "bgkmgpgeempochogfoddiobpbhdfgkdi";  // NoScript

[[nodiscard]] testing::AssertionResult ClickExtensionToggle(
    content::WebContents* web_contents) {
  return content::ExecJs(web_contents,
                         "window.testing.extensionsV2Subpage.getElementById('"
                         "bgkmgpgeempochogfoddiobpbhdfgkdi').click()");
}

[[nodiscard]] testing::AssertionResult ClickExtensionRemove(
    content::WebContents* web_contents) {
  return content::ExecJs(web_contents,
                         "window.testing.extensionsV2Subpage.getElementById('"
                         "bgkmgpgeempochogfoddiobpbhdfgkdi').querySelector('#"
                         "bgkmgpgeempochogfoddiobpbhdfgkdi').click()");
}

bool IsExtensionToggled(content::WebContents* web_contents) {
  return EvalJs(web_contents,
                "window.testing.extensionsV2Subpage.getElementById('"
                "bgkmgpgeempochogfoddiobpbhdfgkdi').checked")
      .ExtractBool();
}

bool IsExtensionToggleEnabled(content::WebContents* web_contents) {
  return EvalJs(web_contents,
                "!window.testing.extensionsV2Subpage.getElementById('"
                "bgkmgpgeempochogfoddiobpbhdfgkdi')."
                "disabled")
      .ExtractBool();
}

void NonBlockingDelay(base::TimeDelta delay) {
  base::RunLoop run_loop(base::RunLoop::Type::kNestableTasksAllowed);
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, run_loop.QuitWhenIdleClosure(), delay);
  run_loop.Run();
}

// The toggle state lives in the settings page, so it can only be read via JS.
// Poll with a deadline so a missed state change fails instead of hanging.
void WaitForExtensionToggled(content::WebContents* web_contents, bool toggled) {
  const base::TimeTicks deadline =
      base::TimeTicks::Now() + TestTimeouts::action_max_timeout();
  while (IsExtensionToggled(web_contents) != toggled) {
    if (base::TimeTicks::Now() >= deadline) {
      FAIL() << "Timeout waiting for extension toggle to become " << toggled;
    }
    NonBlockingDelay(base::Milliseconds(10));
  }
}

std::string GupdateResponse() {
  // For NoScript.
  return R"json(
    {
      "gupdate": {
        "app": [
          {
            "appid": "bgkmgpgeempochogfoddiobpbhdfgkdi",
            "updatecheck": {
              "codebase": "https://a.test/manifest_v2/bgkmgpgeempochogfoddiobpbhdfgkdi.crx"
            }
          }
        ]
      }
    }
  )json";
}

}  // namespace

class BraveExtensionsManifestV2BrowserTest : public InProcessBrowserTest {
 public:
  BraveExtensionsManifestV2BrowserTest() {
    feature_list_.InitAndEnableFeature(
        extensions_mv2::features::kExtensionsManifestV2);
    BraveSettingsUI::ShouldExposeElementsForTesting() = true;
  }

  ~BraveExtensionsManifestV2BrowserTest() override {
    BraveSettingsUI::ShouldExposeElementsForTesting() = false;
  }

  void SimulateInstall() {
    scoped_refptr<const extensions::Extension> extension(
        extensions::ExtensionBuilder("extension").SetID(kExtensionId).Build());
    extensions::ExtensionRegistrar::Get(browser()->GetProfile())
        ->AddExtension(extension);
  }

  void EnableExtension(bool enable) {
    if (enable) {
      extensions::ExtensionRegistrar::Get(browser()->GetProfile())
          ->EnableExtension(kExtensionId);
    } else {
      extensions::ExtensionRegistrar::Get(browser()->GetProfile())
          ->DisableExtension(kExtensionId,
                             {extensions::disable_reason::DISABLE_USER_ACTION});
    }
  }

  bool IsExtensionEnabled() {
    return extensions::ExtensionRegistry::Get(browser()->GetProfile())
        ->enabled_extensions()
        .Contains(kExtensionId);
  }

  bool IsExtensionInstalled() {
    return extensions::ExtensionRegistry::Get(browser()->GetProfile())
        ->GetInstalledExtension(kExtensionId);
  }

  void WaitExtensionToggled(bool toggled) {
    WaitForExtensionToggled(
        browser()->tab_strip_model()->GetActiveWebContents(), toggled);
  }

  void WaitExtensionInstalled() {
    ASSERT_TRUE(base::test::RunUntil([&]() { return IsExtensionInstalled(); }));
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(BraveExtensionsManifestV2BrowserTest, InstallFail) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("brave://settings/extensions/v2")));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  content::WebContentsConsoleObserver console_observer(web_contents);
  console_observer.SetPattern("Failed to download extension manifest.");
  ASSERT_TRUE(ClickExtensionToggle(web_contents));
  ASSERT_TRUE(console_observer.Wait());

  WaitForExtensionToggled(web_contents, false);
  EXPECT_TRUE(IsExtensionToggleEnabled(web_contents));
}

IN_PROC_BROWSER_TEST_F(BraveExtensionsManifestV2BrowserTest,
                       InstallDisableEnableUninstall) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("brave://settings/extensions/v2")));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_FALSE(IsExtensionToggled(web_contents));
  EXPECT_TRUE(IsExtensionToggleEnabled(web_contents));

  SimulateInstall();
  WaitExtensionToggled(true);
  {
    // toggle extension disabled->enabled->disabled
    EnableExtension(false);
    WaitExtensionToggled(false);

    EXPECT_TRUE(IsExtensionInstalled());

    EnableExtension(true);
    WaitExtensionToggled(true);
    EXPECT_TRUE(IsExtensionInstalled());

    EnableExtension(false);
    WaitExtensionToggled(false);
  }

  // enable from settings.
  ASSERT_TRUE(ClickExtensionToggle(web_contents));
  WaitExtensionToggled(true);
  EXPECT_TRUE(IsExtensionInstalled());
  EXPECT_TRUE(IsExtensionEnabled());

  // disabled from settings.
  ASSERT_TRUE(ClickExtensionToggle(web_contents));
  WaitExtensionToggled(false);
  EXPECT_TRUE(IsExtensionInstalled());
  EXPECT_FALSE(IsExtensionEnabled());

  // remove from settings.
  ASSERT_TRUE(ClickExtensionRemove(web_contents));
  EXPECT_FALSE(IsExtensionInstalled());
  EXPECT_FALSE(IsExtensionEnabled());
}

class BraveExtensionsManifestV2InstallerBrowserTest
    : public BraveExtensionsManifestV2BrowserTest {
 public:
  BraveExtensionsManifestV2InstallerBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  ~BraveExtensionsManifestV2InstallerBrowserTest() override = default;

  void SetUp() override {
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    ASSERT_TRUE(https_server_.InitializeAndListen());

    extensions::ChromeContentVerifierDelegate::SetDefaultModeForTesting(
        extensions::ChromeContentVerifierDelegate::VerifyInfo::Mode::
            ENFORCE_STRICT);
    BraveExtensionsManifestV2BrowserTest::SetUp();
  }

  void SetUpOnMainThread() override {
    host_resolver()->AddRule("*", "127.0.0.1");

    auto get_extension = [](const net::test_server::HttpRequest& request)
        -> std::unique_ptr<net::test_server::HttpResponse> {
      if (request.GetURL().path() != "/extensions") {
        return nullptr;
      }

      auto http_response =
          std::make_unique<net::test_server::BasicHttpResponse>();
      http_response->set_code(net::HTTP_OK);
      http_response->set_content(GupdateResponse());
      return http_response;
    };

    https_server_.RegisterDefaultHandler(base::BindRepeating(get_extension));
    https_server_.ServeFilesFromDirectory(
        base::PathService::CheckedGet(brave::DIR_TEST_DATA));
    https_server_.StartAcceptingConnections();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    BraveExtensionsManifestV2BrowserTest::SetUpCommandLine(command_line);
    command_line->RemoveSwitch(switches::kComponentUpdater);
    command_line->AppendSwitchASCII(switches::kComponentUpdater,
                                    "url-source=https://a.test/extensions");
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        "MAP a.test:443 " + https_server_.host_port_pair().ToString());
  }

  void TearDown() override {
    extensions::ChromeContentVerifierDelegate::SetDefaultModeForTesting(
        std::nullopt);
    BraveExtensionsManifestV2BrowserTest::TearDown();
  }

 protected:
  net::EmbeddedTestServer https_server_;
};

IN_PROC_BROWSER_TEST_F(BraveExtensionsManifestV2InstallerBrowserTest,
                       InstallExtension) {
  extensions::ScopedInstallVerifierBypassForTest scoped_install_verifier{
      extensions::ScopedInstallVerifierBypassForTest::kForceOn};

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("brave://settings/extensions/v2")));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_FALSE(IsExtensionToggled(web_contents));
  EXPECT_TRUE(IsExtensionToggleEnabled(web_contents));

  extensions::ScopedTestDialogAutoConfirm confirm(
      extensions::ScopedTestDialogAutoConfirm::ACCEPT);

  // enable from settings.
  ASSERT_TRUE(ClickExtensionToggle(web_contents));

  WaitExtensionToggled(true);
  WaitExtensionInstalled();

  EXPECT_TRUE(IsExtensionInstalled());
  EXPECT_TRUE(IsExtensionEnabled());
}

IN_PROC_BROWSER_TEST_F(BraveExtensionsManifestV2InstallerBrowserTest,
                       InstallCancelExtension) {
  extensions::ScopedInstallVerifierBypassForTest scoped_install_verifier{
      extensions::ScopedInstallVerifierBypassForTest::kForceOn};

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("brave://settings/extensions/v2")));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_FALSE(IsExtensionToggled(web_contents));
  EXPECT_TRUE(IsExtensionToggleEnabled(web_contents));

  extensions::ScopedTestDialogAutoConfirm confirm(
      extensions::ScopedTestDialogAutoConfirm::CANCEL);

  // enable from settings.
  ASSERT_TRUE(ClickExtensionToggle(web_contents));

  WaitExtensionToggled(false);
  EXPECT_FALSE(IsExtensionInstalled());
  EXPECT_FALSE(IsExtensionEnabled());

  auto* extension =
      extensions::ExtensionRegistry::Get(browser()->GetProfile())
          ->GetExtensionById(kExtensionId,
                             extensions::ExtensionRegistry::EVERYTHING);
  EXPECT_FALSE(extension);
}

IN_PROC_BROWSER_TEST_F(BraveExtensionsManifestV2InstallerBrowserTest,
                       ExtensionWorks) {
  base::ScopedAllowBlockingForTesting allow_blocking;
  extensions::ScopedTestMV2Enabler mv2_enabler;

  constexpr char kTestExtension[] =
      "eedcldngdlcmkjdcdlffmjhpbfdcmkce";  // test/data/manifest_v2

  base::FilePath test_extension =
      base::PathService::CheckedGet(brave::DIR_TEST_DATA);
  test_extension = test_extension.AppendASCII(
      "manifest_v2/eedcldngdlcmkjdcdlffmjhpbfdcmkce.crx");

  auto installer =
      extensions::CrxInstaller::CreateSilent(browser()->GetProfile());
  installer->set_allow_silent_install(true);
  installer->set_is_gallery_install(true);

  base::test::TestFuture<std::optional<extensions::CrxInstallError>> future;
  installer->AddInstallerCallback(
      future.GetCallback<const std::optional<extensions::CrxInstallError>&>());

  ui_test_utils::TabAddedWaiter tab_waiter(browser());

  extensions::CRXFileInfo crx;
  crx.path = test_extension;
  crx.required_format = crx_file::VerifierFormat::CRX3;
  installer->InstallCrxFile(crx);

  EXPECT_FALSE(future.Get().has_value());

  content::WebContents* web_contents = tab_waiter.Wait();
  content::WaitForLoadStop(web_contents);
  EXPECT_EQ(u"Extension v2", web_contents->GetTitle());

  const auto* extension =
      extensions::ExtensionRegistry::Get(browser()->GetProfile())
          ->GetInstalledExtension(kTestExtension);
  EXPECT_TRUE(extension->from_webstore());
  EXPECT_TRUE(base::PathExists(extension->path()
                                   .AppendASCII("_metadata")
                                   .AppendASCII("verified_contents.json")));
  EXPECT_TRUE(base::PathExists(extension->path()
                                   .AppendASCII("_metadata")
                                   .AppendASCII("computed_hashes.json")));
}

class BraveExtensionsManifestV2ReplaceBrowserTest
    : public BraveExtensionsManifestV2InstallerBrowserTest {
 public:
  BraveExtensionsManifestV2ReplaceBrowserTest() {
    feature_list_.InitAndEnableFeatureWithParameters(
        extensions_mv2::features::kExtensionsManifestV2,
        {{extensions_mv2::features::kBackupSettings.name, "true"},
         {extensions_mv2::features::kImportSettingsOnInstall.name, "true"},
         {extensions_mv2::features::kAutoInstallBraveHosted.name, "true"}});
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(BraveExtensionsManifestV2ReplaceBrowserTest,
                       AutoReplaceWithBraveHosted) {
  auto extension =
      extensions::ExtensionBuilder("test")
          .SetManifestVersion(2)
          .SetID(extensions_mv2::kWebStoreNoScriptId)
          .AddFlags(extensions::Extension::FROM_WEBSTORE)
          .SetLocation(extensions::mojom::ManifestLocation::kExternalPolicy)
          .Build();

  auto* registrar =
      extensions::ExtensionRegistrar::Get(browser()->GetProfile());
  registrar->AddExtension(extension);
  extensions::ExtensionRegistry::Get(browser()->GetProfile())
      ->TriggerOnInstalled(extension.get(), false);
  registrar->DisableExtension(
      extensions_mv2::kWebStoreNoScriptId,
      {extensions::disable_reason::DISABLE_UNSUPPORTED_MANIFEST_VERSION});
  WaitExtensionInstalled();

  auto* registry = extensions::ExtensionRegistry::Get(browser()->GetProfile());
  EXPECT_FALSE(
      registry->GetInstalledExtension(extensions_mv2::kWebStoreNoScriptId));
  EXPECT_TRUE(registry->GetInstalledExtension(extensions_mv2::kNoScriptId));
}
