/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/renderer/js_ethereum_provider.h"

#include <memory>
#include <optional>
#include <string_view>

#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/path_service.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/wallet_data_files_installer.h"
#include "brave/components/brave_wallet/common/brave_wallet_types.h"
#include "brave/components/brave_wallet/renderer/v8_helper.h"
#include "brave/components/constants/brave_paths.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "content/public/test/render_view_test.h"
#include "extensions/buildflags/buildflags.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "third_party/blink/public/web/web_frame.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_EXTENSIONS)
#include "chrome/browser/extensions/extension_service.h"
#include "extensions/browser/extension_system.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_builder.h"
#endif  // BUILDFLAG(ENABLE_EXTENSIONS)

namespace {

constexpr char kTestEIP6963[] = R"(
    (async () => {
      try {
        let promise = new Promise((resolve) => {
          const listener = (event) => {
            window.removeEventListener("eip6963:announceProvider", listener);
            let is_brave_wallet = event.detail.info.name === "Brave Wallet" &&
                                  event.detail.provider.isBraveWallet === true;
            resolve(is_brave_wallet);
          }
          window.addEventListener("eip6963:announceProvider", listener);
          window.dispatchEvent(new Event("eip6963:requestProvider"));
        })
        return await promise;
      } catch (e) {
        return false;
      }
    })();)";

std::string NonWriteableScriptProperty(const std::string& property) {
  return absl::StrFormat(
      R"(window.ethereum.%s = "brave";
         !(window.ethereum.%s === "brave");)",
      property, property);
}

// Resolves with the provider's chain id once it equals `chain_id`. The check
// and the listener registration run in one JS task, so a change cannot slip
// between them. `connect` is needed too: the provider's first chain id lookup
// may already see the new chain, which suppresses the following `chainChanged`
// without emitting any event, so the `connect` that follows the document's
// load is what reports it.
std::string WaitForChainIdScript(const std::string& provider,
                                 const std::string& chain_id) {
  return absl::StrFormat(
      R"(new Promise((resolve) => {
           const expected = '%s';
           const provider = window.%s;
           if (provider.chainId === expected) {
             resolve(expected);
             return;
           }
           provider.on('chainChanged', (id) => {
             if (id === expected) {
               resolve(id);
             }
           });
           provider.on('connect', (info) => {
             if (info.chainId === expected) {
               resolve(info.chainId);
             }
           });
         }))",
      chain_id, provider);
}

std::string NonWriteableScriptMethod(const std::string& provider,
                                     const std::string& method) {
  return absl::StrFormat(
      R"(window.%s.%s = "brave";
         typeof window.%s.%s === "function";)",
      provider, method, provider, method);
}
}  // namespace

class JSEthereumProviderBrowserTest : public InProcessBrowserTest {
 public:
  JSEthereumProviderBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  ~JSEthereumProviderBrowserTest() override = default;

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  void SetUpOnMainThread() override {
    brave_wallet::SetDefaultEthereumWallet(
        browser()->GetProfile()->GetPrefs(),
        brave_wallet::mojom::DefaultWallet::BraveWallet);
    InProcessBrowserTest::SetUpOnMainThread();

    base::FilePath test_data_dir;
    base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir);
    https_server_.ServeFilesFromDirectory(test_data_dir);
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    // Map all hosts to localhost.
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(https_server_.Start());
    ASSERT_TRUE(test_server_handle_ =
                    embedded_test_server()->StartAndReturnHandle());

    // We need to prevent the wallet creation from being stuck waiting to
    // download a restrictions list that doesn't exist.
    brave_wallet::WalletDataFilesInstaller::GetInstance().Reset();
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  content::RenderFrameHost* primary_main_frame() {
    return web_contents()->GetPrimaryMainFrame();
  }

  void ReloadAndWaitForLoadStop() {
    chrome::Reload(browser(), ui::mojom::WindowOpenDisposition::kCurrentTab);
    ASSERT_TRUE(content::WaitForLoadStop(web_contents()));
  }

