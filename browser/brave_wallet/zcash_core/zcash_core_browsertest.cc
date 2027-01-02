// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_page_binding.h"
#include "brave/browser/ui/webui/brave_wallet/zcash_core/zcash_core_ui.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/content_browser_client.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/common/content_client.h"
#include "content/public/common/result_codes.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "ipc/constants.mojom.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/base/net_errors.h"
#include "net/cookies/site_for_cookies.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "services/network/public/cpp/features.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/public/mojom/web_transport.mojom.h"
#include "services/network/public/mojom/websocket.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

namespace {

// Must match kMockCallPrefix in zcash_core_page.ts.
constexpr char kMockCallPrefix[] = "zcash-core mock: ";

using MockCallFuture =
    base::test::TestFuture<const std::optional<std::string>&,
                           const std::optional<std::string>&>;

content::ContentBrowserClient* BrowserClient() {
  return content::GetContentClientForTesting()->browser();
}

// Fetches `url` through `frame`'s network factory, the one its renderer gets,
// and returns the net error.
int FetchFromFrame(content::RenderFrameHost* frame,
                   const GURL& url,
                   base::Location location = base::Location::Current()) {
  SCOPED_TRACE(location.ToString());
  mojo::Remote<network::mojom::URLLoaderFactory> factory;
  // The result is whether to bypass redirect checks, not success.
  frame->CreateNetworkServiceDefaultFactory(
      factory.BindNewPipeAndPassReceiver());
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->request_initiator = frame->GetLastCommittedOrigin();
  auto loader = network::SimpleURLLoader::Create(std::move(request),
                                                 TRAFFIC_ANNOTATION_FOR_TESTS);
  base::test::TestFuture<std::optional<std::string>> body;
  loader->DownloadToString(factory.get(), body.GetCallback(),
                           /*max_body_size=*/1024 * 1024);
  EXPECT_TRUE(body.Wait());
  return loader->NetError();
}

class WebSocketFailureRecorder
    : public network::mojom::WebSocketHandshakeClient {
 public:
  mojo::PendingRemote<network::mojom::WebSocketHandshakeClient> BindRemote() {
    return receiver_.BindNewPipeAndPassRemote();
  }

  int WaitForNetError() { return net_error_.Get(); }

 private:
  // network::mojom::WebSocketHandshakeClient:
  void OnOpeningHandshakeStarted(
      network::mojom::WebSocketHandshakeRequestPtr request) override {}
  void OnFailure(const std::string& message,
                 int32_t net_error,
                 int32_t response_code) override {
    net_error_.SetValue(net_error);
  }
  void OnConnectionEstablished(
      mojo::PendingRemote<network::mojom::WebSocket> socket,
      mojo::PendingReceiver<network::mojom::WebSocketClient> client_receiver,
      network::mojom::WebSocketHandshakeResponsePtr response,
      mojo::ScopedDataPipeConsumerHandle readable,
      mojo::ScopedDataPipeProducerHandle writable) override {
    ADD_FAILURE() << "WebSocket connected";
  }

  base::test::TestFuture<int> net_error_;
  mojo::Receiver<network::mojom::WebSocketHandshakeClient> receiver_{this};
};

}  // namespace

class ZCashCoreBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    client_ = std::make_unique<ZCashCoreClient>(
        std::make_unique<ZCashCoreHostController>());
  }

  void TearDownOnMainThread() override {
    client_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  ZCashCoreClient* client() { return client_.get(); }

  ZCashCoreHostController* HostController() {
    return static_cast<ZCashCoreHostController*>(
        client_->ReturnLauncherForTesting());
  }

  content::WebContents* host_web_contents() {
    return HostController()->GetWebContentsForTesting();
  }

  // Keeps the hidden page alive with a held call and returns its main frame.
  content::RenderFrameHost* LaunchAndHold(
      MockCallFuture& held,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    client()->PlaceholderCallForTesting(held.GetCallback());
    // A reply on the same pipe proves the page has loaded.
    MockCallFuture ready;
    client()->MockCall("ready", ready.GetCallback());
    EXPECT_TRUE(ready.Wait());
    EXPECT_TRUE(host_web_contents());
    return host_web_contents() ? host_web_contents()->GetPrimaryMainFrame()
                               : nullptr;
  }

 private:
  base::test::ScopedFeatureList feature_list_{
      network::features::kConnectionAllowlists};
  std::unique_ptr<ZCashCoreClient> client_;
};

// The client launches the hidden page, which answers the call.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest,
                       MockCall_LaunchesPageRepliesAndShutsDownWhenIdle) {
  MockCallFuture result;
  client()->MockCall("hello", result.GetCallback());

  EXPECT_EQ(result.Get<1>(), std::nullopt);
  EXPECT_EQ(result.Get<0>(), std::string(kMockCallPrefix) + "hello");
  EXPECT_FALSE(client()->IsBoundForTesting());
  EXPECT_FALSE(host_web_contents());
}

IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, RelaunchesAfterRendererKill) {
  MockCallFuture held;
  client()->PlaceholderCallForTesting(held.GetCallback());

  // A reply on the same pipe proves the page received the held call.
  MockCallFuture ready;
  client()->MockCall("ready", ready.GetCallback());
  ASSERT_TRUE(ready.Wait());
  ASSERT_EQ(ready.Get<0>(), std::string(kMockCallPrefix) + "ready");
  ASSERT_FALSE(held.IsReady());

  ASSERT_TRUE(host_web_contents());
  EXPECT_EQ(host_web_contents()->GetLastCommittedURL(),
            GURL(kUntrustedZCashCoreURL));
  auto* profile =
      Profile::FromBrowserContext(host_web_contents()->GetBrowserContext());
  ASSERT_TRUE(profile);
  EXPECT_TRUE(profile->IsGuestSession());
  EXPECT_TRUE(profile->IsPrimaryOTRProfile());

  auto* process = host_web_contents()->GetPrimaryMainFrame()->GetProcess();
  content::RenderProcessHostWatcher exit_watcher(
      process, content::RenderProcessHostWatcher::WATCH_FOR_PROCESS_EXIT);
  ASSERT_TRUE(process->Shutdown(content::RESULT_CODE_KILLED));
  ASSERT_TRUE(exit_watcher.Wait());
  ASSERT_TRUE(held.Wait());
  EXPECT_EQ(held.Get<0>(), std::nullopt);
  EXPECT_EQ(held.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_FALSE(client()->IsBoundForTesting());
  EXPECT_FALSE(host_web_contents());

  MockCallFuture retry;
  client()->MockCall("retry", retry.GetCallback());
  EXPECT_EQ(retry.Get<1>(), std::nullopt);
  EXPECT_EQ(retry.Get<0>(), std::string(kMockCallPrefix) + "retry");
}

// The page binds nothing outside the launcher's hidden WebContents.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, NotBoundInRegularTab) {
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(
      content::NavigateToURL(web_contents, GURL(kUntrustedZCashCoreURL)));
  EXPECT_FALSE(ZCashCorePageBinding::FromWebContents(web_contents));
  auto* web_ui = web_contents->GetWebUI();
  ASSERT_TRUE(web_ui);
  auto* ui = web_ui->GetController()->GetAs<UntrustedZCashCoreUI>();
  ASSERT_TRUE(ui);
  mojo::Remote<mojom::ZCashCoreHost> host;
  ui->BindInterface(host.BindNewPipeAndPassReceiver());
  host.FlushForTesting();
  EXPECT_FALSE(host.is_connected());
}

// The hidden page's network factory fails every request in the browser,
// before CSP or Connection-Allowlist come into play.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, NetworkFactoryBlocked) {
  const GURL url = embedded_test_server()->GetURL("a.com", "/title1.html");
  MockCallFuture held;
  auto* core_frame = LaunchAndHold(held);
  ASSERT_TRUE(core_frame);
  EXPECT_EQ(FetchFromFrame(core_frame, url), net::ERR_BLOCKED_BY_CLIENT);

  // A regular page's factory still reaches the network.
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(content::NavigateToURL(web_contents, url));
  EXPECT_EQ(FetchFromFrame(web_contents->GetPrimaryMainFrame(), url), net::OK);
}

IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, WebSocketBlocked) {
  MockCallFuture held;
  auto* core_frame = LaunchAndHold(held);
  ASSERT_TRUE(core_frame);
  ASSERT_TRUE(BrowserClient()->WillInterceptWebSocket(
      core_frame, core_frame->GetBrowserContext()));

  WebSocketFailureRecorder recorder;
  BrowserClient()->CreateWebSocketWithFrameId(
      core_frame,
      base::BindOnce(
          [](const GURL&, std::vector<network::mojom::HttpHeaderPtr>,
             mojo::PendingRemote<network::mojom::WebSocketHandshakeClient>,
             mojo::PendingRemote<
                 network::mojom::WebSocketAuthenticationHandler>,
             mojo::PendingRemote<network::mojom::TrustedHeaderClient>) {
            ADD_FAILURE() << "WebSocket reached the network";
          }),
      GURL("wss://a.com/"), net::SiteForCookies(), std::nullopt,
      recorder.BindRemote(), content::ContentBrowserClient::WebSocketOptions(),
      core_frame->GetProcess()->GetDeprecatedID(),
      core_frame->GetLastCommittedOrigin());
  EXPECT_EQ(recorder.WaitForNetError(), net::ERR_BLOCKED_BY_CLIENT);
}

IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, WebTransportBlocked) {
  base::test::TestFuture<
      mojo::PendingRemote<network::mojom::WebTransportHandshakeClient>,
      std::optional<network::mojom::WebTransportErrorPtr>>
      result;
  auto* process = chrome_test_utils::GetActiveWebContents(this)
                      ->GetPrimaryMainFrame()
                      ->GetProcess();
  BrowserClient()->WillCreateWebTransport(
      process->GetDeprecatedID(), IPC::mojom::kRoutingIdNone,
      GURL("https://a.com/"), url::Origin::Create(GURL(kUntrustedZCashCoreURL)),
      mojo::NullRemote(), result.GetCallback());
  auto [handshake_client, error] = result.Take();
  ASSERT_TRUE(error.has_value());
  ASSERT_TRUE(*error);
  EXPECT_EQ((*error)->net_error, net::ERR_BLOCKED_BY_CLIENT);
}

class ZCashCoreWithoutConnectionAllowlistsBrowserTest
    : public ZCashCoreBrowserTest {
 public:
  ZCashCoreWithoutConnectionAllowlistsBrowserTest() {
    feature_list_.InitAndDisableFeature(
        network::features::kConnectionAllowlists);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Without Connection-Allowlist the page is not launched, and calls fail at
// once rather than at the launch timeout.
IN_PROC_BROWSER_TEST_F(ZCashCoreWithoutConnectionAllowlistsBrowserTest,
                       RefusesToLaunch) {
  MockCallFuture result;
  client()->MockCall("hello", result.GetCallback());
  EXPECT_FALSE(host_web_contents());
  EXPECT_EQ(result.Get<0>(), std::nullopt);
  EXPECT_EQ(result.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_FALSE(host_web_contents());
}

}  // namespace brave_wallet
