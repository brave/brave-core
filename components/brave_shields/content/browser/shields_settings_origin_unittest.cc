/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include <optional>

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

TEST_F(ShieldsSettingsOriginTest, DocumentRequestsUseOutermostPage) {
  content::NavigationSimulator::NavigateAndCommitFromBrowser(
      web_contents(), GURL("https://a.test/page"));
  content::RenderFrameHost* child =
      content::RenderFrameHostTester::For(main_rfh())->AppendChild("child");
  child = content::NavigationSimulator::NavigateAndCommitFromDocument(
      GURL("https://b.test/frame"), child);
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForDocumentRequests(*child).GetURL());
  EXPECT_EQ(GURL("https://a.test/"),
            ShieldsSettingsOrigin::ForDocumentRequests(*main_rfh()).GetURL());
}

TEST_F(ShieldsSettingsOriginTest, MainFrameNavigationRequestUsesEachHop) {
  network::ResourceRequest request;
  request.url = GURL("https://b.test/page");
  request.request_initiator = url::Origin::Create(GURL("https://d.test"));
  EXPECT_EQ(
      GURL("https://b.test/"),
      ShieldsSettingsOrigin::ForMainFrameNavigationRequest(request).GetURL());
  request.url = GURL("https://e.test/redirected");
  EXPECT_EQ(
      GURL("https://e.test/"),
      ShieldsSettingsOrigin::ForMainFrameNavigationRequest(request).GetURL());
}

// The tests below cover the temporary fallback for requests without a frame.
// See the TODO on ShieldsSettingsOrigin::ForFramelessRequest().
TEST_F(ShieldsSettingsOriginTest, FramelessRequestUsesIsolationTopFrame) {
  const auto request = MakeRequest(GURL("https://c.test/fetch"),
                                   net::IsolationInfo::RequestType::kOther,
                                   url::Origin::Create(GURL("https://a.test")));
  EXPECT_EQ(GURL("https://a.test/"), ShieldsSettingsOrigin::ForFramelessRequest(
                                         request.trusted_params->isolation_info)
                                         .GetURL());
}

TEST_F(ShieldsSettingsOriginTest,
       FramelessRequestUsesPrecursorOfOpaqueTopFrame) {
  const auto request = MakeRequest(
      GURL("https://c.test/fetch"), net::IsolationInfo::RequestType::kOther,
      url::Origin::Create(GURL("https://a.test")).DeriveNewOpaqueOrigin());
  EXPECT_EQ(GURL("https://a.test/"), ShieldsSettingsOrigin::ForFramelessRequest(
                                         request.trusted_params->isolation_info)
                                         .GetURL());
}

TEST_F(ShieldsSettingsOriginTest, FramelessRequestWithoutTopFrameUsesDefaults) {
  const auto request =
      MakeRequest(GURL("https://c.test/fetch"),
                  net::IsolationInfo::RequestType::kOther, url::Origin());
  EXPECT_TRUE(ShieldsSettingsOrigin::ForFramelessRequest(
                  request.trusted_params->isolation_info)
                  .GetURL()
                  .is_empty());
  EXPECT_TRUE(ShieldsSettingsOrigin::ForFramelessRequest(std::nullopt)
                  .GetURL()
                  .is_empty());
}

}  // namespace
}  // namespace brave_shields
