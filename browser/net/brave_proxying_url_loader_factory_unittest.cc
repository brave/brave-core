/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/net/brave_proxying_url_loader_factory.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/time/time.h"
#include "brave/browser/net/fake_brave_request_handler.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "chrome/test/base/testing_profile.h"
#include "content/public/browser/content_browser_client.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/navigation_simulator.h"
#include "net/base/net_errors.h"
#include "net/http/http_response_headers.h"
#include "net/http/http_util.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_client.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace {

net::RedirectInfo CreateRedirectInfo(const network::ResourceRequest& request,
                                     const GURL& new_url) {
  return net::RedirectInfo::ComputeRedirectInfo(
      request.method, request.url, request.site_for_cookies,
      net::RedirectInfo::FirstPartyURLPolicy::NEVER_CHANGE_URL,
      request.referrer_policy, request.referrer.spec(),
      request.request_initiator, net::HTTP_FOUND, new_url, std::nullopt, false,
      false, false);
}

network::mojom::URLResponseHeadPtr CreateRedirectHead(const GURL& new_url) {
  auto head = network::mojom::URLResponseHead::New();
  head->headers = base::MakeRefCounted<net::HttpResponseHeaders>(
      net::HttpUtil::AssembleRawHeaders(
          "HTTP/1.1 302 Found\nLocation: " + new_url.spec() + "\n\n"));
  return head;
}

// Forwards to the current default task runner, counting the tasks posted to it,
// so a test can tell which Mojo receivers are bound to it.
class CountingTaskRunner : public base::SequencedTaskRunner {
 public:
  CountingTaskRunner()
      : target_(base::SequencedTaskRunner::GetCurrentDefault()) {}

  bool PostDelayedTask(const base::Location& from_here,
                       base::OnceClosure task,
                       base::TimeDelta delay) override {
    ++posted_tasks_;
    return target_->PostDelayedTask(from_here, std::move(task), delay);
  }
  bool PostNonNestableDelayedTask(const base::Location& from_here,
                                  base::OnceClosure task,
                                  base::TimeDelta delay) override {
    ++posted_tasks_;
    return target_->PostNonNestableDelayedTask(from_here, std::move(task),
                                               delay);
  }
  bool RunsTasksInCurrentSequence() const override {
    return target_->RunsTasksInCurrentSequence();
  }

  size_t posted_tasks() const { return posted_tasks_; }

 private:
  ~CountingTaskRunner() override = default;

  const scoped_refptr<base::SequencedTaskRunner> target_;
  size_t posted_tasks_ = 0;
};

class BraveProxyingURLLoaderFactoryTest : public testing::Test {
 public:
  BraveProxyingURLLoaderFactoryTest() {
    request_handler_ =
        std::make_unique<FakeBraveRequestHandler<std::shared_ptr>>();
    profile_ = TestingProfile::Builder().Build();
  }

  mojo::Remote<network::mojom::URLLoaderFactory> CreateFactory(
      scoped_refptr<base::SequencedTaskRunner> task_runner = nullptr) {
    network::URLLoaderFactoryBuilder builder;
    proxy_ = std::make_unique<BraveProxyingURLLoaderFactory<std::shared_ptr>>(
        *request_handler_, profile_.get(),
        content::GlobalRenderFrameHostToken(), builder,
        content::ContentBrowserClient::URLLoaderFactoryType::
            kDocumentSubResource,
        url::Origin::Create(GURL("https://factory-initiator.example")),
        net::IsolationInfo(), std::nullopt,
        base::MakeRefCounted<RequestIDGenerator>(), base::DoNothing(),
        std::move(task_runner));

    mojo::Remote<network::mojom::URLLoaderFactory> factory;
    std::move(builder).Finish(factory.BindNewPipeAndPassReceiver(),
                              test_factory_.GetSafeWeakWrapper());
    return factory;
  }

  void CreateLoaderAndStart(
      mojo::Remote<network::mojom::URLLoaderFactory>& factory,
      mojo::Remote<network::mojom::URLLoader>& loader,
      const network::ResourceRequest& request,
      network::TestURLLoaderClient& client) {
    factory->CreateLoaderAndStart(loader.BindNewPipeAndPassReceiver(), 1, 0,
                                  request, client.CreateRemote(),
                                  net::MutableNetworkTrafficAnnotationTag());
  }

