// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The real chrome-untrusted://zcash-core/ page (stage И2 of
// wasm_ios_plan.md) in a WebState that is never put in a window: it binds
// ZCashCoreHost over MojoFacade and runs the wasm core in its Worker without
// SharedArrayBuffer.

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/sys_string_conversions.h"
#include "base/test/ios/wait_util.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "brave/components/zcash_core/resources/grit/zcash_core_generated_map.h"
#include "brave/ios/web/webui/brave_web_ui_ios_data_source.h"
#include "components/grit/brave_components_resources.h"
#include "ios/components/webui/web_ui_url_constants.h"
#include "ios/web/public/navigation/navigation_manager.h"
#include "ios/web/public/test/fakes/fake_web_client.h"
#include "ios/web/public/test/navigation_test_util.h"
#include "ios/web/public/test/web_test_with_web_state.h"
#include "ios/web/public/web_state.h"
#include "ios/web/public/webui/web_ui_ios.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "ios/web/public/webui/web_ui_ios_controller_factory.h"
#include "ios/web/public/webui/web_ui_ios_data_source.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "url/gurl.h"

using base::test::ios::kWaitForPageLoadTimeout;
using base::test::ios::WaitUntilConditionOrTimeout;

namespace web {

namespace {

namespace wallet_mojom = brave_wallet::mojom;

// Worker start includes compiling the wasm module.
constexpr base::TimeDelta kBindTimeout = base::Seconds(60);
constexpr base::TimeDelta kCallTimeout = base::Seconds(30);

class TestWebClient : public FakeWebClient {
 public:
  // FakeWebClient already registers kChromeUIUntrustedScheme.
  bool IsAppSpecificURL(const GURL& url) const override {
    return FakeWebClient::IsAppSpecificURL(url) ||
           url.SchemeIs(kChromeUIUntrustedScheme);
  }
};

// Stands in for the launcher's host: keeps what the page hands over.
class TestZCashCoreHost : public wallet_mojom::ZCashCoreHost {
 public:
  void Bind(mojo::PendingReceiver<wallet_mojom::ZCashCoreHost> receiver) {
    receivers_.Add(this, std::move(receiver));
  }

  void BindCore(mojo::PendingRemote<wallet_mojom::ZCashCore> core,
                mojo::PendingReceiver<wallet_mojom::ZCashShardStore>
                    shard_store) override {
    core_.Bind(std::move(core));
    shard_store_ = std::move(shard_store);
  }

  mojo::Remote<wallet_mojom::ZCashCore>& core() { return core_; }

 private:
  mojo::ReceiverSet<wallet_mojom::ZCashCoreHost> receivers_;
  mojo::Remote<wallet_mojom::ZCashCore> core_;
  // Unserved: tree calls have no storage channel on iOS yet.
  mojo::PendingReceiver<wallet_mojom::ZCashShardStore> shard_store_;
};

// The data source zcash_core_ui.cc sets up on desktop, CSP included, minus
// COOP/COEP (no effect in WKWebView).
class TestZCashCoreUI : public WebUIIOSController {
 public:
  TestZCashCoreUI(WebUIIOS* web_ui, const GURL& url, TestZCashCoreHost* host)
      : WebUIIOSController(web_ui, url.GetHost()), url_(url) {
    BraveWebUIIOSDataSource* source =
        BraveWebUIIOSDataSource::Create(url.GetHost());
    source->AddResourcePaths(kZcashCoreGenerated);
    source->SetDefaultResource(IDR_BRAVE_WALLET_ZCASH_CORE_HTML);
    source->EnableContentSecurityPolicyHeader();
    using Directive = network::mojom::CSPDirectiveName;
    source->OverrideContentSecurityPolicy(Directive::DefaultSrc,
                                          "default-src 'none';");
    source->OverrideContentSecurityPolicy(
        Directive::ScriptSrc,
        "script-src chrome-untrusted://resources 'self' 'wasm-unsafe-eval';");
    source->OverrideContentSecurityPolicy(Directive::WorkerSrc,
                                          "worker-src 'self';");
    source->OverrideContentSecurityPolicy(Directive::ConnectSrc,
                                          "connect-src 'self';");
    source->OverrideContentSecurityPolicy(Directive::BaseURI,
                                          "base-uri 'none';");
    source->OverrideContentSecurityPolicy(Directive::FormAction,
                                          "form-action 'none';");
    source->OverrideContentSecurityPolicy(Directive::TrustedTypes,
                                          "trusted-types zcash-core-worker;");
    WebState* web_state = web_ui->GetWebState();
    WebUIIOSDataSource::Add(web_state->GetBrowserState(), source);
    web_state->GetInterfaceBinderForMainFrame()->AddUntrustedInterface(
        url_,
        base::BindRepeating(&TestZCashCoreHost::Bind, base::Unretained(host)));
  }