  brave_wallet::JsonRpcService* GetJsonRpcService() {
    return brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
               browser()->GetProfile())
        ->json_rpc_service();
  }
  brave_wallet::KeyringService* GetKeyringService() {
    return brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
               browser()->GetProfile())
        ->keyring_service();
  }

  // Providers are only injected once a wallet exists, so most tests here need
  // one before they navigate.
  void RestoreWallet() {
    ASSERT_TRUE(GetKeyringService()->RestoreWalletSync(
        brave_wallet::kMnemonicScarePiece, brave_wallet::kTestWalletPassword,
        false));
  }

 protected:
  net::test_server::EmbeddedTestServerHandle test_server_handle_;
  content::ContentMockCertVerifier mock_cert_verifier_;
  net::EmbeddedTestServer https_server_;
};

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, AttachOnReload) {
  RestoreWallet();
  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::None);
  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  std::string command = "window.ethereum.isMetaMask";
  EXPECT_THAT(content::EvalJs(primary_main_frame(), command),
              content::EvalJsResult::ErrorIs(
                  testing::HasSubstr("Cannot read properties of undefined")));
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWallet);
  ReloadAndWaitForLoadStop();

  auto result = content::EvalJs(primary_main_frame(), command);
  EXPECT_TRUE(result.is_ok());
  ASSERT_TRUE(result.ExtractBool());
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  // unable to overwrite
  std::string overwrite = "window.ethereum = ['test'];window.ethereum[0]";
  EXPECT_TRUE(content::EvalJs(primary_main_frame(), overwrite).is_ok());
  ASSERT_TRUE(content::EvalJs(primary_main_frame(), command).ExtractBool());
  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension);
  ReloadAndWaitForLoadStop();
  // overwrite successfully
  EXPECT_EQ(content::EvalJs(primary_main_frame(), overwrite).ExtractString(),
            "test");
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       DoNotAttachToChromePages) {
  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::None);
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("chrome://newtab/")));

  {
    std::string command = "window.ethereum.isMetaMask";
    EXPECT_THAT(content::EvalJs(primary_main_frame(), command,
                                content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                ISOLATED_WORLD_ID_TRANSLATE),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  {
    std::string command = "window.braveEthereum.isMetaMask";
    EXPECT_THAT(content::EvalJs(primary_main_frame(), command,
                                content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                ISOLATED_WORLD_ID_TRANSLATE),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWallet);
  ReloadAndWaitForLoadStop();

  {
    std::string command = "window.ethereum.isMetaMask";
    EXPECT_THAT(content::EvalJs(primary_main_frame(), command,
                                content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                ISOLATED_WORLD_ID_TRANSLATE),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  {
    std::string command = "window.braveEthereum.isMetaMask";
    EXPECT_THAT(content::EvalJs(primary_main_frame(), command,
                                content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                ISOLATED_WORLD_ID_TRANSLATE),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       DoNotAttachIfNoWalletCreated) {
  GetKeyringService()->Reset(false);

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension);

  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  // Neither the prefixed nor the unprefixed provider is injected before the
  // user has created a wallet.
  for (const char* command : {"window.ethereum.isBraveWallet",
                              "window.braveEthereum.isBraveWallet"}) {
    SCOPED_TRACE(command);
    EXPECT_THAT(content::EvalJs(primary_main_frame(), command),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, AttachIfWalletCreated) {
  GetKeyringService()->CreateWallet("password", base::DoNothing());

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension);

  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  {
    constexpr char kEvalIsBraveWallet[] = "window.ethereum.isBraveWallet";
    EXPECT_TRUE(content::EvalJs(primary_main_frame(), kEvalIsBraveWallet)
                    .ExtractBool());
  }

  {
    constexpr char kEvalIsBraveWallet[] = "window.braveEthereum.isBraveWallet";
    EXPECT_TRUE(content::EvalJs(primary_main_frame(), kEvalIsBraveWallet)
                    .ExtractBool());
  }

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       DoNotAttachIfDefaultWalletNone) {
  GetKeyringService()->CreateWallet("password", base::DoNothing());

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::None);

  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  {
    constexpr char kEvalIsBraveWallet[] = "window.ethereum.isBraveWallet";
    EXPECT_THAT(content::EvalJs(primary_main_frame(), kEvalIsBraveWallet),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  {
    constexpr char kEvalIsBraveWallet[] = "window.braveEthereum.isBraveWallet";
    EXPECT_THAT(content::EvalJs(primary_main_frame(), kEvalIsBraveWallet),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, EIP6369) {
  GetKeyringService()->CreateWallet("password", base::DoNothing());

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension);

  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  EXPECT_TRUE(
      content::EvalJs(primary_main_frame(), kTestEIP6963).ExtractBool());

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       EIP6369_MetaMaskAttached) {
  GetKeyringService()->CreateWallet("password", base::DoNothing());

  scoped_refptr<const extensions::Extension> extension(
      extensions::ExtensionBuilder("MetaMask")
          .SetID(brave_wallet::kMetamaskExtensionId)
          .Build());
  extensions::ExtensionRegistrar::Get(browser()->GetProfile())
      ->AddExtension(extension);

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension);

  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  constexpr char kEvalIsBraveWallet[] = "window.braveEthereum.isBraveWallet";
  EXPECT_TRUE(
      content::EvalJs(primary_main_frame(), kEvalIsBraveWallet).ExtractBool());

  EXPECT_TRUE(
      content::EvalJs(primary_main_frame(), kTestEIP6963).ExtractBool());

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

#if BUILDFLAG(ENABLE_EXTENSIONS)

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       DoNotAttachIfMetaMaskInstalled) {
  GetKeyringService()->CreateWallet("password", base::DoNothing());

  scoped_refptr<const extensions::Extension> extension(
      extensions::ExtensionBuilder("MetaMask")
          .SetID(brave_wallet::kMetamaskExtensionId)
          .Build());
  extensions::ExtensionRegistrar::Get(browser()->GetProfile())
      ->AddExtension(extension);

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension);

  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  // Check whether window.ethereum is not installed
  {
    std::string command = "window.ethereum.isBraveWallet";
    EXPECT_THAT(content::EvalJs(primary_main_frame(), command),
                content::EvalJsResult::ErrorIs(
                    testing::HasSubstr("Cannot read properties of undefined")));
  }

  // Check whether window.braveEthereum is installed
  {
    std::string command = "window.braveEthereum.isBraveWallet";
    EXPECT_EQ(base::Value(true),
              content::EvalJs(primary_main_frame(), command));
  }

  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}
#endif  // BUILDFLAG(ENABLE_EXTENSIONS)

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, NonWritable) {
  RestoreWallet();
  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  // window.ethereum.* (properties)
  for (const std::string& property : {"isBraveWallet", "_metamask", "chainId",
                                      "networkVersion", "selectedAddress"}) {
    SCOPED_TRACE(property);
    auto result = EvalJs(web_contents(), NonWriteableScriptProperty(property));
    EXPECT_EQ(base::Value(true), result) << result;
  }
  // window.ethereum.* (methods)
  // send should be writable because of
  // https://github.com/brave/brave-browser/issues/25078
  for (const std::string& method :
       {"on", "emit", "removeListener", "removeAllListeners", "request",
        "isConnected", "enable", "sendAsync"}) {
    SCOPED_TRACE(method);
    {
      auto result =
          EvalJs(web_contents(), NonWriteableScriptMethod("ethereum", method));
      EXPECT_EQ(base::Value(true), result) << result;
    }

    {
      auto result = EvalJs(web_contents(),
                           NonWriteableScriptMethod("braveEthereum", method));
      EXPECT_EQ(base::Value(true), result) << result;
    }
  }
  {
    auto result =
        EvalJs(web_contents(), NonWriteableScriptMethod("ethereum", "send"));
    EXPECT_EQ(base::Value(false), result) << result;
  }

  {
    auto result = EvalJs(web_contents(),
                         NonWriteableScriptMethod("braveEthereum", "send"));
    EXPECT_EQ(base::Value(false), result) << result;
  }

  // window._metamask.isUnlocked()
  {
    auto result =
        EvalJs(web_contents(),
               NonWriteableScriptMethod("ethereum._metamask", "isUnlocked"));
    EXPECT_EQ(base::Value(true), result) << result;
  }
}

// See https://github.com/brave/brave-browser/issues/22213 for details
IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, IsMetaMaskWritable) {
  RestoreWallet();
  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  std::string overwrite =
      "window.ethereum.isMetaMask = false;"
      "window.ethereum.isMetaMask";
  EXPECT_FALSE(content::EvalJs(primary_main_frame(), overwrite).ExtractBool());
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, NonConfigurable) {
  RestoreWallet();
  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWallet);
  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  std::string overwrite =
      R"(try {
         Object.defineProperty(window, 'ethereum', {
           writable: true,
         });
       } catch (e) {}
       window.ethereum = 42;
       typeof window.ethereum === 'object'
    )";
  EXPECT_TRUE(content::EvalJs(primary_main_frame(), overwrite).ExtractBool());
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       BraveEthereum_NonConfigurable) {
  RestoreWallet();
  brave_wallet::mojom::DefaultWallet non_configurable_states[] = {
      brave_wallet::mojom::DefaultWallet::BraveWallet,
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension};
  for (const auto& default_wallet : non_configurable_states) {
    brave_wallet::SetDefaultEthereumWallet(browser()->GetProfile()->GetPrefs(),
                                           default_wallet);
    const GURL url = https_server_.GetURL("/simple.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    std::string overwrite =
        R"(try {
           Object.defineProperty(window, 'braveEthereum', {
             writable: true,
           });
         } catch (e) {}
         window.braveEthereum = 42;
         typeof window.braveEthereum === 'object'
      )";
    EXPECT_TRUE(content::EvalJs(primary_main_frame(), overwrite).ExtractBool());
  }
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, OnlyWriteOwnProperty) {
  RestoreWallet();
  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWallet);
  const GURL url = https_server_.GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  const std::string get_chain_id = "window.ethereum.chainId";

  ASSERT_EQ(content::EvalJs(primary_main_frame(),
                            WaitForChainIdScript("ethereum", "0x1")),
            "0x1");

  ASSERT_TRUE(GetJsonRpcService()->SetNetwork(
      "0xaa36a7", brave_wallet::mojom::CoinType::ETH, std::nullopt));
  // The chain change reaches the renderer asynchronously, so wait for it.
  ASSERT_EQ(content::EvalJs(primary_main_frame(),
                            WaitForChainIdScript("ethereum", "0xaa36a7")),
            "0xaa36a7");
  EXPECT_EQ(content::EvalJs(primary_main_frame(), get_chain_id).ExtractString(),
            "0xaa36a7");

  brave_wallet::SetDefaultEthereumWallet(
      browser()->GetProfile()->GetPrefs(),
      brave_wallet::mojom::DefaultWallet::BraveWalletPreferExtension);
  ReloadAndWaitForLoadStop();
  ASSERT_EQ(content::EvalJs(
                primary_main_frame(),
                "window.ethereum = {chainId: '0x89'}; window.ethereum.chainId")
                .ExtractString(),
            "0x89");

  // 0x1 is used because 0x4 is not a known chain.
  ASSERT_TRUE(GetJsonRpcService()->SetNetwork(
      "0x1", brave_wallet::mojom::CoinType::ETH, std::nullopt));
  // Wait for the Brave provider to receive the chain change, then check that
  // the overwritten window.ethereum was left alone.
  ASSERT_EQ(content::EvalJs(primary_main_frame(),
                            WaitForChainIdScript("braveEthereum", "0x1")),
            "0x1");
  EXPECT_EQ(content::EvalJs(primary_main_frame(), get_chain_id).ExtractString(),
            "0x89");
}

