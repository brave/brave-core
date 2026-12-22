// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ntp_background_images/browser/sponsored_content/site/sponsored_sites_matching_util.h"

#include <string>
#include <utility>
#include <vector>

#include "base/containers/to_vector.h"
#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.h"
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
  return base::ToVector(target_urls, [](const std::string& target_url) {
    return CreateSponsoredSite(target_url);
  });
}

std::vector<std::string> GetTargetUrls(
    const std::vector<MatchedSponsoredSite>& matched_sponsored_sites) {
  return base::ToVector(
      matched_sponsored_sites,
      [](const MatchedSponsoredSite& matched_sponsored_site) {
        return matched_sponsored_site.sponsored_site->target_url;
      });
}

std::vector<std::vector<GURL>> GetReplacedTopSites(
    const std::vector<MatchedSponsoredSite>& matched_sponsored_sites) {
  return base::ToVector(matched_sponsored_sites,
                        &MatchedSponsoredSite::replaced_top_sites);
}

}  // namespace

TEST(SponsoredSitesMatchingUtilTest, GetSponsoredSiteForMatchingTopSite) {
  struct TestCase {
    std::string name;
    std::string target_url;
    GURL top_site;
    std::vector<GURL> expected_replaced_top_sites;
  };
  const TestCase test_cases[] = {
      {"ReplacingTopSiteWithSameHost",
       "https://foo.com",
       GURL("https://foo.com/bar"),
       {GURL("https://foo.com/bar")}},
      {"ForTopSiteWithWww",
       "https://foo.com",
       GURL("https://www.foo.com"),
       {GURL("https://www.foo.com")}},
      {"WithWwwForTopSiteWithoutWww",
       "https://www.foo.com",
       GURL("https://foo.com"),
       {GURL("https://foo.com")}},
      {"IgnoringSchemePortAndHostCase",
       "https://foo.com",
       GURL("http://FOO.com:8080"),
       {GURL("http://foo.com:8080")}},
      {"WithoutReplacingTopSiteWithQuery",
       "https://foo.com",
       GURL("https://foo.com/search?q=bar"),
       {}},
      {"ReplacingTopSiteWithEmptyQuery",
       "https://foo.com",
       GURL("https://foo.com/?"),
       {GURL("https://foo.com/?")}},
  };

  for (const auto& test_case : test_cases) {
    SCOPED_TRACE(test_case.name);

    // Act
    const std::vector<MatchedSponsoredSite> matched_sponsored_sites =
        GetSponsoredSitesForTopSites(
            CreateSponsoredSites({test_case.target_url}), {test_case.top_site});

    // Assert
    EXPECT_THAT(GetTargetUrls(matched_sponsored_sites),
                ::testing::ElementsAre(test_case.target_url));
    EXPECT_THAT(GetReplacedTopSites(matched_sponsored_sites),
                ::testing::ElementsAre(::testing::ElementsAreArray(
                    test_case.expected_replaced_top_sites)));
  }
}

TEST(SponsoredSitesMatchingUtilTest, DoNotGetSponsoredSiteWithoutGenuineVisit) {
  // Arrange
  std::vector<mojom::SponsoredSitePtr> sponsored_sites;
  sponsored_sites.push_back(
      CreateSponsoredSite("https://foo.com", /*has_genuine_visit=*/false));

  // Act & Assert
  EXPECT_THAT(GetSponsoredSitesForTopSites(std::move(sponsored_sites),
                                           {GURL("https://foo.com")}),
              ::testing::IsEmpty());
}

TEST(SponsoredSitesMatchingUtilTest,
     GetSponsoredSiteOnceReplacingAllMatchingTopSites) {
  // Act
  const std::vector<MatchedSponsoredSite> matched_sponsored_sites =
      GetSponsoredSitesForTopSites(
          CreateSponsoredSites({"https://foo.com"}),
          {GURL("https://foo.com"), GURL("https://bar.com"),
           GURL("https://www.foo.com")});

  // Assert
  EXPECT_THAT(GetReplacedTopSites(matched_sponsored_sites),
              ::testing::ElementsAre(::testing::ElementsAre(
                  GURL("https://foo.com"), GURL("https://www.foo.com"))));
}

TEST(SponsoredSitesMatchingUtilTest,
     DoNotGetSponsoredSiteWithoutMatchingTopSite) {
  struct TestCase {
    std::string name;
    std::string target_url;
    std::vector<GURL> top_sites;
  };
  const TestCase test_cases[] = {
      {"ForSubdomain", "https://foo.com", {GURL("https://news.foo.com")}},
      {"WithInvalidTargetUrl", "invalid", {GURL("https://foo.com")}},
      {"WithoutTargetUrlHost", "file:///foo", {GURL("file:///bar")}},
      {"WithEmptyAdvertiserDomain", "https://www.", {GURL("file:///bar")}},
      {"ForInvalidTopSite", "https://foo.com", {GURL("invalid")}},
      {"WithoutTopSites", "https://foo.com", {}},
  };

  for (const auto& test_case : test_cases) {
    SCOPED_TRACE(test_case.name);

    // Act & Assert
    EXPECT_THAT(
        GetSponsoredSitesForTopSites(
            CreateSponsoredSites({test_case.target_url}), test_case.top_sites),
        ::testing::IsEmpty());
  }
}

TEST(SponsoredSitesMatchingUtilTest, GetSponsoredSitesInOrder) {
  // Act
  const std::vector<MatchedSponsoredSite> matched_sponsored_sites =
      GetSponsoredSitesForTopSites(
          CreateSponsoredSites(
              {"https://foo.com", "https://qux.com", "https://bar.com"}),
          {GURL("https://bar.com"), GURL("https://foo.com")});

  // Assert
  EXPECT_THAT(GetTargetUrls(matched_sponsored_sites),
              ::testing::ElementsAre("https://foo.com", "https://bar.com"));
}

TEST(SponsoredSitesMatchingUtilTest,
     GetOnlyMatchingSponsoredSitesFromMixedSponsoredSites) {
  // Arrange
  std::vector<mojom::SponsoredSitePtr> sponsored_sites;
  sponsored_sites.push_back(
      CreateSponsoredSite("https://foo.com", /*has_genuine_visit=*/false));
  sponsored_sites.push_back(CreateSponsoredSite("invalid"));
  sponsored_sites.push_back(CreateSponsoredSite("https://bar.com"));

  // Act
  const std::vector<MatchedSponsoredSite> matched_sponsored_sites =
      GetSponsoredSitesForTopSites(
          std::move(sponsored_sites),
          {GURL("https://foo.com"), GURL("https://bar.com")});

  // Assert
  EXPECT_THAT(GetTargetUrls(matched_sponsored_sites),
              ::testing::ElementsAre("https://bar.com"));
  EXPECT_THAT(
      GetReplacedTopSites(matched_sponsored_sites),
      ::testing::ElementsAre(::testing::ElementsAre(GURL("https://bar.com"))));
}

TEST(SponsoredSitesMatchingUtilTest,
     GetSponsoredSitesReplacingSameTopSiteForSameAdvertiserDomain) {
  // Act
  const std::vector<MatchedSponsoredSite> matched_sponsored_sites =
      GetSponsoredSitesForTopSites(
          CreateSponsoredSites({"https://foo.com", "https://www.foo.com/bar"}),
          {GURL("https://foo.com")});

  // Assert
  EXPECT_THAT(
      GetReplacedTopSites(matched_sponsored_sites),
      ::testing::ElementsAre(::testing::ElementsAre(GURL("https://foo.com")),
                             ::testing::ElementsAre(GURL("https://foo.com"))));
}

}  // namespace ntp_background_images
