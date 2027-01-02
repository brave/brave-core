/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "base/feature_list.h"
#include "base/location.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/test/bind.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "content/common/features.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/url_loader_interceptor.h"
#include "extensions/buildflags/buildflags.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/test_support/test_utils.h"
#include "net/cookies/site_for_cookies.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_response_headers.h"
#include "net/http/http_status_code.h"
#include "net/http/http_util.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "net/traffic_annotation/network_traffic_annotation_test_helper.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/http_request_headers_update_params.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "services/network/test/test_url_loader_client.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "extensions/common/extension.h"
#include "extensions/common/mojom/manifest.mojom-shared.h"
#include "extensions/test/test_extension_dir.h"

namespace {

// Handles GET /redirect-to-extension?ext=<extension-id> and replies with a
// server-side 302 redirect to chrome-extension://<extension-id>/callback.html.
// The extension ID is embedded in the query string so this handler is
// stateless and safe to invoke from the IO thread.
std::unique_ptr<net::test_server::HttpResponse> HandleExtensionRedirectRequest(
    const net::test_server::HttpRequest& request) {
  static constexpr std::string_view kPrefix = "/redirect-to-extension?ext=";
  if (!base::StartsWith(request.relative_url, kPrefix)) {
    return nullptr;
  }
  const std::string ext_id = request.relative_url.substr(kPrefix.size());
  auto response = std::make_unique<net::test_server::BasicHttpResponse>();
  response->set_code(net::HTTP_FOUND);
  response->AddCustomHeader(
      "Location", "chrome-extension://" + ext_id + "/callback.html?code=test");
  return response;
}

}  // namespace

// Regression tests for https://github.com/brave/brave-browser/issues/56271
//
// A server-side (302) redirect from an HTTP page to a chrome-extension://
// web_accessible_resource should navigate successfully.
class BraveProxyingURLLoaderFactoryBrowserTest : public PlatformBrowserTest {
 public:
  BraveProxyingURLLoaderFactoryBrowserTest() = default;
  ~BraveProxyingURLLoaderFactoryBrowserTest() override = default;

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");

    // Handlers must be registered before Start().
    embedded_test_server()->RegisterRequestHandler(
        base::BindRepeating(&HandleExtensionRedirectRequest));
    ASSERT_TRUE(embedded_test_server()->Start());

    LoadTestExtension();
  }

 protected:
  const std::string& extension_id() const { return extension_id_; }

  content::WebContents* GetActiveWebContents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

 private:
  void LoadTestExtension() {
    // MV3 extension with a single web_accessible_resource (callback.html)
    // accessible from any origin — the minimal repro from the bug report.
    test_extension_dir_.WriteManifest(R"json({
      "name": "Test Redirect Callback Extension",
      "manifest_version": 3,
      "version": "0.1",
      "web_accessible_resources": [{
        "resources": ["callback.html"],
        "matches": ["<all_urls>"]
      }]
    })json");
    test_extension_dir_.WriteFile(
        FILE_PATH_LITERAL("callback.html"),
        "<html><body>Callback page loaded</body></html>");

    extensions::ChromeTestExtensionLoader loader(
        chrome_test_utils::GetProfile(this));
#if BUILDFLAG(IS_ANDROID)
    // Without kBraveAndroidExtensions, which this leaves off so the WebRequest
    // proxy isn't installed, Android only allows component extensions.
    if (!base::FeatureList::IsEnabled(features::kBraveAndroidExtensions)) {
      loader.set_pack_extension(true);
      loader.set_location(
          extensions::mojom::ManifestLocation::kExternalComponent);
    }
#endif  // BUILDFLAG(IS_ANDROID)
    scoped_refptr<const extensions::Extension> extension =
        loader.LoadExtension(test_extension_dir_.UnpackedPath());
    ASSERT_TRUE(extension) << "Failed to load test extension";
    extension_id_ = extension->id();
  }

  // Must outlive the loaded extension.
  extensions::TestExtensionDir test_extension_dir_;
  std::string extension_id_;
};

