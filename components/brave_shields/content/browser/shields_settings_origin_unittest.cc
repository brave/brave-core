/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include "base/unguessable_token.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "net/base/isolation_info.h"
#include "net/cookies/site_for_cookies.h"
#include "services/network/public/cpp/resource_request.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {
namespace {

using ShieldsSettingsOriginTest = content::RenderViewHostTestHarness;

TEST_F(ShieldsSettingsOriginTest, ForFrameWithoutValueUsesCommittedUrlOrigin) {
  // No Brave observer is attached to this WebContents.
  const GURL page("https://a.test/page");
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             page);
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForFrame(*main_rfh()).GetURL());
}

TEST_F(ShieldsSettingsOriginTest, CommittingDocumentWithoutOpenerData) {
  // The test browser client does not capture an opener value at creation.
  const GURL page("https://a.test/page");
  auto navigation = content::NavigationSimulator::CreateBrowserInitiated(
      page, web_contents());
  navigation->Start();
  navigation->ReadyToCommit();
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForCommittingDocument(
                *navigation->GetNavigationHandle())
                .GetURL());
  navigation->Commit();
}

TEST_F(ShieldsSettingsOriginTest, DocumentFactoryKeepsKeyAfterNavigation) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://a.test/page"));
  const auto token = main_rfh()->GetGlobalFrameToken();
  const auto key = ShieldsSettingsOrigin::ForURLLoaderFactory(
      main_rfh(), content::ContentBrowserClient::URLLoaderFactoryType::
                      kDocumentSubResource);
  ASSERT_TRUE(key);
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://b.test/page"));

  network::ResourceRequest request;
  request.url = GURL("https://c.test/resource");
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForRequest(request, token, key).GetURL());
}

TEST_F(ShieldsSettingsOriginTest, DocumentFactoryKeepsDefaultsAfterNavigation) {
  const auto token = main_rfh()->GetGlobalFrameToken();
  const auto key = ShieldsSettingsOrigin::ForURLLoaderFactory(
      main_rfh(), content::ContentBrowserClient::URLLoaderFactoryType::
                      kDocumentSubResource);
  ASSERT_TRUE(key);
  ASSERT_TRUE(key->GetURL().is_empty());
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://b.test/page"));

  network::ResourceRequest request;
  request.url = GURL("https://c.test/resource");
  request.request_initiator = url::Origin::Create(GURL("https://b.test"));
  EXPECT_TRUE(ShieldsSettingsOrigin::ForRequest(request, token, key)
                  .GetURL()
                  .is_empty());
}

TEST_F(ShieldsSettingsOriginTest, DocumentFactoryUsesCommittingNavigation) {
  auto navigation = content::NavigationSimulator::CreateBrowserInitiated(
      GURL("https://a.test/page"), web_contents());
  navigation->Start();
  navigation->ReadyToCommit();
  auto* handle = navigation->GetNavigationHandle();
  const auto key = ShieldsSettingsOrigin::ForURLLoaderFactory(
      handle->GetRenderFrameHost(),
      content::ContentBrowserClient::URLLoaderFactoryType::kDocumentSubResource,
      handle);
  ASSERT_TRUE(key);
  EXPECT_EQ(GURL("https://a.test/"), key->GetURL());
  navigation->Commit();
}

TEST_F(ShieldsSettingsOriginTest,
       NavigationRedirectUsesEachDestinationWithNonce) {
  const auto origin = url::Origin::Create(GURL("https://a.test"));
  network::ResourceRequest request;
  request.url = GURL("https://b.test/start");
  request.trusted_params.emplace();
  request.trusted_params->isolation_info = net::IsolationInfo::Create(
      net::IsolationInfo::RequestType::kMainFrame, origin, origin,
      net::SiteForCookies::FromOrigin(origin),
      base::UnguessableToken::Create());
  auto key = ShieldsSettingsOrigin::ForRequest(request, {});
  EXPECT_EQ(GURL("https://b.test/"), key.GetURL());
  request.url = GURL("https://c.test/middle");
  key = key.ForRedirect(request);
  EXPECT_EQ(GURL("https://c.test/"), key.GetURL());
  request.url = GURL("https://b.test/end");
  EXPECT_EQ(GURL("https://b.test/"), key.ForRedirect(request).GetURL());
}