// The provider's internals live in an isolated world, so the main world only
// has the facade's script functions.
IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, NoNativeCodeInMainWorld) {
  RestoreWallet();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("/simple.html")));

  EXPECT_EQ("", content::EvalJs(primary_main_frame(), R"(
      (() => {
        const provider = window.ethereum;
        const toString = Function.prototype.toString;
        const isNative = (f) => typeof f === 'function' &&
            toString.call(f).includes('[native code]');
        for (const name of Object.getOwnPropertyNames(provider)) {
          const d = Object.getOwnPropertyDescriptor(provider, name);
          if (isNative(d.value) || isNative(d.get) || isNative(d.set)) {
            return name;
          }
        }
        if (isNative(provider._metamask.isUnlocked)) {
          return 'isUnlocked';
        }
        return Object.getPrototypeOf(provider) === Object.prototype ?
            '' : 'prototype';
      })())"));
}

// The facade captures what it uses before page script runs, so changing
// builtins, prototypes and DOM methods afterwards doesn't affect it.
IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       WorksAfterPrototypePollution) {
  RestoreWallet();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("/simple.html")));
  ASSERT_EQ(content::EvalJs(primary_main_frame(),
                            WaitForChainIdScript("ethereum", "0x1")),
            "0x1");

  EXPECT_EQ("", content::EvalJs(primary_main_frame(), R"(
      (async () => {
        const provider = window.ethereum;
        const stringify = JSON.stringify;
        const apply = Reflect.apply;
        const isArray = Array.isArray;
        const listen = EventTarget.prototype.addEventListener;
        const dispatch = EventTarget.prototype.dispatchEvent;
        const define = Object.defineProperty;
        const poison = () => {
          throw new Error('page code ran');
        };
        // Resolving a promise with an array would run this.
        define(Array.prototype, 'then', {get: poison, configurable: true});
        define(MessageEvent.prototype, 'data', {get: poison});
        define(MessageEvent.prototype, 'source', {get: poison});
        Function.prototype.call = poison;
        Function.prototype.apply = poison;
        JSON.parse = poison;
        JSON.stringify = poison;
        String.prototype.startsWith = poison;
        Object.prototype.hasOwnProperty = poison;
        Object.getOwnPropertyDescriptor = poison;
        Object.setPrototypeOf = poison;
        Object.freeze = poison;
        Object.defineProperty = poison;
        Array.isArray = poison;
        window.postMessage = poison;
        EventTarget.prototype.addEventListener = poison;
        EventTarget.prototype.dispatchEvent = poison;
        window.CustomEvent = poison;
        window.Promise = poison;

        const failures = [];
        const check = (name, ok) => {
          if (!ok) {
            failures[failures.length] = name;
          }
        };
        const run = async (name, request, ok) => {
          try {
            check(name, ok(await request()));
          } catch (error) {
            check(name + ': ' + stringify(error), false);
          }
        };
        await run('web3_clientVersion',
                  () => provider.request({method: 'web3_clientVersion'}),
                  (result) => typeof result === 'string');
        await run('eth_accounts',
                  () => provider.request({method: 'eth_accounts'}),
                  (result) => isArray(result) && result.length === 0);
        await run('send', () => provider.send('eth_accounts'),
                  (result) => isArray(result.result));
        let announced = false;
        apply(listen, window, ['eip6963:announceProvider', (event) => {
          announced = event.detail.provider === provider;
        }]);
        apply(dispatch, window, [new Event('eip6963:requestProvider')]);
        check('announce', announced);
        check('chainId', provider.chainId === '0x1');
        check('isConnected', provider.isConnected());
        return failures.join();
      })())"));
}