// Verifies that a server-side 302 redirect from HTTP to a
// chrome-extension:// web_accessible_resource completes and the extension
// page commits in the active tab.
//
// Regression test for https://github.com/brave/brave-browser/issues/56271.
IN_PROC_BROWSER_TEST_F(BraveProxyingURLLoaderFactoryBrowserTest,
                       ServerRedirectToExtensionWebAccessibleResourceLoads) {
  // Embed the extension ID in the query string so the server-side handler can
  // build the Location header without accessing UI-thread state.
  const GURL redirect_url = embedded_test_server()->GetURL(
      "/redirect-to-extension?ext=" + extension_id());
  const GURL expected_extension_url =
      GURL("chrome-extension://" + extension_id() + "/callback.html?code=test");

  // NavigateToURL follows the 302 and waits for the final page to load.
  // If the regression is present this call hangs indefinitely because
  // the chrome-extension:// URL loader is never started.
  content::WebContents* web_contents = GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(web_contents, redirect_url,
                                     expected_extension_url));

  EXPECT_EQ(expected_extension_url, web_contents->GetLastCommittedURL());
  EXPECT_FALSE(web_contents->IsLoading());
}

// Same scenario navigated in a new foreground tab to rule out any
// single-tab-specific quirks in the loader lifecycle.
//
// Regression test for https://github.com/brave/brave-browser/issues/56271.
IN_PROC_BROWSER_TEST_F(BraveProxyingURLLoaderFactoryBrowserTest,
                       ServerRedirectToExtensionInNewTabLoads) {
  const GURL redirect_url = embedded_test_server()->GetURL(
      "/redirect-to-extension?ext=" + extension_id());
  const GURL expected_extension_url =
      GURL("chrome-extension://" + extension_id() + "/callback.html?code=test");

  content::WebContents* original_tab = GetActiveWebContents();
  content::TestNavigationObserver observer(expected_extension_url);
  observer.StartWatchingNewWebContents();
  original_tab->OpenURL(content::OpenURLParams(
                            redirect_url, content::Referrer(),
                            ui::mojom::WindowOpenDisposition::kNewForegroundTab,
                            ui::PAGE_TRANSITION_TYPED,
                            /*is_renderer_initiated=*/false),
                        /*navigation_handle_callback=*/{});
  observer.Wait();
  EXPECT_TRUE(observer.last_navigation_succeeded());

  content::WebContents* new_tab = GetActiveWebContents();
  ASSERT_NE(original_tab, new_tab);
  EXPECT_EQ(expected_extension_url, new_tab->GetLastCommittedURL());
  EXPECT_FALSE(new_tab->IsLoading());
}

#endif  // BUILDFLAG(ENABLE_EXTENSIONS_CORE)

// BraveProxyingURLLoaderFactory leaves navigation redirect checks to
// NavigationURLLoaderImpl, which must still reject a redirect to an unsafe
// scheme that no proxy authorized.
using BraveProxyingURLLoaderFactoryNavigationRedirectTest = PlatformBrowserTest;

IN_PROC_BROWSER_TEST_F(BraveProxyingURLLoaderFactoryNavigationRedirectTest,
                       UnauthorizedUnsafeRedirectIsBlocked) {
  const GURL redirect_url("https://a.test/redirect");
  const GURL file_url("file:///tmp/unsafe_redirect_target.html");

  // Intercepts below Brave's proxy, so the redirect passes through it like a
  // network response would.
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url != redirect_url) {
          return false;
        }
        net::RedirectInfo redirect_info;
        redirect_info.status_code = net::HTTP_FOUND;
        redirect_info.new_method = "GET";
        redirect_info.new_url = file_url;
        redirect_info.new_site_for_cookies =
            net::SiteForCookies::FromUrl(file_url);
        auto head = network::mojom::URLResponseHead::New();
        head->headers = base::MakeRefCounted<net::HttpResponseHeaders>(
            net::HttpUtil::AssembleRawHeaders(
                "HTTP/1.1 302 Found\nLocation: " + file_url.spec() + "\n\n"));
        params->client->OnReceiveRedirect(redirect_info, std::move(head));
        return true;
      }));

  content::WebContents* web_contents =
      chrome_test_utils::GetActiveWebContents(this);
  content::TestNavigationObserver observer(web_contents);
  EXPECT_FALSE(content::NavigateToURL(web_contents, redirect_url));

  EXPECT_EQ(net::ERR_UNSAFE_REDIRECT, observer.last_net_error_code());
  EXPECT_EQ(redirect_url, web_contents->GetLastCommittedURL());
  EXPECT_TRUE(web_contents->GetPrimaryMainFrame()->IsErrorDocument());
}

