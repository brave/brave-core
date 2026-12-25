// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ntp_background_images/browser/sponsored_content/site/sponsored_sites_top_sites_util.h"

#include <string>
#include <utility>
#include <vector>

#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ntp_background_images {

namespace {

mojom::SponsoredSitePtr CreateSponsoredSite(const std::string& target_url,
                                            bool has_genuine_visit = true) {
  return mojom::SponsoredSite::New(
      /*relative_image_url=*/"foo/logo.webp", /*title=*/"Foo",
      /*ad_disclosure=*/"Sponsored", target_url, has_genuine_visit);
}

std::vector<mojom::SponsoredSitePtr> CreateSponsoredSites(
    const std::vector<std::string>& target_urls) {
  std::vector<mojom::SponsoredSitePtr> sponsored_sites;
  for (const std::string& target_url : target_urls) {
    sponsored_sites.push_back(CreateSponsoredSite(target_url));
  }
  return sponsored_sites;
}

std::vector<std::string> GetTargetUrls(
    const std::vector<TopSitesSponsoredSite>& top_sites_sponsored_sites) {
  std::vector<std::string> target_urls;
  for (const TopSitesSponsoredSite& top_sites_sponsored_site :
       top_sites_sponsored_sites) {
    target_urls.push_back(top_sites_sponsored_site.sponsored_site->target_url);
  }
  return target_urls;
}

}  // namespace