// Request arguments are copied by reading them, so getters and Proxies, such as
// reactive state, work. Cycles become null, and a getter can make its own
// request.
IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, CopiesGettersAndProxies) {
  RestoreWallet();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("/simple.html")));

  EXPECT_EQ("", content::EvalJs(primary_main_frame(), R"(
      (async () => {
        const provider = window.ethereum;
        const failures = [];
        const run = async (name, request, ok) => {
          try {
            if (!ok(await request())) {
              failures.push(name);
            }
          } catch (error) {
            failures.push(name + ': ' + JSON.stringify(error));
          }
        };
        const isAccounts = (result) => Array.isArray(result);

        await run('proxy', () => provider.request(
                      new Proxy({method: 'eth_accounts', params: []}, {})),
                  isAccounts);
        const withGetter = {};
        Object.defineProperty(withGetter, 'method', {
          get: () => 'eth_accounts',
          enumerable: true,
        });
        await run('getter', () => provider.request(withGetter), isAccounts);
        await run('proxy params',
                  () => provider.send('eth_accounts', new Proxy([], {})),
                  (result) => isAccounts(result.result));
        const cyclic = {method: 'eth_accounts'};
        cyclic.self = cyclic;
        await run('cycle', () => provider.request(cyclic), isAccounts);
        let reentered;
        const reentering = {
          get method() {
            reentered = provider.request({method: 'eth_accounts'});
            return 'eth_accounts';
          },
        };
        await run('reentering', () => provider.request(reentering),
                  isAccounts);
        await run('reentered', () => reentered, isAccounts);
        return failures.join();
      })())"));
}

