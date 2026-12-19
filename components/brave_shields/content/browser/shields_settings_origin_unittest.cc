/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include <optional>

#include "base/unguessable_token.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/test/navigation_simulator.h"
#include "content/public/test/test_renderer_host.h"
#include "net/base/isolation_info.h"
#include "net/cookies/site_for_cookies.h"
#include "services/network/public/cpp/resource_request.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom-shared.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {
namespace {

using ShieldsSettingsOriginTest = content::RenderViewHostTestHarness;

network::ResourceRequest MakeRequest(
    const GURL& url,
    net::IsolationInfo::RequestType request_type,
    const url::Origin& top_frame_origin) {
  network::ResourceRequest request;
  request.url = url;
  request.trusted_params.emplace();
  request.trusted_params->isolation_info = net::IsolationInfo::Create(
      request_type, top_frame_origin, top_frame_origin,
      net::SiteForCookies::FromOrigin(top_frame_origin));
  return request;
}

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

TEST_F(ShieldsSettingsOriginTest,
       MainFrameRequestUsesEachDestinationWithNonce) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://a.test/page"));
  auto request = MakeRequest(GURL("https://b.test/page"),
                             net::IsolationInfo::RequestType::kMainFrame,
                             url::Origin::Create(GURL("https://c.test")));
  const auto origin = url::Origin::Create(GURL("https://c.test"));
  request.trusted_params->isolation_info = net::IsolationInfo::Create(
      net::IsolationInfo::RequestType::kMainFrame, origin, origin,
      net::SiteForCookies::FromOrigin(origin),
      base::UnguessableToken::Create());
  request.request_initiator = url::Origin::Create(GURL("https://d.test"));

  EXPECT_EQ(GURL("https://b.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, main_rfh()->GetGlobalFrameToken(),
                request.trusted_params->isolation_info)
                .GetURL());
  request.url = GURL("https://e.test/redirected");
  EXPECT_EQ(GURL("https://e.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, main_rfh()->GetGlobalFrameToken(),
                request.trusted_params->isolation_info)
                .GetURL());
}

// This fallback cannot reproduce navigation-owned inheritance. It must use
// available isolation context rather than force defaults or read the outgoing
// document. See ForRequest()'s documented gap.
TEST_F(ShieldsSettingsOriginTest,
       MainFrameRequestWithoutUrlKeyUsesIsolationFallback) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://outgoing.test/page"));
  const auto request = MakeRequest(GURL("about:blank"),
                                   net::IsolationInfo::RequestType::kMainFrame,
                                   url::Origin::Create(GURL("https://a.test")));
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, main_rfh()->GetGlobalFrameToken(),
                request.trusted_params->isolation_info)
                .GetURL());
}

TEST_F(ShieldsSettingsOriginTest, SubFrameRequestUsesOutermostPage) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://a.test/page"));
  content::RenderFrameHost* child =
      content::RenderFrameHostTester::For(main_rfh())->AppendChild("child");
  child = content::NavigationSimulator::NavigateAndCommitFromDocument(
      GURL("https://b.test/frame"), child);
  auto request = MakeRequest(GURL("https://c.test/frame"),
                             net::IsolationInfo::RequestType::kSubFrame,
                             url::Origin::Create(GURL("https://other.test")));
  request.request_initiator = url::Origin::Create(GURL("https://b.test"));
  EXPECT_EQ(GURL("https://a.test/"), ShieldsSettingsOrigin::ForRequest(
                                         request, child->GetGlobalFrameToken(),
                                         request.trusted_params->isolation_info)
                                         .GetURL());
}

TEST_F(ShieldsSettingsOriginTest, FrameDefaultsOverrideIsolationFallback) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("data:text/html,hello"));
  const auto request = MakeRequest(
      GURL("https://c.test/frame"), net::IsolationInfo::RequestType::kSubFrame,
      url::Origin::Create(GURL("https://a.test")).DeriveNewOpaqueOrigin());
  EXPECT_TRUE(ShieldsSettingsOrigin::ForRequest(
                  request, main_rfh()->GetGlobalFrameToken(),
                  request.trusted_params->isolation_info)
                  .GetURL()
                  .is_empty());
}

TEST_F(ShieldsSettingsOriginTest, RequestWithoutFrameUsesIsolationFallback) {
  auto request = MakeRequest(GURL("https://c.test/fetch"),
                             net::IsolationInfo::RequestType::kOther,
                             url::Origin::Create(GURL("https://a.test")));
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kXhr);
  request.request_initiator = url::Origin::Create(GURL("https://b.test"));
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, {}, request.trusted_params->isolation_info)
                .GetURL());

  // Service-worker fetches can retain kMainFrame without being navigations.
  request.resource_type =
      static_cast<int>(blink::mojom::ResourceType::kMainFrame);
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, {}, request.trusted_params->isolation_info)
                .GetURL());
}

TEST_F(ShieldsSettingsOriginTest, IsolationFallbackUsesOpaquePrecursor) {
  const auto request = MakeRequest(
      GURL("https://c.test/fetch"), net::IsolationInfo::RequestType::kOther,
      url::Origin::Create(GURL("https://a.test")).DeriveNewOpaqueOrigin());
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, {}, request.trusted_params->isolation_info)
                .GetURL());
}

TEST_F(ShieldsSettingsOriginTest, MissingIsolationKeyDoesNotUseInitiatorOrUrl) {
  auto request =
      MakeRequest(GURL("https://c.test/fetch"),
                  net::IsolationInfo::RequestType::kOther, url::Origin());
  request.request_initiator = url::Origin::Create(GURL("https://b.test"));
  EXPECT_TRUE(ShieldsSettingsOrigin::ForRequest(
                  request, {}, request.trusted_params->isolation_info)
                  .GetURL()
                  .is_empty());
  EXPECT_TRUE(ShieldsSettingsOrigin::ForRequest(request, {}, std::nullopt)
                  .GetURL()
                  .is_empty());
}

}  // namespace
}  // namespace brave_shields
