/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/tabs/tab_manager.h"

#include "base/scoped_observation.h"
#include "brave/components/brave_ads/core/internal/ad_units/test/ad_test_constants.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/tabs/tab_manager_observer.h"
#include "brave/components/brave_ads/core/internal/tabs/test/tab_manager_observer_mock.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

class BraveAdsTabManagerTest : public test::TestBase {
 protected:
  void SetUp() override {
    test::TestBase::SetUp();

    observation_.Observe(&TabManager::GetInstance());
  }

  ::testing::StrictMock<TabManagerObserverMock> tab_manager_observer_mock_;
  base::ScopedObservation<TabManager, TabManagerObserver> observation_{
      &tab_manager_observer_mock_};
};

TEST_F(BraveAdsTabManagerTest, OpenNewTab) {
  // Act & Assert
  EXPECT_CALL(
      tab_manager_observer_mock_,
      OnDidOpenNewTab(TabInfo{/*id=*/1,
                              /*is_visible=*/true,
                              /*redirect_chain=*/{GURL("https://brave.com")},
                              /*is_playing_media=*/false}));
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
}

TEST_F(BraveAdsTabManagerTest, DoNotChangeOccludedTabIfMatchingRedirectChain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/false);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange).Times(0);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/false);
}

TEST_F(BraveAdsTabManagerTest, DoNotChangeVisibleTabIfMatchingRedirectChain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange).Times(0);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
}

TEST_F(BraveAdsTabManagerTest, DoNotNotifyForRestoredTabs) {
  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab).Times(0);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange).Times(0);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus).Times(0);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/true, /*is_visible=*/true);
}

TEST_F(BraveAdsTabManagerTest,
       DoNotNotifyTabDidChangeIfReturningToPreviouslyCommittedNavigation) {
  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange).Times(0);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/false, /*is_restoring=*/true, /*is_visible=*/true);
}

TEST_F(BraveAdsTabManagerTest, ChangeTabFocusToOccluded) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus(/*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/false);
}

TEST_F(BraveAdsTabManagerTest, ChangeTabFocusToVisible) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/false);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus(/*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
}

TEST_F(BraveAdsTabManagerTest, ChangeOccudedTabIfMismatchingRedirectChain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/false);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabDidChange(TabInfo{
                  /*id=*/1,
                  /*is_visible=*/false,
                  /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
                  /*is_playing_media=*/
                  false}));
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1,
      /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/false);
}

TEST_F(BraveAdsTabManagerTest, ChangeVisibleTabIfMismatchingRedirectChain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabDidChange(TabInfo{
                  /*id=*/1,
                  /*is_visible=*/true,
                  /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
                  /*is_playing_media=*/
                  false}));
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1,
      /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
}

TEST_F(BraveAdsTabManagerTest, CloseTab) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnDidCloseTab(/*tab_id=*/1));
  ads_client_notifier_.NotifyDidCloseTab(/*tab_id=*/1);
}

TEST_F(BraveAdsTabManagerTest, FailToLoadTab) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_CALL(
      tab_manager_observer_mock_,
      OnTabDidFailToLoad(TabInfo{/*id=*/1,
                                 /*is_visible=*/true,
                                 /*redirect_chain=*/{GURL("https://brave.com")},
                                 /*is_playing_media=*/false}));
  ads_client_notifier_.NotifyTabDidFailToLoad(/*tab_id=*/1);
}

TEST_F(BraveAdsTabManagerTest, IsPlayingMedia) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabDidStartPlayingMedia(/*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(/*tab_id=*/1);

  // Act & Assert
  EXPECT_TRUE(TabManager::GetInstance().IsPlayingMedia(/*tab_id=*/1));
}

TEST_F(BraveAdsTabManagerTest, IsNotPlayingMedia) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_FALSE(TabManager::GetInstance().IsPlayingMedia(/*tab_id=*/1));
}