// The provider only takes requests that the window posted to itself, so other
// frames can't make requests on its behalf.
IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       IgnoresRequestsFromOtherFrames) {
  RestoreWallet();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("a.com", "/iframe.html")));
  ASSERT_TRUE(NavigateIframeToURL(
      web_contents(), "test", https_server_.GetURL("b.com", "/simple.html")));

  // Records the message that a request posts, and counts the responses to it.
  const std::string request = content::EvalJs(primary_main_frame(), R"(
          new Promise((resolve) => {
            window.responses = 0;
            let id;
            window.addEventListener('message', (event) => {
              if (typeof event.data !== 'string') {
                return;
              }
              if (event.data.startsWith('{"braveEthereumRequest":') &&
                  id === undefined) {
                id = JSON.parse(event.data).braveEthereumRequest.id;
                resolve(event.data);
              } else if (event.data.startsWith('{"braveEthereumUpdate":')) {
                const update = JSON.parse(event.data).braveEthereumUpdate;
                if (update.kind === 'response' && update.id === id) {
                  ++window.responses;
                }
              }
            });
            window.ethereum.request({method: 'eth_accounts'});
          }))")
                                  .ExtractString();

  // A later request is answered after any answer to the posted one.
  constexpr char kCountResponses[] = R"(
      window.posted
          .then(() => window.ethereum.request({method: 'eth_accounts'}))
          .then(() => window.responses))";

  // The same message from the child frame is ignored.
  ASSERT_TRUE(content::ExecJs(primary_main_frame(), R"(
      window.posted = new Promise((resolve) => {
        window.addEventListener('message', (event) => {
          if (event.data === 'done') {
            resolve();
          }
        });
      }))",
                              content::EXECUTE_SCRIPT_NO_RESOLVE_PROMISES));
  ASSERT_TRUE(
      content::ExecJs(ChildFrameAt(primary_main_frame(), 0),
                      content::JsReplace("parent.postMessage($1, '*');"
                                         "parent.postMessage('done', '*');",
                                         request)));
  EXPECT_EQ(1, content::EvalJs(primary_main_frame(), kCountResponses));

  // But the window can post it again itself.
  ASSERT_TRUE(
      content::ExecJs(primary_main_frame(),
                      content::JsReplace("window.postMessage($1, '/');"
                                         "window.posted = Promise.resolve();",
                                         request)));
  EXPECT_EQ(2, content::EvalJs(primary_main_frame(), kCountResponses));
}

