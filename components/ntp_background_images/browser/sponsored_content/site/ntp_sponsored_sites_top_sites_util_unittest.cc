/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ntp_background_images/browser/sponsored_content/site/ntp_sponsored_sites_top_sites_util.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ntp_background_images {

namespace {

struct SponsoredSiteInfo {
  std::string_view target_url;
  bool has_genuine_visit = false;
};

std::vector<mojom::SponsoredSitePtr> CreateSponsoredSites(
    std::initializer_list<SponsoredSiteInfo> sponsored_site_infos) {
  std::vector<mojom::SponsoredSitePtr> sponsored_sites;
  for (const auto& sponsored_site_info : sponsored_site_infos) {
    mojom::SponsoredSitePtr sponsored_site = mojom::SponsoredSite::New();
    sponsored_site->target_url = std::string(sponsored_site_info.target_url);
    sponsored_site->has_genuine_visit = sponsored_site_info.has_genuine_visit;
    sponsored_sites.push_back(std::move(sponsored_site));
  }
  return sponsored_sites;
}

auto SponsoredSiteTargetUrlIs(std::string_view target_url) {
  return ::testing::Pointee(::testing::Field(&mojom::SponsoredSite::target_url,
                                             std::string(target_url)));
}

}  // namespace

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsNoSponsoredSitesWhenNoTopSites) {
  EXPECT_THAT(SponsoredSitesMatchingTopSites(
                  /*top_sites=*/{},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsSponsoredSiteMatchingTopSite) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://foo.com"), GURL("https://bar.com")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://bar.com")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     DoesNotReturnSponsoredSiteWithoutGenuineVisit) {
  EXPECT_THAT(SponsoredSitesMatchingTopSites(
                  {GURL("https://bar.com")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/false}})),
              ::testing::IsEmpty());
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     DoesNotReturnSponsoredSiteWithInvalidTargetUrl) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://bar.com")},
          CreateSponsoredSites({{"not-a-url", /*has_genuine_visit=*/true}})),
      ::testing::IsEmpty());
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsSponsoredSiteMatchingWwwVariantOfTopSite) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://www.bar.com")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://bar.com")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsSponsoredSiteWithWwwTargetUrlMatchingTopSite) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://bar.com")},
          CreateSponsoredSites(
              {{"https://www.bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://www.bar.com")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     DoesNotReturnSponsoredSiteForUnrelatedSubdomain) {
  EXPECT_THAT(SponsoredSitesMatchingTopSites(
                  {GURL("https://foo.bar.com")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsSponsoredSiteMatchingTopSiteWithSearchQuery) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://www.bar.com/s?k=waldo")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://bar.com")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsOnlyMatchingSponsoredSitesInOriginalOrder) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://foo.com"), GURL("https://qux.com"),
           GURL("https://bar.com")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true},
               {"https://baz.com", /*has_genuine_visit=*/true},
               {"https://foo.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://bar.com"),
                             SponsoredSiteTargetUrlIs("https://foo.com")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsSponsoredSiteWhenTopSiteHostHasDifferentCase) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://WWW.Bar.COM")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://bar.com")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsSponsoredSiteWhenTopSiteHasPort) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://bar.com:8080")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://bar.com")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsBothSponsoredSitesWhenTheyShareDomain) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("https://bar.com")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true},
               {"https://www.bar.com/deals", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(
          SponsoredSiteTargetUrlIs("https://bar.com"),
          SponsoredSiteTargetUrlIs("https://www.bar.com/deals")));
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     DoesNotReturnSponsoredSiteWhenTopSiteUrlIsInvalid) {
  EXPECT_THAT(SponsoredSitesMatchingTopSites(
                  {GURL("not-a-url")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPSponsoredSitesMatchingTopSitesTest,
     ReturnsSponsoredSiteWhenTopSiteSchemeDiffers) {
  EXPECT_THAT(
      SponsoredSitesMatchingTopSites(
          {GURL("http://bar.com")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(SponsoredSiteTargetUrlIs("https://bar.com")));
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     ReturnsNoTopSitesWhenNoTopSites) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  /*top_sites=*/{},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     ReturnsTopSitesUnchangedWhenNoSponsoredSites) {
  EXPECT_THAT(
      TopSitesWithoutSponsoredSiteDuplicates(
          {GURL("https://foo.com"), GURL("https://baz.com")},
          /*sponsored_sites=*/{}),
      ::testing::ElementsAre(GURL("https://foo.com"), GURL("https://baz.com")));
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     KeepsTopSiteWhenSubdomainDiffersFromAdvertiserDomain) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://foo.bar.com")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::ElementsAre(GURL("https://foo.bar.com")));
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     RemovesTopSiteWhenItIsWwwVariantOfAdvertiserDomain) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://www.bar.com")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     RemovesTopSiteWhenAdvertiserDomainIsItsWwwVariant) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://bar.com")},
                  CreateSponsoredSites(
                      {{"https://www.bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     KeepsTopSiteWithInvalidUrl) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("not-a-url")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::ElementsAre(GURL("not-a-url")));
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     KeepsTopSiteWithSearchQueryWhenDomainMatches) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://www.bar.com/s?k=waldo")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::ElementsAre(GURL("https://www.bar.com/s?k=waldo")));
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     RemovesDuplicatesOfMultipleSponsoredSites) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://bar.com"), GURL("https://qux.com"),
                   GURL("https://foo.com")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true},
                       {"https://foo.com", /*has_genuine_visit=*/true}})),
              ::testing::ElementsAre(GURL("https://qux.com")));
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     RemovesTopSiteWhenQueryIsEmpty) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://bar.com/?")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     RemovesTopSiteWhenHostHasDifferentCaseOrPort) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://WWW.Bar.COM"), GURL("https://bar.com:8080")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/true}})),
              ::testing::IsEmpty());
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     KeepsTopSitesWhenSponsoredSiteTargetUrlIsInvalid) {
  EXPECT_THAT(
      TopSitesWithoutSponsoredSiteDuplicates(
          {GURL("https://bar.com")},
          CreateSponsoredSites({{"not-a-url", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(GURL("https://bar.com")));
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     RemovesTopSiteRegardlessOfGenuineVisit) {
  EXPECT_THAT(TopSitesWithoutSponsoredSiteDuplicates(
                  {GURL("https://bar.com")},
                  CreateSponsoredSites(
                      {{"https://bar.com", /*has_genuine_visit=*/false}})),
              ::testing::IsEmpty());
}

TEST(NTPTopSitesWithoutSponsoredSiteDuplicatesTest,
     KeepsOrderOfRemainingTopSitesWhenDuplicateIsInMiddle) {
  EXPECT_THAT(
      TopSitesWithoutSponsoredSiteDuplicates(
          {GURL("https://foo.com"), GURL("https://bar.com"),
           GURL("https://baz.com"), GURL("https://qux.com")},
          CreateSponsoredSites(
              {{"https://bar.com", /*has_genuine_visit=*/true}})),
      ::testing::ElementsAre(GURL("https://foo.com"), GURL("https://baz.com"),
                             GURL("https://qux.com")));
}

}  // namespace ntp_background_images
