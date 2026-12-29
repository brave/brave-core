/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/misc_metrics/web3_metrics.h"

#include <string_view>

#include "base/path_service.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"

namespace misc_metrics {

namespace {

// Only the proxy defines `window.web3`, as an accessor.
constexpr char kHasProxy[] =
    "!!Object.getOwnPropertyDescriptor(window, 'web3')?.get";

// Removes a same-origin iframe from a page microtask that is pending while the
// web3 providers and proxy are installed into it. The microtask comes from a
// getter for `Array`, which the safe builtins setup reads, on a window that the
// iframe's next document reuses. The iframe starts without allow-scripts, so
// nothing is installed until that document, which it navigates to by setting
// attribute $1 to $2. Resolves with the number of times the getter ran, once
// the iframe is removed or has loaded.
constexpr char kRemoveFrameByMicrotaskDuringInstall[] = R"(
  new Promise((resolve) => {
    let runs = 0;
    const f = document.createElement('iframe');
    f.sandbox = 'allow-same-origin';
    f.src = location.href;
    document.body.appendChild(f);
    const array = f.contentWindow.Array;
    Object.defineProperty(f.contentWindow, 'Array', {
      get() {
        ++runs;
        Promise.resolve().then(() => {
          f.remove();
          resolve(runs);
        });
        return array;
      }
    });
    f.onload = () => resolve(runs);
    f.sandbox = 'allow-same-origin allow-scripts';
    f[$1] = $2;
  }))";

}  // namespace

class Web3MetricsBrowserTest : public PlatformBrowserTest {
 public:
  Web3MetricsBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}
  ~Web3MetricsBrowserTest() override = default;

  void SetUpCommandLine(base::CommandLine* command_line) override {
    PlatformBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    PlatformBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    PlatformBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();

    // The proxy is only injected while a wallet provider is installed, which
    // itself requires a created wallet.
    auto* keyring_service =
        brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
            chrome_test_utils::GetProfile(this))
            ->keyring_service();
    ASSERT_TRUE(keyring_service->RestoreWalletSync(
        brave_wallet::kMnemonicScarePiece, brave_wallet::kTestWalletPassword,
        false));

    base::FilePath test_data_dir;
    base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir);
    https_server_.ServeFilesFromDirectory(test_data_dir);
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(https_server_.Start());
  }

  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  content::RenderFrameHost* primary_main_frame() {
    return web_contents()->GetPrimaryMainFrame();
  }

  void WaitForDappVisits(int count) {
    ASSERT_TRUE(base::test::RunUntil([this, count]() {
      return histogram_tester_.GetBucketCount(kWeb3DappVisitHistogramName, 1) ==
             count;
    }));
  }

  // Runs kRemoveFrameByMicrotaskDuringInstall in the main frame, navigating
  // the iframe by setting `attribute` to `value`, and checks that the getter
  // ran and the renderer survived.
  void RemoveFrameByMicrotaskDuringInstall(std::string_view attribute,
                                           std::string_view value) {
    const content::EvalJsResult runs =
        content::EvalJs(primary_main_frame(),
                        content::JsReplace(kRemoveFrameByMicrotaskDuringInstall,
                                           attribute, value));
    ASSERT_TRUE(runs.is_int()) << runs;
    EXPECT_GE(runs.ExtractInt(), 1);
    // The renderer survived the install.
    EXPECT_EQ(2, content::EvalJs(primary_main_frame(), "1 + 1"));
  }

 protected:
  base::HistogramTester histogram_tester_;
  content::ContentMockCertVerifier mock_cert_verifier_;
  net::EmbeddedTestServer https_server_;
};

// Dispatching an EIP-6963 provider discovery request is reported.
IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest, RequestProviderReported) {
  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     https_server_.GetURL("/simple.html")));

  histogram_tester_.ExpectTotalCount(kWeb3DappVisitHistogramName, 0);

  ASSERT_TRUE(content::ExecJs(
      primary_main_frame(),
      "window.dispatchEvent(new Event('eip6963:requestProvider'));"));

  WaitForDappVisits(2);
}

// Accessing a provider that the page itself installed is reported.
IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest, ProviderAccessReported) {
  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     https_server_.GetURL("/simple.html")));

  histogram_tester_.ExpectTotalCount(kWeb3DappVisitHistogramName, 0);

  // Assign a provider (routes through the injected setter) and then call a
  // method on it. Only reading `.request` fires the proxy `get` trap; the
  // returned function is not wrapped, so invoking it records nothing.
  ASSERT_TRUE(content::ExecJs(primary_main_frame(),
                              "window.ethereum = { request: () => 42 };"
                              "window.ethereum.request();"));

  WaitForDappVisits(1);
}

// With no wallet the proxy isn't installed, so the page keeps a plain
// assignable `window.ethereum`.
IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest, NoWalletNotInstrumented) {
  auto* keyring_service =
      brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
          chrome_test_utils::GetProfile(this))
          ->keyring_service();
  keyring_service->Reset(false);

  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     https_server_.GetURL("/simple.html")));

  // The property is a plain own data property, not the proxy's accessor.
  EXPECT_TRUE(content::EvalJs(primary_main_frame(),
                              "window.ethereum = { request: () => 42 };"
                              "window.ethereum.request();"
                              "!Object.getOwnPropertyDescriptor("
                              "    window, 'ethereum').get")
                  .ExtractBool());
}