// The synchronous properties are updated before the events that change them
// are emitted.
IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, PropertiesMatchEvents) {
  RestoreWallet();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("/simple.html")));
  ASSERT_EQ(content::EvalJs(primary_main_frame(),
                            WaitForChainIdScript("ethereum", "0x1")),
            "0x1");

  ASSERT_TRUE(content::ExecJs(primary_main_frame(), R"(
      window.chainChanged = new Promise((resolve) => {
        window.ethereum.on('chainChanged', (chainId) => {
          resolve([chainId, window.ethereum.chainId,
                   window.ethereum.networkVersion].join());
        });
      }))",
                              content::EXECUTE_SCRIPT_NO_RESOLVE_PROMISES));
  ASSERT_TRUE(GetJsonRpcService()->SetNetwork(
      "0xaa36a7", brave_wallet::mojom::CoinType::ETH, std::nullopt));
  EXPECT_EQ("0xaa36a7,0xaa36a7,11155111",
            content::EvalJs(primary_main_frame(), "window.chainChanged"));
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, Iframe3P) {
  RestoreWallet();
  constexpr char kEvalEthereumUndefined[] =
      R"(typeof window.ethereum === 'undefined')";

  GURL secure_top_url(https_server_.GetURL("a.com", "/iframe.html"));
  GURL insecure_top_url =
      embedded_test_server()->GetURL("a.com", "/iframe.html");
  GURL data_top_url = GURL(
      "data:text/html;,<html><body><iframe id='test'></iframe></body></html>");
  GURL iframe_url_3p(https_server_.GetURL("b.a.com", "/simple.html"));
  GURL iframe_url_1p(https_server_.GetURL("a.com", "/"));
  GURL data_simple_url = GURL("data:text/html;,<html><body></body></html>");

  const struct {
    std::string script;
    GURL top_url;
    GURL iframe_url;
  } ethereum_undefined_cases[] =
      {{// 3p iframe
        "", secure_top_url, iframe_url_3p},
       {// 1st party iframe with sandbox="allow-scripts"
        R"(
      document.querySelector('iframe').setAttribute('sandbox', 'allow-scripts');
      )",
        secure_top_url, iframe_url_1p},
       {// 3p iframe with sandbox="allow-scripts allow-same-origin"
        R"(
      document.querySelector('iframe')
          .setAttribute('sandbox', 'allow-scripts allow-same-origin');
      )",
        secure_top_url, iframe_url_3p},
       {// 3p iframe with insecure top level
        "", insecure_top_url, iframe_url_3p},
       {// 3p iframe with insecure top level (data URI)
        "", data_top_url, iframe_url_3p},
       {// insecure iframe
        "", secure_top_url, data_simple_url},
       {// insecure top level and insecure iframe
        "", data_top_url, data_simple_url}},
    ethereum_defined_cases[] = {
        {// 1st party iframe
         "", secure_top_url, iframe_url_1p},
        {// 1st party iframe sandbox="allow-scripts allow-same-origin"
         R"(
      document.querySelector('iframe')
          .setAttribute('sandbox', 'allow-scripts allow-same-origin');
      )",
         secure_top_url, iframe_url_1p}};

  for (auto& c : ethereum_undefined_cases) {
    SCOPED_TRACE(testing::Message() << c.script << c.top_url << c.iframe_url);
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), c.top_url));
    EXPECT_TRUE(content::ExecJs(primary_main_frame(), c.script));
    EXPECT_TRUE(NavigateIframeToURL(web_contents(), "test", c.iframe_url));
    EXPECT_TRUE(content::EvalJs(ChildFrameAt(primary_main_frame(), 0),
                                kEvalEthereumUndefined)
                    .ExtractBool());
  }
  for (auto& c : ethereum_defined_cases) {
    SCOPED_TRACE(testing::Message() << c.script << c.top_url << c.iframe_url);
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), c.top_url));
    EXPECT_TRUE(content::ExecJs(primary_main_frame(), c.script));
    EXPECT_TRUE(NavigateIframeToURL(web_contents(), "test", c.iframe_url));
    EXPECT_FALSE(content::EvalJs(ChildFrameAt(primary_main_frame(), 0),
                                 kEvalEthereumUndefined)
                     .ExtractBool());
  }
}

