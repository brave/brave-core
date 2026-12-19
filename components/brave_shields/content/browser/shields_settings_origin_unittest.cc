/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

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

TEST_F(ShieldsSettingsOriginTest, MainFrameRequestUsesDestination) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://a.test/page"));
  const auto request = MakeRequest(GURL("https://b.test/page"),
                                   net::IsolationInfo::RequestType::kMainFrame,
                                   url::Origin::Create(GURL("https://c.test")));

  // Neither the frame's page, the isolation info's top frame nor the initiator
  // is used.
  EXPECT_EQ(GURL("https://b.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, main_rfh()->GetGlobalFrameToken(),
                url::Origin::Create(GURL("https://d.test")))
                .GetURL());
}

TEST_F(ShieldsSettingsOriginTest, MainFrameRequestToOpaqueUrlUsesDefaults) {
  const auto request =
      MakeRequest(GURL("data:text/html,hello"),
                  net::IsolationInfo::RequestType::kMainFrame, url::Origin());
  EXPECT_TRUE(ShieldsSettingsOrigin::ForRequest(
                  request, {}, url::Origin::Create(GURL("https://a.test")))
                  .GetURL()
                  .is_empty());
}

TEST_F(ShieldsSettingsOriginTest, SubFrameRequestUsesOutermostPage) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://a.test/page"));
  content::RenderFrameHost* child =
      content::RenderFrameHostTester::For(main_rfh())->AppendChild("child");
  child = content::NavigationSimulator::NavigateAndCommitFromDocument(
      GURL("https://b.test/frame"), child);
  const auto request = MakeRequest(GURL("https://c.test/frame"),
                                   net::IsolationInfo::RequestType::kSubFrame,
                                   url::Origin::Create(GURL("https://a.test")));

  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForRequest(
                request, child->GetGlobalFrameToken(),
                url::Origin::Create(GURL("https://b.test")))
                .GetURL());
}

// Requests without a frame keep the previous behavior until content carries a
// worker's key. See the known gaps in the header.
TEST_F(ShieldsSettingsOriginTest,
       RequestWithoutFrameUsesCompatibilityFallback) {
  const auto b_test = url::Origin::Create(GURL("https://b.test"));
  auto request = MakeRequest(GURL("https://c.test/fetch"),
                             net::IsolationInfo::RequestType::kOther,
                             url::Origin::Create(GURL("https://a.test")));
  request.resource_type = static_cast<int>(blink::mojom::ResourceType::kXhr);

  // The initiator, not the isolation info's top frame.
  EXPECT_EQ(GURL("https://b.test/"),
            ShieldsSettingsOrigin::ForRequest(request, {}, b_test).GetURL());
  // An opaque initiator selects the profile defaults.
  EXPECT_TRUE(ShieldsSettingsOrigin::ForRequest(request, {},
                                                b_test.DeriveNewOpaqueOrigin())
                  .GetURL()
                  .is_empty());
  // The request URL without an initiator.
  EXPECT_EQ(
      GURL("https://c.test/"),
      ShieldsSettingsOrigin::ForRequest(request, {}, std::nullopt).GetURL());

  // A main-frame resource that isn't a main-frame navigation, such as a
  // service worker's fetch for a navigation, uses the request URL unless its
  // initiator is opaque.
  request.resource_type =
      static_cast<int>(blink::mojom::ResourceType::kMainFrame);
  EXPECT_EQ(GURL("https://c.test/"),
            ShieldsSettingsOrigin::ForRequest(request, {}, b_test).GetURL());
  EXPECT_TRUE(ShieldsSettingsOrigin::ForRequest(request, {},
                                                b_test.DeriveNewOpaqueOrigin())
                  .GetURL()
                  .is_empty());
}

}  // namespace
}  // namespace brave_shields