TEST(SponsoredSitesTopSitesUtilTest,
     GetSponsoredSiteReplacingTopSiteWithSameHost) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(CreateSponsoredSites({"https://foo.com"}),
                                   {GURL("https://foo.com/bar")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_EQ("https://foo.com",
            top_sites_sponsored_sites[0].sponsored_site->target_url);
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://foo.com/bar")));
}

TEST(SponsoredSitesTopSitesUtilTest, DoNotGetSponsoredSiteWithoutGenuineVisit) {
  // Arrange
  std::vector<mojom::SponsoredSitePtr> sponsored_sites;
  sponsored_sites.push_back(
      CreateSponsoredSite("https://foo.com", /*has_genuine_visit=*/false));

  // Act & Assert
  EXPECT_THAT(GetSponsoredSitesForTopSites(std::move(sponsored_sites),
                                           {GURL("https://foo.com")}),
              ::testing::IsEmpty());
}

TEST(SponsoredSitesTopSitesUtilTest, GetSponsoredSiteForTopSiteWithWww) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(CreateSponsoredSites({"https://foo.com"}),
                                   {GURL("https://www.foo.com")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://www.foo.com")));
}

TEST(SponsoredSitesTopSitesUtilTest,
     GetSponsoredSiteWithWwwForTopSiteWithoutWww) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(
          CreateSponsoredSites({"https://www.foo.com"}),
          {GURL("https://foo.com")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://foo.com")));
}

TEST(SponsoredSitesTopSitesUtilTest, DoNotGetSponsoredSiteForSubdomain) {
  // Act & Assert
  EXPECT_THAT(
      GetSponsoredSitesForTopSites(CreateSponsoredSites({"https://foo.com"}),
                                   {GURL("https://news.foo.com")}),
      ::testing::IsEmpty());
}

TEST(SponsoredSitesTopSitesUtilTest,
     GetSponsoredSiteIgnoringSchemePortAndHostCase) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(CreateSponsoredSites({"https://foo.com"}),
                                   {GURL("http://FOO.com:8080")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("http://foo.com:8080")));
}

TEST(SponsoredSitesTopSitesUtilTest,
     GetSponsoredSiteOnceReplacingAllMatchingTopSites) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(
          CreateSponsoredSites({"https://foo.com"}),
          {GURL("https://foo.com"), GURL("https://bar.com"),
           GURL("https://www.foo.com")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://foo.com"),
                                     GURL("https://www.foo.com")));
}

TEST(SponsoredSitesTopSitesUtilTest,
     GetSponsoredSiteWithoutReplacingTopSiteWithQuery) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(CreateSponsoredSites({"https://foo.com"}),
                                   {GURL("https://foo.com/search?q=bar")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::IsEmpty());
}

TEST(SponsoredSitesTopSitesUtilTest,
     GetSponsoredSiteReplacingTopSiteWithEmptyQuery) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(CreateSponsoredSites({"https://foo.com"}),
                                   {GURL("https://foo.com/?")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://foo.com/?")));
}

TEST(SponsoredSitesTopSitesUtilTest,
     DoNotGetSponsoredSiteWithInvalidTargetUrl) {
  // Act & Assert
  EXPECT_THAT(GetSponsoredSitesForTopSites(CreateSponsoredSites({"invalid"}),
                                           {GURL("https://foo.com")}),
              ::testing::IsEmpty());
}

TEST(SponsoredSitesTopSitesUtilTest,
     DoNotGetSponsoredSiteWithoutTargetUrlHost) {
  // Act & Assert
  EXPECT_THAT(GetSponsoredSitesForTopSites(
                  CreateSponsoredSites({"file:///foo"}), {GURL("file:///bar")}),
              ::testing::IsEmpty());
}

TEST(SponsoredSitesTopSitesUtilTest, DoNotGetSponsoredSiteForInvalidTopSite) {
  // Act & Assert
  EXPECT_THAT(GetSponsoredSitesForTopSites(
                  CreateSponsoredSites({"https://foo.com"}), {GURL("invalid")}),
              ::testing::IsEmpty());
}

TEST(SponsoredSitesTopSitesUtilTest, DoNotGetSponsoredSitesWithoutTopSites) {
  // Act & Assert
  EXPECT_THAT(GetSponsoredSitesForTopSites(
                  CreateSponsoredSites({"https://foo.com"}), {}),
              ::testing::IsEmpty());
}

TEST(SponsoredSitesTopSitesUtilTest, GetSponsoredSitesInOrder) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(
          CreateSponsoredSites(
              {"https://foo.com", "https://qux.com", "https://bar.com"}),
          {GURL("https://bar.com"), GURL("https://foo.com")});

  // Assert
  EXPECT_THAT(GetTargetUrls(top_sites_sponsored_sites),
              ::testing::ElementsAre("https://foo.com", "https://bar.com"));
}

TEST(SponsoredSitesTopSitesUtilTest,
     GetOnlyMatchingSponsoredSitesFromMixedSponsoredSites) {
  // Arrange
  std::vector<mojom::SponsoredSitePtr> sponsored_sites;
  sponsored_sites.push_back(
      CreateSponsoredSite("https://foo.com", /*has_genuine_visit=*/false));
  sponsored_sites.push_back(CreateSponsoredSite("invalid"));
  sponsored_sites.push_back(CreateSponsoredSite("https://bar.com"));

  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(
          std::move(sponsored_sites),
          {GURL("https://foo.com"), GURL("https://bar.com")});

  // Assert
  ASSERT_EQ(1U, top_sites_sponsored_sites.size());
  EXPECT_EQ("https://bar.com",
            top_sites_sponsored_sites[0].sponsored_site->target_url);
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://bar.com")));
}

TEST(SponsoredSitesTopSitesUtilTest,
     GetSponsoredSitesReplacingSameTopSiteForSameAdvertiserDomain) {
  // Act
  const std::vector<TopSitesSponsoredSite> top_sites_sponsored_sites =
      GetSponsoredSitesForTopSites(
          CreateSponsoredSites({"https://foo.com", "https://www.foo.com/bar"}),
          {GURL("https://foo.com")});

  // Assert
  ASSERT_EQ(2U, top_sites_sponsored_sites.size());
  EXPECT_THAT(top_sites_sponsored_sites[0].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://foo.com")));
  EXPECT_THAT(top_sites_sponsored_sites[1].replaced_top_sites,
              ::testing::ElementsAre(GURL("https://foo.com")));
}

}  // namespace ntp_background_images