// Page script must not run while providers are installed: a getter on a
// property only they use can remove the frame in the middle of the navigation
// commit, which Blink doesn't expect and crashes the renderer. The getter is
// defined on the window of a sandboxed iframe without allow-scripts, then a
// same-origin navigation with allow-scripts reuses that window and installs the
// providers. Resolves with the number of times the getter ran.
IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest,
                       PageScriptDoesNotRunDuringInstall) {
  RestoreWallet();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("/simple.html")));
  // The providers touch these properties only if they get installed.
  ASSERT_TRUE(content::EvalJs(primary_main_frame(),
                              "!!window.braveEthereum && !!window.braveSolana")
                  .ExtractBool());

  for (const char* property : {"braveEthereum", "braveSolana"}) {
    SCOPED_TRACE(property);
    EXPECT_EQ(0,
              content::EvalJs(primary_main_frame(), absl::StrFormat(R"(
          new Promise((resolve) => {
            let runs = 0;
            const f = document.createElement('iframe');
            f.sandbox = 'allow-same-origin';
            f.src = location.href;
            document.body.appendChild(f);
            Object.defineProperty(f.contentWindow, '%s', {
              get() {
                ++runs;
                f.remove();
                return 1;
              }
            });
            f.onload = () => resolve(runs);
            f.sandbox = 'allow-same-origin allow-scripts';
            f.src = location.href + '?2';
          }))",
                                                                    property)));
    // The renderer must have survived the install.
    EXPECT_EQ(2, content::EvalJs(primary_main_frame(), "1 + 1"));
  }
}