TEST_F(BraveAdsTabManagerTest, StartPlayingMedia) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabDidStartPlayingMedia(/*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(/*tab_id=*/1);
}

TEST_F(BraveAdsTabManagerTest, DoNotStartPlayingMediaIfAlreadyPlaying) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false,
      /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabDidStartPlayingMedia(/*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(/*tab_id=*/1);

  // Act & Assert
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(/*tab_id=*/1);
}

TEST_F(BraveAdsTabManagerTest, StopPlayingMedia) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabDidStartPlayingMedia(/*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(/*tab_id=*/1);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabDidStopPlayingMedia(/*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidStopPlayingMedia(/*tab_id=*/1);
}

TEST_F(BraveAdsTabManagerTest, GetVisibleTab) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  const TabInfo tab{/*id=*/1, /*is_visible=*/true,
                    /*redirect_chain=*/{GURL("https://brave.com")},
                    /*is_playing_media=*/
                    false};
  EXPECT_EQ(tab, TabManager::GetInstance().MaybeGetVisible());
}

TEST_F(BraveAdsTabManagerTest, DoNotGetVisibleTabIfNoTabs) {
  // Act & Assert
  EXPECT_FALSE(TabManager::GetInstance().MaybeGetVisible());
}

TEST_F(BraveAdsTabManagerTest, GetTabForId) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/2,
      /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  const TabInfo tab{
      /*id=*/2, /*is_visible=*/true,
      /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
      /*is_playing_media=*/
      false};
  EXPECT_EQ(tab, TabManager::GetInstance().MaybeGetForId(2));
}

TEST_F(BraveAdsTabManagerTest, DoNotGetIfMissingTab) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act & Assert
  EXPECT_FALSE(TabManager::GetInstance().MaybeGetForId(2));
}

TEST_F(BraveAdsTabManagerTest, DoNotGetIfNoTabs) {
  // Act & Assert
  EXPECT_FALSE(TabManager::GetInstance().MaybeGetForId(1));
}

TEST_F(BraveAdsTabManagerTest, SetOrderIdExtractedForTab) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_EQ("336121537", extracted_order.id);
}

TEST_F(BraveAdsTabManagerTest, SetOrderValueExtractedForTab) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/false,
                                  /*value_requested=*/true));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{},
      /*value_extraction_campaign_ids=*/{test::kCampaignId},
      /*id_requested=*/false,
      /*id=*/std::nullopt, /*value_requested=*/true, /*value=*/"4.98",
      /*currency=*/"EUR");

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_THAT(extracted_order,
              ::testing::FieldsAre(/*id=*/std::nullopt, /*value=*/"4.98",
                                   /*currency=*/"EUR"));
}

TEST_F(BraveAdsTabManagerTest,
       RetainsExtractedOrderIdWhenLaterPageFindsNothing) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false))
      .Times(2);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Act
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/std::nullopt, /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_EQ("336121537", extracted_order.id);
}

TEST_F(BraveAdsTabManagerTest,
       UpdatesExtractedOrderIdWhenLaterPageFindsAnotherId) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false))
      .Times(2);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Act
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"981132465", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_EQ("981132465", extracted_order.id);
}

TEST_F(BraveAdsTabManagerTest,
       RetainsExtractedOrderValueWhenLaterPageFindsNothing) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/false,
                                  /*value_requested=*/true))
      .Times(2);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{},
      /*value_extraction_campaign_ids=*/{test::kCampaignId},
      /*id_requested=*/false,
      /*id=*/std::nullopt, /*value_requested=*/true, /*value=*/"4.98",
      /*currency=*/"EUR");

  // Act
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{},
      /*value_extraction_campaign_ids=*/{test::kCampaignId},
      /*id_requested=*/false,
      /*id=*/std::nullopt, /*value_requested=*/true, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_THAT(extracted_order,
              ::testing::FieldsAre(/*id=*/std::nullopt, /*value=*/"4.98",
                                   /*currency=*/"EUR"));
}