TEST_F(ShieldsSettingsOriginTest, WorkerRedirectPreservesDefaultKey) {
  auto context = ShieldsSettingsOrigin::CaptureWorkerContext(main_rfh());
  const auto factory_key = ShieldsSettingsOrigin::ForURLLoaderFactory(
      nullptr,
      content::ContentBrowserClient::URLLoaderFactoryType::kWorkerSubResource,
      nullptr, context.get());
  ASSERT_TRUE(factory_key);
  network::ResourceRequest request;
  request.url = GURL("https://b.test/start");
  request.request_initiator = url::Origin::Create(request.url);
  const auto key = ShieldsSettingsOrigin::ForRequest(request, {}, factory_key);
  ASSERT_TRUE(key.GetURL().is_empty());
  request.url = GURL("https://c.test/end");
  EXPECT_TRUE(key.ForRedirect(request).GetURL().is_empty());
}

TEST_F(ShieldsSettingsOriginTest, WorkerContextKeepsExactCreatorOrigin) {
  const GURL page("https://subdomain.a.test:8443/page");
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             page);
  auto context = ShieldsSettingsOrigin::CaptureWorkerContext(main_rfh());
  auto nested_context = context->Clone();
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://b.test/page"));
  const auto key = ShieldsSettingsOrigin::ForURLLoaderFactory(
      nullptr,
      content::ContentBrowserClient::URLLoaderFactoryType::kWorkerSubResource,
      nullptr, nested_context.get());
  ASSERT_TRUE(key);
  EXPECT_EQ(url::Origin::Create(page).GetURL(), key->GetURL());
  network::ResourceRequest request;
  request.url = GURL("https://c.test/resource");
  EXPECT_EQ(key->GetURL(),
            ShieldsSettingsOrigin::ForRequest(request, {}, key).GetURL());
  EXPECT_EQ(key->GetURL(), key->ForRedirect(request).GetURL());
}

TEST_F(ShieldsSettingsOriginTest, WebSocketCannotRecoverKeyFromIsolationInfo) {
  network::ResourceRequest request;
  request.url = GURL("wss://c.test/socket");
  request.request_initiator = url::Origin::Create(GURL("https://b.test"));
  const auto top = url::Origin::Create(GURL("https://a.test"));
  request.trusted_params.emplace();
  request.trusted_params->isolation_info = net::IsolationInfo::Create(
      net::IsolationInfo::RequestType::kOther, top, *request.request_initiator,
      net::SiteForCookies());
  EXPECT_TRUE(
      ShieldsSettingsOrigin::ForRequest(request, {}).GetURL().is_empty());
}

TEST_F(ShieldsSettingsOriginTest, WorkerKeyStorageRoundTrip) {
  const GURL page("https://subdomain.a.test:8443/page");
  content::NavigationSimulator::NavigateAndCommitFromBrowser(web_contents(),
                                                             page);
  auto context = ShieldsSettingsOrigin::CaptureWorkerContext(main_rfh());
  const auto saved =
      ShieldsSettingsOrigin::SerializeWorkerContext(context.get());
  EXPECT_EQ("1:https://subdomain.a.test:8443/", saved);
  context.reset();
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://b.test/page"));
  const auto restored = ShieldsSettingsOrigin::RestoreWorkerContext(saved);
  EXPECT_EQ(url::Origin::Create(page).GetURL(),
            ShieldsSettingsOrigin::ForWorkerContext(restored.get()).GetURL());
}

TEST_F(ShieldsSettingsOriginTest, WorkerDefaultKeyStorageRoundTrip) {
  auto context = ShieldsSettingsOrigin::CaptureWorkerContext(nullptr);
  const auto saved =
      ShieldsSettingsOrigin::SerializeWorkerContext(context.get());
  EXPECT_EQ("1:null", saved);
  const auto restored = ShieldsSettingsOrigin::RestoreWorkerContext(saved);
  EXPECT_TRUE(ShieldsSettingsOrigin::ForWorkerContext(restored.get())
                  .GetURL()
                  .is_empty());
}

TEST_F(ShieldsSettingsOriginTest, UnusableWorkerStorageRecordsUseDefaults) {
  for (const auto* saved :
       {"", "https://a.test/", "2:https://a.test/", "1:chrome://settings/",
        "1:https://a.test/path", "1:https://user:pass@a.test/",
        "1:https://a.test/#x", "1:https://a.test/?x", "1:https://A.TEST/"}) {
    SCOPED_TRACE(saved);
    const auto restored = ShieldsSettingsOrigin::RestoreWorkerContext(saved);
    EXPECT_TRUE(ShieldsSettingsOrigin::ForWorkerContext(restored.get())
                    .GetURL()
                    .is_empty());
  }
}

}  // namespace
}  // namespace brave_shields