// Test fixture for validation of URLLoader::FollowRedirect() in
// BraveProxyingURLLoaderFactory. Regression coverage for the hardening ported
// into BraveProxyingURLLoaderFactory::InProgressRequest::FollowRedirect() from
// WebRequestProxyingURLLoaderFactory (crbug.com/497494634): without it, a
// compromised renderer could send an unsolicited FollowRedirect() to swap the
// request URL out from under Brave's ad-block/shields request handling.
//
// Mirrors WebRequestProxyingURLLoaderFactoryFollowRedirectTest in
// chrome/browser/extensions/api/web_request/
// web_request_proxying_url_loader_factory_browsertest.cc, but drives
// BraveProxyingURLLoaderFactory directly and needs no extension, since that
// proxy is unconditionally installed for every frame request.
class BraveProxyingURLLoaderFactoryFollowRedirectTest
    : public PlatformBrowserTest {
 public:
  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(
        content::NavigateToURL(GetActiveWebContents(),
                               embedded_test_server()->GetURL("/simple.html")));
    initiator_origin_ =
        GetActiveWebContents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  }

 protected:
  content::WebContents* GetActiveWebContents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  // Binds a URLLoaderFactory equivalent to the one the renderer holds, i.e.
  // one wrapped by BraveProxyingURLLoaderFactory.
  mojo::Remote<network::mojom::URLLoaderFactory> CreateFrameFactory() {
    mojo::Remote<network::mojom::URLLoaderFactory> factory;
    // The result only says whether an upstream proxy, such as WebRequest's
    // (absent on Android), bypasses downstream redirect checks.
    std::ignore = GetActiveWebContents()
                      ->GetPrimaryMainFrame()
                      ->CreateNetworkServiceDefaultFactory(
                          factory.BindNewPipeAndPassReceiver());
    return factory;
  }

  void StartRequest(network::mojom::URLLoaderFactory* factory,
                    mojo::Remote<network::mojom::URLLoader>& loader,
                    network::TestURLLoaderClient& client,
                    const GURL& url) {
    network::ResourceRequest request;
    request.url = url;
    request.request_initiator = initiator_origin_;
    factory->CreateLoaderAndStart(
        loader.BindNewPipeAndPassReceiver(), next_request_id_++,
        network::mojom::kURLLoadOptionNone, request, client.CreateRemote(),
        net::MutableNetworkTrafficAnnotationTag(TRAFFIC_ANNOTATION_FOR_TESTS));
  }

  // Returns a URL which server-redirects to `target`.
  GURL RedirectingUrlTo(const GURL& target) {
    return embedded_test_server()->GetURL("/server-redirect?" + target.spec());
  }

 private:
  url::Origin initiator_origin_;
  int32_t next_request_id_ = 1;
};

