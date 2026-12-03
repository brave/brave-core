/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/net/url_context.h"

#include <memory>
#include <optional>
#include <utility>

#include "brave/browser/brave_shields/brave_shields_web_contents_observer.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "chrome/test/base/testing_profile.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/content_browser_client.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "net/base/isolation_info.h"
#include "net/cookies/site_for_cookies.h"
#include "net/http/http_response_headers.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_request.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave {
namespace {

net::IsolationInfo MakeIsolationInfo(
    const url::Origin& top_frame_origin,
    net::IsolationInfo::RequestType request_type =
        net::IsolationInfo::RequestType::kOther) {
  return net::IsolationInfo::Create(
      request_type, top_frame_origin, top_frame_origin,
      net::SiteForCookies::FromOrigin(top_frame_origin));
}

std::unique_ptr<BraveRequestInfo> MakeRequestContext(
    const network::ResourceRequest& request,
    content::GlobalRenderFrameHostToken token,
    uint64_t identifier,
    content::BrowserContext* context,
    BraveRequestInfo* old_ctx,
    base::optional_ref<const url::Origin> original_initiator = std::nullopt,
    std::optional<content::ContentBrowserClient::URLLoaderFactoryType> type =
        std::nullopt,
    base::optional_ref<const url::Origin> factory_initiator = std::nullopt,
    base::optional_ref<const net::IsolationInfo> factory_info = std::nullopt) {
  return BraveRequestInfo::MakeCTX(
      request, token,
      brave_shields::ShieldsSettingsOrigin::ForRequest(request, token, type,
                                                       factory_info),
      identifier, context, old_ctx, original_initiator, type, factory_initiator,
      factory_info);
}

class BraveRequestInfoTest : public testing::Test {
 protected:
  // Builds a context for a request without a frame. A main frame navigation
  // always gets main frame isolation info, with `top_frame_origin` or the
  // request URL's origin as its top frame. Other requests get isolation info
  // only when `top_frame_origin` is given.
  std::unique_ptr<BraveRequestInfo> MakeCTX(
      const GURL& url,
      blink::mojom::ResourceType resource_type,
      std::optional<url::Origin> initiator = std::nullopt,
      std::optional<url::Origin> top_frame_origin = std::nullopt) {
    network::ResourceRequest request;
    request.url = url;
    request.resource_type = static_cast<int>(resource_type);
    request.request_initiator = std::move(initiator);
    const bool main_frame =
        resource_type == blink::mojom::ResourceType::kMainFrame;
    if (main_frame || top_frame_origin) {
      request.trusted_params = network::ResourceRequest::TrustedParams();
      request.trusted_params->isolation_info = MakeIsolationInfo(
          top_frame_origin.value_or(url::Origin::Create(url)),
          main_frame ? net::IsolationInfo::RequestType::kMainFrame
                     : net::IsolationInfo::RequestType::kOther);
    }
    return MakeRequestContext(request, content::GlobalRenderFrameHostToken(), 1,
                              &profile_, /*old_ctx=*/nullptr);
  }

  content::BrowserTaskEnvironment task_environment_;
  TestingProfile profile_;
};

TEST_F(BraveRequestInfoTest,
       UsesFactoryContextWhenWorkerRequestOmitsRequestContext) {
  TestingProfile profile;
  network::ResourceRequest request;
  request.url = GURL("https://worker.example/fetch");
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kXhr);
  ASSERT_FALSE(request.request_initiator);
  ASSERT_FALSE(request.trusted_params);

  const url::Origin factory_initiator =
      url::Origin::Create(GURL("https://worker-initiator.example"));
  const url::Origin factory_top_frame_origin =
      url::Origin::Create(GURL("https://top-frame.example"));
  const net::IsolationInfo factory_isolation_info =
      MakeIsolationInfo(factory_top_frame_origin);

  auto ctx = MakeRequestContext(
      request, content::GlobalRenderFrameHostToken(), 1, &profile,
      /*old_ctx=*/nullptr, /*original_request_initiator=*/std::nullopt,
      content::ContentBrowserClient::URLLoaderFactoryType::kWorkerSubResource,
      factory_initiator, factory_isolation_info);