TEST_F(BraveAdsTabManagerTest,
       SettingOrderIdExtractedForTabDoesNotClearOrderValue) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/false,
                                  /*value_requested=*/true));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{},
      /*value_extraction_campaign_ids=*/{test::kCampaignId},
      /*id_requested=*/false,
      /*id=*/std::nullopt, /*value_requested=*/true, /*value=*/"4.98",
      /*currency=*/"EUR");

  // Act
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_THAT(extracted_order,
              ::testing::FieldsAre(/*id=*/"336121537", /*value=*/"4.98",
                                   /*currency=*/"EUR"));
}

TEST_F(BraveAdsTabManagerTest,
       DoesNotInheritAnEarlierPurchasesOrderIdForANewlyJoiningCampaign) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Act: `kAnotherCampaignId` joins alongside `kCampaignId`, but this
  // resolution does not request an id, so its own slot must not inherit one.
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/false,
                                  /*value_requested=*/true));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{},
      /*value_extraction_campaign_ids=*/
      {test::kCampaignId, test::kAnotherCampaignId}, /*id_requested=*/false,
      /*id=*/std::nullopt, /*value_requested=*/true, /*value=*/"4.98",
      /*currency=*/"EUR");

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kAnotherCampaignId);
  EXPECT_THAT(extracted_order,
              ::testing::FieldsAre(/*id=*/std::nullopt, /*value=*/"4.98",
                                   /*currency=*/"EUR"));
}

TEST_F(BraveAdsTabManagerTest,
       DoesNotReuseExtractedOrderSequenceNumberAfterTabCloseAndReopen) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // A conversion reads the cache entry here, as `Conversions::Convert` does,
  // capturing the sequence number before the tab is discarded and reopened.
  std::optional<size_t> sequence_number_captured_before_close =
      TabManager::GetInstance().MaybeGetExtractedOrderSequenceNumberForCampaign(
          /*tab_id=*/1, test::kCampaignId);
  ASSERT_TRUE(sequence_number_captured_before_close);

  // A tab discard reports the same tab ID as closed and immediately
  // reopened; see `AdsTabHelper::OnDiscardContents`.
  EXPECT_CALL(tab_manager_observer_mock_, OnDidCloseTab(/*tab_id=*/1));
  ads_client_notifier_.NotifyDidCloseTab(/*tab_id=*/1);
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act: the reopened tab extracts a fresh order for the same campaign.
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"981132465", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert: clearing with the pre-close sequence number must not succeed,
  // even though the tab ID is identical, or the post-reopen order is lost.
  TabManager::GetInstance().ClearExtractedOrderForCampaignIfUnchanged(
      /*tab_id=*/1, test::kCampaignId, *sequence_number_captured_before_close);
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_EQ("981132465", extracted_order.id);
}

TEST_F(BraveAdsTabManagerTest, RejectsExtractedOrderIdFromPreviousDomain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1,
      /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act: resolved for the domain just left, not the tab's current domain,
  // so this must not be observed at all.
  EXPECT_CALL(tab_manager_observer_mock_, OnTabExtractedOrder).Times(0);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  EXPECT_THAT(tab->extracted_orders_by_campaign_id, ::testing::IsEmpty());
}

TEST_F(BraveAdsTabManagerTest,
       ClearsExtractedOrderForTabAfterNotifyingObserversOnDomainChange) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com/checkout")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com/checkout"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Act & Assert: `OnTabDidChange` still carries the page just left's order;
  // the tab's own state is cleared only after observers are notified.
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange)
      .WillOnce([](const TabInfo& tab) {
        const ExtractedOrderInfo& extracted_order =
            tab.extracted_orders_by_campaign_id.at(test::kCampaignId);
        EXPECT_EQ("336121537", extracted_order.id);
      });
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1,
      /*redirect_chain=*/{GURL("https://basicattentiontoken.org")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Confirms the clear still happens, just after observers are notified.
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  EXPECT_THAT(tab->extracted_orders_by_campaign_id, ::testing::IsEmpty());
}