// Verifies that calls to FollowRedirect() that are unexpected (either in their
// arguments or ordering) are rejected.
IN_PROC_BROWSER_TEST_F(BraveProxyingURLLoaderFactoryFollowRedirectTest,
                       BadFollowRedirectCallsAreRejected) {
  mojo::Remote<network::mojom::URLLoaderFactory> factory = CreateFrameFactory();
  const GURL echo_url = embedded_test_server()->GetURL("/echo");
  const GURL redirect_url = RedirectingUrlTo(echo_url);

  // 1. Calling FollowRedirect() when no redirect is pending.
  {
    mojo::test::BadMessageObserver bad_message_observer;
    network::TestURLLoaderClient client;
    mojo::Remote<network::mojom::URLLoader> loader;
    StartRequest(factory.get(), loader, client, echo_url);

    loader->FollowRedirect(network::HttpRequestHeadersUpdateParams(),
                           std::nullopt);

    EXPECT_EQ("Unexpected FollowRedirect",
              bad_message_observer.WaitForBadMessage());
    client.RunUntilComplete();
    EXPECT_EQ(net::ERR_INVALID_ARGUMENT, client.completion_status().error_code);
  }

  // 2. Calling FollowRedirect() twice sequentially for a single redirect.
  {
    mojo::test::BadMessageObserver bad_message_observer;
    network::TestURLLoaderClient client;
    mojo::Remote<network::mojom::URLLoader> loader;
    StartRequest(factory.get(), loader, client, redirect_url);

    client.RunUntilRedirectReceived();
    ASSERT_TRUE(client.has_received_redirect());

    loader->FollowRedirect(network::HttpRequestHeadersUpdateParams(),
                           std::nullopt);
    loader->FollowRedirect(network::HttpRequestHeadersUpdateParams(),
                           std::nullopt);

    EXPECT_EQ("Unexpected FollowRedirect",
              bad_message_observer.WaitForBadMessage());
    client.RunUntilComplete();
    EXPECT_EQ(net::ERR_INVALID_ARGUMENT, client.completion_status().error_code);
  }

  // 3. Calling FollowRedirect() with a cross-origin `new_url`.
  {
    mojo::test::BadMessageObserver bad_message_observer;
    network::TestURLLoaderClient client;
    mojo::Remote<network::mojom::URLLoader> loader;
    StartRequest(factory.get(), loader, client, redirect_url);

    client.RunUntilRedirectReceived();
    ASSERT_TRUE(client.has_received_redirect());

    loader->FollowRedirect(network::HttpRequestHeadersUpdateParams(),
                           GURL("https://example.com/other"));

    EXPECT_EQ("Unexpected new_url in FollowRedirect",
              bad_message_observer.WaitForBadMessage());
    client.RunUntilComplete();
    EXPECT_EQ(net::ERR_INVALID_ARGUMENT, client.completion_status().error_code);
  }

  // 4. Calling FollowRedirect() with same-origin but credentialed `new_url`.
  {
    GURL::Replacements add_credentials;
    add_credentials.SetUsernameStr("user");
    add_credentials.SetPasswordStr("password");

    mojo::test::BadMessageObserver bad_message_observer;
    network::TestURLLoaderClient client;
    mojo::Remote<network::mojom::URLLoader> loader;
    StartRequest(factory.get(), loader, client, redirect_url);

    client.RunUntilRedirectReceived();
    ASSERT_TRUE(client.has_received_redirect());

    loader->FollowRedirect(network::HttpRequestHeadersUpdateParams(),
                           echo_url.ReplaceComponents(add_credentials));

    EXPECT_EQ("new_url with credentials in FollowRedirect",
              bad_message_observer.WaitForBadMessage());
    client.RunUntilComplete();
    EXPECT_EQ(net::ERR_INVALID_ARGUMENT, client.completion_status().error_code);
  }
}

// With no extension loaded, BraveProxyingURLLoaderFactory is the only UI-thread
// proxy of the frame's factory, so this covers it alone.
class BraveProxyingURLLoaderFactorySubresourceTaskQueueTest
    : public BraveProxyingURLLoaderFactoryFollowRedirectTest {
 public:
  BraveProxyingURLLoaderFactorySubresourceTaskQueueTest() {
    feature_list_.InitAndEnableFeature(
        features::kSubresourceLoaderProxyTaskQueue);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Mirrors upstream's
// WebRequestProxyingURLLoaderFactorySubresourceTaskQueueTest.
// ClonedFactoryAndHeaderClientUseSubresourceLoaderProxyQueue: a nested clone
// is only bound once the proxy's Clone() runs, so its flush only beats a task
// already queued on kDefault if the clones are on kSubresourceLoaderProxy.
IN_PROC_BROWSER_TEST_F(BraveProxyingURLLoaderFactorySubresourceTaskQueueTest,
                       ClonedFactoryUsesSubresourceLoaderProxyQueue) {
  auto proxy_task_runner = content::GetUIThreadTaskRunner(
      {content::BrowserTaskType::kSubresourceLoaderProxy});
  auto default_task_runner =
      content::GetUIThreadTaskRunner({content::BrowserTaskType::kDefault});

  mojo::Remote<network::mojom::URLLoaderFactory> factory = CreateFrameFactory();
  mojo::Remote<network::mojom::URLLoaderFactory> cloned_factory;
  mojo::Remote<network::mojom::URLLoaderFactory> second_cloned_factory;
  factory->Clone(cloned_factory.BindNewPipeAndPassReceiver(proxy_task_runner));
  cloned_factory->Clone(
      second_cloned_factory.BindNewPipeAndPassReceiver(proxy_task_runner));

  base::RunLoop run_loop;
  std::vector<std::string> execution_order;
  auto record = [&](std::string_view event) {
    execution_order.emplace_back(event);
    if (execution_order.size() == 2u) {
      run_loop.Quit();
    }
  };
  second_cloned_factory.FlushAsyncForTesting(
      base::BindLambdaForTesting([&] { record("cloned_factory_flushed"); }));
  default_task_runner->PostTask(FROM_HERE, base::BindLambdaForTesting([&] {
                                  record("default_queue_task");
                                }));
  run_loop.Run();

  EXPECT_THAT(execution_order, testing::ElementsAre("cloned_factory_flushed",
                                                    "default_queue_task"));
}