  ASSERT_TRUE(ctx->request_initiator());
  EXPECT_EQ(factory_initiator, *ctx->request_initiator());
  EXPECT_EQ(factory_top_frame_origin.GetURL(), ctx->tab_origin());
  EXPECT_EQ(factory_top_frame_origin,
            ctx->first_party_origin_for_adblock_rules());
  EXPECT_EQ(ctx->network_anonymization_key(),
            factory_isolation_info.network_anonymization_key());
}

// The request intentionally omits both initiator sources available after
// construction so only the worker factory initiator can populate the context.
TEST_F(BraveRequestInfoTest, WorkerRequestFallsBackToFactoryInitiator) {
  TestingProfile profile;
  network::ResourceRequest request;
  request.url = GURL("https://worker.example/fetch");
  ASSERT_FALSE(request.request_initiator);

  const url::Origin factory_initiator =
      url::Origin::Create(GURL("https://factory-initiator.example"));

  auto ctx = MakeRequestContext(
      request, content::GlobalRenderFrameHostToken(), 1, &profile,
      /*old_ctx=*/nullptr, /*original_request_initiator=*/std::nullopt,
      content::ContentBrowserClient::URLLoaderFactoryType::kWorkerSubResource,
      factory_initiator);

  ASSERT_TRUE(ctx->request_initiator());
  EXPECT_EQ(factory_initiator, *ctx->request_initiator());
}

TEST_F(BraveRequestInfoTest, OriginalInitiatorOverridesRequestInitiator) {
  TestingProfile profile;
  const url::Origin original_request_initiator =
      url::Origin::Create(GURL("https://original-initiator.example"));
  network::ResourceRequest request;
  request.url = GURL("https://document.example/fetch");
  request.request_initiator =
      url::Origin::Create(GURL("https://request-initiator.example"));

  auto ctx = MakeRequestContext(
      request, content::GlobalRenderFrameHostToken(), 1, &profile,
      /*old_ctx=*/nullptr, original_request_initiator);

  ASSERT_TRUE(ctx->request_initiator()) << "Request URL: " << request.url;
  EXPECT_EQ(original_request_initiator, *ctx->request_initiator())
      << "Request URL: " << request.url
      << ", request initiator: " << *request.request_initiator;
}

TEST_F(BraveRequestInfoTest, RequestContextOverridesFactoryContext) {
  TestingProfile profile;
  const url::Origin request_initiator =
      url::Origin::Create(GURL("https://request-initiator.example"));
  const url::Origin request_top_frame_origin =
      url::Origin::Create(GURL("https://request-top-frame.example"));
  const url::Origin factory_initiator =
      url::Origin::Create(GURL("https://factory-initiator.example"));
  const url::Origin factory_top_frame_origin =
      url::Origin::Create(GURL("https://factory-top-frame.example"));

  network::ResourceRequest request;
  request.url = GURL("https://worker.example/fetch");
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kXhr);
  request.request_initiator = request_initiator;
  request.trusted_params = network::ResourceRequest::TrustedParams();
  request.trusted_params->isolation_info =
      MakeIsolationInfo(request_top_frame_origin);

  auto ctx = MakeRequestContext(
      request, content::GlobalRenderFrameHostToken(), 1, &profile,
      /*old_ctx=*/nullptr, /*original_request_initiator=*/std::nullopt,
      content::ContentBrowserClient::URLLoaderFactoryType::kWorkerSubResource,
      factory_initiator, MakeIsolationInfo(factory_top_frame_origin));

  ASSERT_TRUE(ctx->request_initiator());
  EXPECT_EQ(request_initiator, *ctx->request_initiator());
  EXPECT_EQ(request_top_frame_origin.GetURL(), ctx->tab_origin());
  EXPECT_EQ(request_top_frame_origin,
            ctx->first_party_origin_for_adblock_rules());
  EXPECT_EQ(ctx->network_anonymization_key(),
            request.trusted_params->isolation_info.network_anonymization_key());
}