  ~TestZCashCoreUI() override {
    web_ui()
        ->GetWebState()
        ->GetInterfaceBinderForMainFrame()
        ->RemoveUntrustedInterface(url_, wallet_mojom::ZCashCoreHost::Name_);
  }

 private:
  const GURL url_;
};

class TestZCashCoreUIFactory : public WebUIIOSControllerFactory {
 public:
  explicit TestZCashCoreUIFactory(TestZCashCoreHost* host) : host_(host) {}

  std::unique_ptr<WebUIIOSController> CreateWebUIIOSControllerForURL(
      WebUIIOS* web_ui,
      const GURL& url) const override {
    if (!url.SchemeIs(kChromeUIUntrustedScheme) ||
        url.host() != kUntrustedZCashCoreHost) {
      return nullptr;
    }
    return std::make_unique<TestZCashCoreUI>(web_ui, url, host_);
  }

  NSInteger GetErrorCodeForWebUIURL(const GURL& url) const override {
    return url.SchemeIs(kChromeUIUntrustedScheme) ? 0
                                                  : NSURLErrorUnsupportedURL;
  }

 private:
  raw_ptr<TestZCashCoreHost> host_;
};

}  // namespace

class ZCashCorePageTest : public WebTestWithWebState {
 protected:
  ZCashCorePageTest()
      : WebTestWithWebState(std::make_unique<TestWebClient>()) {}

  void SetUp() override {
    WebTestWithWebState::SetUp();
    factory_ = std::make_unique<TestZCashCoreUIFactory>(&host_);
    WebUIIOSControllerFactory::RegisterFactory(factory_.get());
  }

  void TearDown() override {
    WebUIIOSControllerFactory::DeregisterFactory(factory_.get());
    WebTestWithWebState::TearDown();
  }

  // Loads the page and waits until it bound the core.
  void LoadAndBind() {
    GURL url(base::StrCat(
        {kChromeUIUntrustedScheme, "://", kUntrustedZCashCoreHost, "/"}));
    test::LoadUrl(web_state(), url);
    web_state()->GetNavigationManager()->LoadIfNecessary();
    ASSERT_TRUE(WaitUntilConditionOrTimeout(kWaitForPageLoadTimeout,
                                            /*run_message_loop=*/true, ^{
                                              return !web_state()->IsLoading();
                                            }));
    ASSERT_EQ(url, web_state()->GetLastCommittedURL());
    ASSERT_TRUE(WaitUntilConditionOrTimeout(kBindTimeout,
                                            /*run_message_loop=*/true,
                                            ^{
                                              return host_.core().is_bound();
                                            }))
        << "page did not bind the core";
  }

  // Waits for `future` while pumping both the message loop and the NSRunLoop
  // WebKit replies on (TestFuture::Wait() only runs the former).
  template <typename Future>
  [[nodiscard]] bool WaitFor(Future& future) {
    return WaitUntilConditionOrTimeout(kCallTimeout,
                                       /*run_message_loop=*/true, ^{
                                         return future.IsReady();
                                       });
  }

  wallet_mojom::ZCashCore* core() { return host_.core().get(); }

  // Whether the core's wasm memory holds `bytes` (the page's probe), or
  // nullopt if the probe didn't answer.
  std::optional<bool> CoreMemoryContains(base::span<const uint8_t> bytes) {
    base::ListValue pattern;
    for (uint8_t byte : bytes) {
      pattern.Append(byte);
    }
    ExecuteJavaScript(base::SysUTF8ToNSString(base::StrCat(
        {"window.zcashProbe = undefined; "
         "zcashCoreMemoryContainsForTesting(",
         *base::WriteJson(pattern), ").then(v => window.zcashProbe = v)"})));
    __block id result = nil;
    if (!WaitUntilConditionOrTimeout(kCallTimeout,
                                     /*run_message_loop=*/true, ^{
                                       result = ExecuteJavaScript(
                                           @"window.zcashProbe");
                                       return result != nil;
                                     })) {
      return std::nullopt;
    }
    return [result boolValue];
  }