TEST_F(BraveAdsTabManagerTest,
       AcceptsExtractedOrderIdFromEarlierPageOnSameDomain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com/checkout")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com/thank-you")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com/checkout"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  const ExtractedOrderInfo& extracted_order =
      tab->extracted_orders_by_campaign_id.at(test::kCampaignId);
  EXPECT_EQ("336121537", extracted_order.id);
}

TEST_F(BraveAdsTabManagerTest, GetOrderExtractionsIncludesTabWithResolvedId) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Act
  const std::vector<TabInfo> order_extractions =
      TabManager::GetInstance().GetOrderExtractions();

  // Assert
  EXPECT_THAT(order_extractions,
              ::testing::ElementsAre(::testing::Field(&TabInfo::id, 1)));
}

TEST_F(BraveAdsTabManagerTest,
       AssignsSequenceNumberToNewlyCreatedEmptyExtractedOrderEntry) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act: a concluded attempt that finds nothing still creates a tagged,
  // empty entry rather than no entry at all.
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/std::nullopt, /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert: a sequence number was assigned to the empty entry, so a
  // conversion reading it can later clear it.
  EXPECT_TRUE(
      TabManager::GetInstance().MaybeGetExtractedOrderSequenceNumberForCampaign(
          /*tab_id=*/1, test::kCampaignId));
}

TEST_F(BraveAdsTabManagerTest,
       RetainsExtractedOrderSequenceNumberWhenLaterAttemptFindsNothingNew) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);
  std::optional<size_t> sequence_number_after_first_resolve =
      TabManager::GetInstance().MaybeGetExtractedOrderSequenceNumberForCampaign(
          /*tab_id=*/1, test::kCampaignId);
  ASSERT_TRUE(sequence_number_after_first_resolve);

  // Act: a later attempt requests the same field again but finds nothing,
  // leaving the already-resolved id untouched.
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/std::nullopt, /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert: the sequence number is unchanged, so a conversion that read it
  // before this unsuccessful attempt can still clear it afterwards.
  EXPECT_EQ(
      sequence_number_after_first_resolve,
      TabManager::GetInstance().MaybeGetExtractedOrderSequenceNumberForCampaign(
          /*tab_id=*/1, test::kCampaignId));
}

TEST_F(BraveAdsTabManagerTest,
       AssignsFreshSequenceNumberWhenIdenticalOrderDetailsAreExtractedAgain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);
  std::optional<size_t> sequence_number_captured_before_rewrite =
      TabManager::GetInstance().MaybeGetExtractedOrderSequenceNumberForCampaign(
          /*tab_id=*/1, test::kCampaignId);
  ASSERT_TRUE(sequence_number_captured_before_rewrite);

  // Act: a later attempt re-resolves the exact same id.
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert: clearing with the stale sequence number must fail, even with
  // identical content, or a conversion reading the rewrite loses it.
  TabManager::GetInstance().ClearExtractedOrderForCampaignIfUnchanged(
      /*tab_id=*/1, test::kCampaignId,
      *sequence_number_captured_before_rewrite);
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  EXPECT_EQ("336121537",
            tab->extracted_orders_by_campaign_id.at(test::kCampaignId).id);
}