IN_PROC_BROWSER_TEST_F(JSEthereumProviderBrowserTest, SecureContextOnly) {
  RestoreWallet();
  // Secure context HTTPS server
  GURL url = https_server_.GetURL("a.com", "/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  constexpr char kEvalEthereum[] = "typeof window.ethereum !== 'undefined'";
  EXPECT_TRUE(
      content::EvalJs(primary_main_frame(), kEvalEthereum).ExtractBool());

  // Insecure context
  url = embedded_test_server()->GetURL("a.com", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_FALSE(
      content::EvalJs(primary_main_frame(), kEvalEthereum).ExtractBool());

  // Secure context localhost HTTP
  url = embedded_test_server()->GetURL("localhost", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(
      content::EvalJs(primary_main_frame(), kEvalEthereum).ExtractBool());

  // Secure context 127.0.0.1 HTTP
  url = embedded_test_server()->GetURL("localhost", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(
      content::EvalJs(primary_main_frame(), kEvalEthereum).ExtractBool());
}

// The installer is called directly, not from DidCreateScriptContext(), so that
// a frame removed by the test doesn't also reach Blink code that doesn't expect
// it.
class EthereumFrameRemovalTest : public content::RenderViewTest {
 public:
  void SetUp() override {
    content::RenderViewTest::SetUp();
    LoadHTMLWithUrlOverride(
        R"(<html><body><iframe id="child"></iframe></body></html>)",
        "https://example.test");
    blink::WebFrame* child = GetMainFrame()->FirstChild();
    ASSERT_TRUE(child);
    lifetime_observer_ =
        std::make_unique<brave_wallet::RenderFrameLifetimeObserver>(
            content::RenderFrame::FromWebFrame(child->ToWebLocalFrame()));
  }

  void TearDown() override {
    lifetime_observer_.reset();
    content::RenderViewTest::TearDown();
  }

 protected:
  // Makes `property` of the child's window a getter that removes the child,
  // installs, and checks that the getter didn't run.
  void ExpectInstallDoesNotRunGetter(std::string_view property) {
    ExecuteJavaScriptForTests(absl::StrFormat(
        R"((() => {
          const f = document.getElementById('child');
          window.getterRuns = 0;
          Object.defineProperty(f.contentWindow, '%s', {
            get() { ++window.getterRuns; f.remove(); }
          });
        })())",
        property));
    base::WeakPtr<content::RenderFrame> frame =
        lifetime_observer_->GetWeakPtr();
    ASSERT_TRUE(frame.get());

    brave_wallet::JSEthereumProvider::Install(
        /*install_ethereum_provider=*/true,
        /*allow_overwrite_window_ethereum_provider=*/false,
        ISOLATED_WORLD_ID_BRAVE_WALLET, frame);

    EXPECT_NE(nullptr, frame.get());
    int runs = -1;
    ASSERT_TRUE(
        ExecuteJavaScriptAndReturnIntValue(u"window.getterRuns", &runs));
    EXPECT_EQ(0, runs);
  }

  std::unique_ptr<brave_wallet::RenderFrameLifetimeObserver> lifetime_observer_;
};

TEST_F(EthereumFrameRemovalTest, DoesNotRunBraveEthereumGetter) {
  ExpectInstallDoesNotRunGetter("braveEthereum");
}

TEST_F(EthereumFrameRemovalTest, DoesNotRunEthereumGetter) {
  ExpectInstallDoesNotRunGetter("ethereum");
}

// An installer that runs after another one that removed the frame is called
// with a frame that is already gone.
TEST_F(EthereumFrameRemovalTest, SkipsAFrameThatIsAlreadyGone) {
  base::WeakPtr<content::RenderFrame> frame = lifetime_observer_->GetWeakPtr();
  ASSERT_TRUE(frame.get());
  ExecuteJavaScriptForTests("document.getElementById('child').remove()");
  ASSERT_EQ(nullptr, frame.get());

  brave_wallet::JSEthereumProvider::Install(
      /*install_ethereum_provider=*/true,
      /*allow_overwrite_window_ethereum_provider=*/false,
      ISOLATED_WORLD_ID_BRAVE_WALLET, frame);
}