  network::ResourceRequest CreateRequest(const GURL& url,
                                         std::optional<url::Origin> initiator) {
    network::ResourceRequest request;
    request.url = url;
    request.request_initiator = std::move(initiator);
    return request;
  }

 protected:
  content::BrowserTaskEnvironment task_environment_;
  std::unique_ptr<FakeBraveRequestHandler<std::shared_ptr>> request_handler_;
  std::unique_ptr<TestingProfile> profile_;
  network::TestURLLoaderFactory test_factory_;
  std::unique_ptr<BraveProxyingURLLoaderFactory<std::shared_ptr>> proxy_;
};

TEST_F(BraveProxyingURLLoaderFactoryTest, BlocksUnsafeNetworkRedirect) {
  const GURL request_url("https://example.com/source");
  const GURL unsafe_url("data:text/plain,unsafe");
  network::ResourceRequest request = CreateRequest(
      request_url, url::Origin::Create(GURL("https://initiator.example")));
  network::TestURLLoaderFactory::Redirects redirects;
  redirects.emplace_back(CreateRedirectInfo(request, unsafe_url),
                         CreateRedirectHead(unsafe_url));
  test_factory_.AddResponse(request_url, network::mojom::URLResponseHead::New(),
                            "", network::URLLoaderCompletionStatus(net::OK),
                            std::move(redirects));

  auto factory = CreateFactory();
  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  CreateLoaderAndStart(factory, loader, request, client);
  client.RunUntilComplete();

  EXPECT_FALSE(client.has_received_redirect());
  EXPECT_EQ(net::ERR_UNSAFE_REDIRECT, client.completion_status().error_code);
}

TEST_F(BraveProxyingURLLoaderFactoryTest,
       AllowsUnsafeRedirectWithFactoryBypassRedirectChecks) {
  // Mimics an inner proxy (e.g. WebRequest) authorizing a redirect to a
  // non-navigation request, signaled via the factory-level flag.
  const GURL request_url("https://example.com/source");
  const GURL unsafe_url("data:text/plain,unsafe");
  network::ResourceRequest request = CreateRequest(
      request_url, url::Origin::Create(GURL("https://initiator.example")));
  network::TestURLLoaderFactory::Redirects redirects;
  redirects.emplace_back(CreateRedirectInfo(request, unsafe_url),
                         CreateRedirectHead(unsafe_url));
  test_factory_.AddResponse(request_url, network::mojom::URLResponseHead::New(),
                            "", network::URLLoaderCompletionStatus(net::OK),
                            std::move(redirects));

  auto factory = CreateFactory();
  proxy_->set_bypass_redirect_checks(true);
  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  CreateLoaderAndStart(factory, loader, request, client);
  client.RunUntilRedirectReceived();

  EXPECT_EQ(unsafe_url, client.redirect_info().new_url);
  EXPECT_FALSE(client.has_received_completion());
}

TEST_F(BraveProxyingURLLoaderFactoryTest,
       TaintsInitiatorOnCrossOriginBraveRedirect) {
  // When the handler rewrites a request to a cross-origin URL (mimicking a
  // Brave static/adblock redirect), the outgoing request's initiator must be
  // tainted to an opaque origin, matching Chromium's WebRequest behavior for
  // step 10 of "4.4. HTTP-redirect fetch"
  // (https://fetch.spec.whatwg.org/#http-redirect-fetch).
  const GURL request_url("https://redirect-source.example/resource");
  const GURL redirected_url("https://redirect-target.example/resource");
  const url::Origin initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  ASSERT_FALSE(initiator.opaque());

  request_handler_->SetRedirect(request_url, redirected_url);

  std::optional<url::Origin> redirected_request_initiator;
  test_factory_.SetInterceptor(base::BindLambdaForTesting(
      [&redirected_request_initiator,
       redirected_url](const network::ResourceRequest& request) {
        if (request.url == redirected_url) {
          redirected_request_initiator = request.request_initiator;
        }
      }));
  test_factory_.AddResponse(redirected_url.spec(), "ok");

  auto factory = CreateFactory();
  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  CreateLoaderAndStart(factory, loader, CreateRequest(request_url, initiator),
                       client);

  client.RunUntilRedirectReceived();
  loader->FollowRedirect({}, std::nullopt);
  client.RunUntilComplete();

  ASSERT_TRUE(redirected_request_initiator.has_value());
  EXPECT_TRUE(redirected_request_initiator->opaque());
  EXPECT_NE(initiator, *redirected_request_initiator);
  EXPECT_EQ(net::OK, client.completion_status().error_code);
}

