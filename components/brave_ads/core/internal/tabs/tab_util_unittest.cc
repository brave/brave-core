/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/tabs/tab_util.h"

#include "brave/components/brave_ads/core/internal/tabs/tab_info.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

TEST(BraveAdsTabUtilTest, IsSameDomainOrHostForMatchingHost) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com/checkout")},
                    /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_TRUE(IsSameDomainOrHost(tab, GURL("https://brave.com/thank-you")));
}

TEST(BraveAdsTabUtilTest, IsSameDomainOrHostForMatchingRegistrableDomain) {
  // Arrange
  const TabInfo tab(
      /*id=*/1, /*is_visible=*/true,
      /*redirect_chain=*/{GURL("https://checkout.brave.com/cart")},
      /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_TRUE(IsSameDomainOrHost(tab, GURL("https://brave.com/thank-you")));
}

TEST(BraveAdsTabUtilTest, DoesNotHaveSameDomainOrHostForDifferentDomain) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com/checkout")},
                    /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_FALSE(IsSameDomainOrHost(
      tab, GURL("https://basicattentiontoken.org/thank-you")));
}

TEST(BraveAdsTabUtilTest, DoesNotHaveSameDomainOrHostForEmptyRedirectChain) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{}, /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_FALSE(IsSameDomainOrHost(tab, GURL("https://brave.com/thank-you")));
}

TEST(BraveAdsTabUtilTest, HasOrderExtractionActivityForResolvedId) {
  // Arrange
  TabInfo tab;
  tab.extracted_orders_by_campaign_id["campaign-id"].id = "336121537";

  // Act & Assert
  EXPECT_TRUE(HasOrderExtractionActivity(tab));
}

TEST(BraveAdsTabUtilTest, HasOrderExtractionActivityForResolvedValue) {
  // Arrange
  TabInfo tab;
  tab.extracted_orders_by_campaign_id["campaign-id"].value = "4.98";

  // Act & Assert
  EXPECT_TRUE(HasOrderExtractionActivity(tab));
}

TEST(BraveAdsTabUtilTest,
     HasOrderExtractionActivityForTaggedCampaignsWithNothingResolved) {
  // Arrange
  TabInfo tab;
  tab.extracted_orders_by_campaign_id["campaign-id"] = ExtractedOrderInfo();

  // Act & Assert
  EXPECT_TRUE(HasOrderExtractionActivity(tab));
}

TEST(BraveAdsTabUtilTest, DoesNotHaveOrderExtractionActivity) {
  // Act & Assert
  EXPECT_FALSE(HasOrderExtractionActivity(TabInfo()));
}

TEST(BraveAdsTabUtilTest,
     ShouldClearExtractedOrderWhenNavigatingToDifferentDomain) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com/checkout")},
                    /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_TRUE(ShouldClearExtractedOrder(
      /*does_exist=*/true, tab,
      /*new_redirect_chain=*/{GURL("https://basicattentiontoken.org")}));
}

TEST(BraveAdsTabUtilTest,
     DoesNotClearExtractedOrderWhenNavigatingToSameDomain) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com/checkout")},
                    /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_FALSE(ShouldClearExtractedOrder(
      /*does_exist=*/true, tab,
      /*new_redirect_chain=*/{GURL("https://brave.com/thank-you")}));
}

TEST(BraveAdsTabUtilTest,
     DoesNotClearExtractedOrderForTabWithNoPreviousRedirectChain) {
  // Arrange: a tab can exist with no redirect chain yet, e.g. one only known
  // to `TabManager` because media started playing before any navigation.
  const TabInfo tab;

  // Act & Assert
  EXPECT_FALSE(ShouldClearExtractedOrder(
      /*does_exist=*/true, tab,
      /*new_redirect_chain=*/{GURL("https://basicattentiontoken.org")}));
}

TEST(BraveAdsTabUtilTest, DoesNotClearExtractedOrderForTabThatDoesNotExist) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com/checkout")},
                    /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_FALSE(ShouldClearExtractedOrder(
      /*does_exist=*/false, tab,
      /*new_redirect_chain=*/{GURL("https://basicattentiontoken.org")}));
}

}  // namespace brave_ads