TEST_F(BraveRequestInfoTest,
       NonWorkerFactoryTypeIgnoresFactoryContextFallback) {
  TestingProfile profile;
  network::ResourceRequest request;
  request.url = GURL("https://document.example/fetch");
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kXhr);
  ASSERT_FALSE(request.request_initiator);
  ASSERT_FALSE(request.trusted_params);

  const url::Origin factory_initiator =
      url::Origin::Create(GURL("https://factory-initiator.example"));
  const url::Origin factory_top_frame_origin =
      url::Origin::Create(GURL("https://factory-top-frame.example"));

  auto ctx = MakeRequestContext(
      request, content::GlobalRenderFrameHostToken(), 1, &profile,
      /*old_ctx=*/nullptr, /*original_request_initiator=*/std::nullopt,
      content::ContentBrowserClient::URLLoaderFactoryType::kDocumentSubResource,
      factory_initiator, MakeIsolationInfo(factory_top_frame_origin));

  EXPECT_FALSE(ctx->request_initiator());
  EXPECT_TRUE(ctx->tab_origin().is_empty());
  EXPECT_EQ(url::Origin::Create(request.url),
            ctx->first_party_origin_for_adblock_rules());
  EXPECT_TRUE(ctx->network_anonymization_key().IsEmpty());
}

TEST_F(BraveRequestInfoTest, FramelessRequestIgnoresInitiatorForTabOrigin) {
  TestingProfile profile;
  network::ResourceRequest request;
  request.url = GURL("wss://socket.example/socket");
  request.request_initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  ASSERT_FALSE(request.trusted_params);

  auto ctx = MakeRequestContext(request, content::GlobalRenderFrameHostToken(),
                                1, &profile,
                                /*old_ctx=*/nullptr);

  EXPECT_TRUE(ctx->tab_origin().is_empty());
}

TEST_F(BraveRequestInfoTest, FramelessRequestWithOpaqueTopFrameHasNoTabOrigin) {
  TestingProfile profile;
  network::ResourceRequest request;
  request.url = GURL("wss://socket.example/socket");
  request.request_initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  request.trusted_params = network::ResourceRequest::TrustedParams();
  request.trusted_params->isolation_info = MakeIsolationInfo(url::Origin());

  auto ctx = MakeRequestContext(request, content::GlobalRenderFrameHostToken(),
                                1, &profile,
                                /*old_ctx=*/nullptr);

  EXPECT_TRUE(ctx->tab_origin().is_empty());
}

// WebSocket handshakes don't set a resource type, so it defaults to
// `kMainFrame`, but they are not main frame navigations.
TEST_F(BraveRequestInfoTest, WebSocketIsNotMainFrameNavigation) {
  TestingProfile profile;
  const url::Origin initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  network::ResourceRequest request;
  request.url = GURL("wss://socket.example/socket");
  request.request_initiator = initiator;
  ASSERT_EQ(static_cast<int>(blink::mojom::ResourceType::kMainFrame),
            request.resource_type);
  ASSERT_FALSE(request.trusted_params);

  auto ctx = MakeRequestContext(request, content::GlobalRenderFrameHostToken(),
                                1, &profile,
                                /*old_ctx=*/nullptr);

  EXPECT_EQ(initiator, ctx->first_party_origin_for_adblock_rules());
}

// A service worker fetching a navigation request keeps the `kMainFrame`
// resource type, but uses the service worker's isolation info.
TEST_F(BraveRequestInfoTest, ServiceWorkerNavigationFetchUsesTopFrame) {
  TestingProfile profile;
  const url::Origin a_com = url::Origin::Create(GURL("https://a.com"));
  network::ResourceRequest request;
  request.url = GURL("https://b.com/page");
  request.request_initiator = a_com;
  request.resource_type =
      static_cast<int>(blink::mojom::ResourceType::kMainFrame);

  auto ctx = MakeRequestContext(
      request, content::GlobalRenderFrameHostToken(), 1, &profile,
      /*old_ctx=*/nullptr, /*original_request_initiator=*/std::nullopt,
      content::ContentBrowserClient::URLLoaderFactoryType::
          kServiceWorkerSubResource,
      a_com, MakeIsolationInfo(a_com));

  EXPECT_EQ(a_com, ctx->first_party_origin_for_adblock_rules());
}