TEST_F(BraveProxyingURLLoaderFactoryTest,
       PreservesOriginalInitiatorForHandlerAfterBraveRedirect) {
  // Although the outgoing network request's initiator is tainted to an opaque
  // origin after a cross-origin Brave redirect (as verified by
  // TaintsInitiatorOnCrossOriginBraveRedirect), the BraveRequestInfo handed to
  // the request handler for the redirected request must still carry the real,
  // original initiator so Shields/adblock can attribute the request to the true
  // initiator. Using the outgoing request's initiator here would instead expose
  // the opaque tainted origin to the handler.
  const GURL request_url("https://redirect-source.example/resource");
  const GURL redirected_url("https://redirect-target.example/resource");
  ASSERT_TRUE(request_url.is_valid()) << request_url;
  ASSERT_TRUE(redirected_url.is_valid()) << redirected_url;
  const url::Origin initiator =
      url::Origin::Create(GURL("https://initiator.example"));
  ASSERT_FALSE(initiator.opaque()) << initiator;

  request_handler_->SetRedirect(request_url, redirected_url);
  test_factory_.AddResponse(redirected_url.spec(), "ok");

  auto factory = CreateFactory();
  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  CreateLoaderAndStart(factory, loader, CreateRequest(request_url, initiator),
                       client);

  client.RunUntilRedirectReceived();
  loader->FollowRedirect({}, std::nullopt);
  client.RunUntilComplete();

  EXPECT_EQ(net::OK, client.completion_status().error_code)
      << "Request URL: " << request_url
      << ", redirected URL: " << redirected_url;

  bool saw_redirected_request = false;
  std::optional<url::Origin> initiator_for_redirected;
  for (const auto& observation : request_handler_->observations()) {
    if (observation.first == redirected_url) {
      saw_redirected_request = true;
      initiator_for_redirected = observation.second;
    }
  }
  ASSERT_TRUE(saw_redirected_request)
      << "No handler observation for " << redirected_url;
  ASSERT_TRUE(initiator_for_redirected.has_value())
      << "Missing initiator for " << redirected_url;
  EXPECT_FALSE(initiator_for_redirected->opaque())
      << "Redirected URL: " << redirected_url
      << ", initiator: " << *initiator_for_redirected;
  EXPECT_EQ(initiator, *initiator_for_redirected)
      << "Redirected URL: " << redirected_url;
}