 private:
  TestZCashCoreHost host_;
  std::unique_ptr<TestZCashCoreUIFactory> factory_;
};

// The page binds over MojoFacade under its CSP and the fee comes from the
// wasm core in the Worker.
TEST_F(ZCashCorePageTest, CalculateFee) {
  ASSERT_NO_FATAL_FAILURE(LoadAndBind());
  auto shape = wallet_mojom::ZCashCoreFeeShape::New();
  shape->transparent_inputs = 1;
  shape->transparent_outputs = 1;
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  core()->CalculateFee(std::move(shape), fee.GetCallback());
  ASSERT_TRUE(WaitFor(fee));
  EXPECT_EQ(fee.Get<1>(), std::nullopt);
  // ZIP 317: two logical actions.
  EXPECT_EQ(fee.Get<0>(), 10000u);
}

// Without SharedArrayBuffer the core can't reach tree storage mid-call; the
// call fails instead of hanging (snapshot mode, stage И4, lifts this).
TEST_F(ZCashCorePageTest, TreeCallFailsWithoutChannel) {
  ASSERT_NO_FATAL_FAILURE(LoadAndBind());
  auto tree = wallet_mojom::ZCashCoreTreeId::New();
  tree->account_key = "account";
  tree->pool = wallet_mojom::ZCashCorePool::kOrchard;
  base::test::TestFuture<bool, const std::optional<std::string>&> truncate;
  core()->TreeTruncate(std::move(tree), 1, truncate.GetCallback());
  ASSERT_TRUE(WaitFor(truncate));
  ASSERT_TRUE(truncate.Get<1>());
  EXPECT_NE(truncate.Get<1>()->find("no storage channel"), std::string::npos)
      << *truncate.Get<1>();
}

// The seed goes as bytes over MojoFacade, the keys match zcash-test-vectors
// and the seed doesn't linger in the core's memory.
TEST_F(ZCashCorePageTest, DeriveOrchardAccountsFromBytes) {
  ASSERT_NO_FATAL_FAILURE(LoadAndBind());
  std::array<uint8_t, 32> seed;
  for (size_t i = 0; i < seed.size(); ++i) {
    seed[i] = static_cast<uint8_t>(i);
  }
  base::test::TestFuture<
      std::optional<std::vector<wallet_mojom::ZCashCoreOrchardAccountKeysPtr>>,
      const std::optional<std::string>&>
      keys;
  core()->DeriveOrchardAccounts(
      wallet_mojom::ZCashCoreSecret::NewBytes(base::ToVector(seed)),
      seed.size(), /*testnet=*/false, {0, 1}, keys.GetCallback());
  ASSERT_TRUE(WaitFor(keys));
  ASSERT_EQ(keys.Get<1>(), std::nullopt);
  const auto& accounts = keys.Get<0>();
  ASSERT_TRUE(accounts);
  ASSERT_EQ(accounts->size(), 2u);
  // zcash-test-vectors.
  EXPECT_EQ(base::HexEncodeLower(base::span(accounts->at(0)->fvk).first(12u)),
            "7648764a4567b7165410bc31");

  // Native derivation isn't linkable here; zcash_core_browsertest.cc checks
  // the same wasm derivation against it.
  for (uint32_t account : {0u, 1u}) {
    SCOPED_TRACE(account);
    const auto& derived = *accounts->at(account);
    EXPECT_EQ(derived.account, account);
    EXPECT_EQ(derived.fvk.size(), 96u);
    EXPECT_EQ(derived.spending_key.size(), 32u);
  }
  EXPECT_NE(accounts->at(0)->fvk, accounts->at(1)->fvk);

  // The probe works: it finds a message from the core's data segment.
  EXPECT_EQ(
      CoreMemoryContains(base::byte_span_from_cstring("secret too large")),
      true);
  EXPECT_EQ(CoreMemoryContains(seed), false) << "seed left in core memory";
}

}  // namespace web
