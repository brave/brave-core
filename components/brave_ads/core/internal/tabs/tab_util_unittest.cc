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

TEST(BraveAdsTabUtilTest, IsSameDomainForMatchingHost) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com/checkout")},
                    /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_TRUE(IsSameDomain(tab, GURL("https://brave.com/thank-you")));
}

TEST(BraveAdsTabUtilTest, IsSameDomainForMatchingRegistrableDomain) {
  // Arrange
  const TabInfo tab(
      /*id=*/1, /*is_visible=*/true,
      /*redirect_chain=*/{GURL("https://checkout.brave.com/cart")},
      /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_TRUE(IsSameDomain(tab, GURL("https://brave.com/thank-you")));
}

TEST(BraveAdsTabUtilTest, DoesNotHaveSameDomainForDifferentDomain) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com/checkout")},
                    /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_FALSE(
      IsSameDomain(tab, GURL("https://basicattentiontoken.org/thank-you")));
}

TEST(BraveAdsTabUtilTest, DoesNotHaveSameDomainForEmptyRedirectChain) {
  // Arrange
  const TabInfo tab(/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{}, /*is_playing_media=*/false);

  // Act & Assert
  EXPECT_FALSE(IsSameDomain(tab, GURL("https://brave.com/thank-you")));
}

TEST(BraveAdsTabUtilTest, HasExtractedOrderForId) {
  // Arrange
  TabInfo tab;
  tab.extracted_order.id = "336121537";

  // Act & Assert
  EXPECT_TRUE(HasExtractedOrder(tab));
}

TEST(BraveAdsTabUtilTest, HasExtractedOrderForValue) {
  // Arrange
  TabInfo tab;
  tab.extracted_order.value = "4.98";

  // Act & Assert
  EXPECT_TRUE(HasExtractedOrder(tab));
}

TEST(BraveAdsTabUtilTest, DoesNotHaveExtractedOrder) {
  // Act & Assert
  EXPECT_FALSE(HasExtractedOrder(TabInfo()));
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