// Under content's `kSubresourceLoaderProxyTaskQueue`, a main frame's
// subresource factory gets a high-priority task runner. Every receiver of the
// proxy must use it, rather than the default queue, as upstream's WebRequest
// proxy does.
TEST_F(BraveProxyingURLLoaderFactoryTest,
       SubresourceFactoryReceiversUseItsTaskRunner) {
  auto task_runner = base::MakeRefCounted<CountingTaskRunner>();
  auto factory = CreateFactory(task_runner);

  size_t posted_tasks = task_runner->posted_tasks();
  factory.FlushForTesting();
  EXPECT_GT(task_runner->posted_tasks(), posted_tasks) << "Factory receiver";

  mojo::Remote<network::mojom::URLLoaderFactory> clone;
  factory->Clone(clone.BindNewPipeAndPassReceiver());
  factory.FlushForTesting();
  posted_tasks = task_runner->posted_tasks();
  clone.FlushForTesting();
  EXPECT_GT(task_runner->posted_tasks(), posted_tasks) << "Cloned receiver";

  mojo::Remote<network::mojom::URLLoaderFactory> clone_of_clone;
  clone->Clone(clone_of_clone.BindNewPipeAndPassReceiver());
  clone.FlushForTesting();
  posted_tasks = task_runner->posted_tasks();
  clone_of_clone.FlushForTesting();
  EXPECT_GT(task_runner->posted_tasks(), posted_tasks)
      << "Receiver cloned from a clone";

  const GURL request_url("https://example.com/resource");
  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  CreateLoaderAndStart(
      clone, loader,
      CreateRequest(request_url,
                    url::Origin::Create(GURL("https://initiator.example"))),
      client);
  // `NumPending()` runs the loop until idle itself; calling it from
  // `RunUntil()`'s idle callback nests that loop, which never quits on Mac.
  ASSERT_EQ(1, test_factory_.NumPending());

  posted_tasks = task_runner->posted_tasks();
  loader.FlushForTesting();
  EXPECT_GT(task_runner->posted_tasks(), posted_tasks) << "URLLoader receiver";

  posted_tasks = task_runner->posted_tasks();
  ASSERT_TRUE(
      test_factory_.SimulateResponseForPendingRequest(request_url.spec(), ""));
  client.RunUntilComplete();
  EXPECT_GT(task_runner->posted_tasks(), posted_tasks)
      << "URLLoaderClient receiver";
  EXPECT_EQ(net::OK, client.completion_status().error_code);
}

// Coverage for AuthorizeBypassRedirectChecks() and for redirects authorized by
// an inner proxy.
class BraveProxyingURLLoaderFactoryNavigationTest
    : public ChromeRenderViewHostTestHarness {
 public:
  BraveProxyingURLLoaderFactoryNavigationTest() {
    request_handler_ =
        std::make_unique<FakeBraveRequestHandler<std::shared_ptr>>();
  }

  void TearDown() override {
    // The factory keeps a raw_ptr to the BrowserContext owned by the harness,
    // so it has to go away first.
    proxy_.reset();
    ChromeRenderViewHostTestHarness::TearDown();
  }

 protected:
  // Creates a navigation factory for `navigation_id` on the main frame, with
  // `test_factory_` as the target factory.
  mojo::Remote<network::mojom::URLLoaderFactory> CreateNavigationFactory(
      int64_t navigation_id) {
    network::URLLoaderFactoryBuilder builder;
    proxy_ = std::make_unique<BraveProxyingURLLoaderFactory<std::shared_ptr>>(
        *request_handler_, browser_context(), main_rfh()->GetGlobalFrameToken(),
        builder,
        content::ContentBrowserClient::URLLoaderFactoryType::kNavigation,
        url::Origin::Create(GURL("https://factory-initiator.example")),
        net::IsolationInfo(), navigation_id,
        base::MakeRefCounted<RequestIDGenerator>(), base::DoNothing(), nullptr);

    mojo::Remote<network::mojom::URLLoaderFactory> factory;
    std::move(builder).Finish(factory.BindNewPipeAndPassReceiver(),
                              test_factory_.GetSafeWeakWrapper());
    return factory;
  }

  // Makes `test_factory_` answer `url` with a redirect to `new_url`.
  void AddRedirectResponse(const GURL& url, const GURL& new_url) {
    network::ResourceRequest request;
    request.url = url;
    network::TestURLLoaderFactory::Redirects redirects;
    redirects.emplace_back(CreateRedirectInfo(request, new_url),
                           CreateRedirectHead(new_url));
    test_factory_.AddResponse(url, network::mojom::URLResponseHead::New(), "",
                              network::URLLoaderCompletionStatus(net::OK),
                              std::move(redirects));
  }

  std::unique_ptr<FakeBraveRequestHandler<std::shared_ptr>> request_handler_;
  network::TestURLLoaderFactory test_factory_;
  std::unique_ptr<BraveProxyingURLLoaderFactory<std::shared_ptr>> proxy_;
};