// Opaque top frame origins are kept as is, so their precursor is not lost.
TEST_F(BraveRequestInfoTest, KeepsOpaqueTopFrameOrigin) {
  TestingProfile profile;
  const url::Origin a_com = url::Origin::Create(GURL("https://a.com"));
  const url::Origin sandboxed = a_com.DeriveNewOpaqueOrigin();
  network::ResourceRequest request;
  request.url = GURL("https://b.com/script.js");
  request.request_initiator = url::Origin::Create(GURL("https://b.com"));
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kScript);
  request.trusted_params = network::ResourceRequest::TrustedParams();
  request.trusted_params->isolation_info = MakeIsolationInfo(sandboxed);

  auto ctx = MakeRequestContext(request, content::GlobalRenderFrameHostToken(),
                                1, &profile,
                                /*old_ctx=*/nullptr);

  EXPECT_EQ(a_com, ctx->first_party_origin_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest, KeepsOpaqueTopFrameOriginWithoutPrecursor) {
  TestingProfile profile;
  const url::Origin opaque;
  network::ResourceRequest request;
  request.url = GURL("https://b.com/script.js");
  request.request_initiator = url::Origin::Create(GURL("https://b.com"));
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kScript);
  request.trusted_params = network::ResourceRequest::TrustedParams();
  request.trusted_params->isolation_info = MakeIsolationInfo(opaque);

  auto ctx = MakeRequestContext(request, content::GlobalRenderFrameHostToken(),
                                1, &profile,
                                /*old_ctx=*/nullptr);

  EXPECT_TRUE(ctx->first_party_origin_for_adblock_rules().opaque());
}