TEST_F(BraveAdsTabManagerTest,
       ClearsEmptyExtractedOrderEntryAfterSuccessfulConversion) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/false));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/std::nullopt, /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);
  std::optional<size_t> sequence_number =
      TabManager::GetInstance().MaybeGetExtractedOrderSequenceNumberForCampaign(
          /*tab_id=*/1, test::kCampaignId);
  ASSERT_TRUE(sequence_number);

  // Act: a conversion that read the empty entry clears it on success, the
  // same as it would a resolved one.
  TabManager::GetInstance().ClearExtractedOrderForCampaignIfUnchanged(
      /*tab_id=*/1, test::kCampaignId, *sequence_number);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  EXPECT_FALSE(
      tab->extracted_orders_by_campaign_id.contains(test::kCampaignId));
  EXPECT_FALSE(
      TabManager::GetInstance().MaybeGetExtractedOrderSequenceNumberForCampaign(
          /*tab_id=*/1, test::kCampaignId));
}

TEST_F(BraveAdsTabManagerTest, GetOrderExtractionsIncludesTabThatFoundNothing) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // A concluded attempt tags the campaign even when it resolved nothing, so
  // extraction activity still shows before any conversion completes.
  EXPECT_CALL(tab_manager_observer_mock_,
              OnTabExtractedOrder(::testing::_, /*id_requested=*/true,
                                  /*value_requested=*/true));
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{test::kCampaignId},
      /*id_requested=*/true,
      /*id=*/std::nullopt, /*value_requested=*/true, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Act
  const std::vector<TabInfo> order_extractions =
      TabManager::GetInstance().GetOrderExtractions();

  // Assert
  EXPECT_THAT(order_extractions,
              ::testing::ElementsAre(::testing::Field(&TabInfo::id, 1)));
}

TEST_F(BraveAdsTabManagerTest,
       GetOrderExtractionsDoesNotIncludeTabWithNoExtractionActivity) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnDidOpenNewTab);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);

  // Act
  const std::vector<TabInfo> order_extractions =
      TabManager::GetInstance().GetOrderExtractions();

  // Assert
  EXPECT_THAT(order_extractions, ::testing::IsEmpty());
}

TEST_F(BraveAdsTabManagerTest, DoesNotSetOrderIdExtractedForUnknownTab) {
  // Act
  EXPECT_CALL(tab_manager_observer_mock_, OnTabExtractedOrder).Times(0);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  EXPECT_FALSE(TabManager::GetInstance().MaybeGetForId(1));
}

TEST_F(BraveAdsTabManagerTest,
       DoesNotSetOrderIdExtractedForTabWithNoKnownRedirectChain) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidStartPlayingMedia(
                                              /*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(/*tab_id=*/1);

  // Act
  EXPECT_CALL(tab_manager_observer_mock_, OnTabExtractedOrder).Times(0);
  ads_client_notifier_.NotifyOrderExtractionHasResolved(
      /*tab_id=*/1, /*extracted_for_url=*/GURL("https://brave.com"),
      /*id_extraction_campaign_ids=*/{test::kCampaignId},
      /*value_extraction_campaign_ids=*/{}, /*id_requested=*/true,
      /*id=*/"336121537", /*value_requested=*/false, /*value=*/std::nullopt,
      /*currency=*/std::nullopt);

  // Assert
  std::optional<TabInfo> tab = TabManager::GetInstance().MaybeGetForId(1);
  ASSERT_TRUE(tab);
  EXPECT_THAT(tab->extracted_orders_by_campaign_id, ::testing::IsEmpty());
}

TEST_F(BraveAdsTabManagerTest,
       DoesNotCrashOnFirstNavigationAfterMediaStartedPlayingForUnknownTab) {
  // Arrange
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidStartPlayingMedia(
                                              /*tab_id=*/1));
  ads_client_notifier_.NotifyTabDidStartPlayingMedia(/*tab_id=*/1);

  // Act & Assert
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChange);
  EXPECT_CALL(tab_manager_observer_mock_, OnTabDidChangeFocus);
  ads_client_notifier_.NotifyTabDidChange(
      /*tab_id=*/1, /*redirect_chain=*/{GURL("https://brave.com")},
      /*is_new_navigation=*/true, /*is_restoring=*/false, /*is_visible=*/true);
}

}  // namespace brave_ads