// A redirect to a file:// URL is not a safe redirect target on its own, but an
// inner proxy (Chromium's WebRequest proxy synthesizing an extension or DNR
// redirect) can authorize it. We must forward such a redirect, and leave the
// authorization for NavigationURLLoaderImpl to consume.
TEST_F(BraveProxyingURLLoaderFactoryNavigationTest,
       ForwardsUnsafeRedirectAuthorizedByInnerProxy) {
  const GURL request_url("https://example.com/redirect");
  const GURL file_url("file:///tmp/test_file.html");

  auto navigation = content::NavigationSimulator::CreateBrowserInitiated(
      request_url, web_contents());
  navigation->Start();
  content::NavigationHandle* handle = navigation->GetNavigationHandle();
  ASSERT_TRUE(handle);

  AddRedirectResponse(request_url, file_url);
  auto factory = CreateNavigationFactory(handle->GetNavigationId());

  // Mimic the inner proxy authorizing the redirect it is about to synthesize.
  handle->SetBypassRedirectChecksForNextRedirect(true);

  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  network::ResourceRequest request;
  request.url = request_url;
  factory->CreateLoaderAndStart(loader.BindNewPipeAndPassReceiver(), 1, 0,
                                request, client.CreateRemote(),
                                net::MutableNetworkTrafficAnnotationTag());
  client.RunUntilRedirectReceived();

  ASSERT_TRUE(client.has_received_redirect());
  EXPECT_EQ(file_url, client.redirect_info().new_url);
  // The authorization is still pending for the navigation loader.
  EXPECT_TRUE(handle->ConsumeBypassRedirectChecksForNextRedirect());
}

TEST_F(BraveProxyingURLLoaderFactoryNavigationTest,
       BlocksUnsafeNavigationRedirectWithoutAuthorization) {
  const GURL request_url("https://example.com/redirect");
  const GURL file_url("file:///tmp/test_file.html");

  auto navigation = content::NavigationSimulator::CreateBrowserInitiated(
      request_url, web_contents());
  navigation->Start();
  content::NavigationHandle* handle = navigation->GetNavigationHandle();
  ASSERT_TRUE(handle);

  AddRedirectResponse(request_url, file_url);
  auto factory = CreateNavigationFactory(handle->GetNavigationId());

  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  network::ResourceRequest request;
  request.url = request_url;
  factory->CreateLoaderAndStart(loader.BindNewPipeAndPassReceiver(), 1, 0,
                                request, client.CreateRemote(),
                                net::MutableNetworkTrafficAnnotationTag());
  client.RunUntilComplete();

  EXPECT_FALSE(client.has_received_redirect());
  EXPECT_EQ(net::ERR_UNSAFE_REDIRECT, client.completion_status().error_code);
}

TEST_F(BraveProxyingURLLoaderFactoryNavigationTest,
       AuthorizeBypassRedirectChecksMarksNavigationHandle) {
  auto navigation = content::NavigationSimulator::CreateBrowserInitiated(
      GURL("https://example.com/"), web_contents());
  navigation->Start();
  content::NavigationHandle* handle = navigation->GetNavigationHandle();
  ASSERT_TRUE(handle);

  content::RenderFrameHost* rfh = main_rfh();
  ASSERT_TRUE(rfh);

  network::URLLoaderFactoryBuilder builder;
  network::TestURLLoaderFactory test_factory;
  BraveProxyingURLLoaderFactory<std::shared_ptr> factory(
      *request_handler_, browser_context(), rfh->GetGlobalFrameToken(), builder,
      content::ContentBrowserClient::URLLoaderFactoryType::kNavigation,
      url::Origin::Create(GURL("https://factory-initiator.example")),
      net::IsolationInfo(), handle->GetNavigationId(),
      base::MakeRefCounted<RequestIDGenerator>(), base::DoNothing(), nullptr);
  mojo::Remote<network::mojom::URLLoaderFactory> factory_remote;
  std::move(builder).Finish(factory_remote.BindNewPipeAndPassReceiver(),
                            test_factory.GetSafeWeakWrapper());

  network::ResourceRequest request;
  request.url = GURL("https://example.com/");
  mojo::Remote<network::mojom::URLLoader> loader;
  network::TestURLLoaderClient client;
  BraveProxyingURLLoaderFactory<std::shared_ptr>::InProgressRequest
      in_progress_request(
          factory, /*request_id=*/1, /*network_service_request_id=*/1,
          rfh->GetGlobalFrameToken(), /*options=*/0, request, browser_context(),
          net::MutableNetworkTrafficAnnotationTag(),
          loader.BindNewPipeAndPassReceiver(), client.CreateRemote(), nullptr);

  const GURL new_url("https://example.com/redirected");
  EXPECT_FALSE(handle->ConsumeBypassRedirectChecksForRedirectTo(new_url));

  in_progress_request.AuthorizeBypassRedirectChecks(new_url);

  EXPECT_TRUE(handle->ConsumeBypassRedirectChecksForRedirectTo(new_url));
  // Consuming resets the flag until authorized again.
  EXPECT_FALSE(handle->ConsumeBypassRedirectChecksForRedirectTo(new_url));
}