TEST_F(BraveRequestInfoTest, RequestInitiatorForAdblockRulesNoInitiator) {
  BraveRequestInfo ctx(GURL("https://example.com/script.js"));

  EXPECT_EQ(std::nullopt, ctx.request_initiator_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest, RequestInitiatorForAdblockRulesNonOpaque) {
  const url::Origin initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  BraveRequestInfo ctx(GURL("https://example.com/script.js"));
  ctx.set_request_initiator(initiator);

  EXPECT_EQ(initiator, ctx.request_initiator_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest, RequestInitiatorForAdblockRulesUsesPrecursor) {
  const url::Origin precursor =
      url::Origin::Create(GURL("https://initiator.example"));
  BraveRequestInfo ctx(GURL("https://example.com/script.js"));
  ctx.set_request_initiator(precursor.DeriveNewOpaqueOrigin());

  EXPECT_EQ(precursor, ctx.request_initiator_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest,
       RequestInitiatorForAdblockRulesOpaqueWithoutPrecursor) {
  const url::Origin opaque;
  BraveRequestInfo ctx(GURL("https://example.com/script.js"));
  ctx.set_request_initiator(opaque);

  EXPECT_EQ(opaque, ctx.request_initiator_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest, FirstPartyOriginForAdblockRulesMainFrame) {
  const GURL url("https://example.com/page");
  const url::Origin url_origin = url::Origin::Create(url);
  constexpr auto kMainFrame = blink::mojom::ResourceType::kMainFrame;

  EXPECT_EQ(url_origin,
            MakeCTX(url, kMainFrame)->first_party_origin_for_adblock_rules());

  // The initiator is ignored, even if it is opaque.
  EXPECT_EQ(url_origin,
            MakeCTX(url, kMainFrame,
                    url::Origin::Create(GURL("https://initiator.example")))
                ->first_party_origin_for_adblock_rules());
  EXPECT_EQ(url_origin, MakeCTX(url, kMainFrame, url::Origin())
                            ->first_party_origin_for_adblock_rules());

  // The isolation info's top frame origin is ignored.
  EXPECT_EQ(url_origin,
            MakeCTX(url, kMainFrame, std::nullopt,
                    url::Origin::Create(GURL("https://top-frame.example")))
                ->first_party_origin_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest,
       FirstPartyOriginForAdblockRulesOpaqueMainFrameUsesInitiator) {
  const url::Origin initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  auto ctx = MakeCTX(GURL("data:text/html,hello"),
                     blink::mojom::ResourceType::kMainFrame, initiator);

  EXPECT_EQ(initiator, ctx->first_party_origin_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest,
       FirstPartyOriginForAdblockRulesSubFrameUsesTopFrame) {
  const GURL url("https://example.com/frame");
  const url::Origin initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  const url::Origin top_frame_origin =
      url::Origin::Create(GURL("https://top-frame.example"));
  constexpr auto kSubFrame = blink::mojom::ResourceType::kSubFrame;

  // Falls back to the request URL without an initiator or top frame origin.
  EXPECT_EQ(url::Origin::Create(url),
            MakeCTX(url, kSubFrame)->first_party_origin_for_adblock_rules());

  // Falls back to the initiator without a top frame origin.
  EXPECT_EQ(initiator, MakeCTX(url, kSubFrame, initiator)
                           ->first_party_origin_for_adblock_rules());

  EXPECT_EQ(top_frame_origin,
            MakeCTX(url, kSubFrame, initiator, top_frame_origin)
                ->first_party_origin_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest,
       FirstPartyOriginForAdblockRulesSubresourceUsesTopFrame) {
  const url::Origin top_frame_origin =
      url::Origin::Create(GURL("https://a.com"));
  // A subresource of a b.com iframe embedded in a.com.
  auto ctx = MakeCTX(
      GURL("https://c.com/script.js"), blink::mojom::ResourceType::kScript,
      url::Origin::Create(GURL("https://b.com")), top_frame_origin);

  EXPECT_EQ(top_frame_origin, ctx->first_party_origin_for_adblock_rules());
}

// Sandboxed documents have an opaque origin, but Shields uses the origin it
// was derived from.
TEST_F(BraveRequestInfoTest,
       FirstPartyOriginForAdblockRulesSandboxedInitiator) {
  const url::Origin a_com = url::Origin::Create(GURL("https://a.com"));
  const url::Origin sandboxed = a_com.DeriveNewOpaqueOrigin();
  ASSERT_TRUE(sandboxed.opaque());

  EXPECT_EQ(a_com, MakeCTX(GURL("https://b.com/frame"),
                           blink::mojom::ResourceType::kSubFrame, sandboxed)
                       ->first_party_origin_for_adblock_rules());

  EXPECT_EQ(a_com, MakeCTX(GURL("https://a.com/script.js"),
                           blink::mojom::ResourceType::kScript, sandboxed)
                       ->first_party_origin_for_adblock_rules());

  // A main frame with an opaque request URL origin also uses the initiator's
  // precursor.
  EXPECT_EQ(a_com, MakeCTX(GURL("data:text/html,hello"),
                           blink::mojom::ResourceType::kMainFrame, sandboxed)
                       ->first_party_origin_for_adblock_rules());

  // A main frame with a regular request URL still ignores the initiator.
  EXPECT_EQ(url::Origin::Create(GURL("https://b.com")),
            MakeCTX(GURL("https://b.com/page"),
                    blink::mojom::ResourceType::kMainFrame, sandboxed)
                ->first_party_origin_for_adblock_rules());
}

TEST_F(BraveRequestInfoTest,
       FirstPartyOriginForAdblockRulesOpaqueWithoutPrecursor) {
  // An opaque origin without a precursor stays opaque.
  EXPECT_TRUE(MakeCTX(GURL("https://a.com/frame"),
                      blink::mojom::ResourceType::kSubFrame, url::Origin())
                  ->first_party_origin_for_adblock_rules()
                  .opaque());

  EXPECT_TRUE(MakeCTX(GURL("data:text/html,hello"),
                      blink::mojom::ResourceType::kMainFrame)
                  ->first_party_origin_for_adblock_rules()
                  .opaque());
}

class BraveRequestInfoFrameTest : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    brave_shields::BraveShieldsWebContentsObserver::CreateForWebContents(
        web_contents());
  }

  void CommitInheritedPage(const url::Origin& opener) {
    auto sandboxed = content::NavigationSimulator::CreateBrowserInitiated(
        opener.GetURL(), web_contents());
    sandboxed->SetResponseHeaders(net::HttpResponseHeaders::TryToCreate(
        "HTTP/1.1 200 OK\nContent-Security-Policy: sandbox allow-scripts\n"));
    sandboxed->Commit();
    auto navigation = content::NavigationSimulator::CreateRendererInitiated(
        GURL("about:blank"), main_rfh());
    navigation->SetInitiatorFrame(main_rfh());
    navigation->Commit();
    ASSERT_EQ(GURL("about:blank"), main_rfh()->GetLastCommittedURL());
    ASSERT_TRUE(main_rfh()->GetLastCommittedOrigin().opaque());
  }

  std::unique_ptr<BraveRequestInfo> MakeCTXForMainFrame(
      const url::Origin& top_frame_origin,
      net::IsolationInfo::RequestType request_type =
          net::IsolationInfo::RequestType::kMainFrame) {
    network::ResourceRequest request;
    request.url = GURL("https://request.example/fetch");
    request.resource_type = static_cast<int>(
        request_type == net::IsolationInfo::RequestType::kMainFrame
            ? blink::mojom::ResourceType::kMainFrame
            : blink::mojom::ResourceType::kScript);
    request.trusted_params = network::ResourceRequest::TrustedParams();
    request.trusted_params->isolation_info =
        MakeIsolationInfo(top_frame_origin, request_type);
    return MakeRequestContext(request, main_rfh()->GetGlobalFrameToken(), 1,
                              profile(), /*old_ctx=*/nullptr);
  }

  // Returns a child of the main frame that has committed `url`.
  content::RenderFrameHost* CommitChild(const GURL& url) {
    content::RenderFrameHost* child =
        content::RenderFrameHostTester::For(main_rfh())->AppendChild("child");
    return content::NavigationSimulator::NavigateAndCommitFromDocument(url,
                                                                       child);
  }

  // Makes a context for a script request from `render_frame_host` that has no
  // isolation info.
  std::unique_ptr<BraveRequestInfo> MakeCTXWithoutIsolationInfo(
      content::RenderFrameHost* render_frame_host) {
    network::ResourceRequest request;
    request.url = GURL("https://request.example/script.js");
    request.request_initiator = render_frame_host->GetLastCommittedOrigin();
    request.resource_type =
        static_cast<int>(blink::mojom::ResourceType::kScript);
    return MakeRequestContext(request, render_frame_host->GetGlobalFrameToken(),
                              1, profile(),
                              /*old_ctx=*/nullptr);
  }
};

// A fresh lookup against the current frame would now find the new page.
// Rebuilding a context for the original request must honor the owner's copy.
TEST_F(BraveRequestInfoFrameTest, RebuiltContextUsesSuppliedSnapshot) {
  network::ResourceRequest request;
  request.url = GURL("https://request.example/script.js");
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kScript);
  const GURL first("https://first.example/");
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             first);
  auto snapshot = brave_shields::ShieldsSettingsOrigin::ForRequest(
      request, main_rfh()->GetGlobalFrameToken());
  auto original =
      BraveRequestInfo::MakeCTX(request, main_rfh()->GetGlobalFrameToken(),
                                snapshot, 1, profile(), nullptr);
  const GURL second("https://second.example/");
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             second);
  auto token = main_rfh()->GetGlobalFrameToken();
  ASSERT_EQ(second,
            brave_shields::ShieldsSettingsOrigin::ForRequest(request, token)
                .GetURL());
  auto rebuilt = BraveRequestInfo::MakeCTX(request, token, snapshot, 1,
                                           profile(), original.get());
  EXPECT_EQ(first, rebuilt->tab_origin());
}

TEST_F(BraveRequestInfoFrameTest, RedirectOnlyReplacesMainFrameKey) {
  const GURL first("https://first.example/");
  const GURL second("https://second.example/");
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             first);
  const auto original =
      brave_shields::ShieldsSettingsOrigin::ForFrame(*main_rfh());
  network::ResourceRequest redirected;
  redirected.url = second;
  EXPECT_EQ(first, original.ForRedirect(redirected).GetURL());
  redirected.trusted_params.emplace();
  for (auto type : {net::IsolationInfo::RequestType::kOther,
                    net::IsolationInfo::RequestType::kSubFrame,
                    net::IsolationInfo::RequestType::kMainFrame}) {
    redirected.trusted_params->isolation_info =
        MakeIsolationInfo(url::Origin::Create(second), type);
    EXPECT_EQ(
        type == net::IsolationInfo::RequestType::kMainFrame ? second : first,
        original.ForRedirect(redirected).GetURL());
  }
}

TEST_F(BraveRequestInfoFrameTest, RedirectPreservesOrReplacesDefaultKey) {
  const auto site = url::Origin::Create(GURL("https://site.example"));
  const auto main = net::IsolationInfo::RequestType::kMainFrame;
  const auto defaults = brave_shields::ShieldsSettingsOrigin();
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             site.GetURL());
  const auto original =
      brave_shields::ShieldsSettingsOrigin::ForFrame(*main_rfh());
  network::ResourceRequest redirected;
  redirected.url = GURL("https://site.example/new");
  EXPECT_EQ(GURL(), defaults.ForRedirect(redirected).GetURL());
  redirected.trusted_params.emplace();
  for (auto type : {net::IsolationInfo::RequestType::kSubFrame,
                    net::IsolationInfo::RequestType::kOther}) {
    redirected.trusted_params->isolation_info = MakeIsolationInfo(site, type);
    EXPECT_EQ(GURL(), defaults.ForRedirect(redirected).GetURL());
  }
  redirected.trusted_params->isolation_info = MakeIsolationInfo(site, main);
  EXPECT_EQ(site.GetURL(), original.ForRedirect(redirected).GetURL());
  EXPECT_EQ(site.GetURL(), defaults.ForRedirect(redirected).GetURL());
  redirected.trusted_params->isolation_info =
      MakeIsolationInfo(site.DeriveNewOpaqueOrigin(), main);
  EXPECT_EQ(GURL(), original.ForRedirect(redirected).GetURL());
}