// Pages that never touch a web3 provider record nothing.
IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest, NoProviderUsageNotReported) {
  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     https_server_.GetURL("/simple.html")));

  // Run benign script that should never trigger the proxy.
  ASSERT_TRUE(content::ExecJs(primary_main_frame(), "1 + 1;"));

  // Then trigger a known interaction as a fence. Because both messages travel
  // on the same Web3Metrics pipe (same frame), FIFO ordering guarantees that
  // any erroneous sample from the benign script would already be counted by the
  // time this fence sample lands. Waiting for exactly the fence's sample count
  // proves the benign script contributed none.
  ASSERT_TRUE(content::ExecJs(
      primary_main_frame(),
      "window.dispatchEvent(new Event('eip6963:requestProvider'));"));
  WaitForDappVisits(2);
}

// The wallet providers are installed first and set up the safe builtins. The
// page's microtask must not run until the installs are done: removing the frame
// mid-install crashes the renderer.
IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest,
                       FrameRemovedByMicrotaskDuringInstall) {
  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     https_server_.GetURL("/simple.html")));
  RemoveFrameByMicrotaskDuringInstall(
      "src", https_server_.GetURL("/simple.html?2").spec());
}

// As FrameRemovedByMicrotaskDuringInstall, for a srcdoc iframe, which inherits
// the page's origin and whose document is parsed while its navigation commits,
// right after the install.
IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest,
                       SrcdocFrameRemovedByMicrotaskDuringInstall) {
  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     https_server_.GetURL("/simple.html")));
  RemoveFrameByMicrotaskDuringInstall("srcdoc", "<p>srcdoc</p>");
}

// A sandboxed iframe without allow-same-origin has an opaque origin, even
// though its URL is https.
IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest, NotInstalledInOpaqueOrigin) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(), https_server_.GetURL("a.test", "/iframe.html")));
  // Installed in the same-origin iframe before it's sandboxed.
  ASSERT_EQ(true,
            content::EvalJs(content::ChildFrameAt(primary_main_frame(), 0),
                            kHasProxy));

  ASSERT_TRUE(content::ExecJs(
      primary_main_frame(),
      "document.querySelector('iframe').sandbox = 'allow-scripts';"));
  ASSERT_TRUE(content::NavigateIframeToURL(
      web_contents(), "test",
      https_server_.GetURL("a.test", "/simple.html?sandboxed")));

  EXPECT_EQ(false,
            content::EvalJs(content::ChildFrameAt(primary_main_frame(), 0),
                            kHasProxy));
}

IN_PROC_BROWSER_TEST_F(Web3MetricsBrowserTest, NotInstalledInThirdPartyIframe) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(), https_server_.GetURL("a.test", "/iframe.html")));
  // Installed in the iframe while it's same-origin.
  ASSERT_EQ(true,
            content::EvalJs(content::ChildFrameAt(primary_main_frame(), 0),
                            kHasProxy));

  ASSERT_TRUE(content::NavigateIframeToURL(
      web_contents(), "test", https_server_.GetURL("b.test", "/simple.html")));

  EXPECT_EQ(false,
            content::EvalJs(content::ChildFrameAt(primary_main_frame(), 0),
                            kHasProxy));
}

// Only the Cardano provider is installed, which neither sets up the safe
// builtins nor runs page script, so the page's getter and microtask reach the
// web3 metrics install.
class Web3MetricsCardanoOnlyBrowserTest : public Web3MetricsBrowserTest {
 public:
  Web3MetricsCardanoOnlyBrowserTest() {
    scoped_feature_list_.InitAndEnableFeatureWithParameters(
        brave_wallet::features::kBraveWalletCardanoFeature,
        {{"cardano_dapp_support", "true"}});
  }

  void SetUpOnMainThread() override {
    Web3MetricsBrowserTest::SetUpOnMainThread();
    PrefService* prefs = chrome_test_utils::GetProfile(this)->GetPrefs();
    brave_wallet::SetDefaultEthereumWallet(
        prefs, brave_wallet::mojom::DefaultWallet::None);
    brave_wallet::SetDefaultSolanaWallet(
        prefs, brave_wallet::mojom::DefaultWallet::None);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// The page's microtask must not run until the proxy install is done, or it
// deletes the observer that is installing it.
IN_PROC_BROWSER_TEST_F(Web3MetricsCardanoOnlyBrowserTest,
                       FrameRemovedByMicrotaskDuringInstall) {
  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     https_server_.GetURL("/simple.html")));
  // Neither provider that sets up safe builtins is installed, but the proxy
  // is.
  ASSERT_EQ(true, content::EvalJs(
                      primary_main_frame(),
                      "!window.braveEthereum && !window.braveSolana && "
                      "!!Object.getOwnPropertyDescriptor(window, 'ethereum')"));

  RemoveFrameByMicrotaskDuringInstall(
      "src", https_server_.GetURL("/simple.html?2").spec());
}

}  // namespace misc_metrics