// A bypass we authorize for our own internal redirect must not carry over to a
// redirect elsewhere, e.g. one a service worker produces after answering the
// navigation in place of our redirect.
TEST_F(BraveProxyingURLLoaderFactoryNavigationTest,
       AuthorizedBypassOnlyCoversItsRedirectTarget) {
  auto navigation = content::NavigationSimulator::CreateBrowserInitiated(
      GURL("https://example.com/"), web_contents());
  navigation->Start();
  content::NavigationHandle* handle = navigation->GetNavigationHandle();
  ASSERT_TRUE(handle);

  const GURL authorized_url("https://example.com/?filtered");
  const GURL other_url("devtools://devtools/bundled/inspector.html");

  content::NavigationHandle::SetBypassRedirectChecksForNextRedirectTo(
      main_rfh()->GetFrameTreeNodeId(), handle->GetNavigationId(),
      authorized_url);
  EXPECT_FALSE(handle->ConsumeBypassRedirectChecksForRedirectTo(other_url));
  // The mismatch used up the bypass.
  EXPECT_FALSE(
      handle->ConsumeBypassRedirectChecksForRedirectTo(authorized_url));

  // With no target of ours stored, a bypass set by upstream code is not bound
  // to a URL.
  handle->SetBypassRedirectChecksForNextRedirect(true);
  EXPECT_TRUE(handle->ConsumeBypassRedirectChecksForRedirectTo(other_url));

  // A target whose redirect never reached the loader still binds a bypass that
  // upstream code sets before the next redirect. This fails closed.
  content::NavigationHandle::SetBypassRedirectChecksForNextRedirectTo(
      main_rfh()->GetFrameTreeNodeId(), handle->GetNavigationId(),
      authorized_url);
  handle->SetBypassRedirectChecksForNextRedirect(true);
  EXPECT_FALSE(handle->ConsumeBypassRedirectChecksForRedirectTo(other_url));
}

// An inner proxy's redirect to an unsafe URL must still be blocked when the
// pending bypass was authorized for a different URL.
TEST_F(BraveProxyingURLLoaderFactoryNavigationTest,
       BlocksUnsafeRedirectWhenBypassIsForAnotherTarget) {
  const GURL request_url("https://example.com/redirect");
  const GURL file_url("file:///tmp/test_file.html");

  auto navigation = content::NavigationSimulator::CreateBrowserInitiated(
      request_url, web_contents());
  navigation->Start();
  content::NavigationHandle* handle = navigation->GetNavigationHandle();
  ASSERT_TRUE(handle);

  AddRedirectResponse(request_url, file_url);
  auto factory = CreateNavigationFactory(handle->GetNavigationId());

  content::NavigationHandle::SetBypassRedirectChecksForNextRedirectTo(
      main_rfh()->GetFrameTreeNodeId(), handle->GetNavigationId(),
      GURL("https://example.com/other"));

  network::TestURLLoaderClient client;
  mojo::Remote<network::mojom::URLLoader> loader;
  network::ResourceRequest request;
  request.url = request_url;
  factory->CreateLoaderAndStart(loader.BindNewPipeAndPassReceiver(), 1, 0,
                                request, client.CreateRemote(),
                                net::MutableNetworkTrafficAnnotationTag());
  client.RunUntilComplete();

  EXPECT_FALSE(client.has_received_redirect());
  EXPECT_EQ(net::ERR_UNSAFE_REDIRECT, client.completion_status().error_code);
}

}  // namespace