TEST_F(BraveRequestInfoFrameTest,
       MainFrameResourceTypeWithoutIsolationUsesDocumentKey) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://first.example/"));
  network::ResourceRequest request;
  request.url = GURL("https://second.example/");
  request.resource_type =
      static_cast<int>(blink::mojom::ResourceType::kMainFrame);
  EXPECT_EQ(GURL("https://first.example/"),
            brave_shields::ShieldsSettingsOrigin::ForRequest(
                request, main_rfh()->GetGlobalFrameToken())
                .GetURL());
  EXPECT_TRUE(brave_shields::ShieldsSettingsOrigin::ForRequest(
                  request, content::GlobalRenderFrameHostToken())
                  .GetURL()
                  .is_empty());
}

TEST_F(BraveRequestInfoFrameTest, WithoutIsolationInfoUsesStoredPageValue) {
  const url::Origin stored =
      url::Origin::Create(GURL("https://stored.example"));
  CommitInheritedPage(stored);
  content::RenderFrameHost* child = CommitChild(GURL("https://child.example/"));

  EXPECT_EQ(stored.GetURL(), MakeCTXWithoutIsolationInfo(child)->tab_origin());
}

TEST_F(BraveRequestInfoFrameTest,
       MainFrameNavigationUsesNonOpaqueTopFrameOrigin) {
  const url::Origin top_frame_origin =
      url::Origin::Create(GURL("https://top-frame.example"));
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://outgoing.example/"));

  EXPECT_EQ(top_frame_origin.GetURL(),
            MakeCTXForMainFrame(top_frame_origin)->tab_origin());
}

