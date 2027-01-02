/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/account/confirmations/payload/confirmation_payload_json_writer.h"

#include <optional>

#include "base/test/values_test_util.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/confirmation_info.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/non_reward/non_reward_confirmation_util.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/non_reward/test/non_reward_confirmation_test_util.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/reward/reward_confirmation_util.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/reward/test/reward_confirmation_test_util.h"
#include "brave/components/brave_ads/core/internal/account/confirmations/user_data_builder/test/confirmation_user_data_builder_test_util.h"
#include "brave/components/brave_ads/core/internal/account/tokens/confirmation_tokens/test/confirmation_tokens_test_util.h"
#include "brave/components/brave_ads/core/internal/account/tokens/test/token_generator_test_util.h"
#include "brave/components/brave_ads/core/internal/account/transactions/test/transactions_test_util.h"
#include "brave/components/brave_ads/core/internal/account/transactions/transaction_info.h"
#include "brave/components/brave_ads/core/internal/common/test/test_base.h"
#include "brave/components/brave_ads/core/internal/common/test/time_test_util.h"
#include "brave/components/brave_ads/core/internal/settings/test/settings_test_util.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

class BraveAdsConfirmationPayloadJsonWriterTest : public test::TestBase {
 protected:
  void SetUp() override {
    test::TestBase::SetUp();

    test::MockConfirmationUserData();

    AdvanceClockTo(test::TimeFromUTCString("Mon, 8 Jul 1996 09:25"));
  }
};

TEST_F(BraveAdsConfirmationPayloadJsonWriterTest,
       WriteRewardConfirmationPayload) {
  // Arrange
  test::MockTokenGenerator(/*count=*/1);
  test::RefillConfirmationTokens(/*count=*/1);

  std::optional<ConfirmationInfo> confirmation =
      test::BuildRewardConfirmation(/*use_random_uuids=*/false);
  ASSERT_TRUE(confirmation);

  // Act
  const std::string confirmation_payload =
      json::writer::WriteConfirmationPayload(*confirmation);

  // Assert
  EXPECT_EQ(base::test::ParseJsonDict(
                R"JSON(
                    {
                      "blindedPaymentTokens": [
                        "Gth1bHgNtDx689fPCEdua/1ggMRHRahtzIdDr/EyWAg="
                      ],
                      "buildChannel": "release",
                      "catalog": [
                        {
                          "id": "29e5c8bc0ba319069980bb390d8e8f9b58c05a20"
                        }
                      ],
                      "countryCode": "US",
                      "createdAtTimestamp": "1996-07-08T09:00:00.000Z",
                      "creativeInstanceId": "546fe7b0-5047-4f28-a11c-81f14edcf0f6",
                      "diagnosticId": "c1298fde-7fdb-401f-a3ce-0b58fe86e6e2",
                      "platform": "windows",
                      "publicKey": "OqhZpUC8B15u+Gc11rQYRl8O3zOSAUIEC2JuDHI32TM=",
                      "rotatingHash": "jBdiJH7Hu3wj31WWNLjKV5nVxFxWSDWkYh5zXCS3rXY=",
                      "segment": "untargeted",
                      "studies": [],
                      "systemTimestamp": "1996-07-08T09:00:00.000Z",
                      "transactionId": "8b742869-6e4a-490c-ac31-31b49130098a",
                      "type": "view",
                      "versionNumber": "1.2.0.0"
                    })JSON"),
            base::test::ParseJsonDict(confirmation_payload));
}

TEST_F(BraveAdsConfirmationPayloadJsonWriterTest,
       WriteNonRewardConfirmationPayload) {
  // Arrange
  test::DisableBraveRewards();

  std::optional<ConfirmationInfo> confirmation =
      test::BuildNonRewardConfirmation(/*use_random_uuids=*/false);
  ASSERT_TRUE(confirmation);

  // Act
  const std::string confirmation_payload =
      json::writer::WriteConfirmationPayload(*confirmation);

  // Assert
  EXPECT_EQ(base::test::ParseJsonDict(R"JSON(
              {
                "buildChannel": "release",
                "countryCode": "US",
                "creativeInstanceId": "546fe7b0-5047-4f28-a11c-81f14edcf0f6",
                "platform": "windows",
                "type": "view",
                "versionNumber": "1.2.0.0"
              })JSON"),
            base::test::ParseJsonDict(confirmation_payload));
}

TEST_F(BraveAdsConfirmationPayloadJsonWriterTest,
       WriteConversionConfirmationPayloadForRewardsUser) {
  // Arrange
  const TransactionInfo transaction = test::BuildUnreconciledTransaction(
      /*value=*/0.01, mojom::AdType::kNotificationAd,
      mojom::ConfirmationType::kConversion,
      /*use_random_uuids=*/false);
  std::optional<ConfirmationInfo> confirmation =
      BuildNonRewardConfirmation(transaction, /*user_data=*/{});
  ASSERT_TRUE(confirmation);

  // Act
  const std::string confirmation_payload =
      json::writer::WriteConfirmationPayload(*confirmation);

  // Assert

  // Matches a genuine non-Rewards user's payload; see
  // `WriteNonRewardConfirmationPayload`.
  EXPECT_EQ(base::test::ParseJsonDict(R"JSON(
              {
                "buildChannel": "release",
                "countryCode": "US",
                "creativeInstanceId": "546fe7b0-5047-4f28-a11c-81f14edcf0f6",
                "platform": "windows",
                "type": "conversion",
                "versionNumber": "1.2.0.0"
              })JSON"),
            base::test::ParseJsonDict(confirmation_payload));
}

}  // namespace brave_ads