TEST_F(BraveRequestInfoFrameTest, StoredDefaultsOverrideConflictingIsolation) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("data:text/html,page"));
  EXPECT_TRUE(MakeCTXForMainFrame(
                  url::Origin::Create(GURL("https://conflict.example/")),
                  net::IsolationInfo::RequestType::kOther)
                  ->tab_origin()
                  .is_empty());
}

TEST_F(BraveRequestInfoFrameTest, FrameRequestUsesStoredPageValue) {
  const url::Origin stored =
      url::Origin::Create(GURL("https://stored.example"));
  CommitInheritedPage(stored);

  for (auto request_type : {net::IsolationInfo::RequestType::kSubFrame,
                            net::IsolationInfo::RequestType::kOther}) {
    SCOPED_TRACE(static_cast<int>(request_type));
    EXPECT_EQ(stored.GetURL(),
              MakeCTXForMainFrame(
                  url::Origin::Create(GURL("https://top-frame.example")),
                  request_type)
                  ->tab_origin());
  }
}

TEST_F(BraveRequestInfoFrameTest,
       MainFrameNavigationWithOpaqueTopFrameUsesDefaults) {
  const url::Origin stored =
      url::Origin::Create(GURL("https://stored.example"));
  CommitInheritedPage(stored);

  EXPECT_TRUE(MakeCTXForMainFrame(stored.DeriveNewOpaqueOrigin())
                  ->tab_origin()
                  .is_empty());
}

TEST_F(BraveRequestInfoFrameTest,
       MainFrameNavigationWithOpaqueStoredPageValueHasNoTabOrigin) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("data:text/html,page"));

  EXPECT_TRUE(MakeCTXForMainFrame(url::Origin())->tab_origin().is_empty());
}

}  // namespace
}  // namespace brave
