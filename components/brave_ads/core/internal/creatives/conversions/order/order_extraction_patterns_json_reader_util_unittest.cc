/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_json_reader_util.h"

#include "base/test/values_test_util.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_selector_info.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads::json::reader {

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest, ParseCheckoutPageType) {
  // Act & Assert
  EXPECT_EQ(OrderExtractionPageType::kCheckout, MaybeParsePageType("checkout"));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest, ParseThankYouPageType) {
  // Act & Assert
  EXPECT_EQ(OrderExtractionPageType::kThankYou, MaybeParsePageType("thankYou"));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     DoesNotParseUnrecognizedPageType) {
  // Act & Assert
  EXPECT_FALSE(MaybeParsePageType("cart"));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     ParsesSelectorListWithTextContentSelector) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "[data-test=\"checkout-total\"]"
      }
    ])JSON");

  // Act
  std::optional<OrderExtractionSelectors> order_extraction_selectors =
      MaybeParseSelectorList(list);
  ASSERT_TRUE(order_extraction_selectors);

  // Assert
  EXPECT_THAT(*order_extraction_selectors,
              ::testing::ElementsAre(::testing::FieldsAre(
                  R"([data-test="checkout-total"])",
                  /*attribute_name=*/std::nullopt, /*pattern=*/std::nullopt,
                  /*validation_pattern=*/std::nullopt)));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     ParsesSelectorListWithAttributeNameSelector) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "[data-order-id]",
        "attributeName": "data-order-id"
      }
    ])JSON");

  // Act
  std::optional<OrderExtractionSelectors> order_extraction_selectors =
      MaybeParseSelectorList(list);
  ASSERT_TRUE(order_extraction_selectors);

  // Assert
  EXPECT_THAT(
      *order_extraction_selectors,
      ::testing::ElementsAre(::testing::FieldsAre(
          "[data-order-id]", /*attribute_name=*/"data-order-id",
          /*pattern=*/std::nullopt, /*validation_pattern=*/std::nullopt)));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     ParsesSelectorListWithPatternAndValidationPattern) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "script:not([src])",
        "pattern": "(?i)xvpn:sub:([0-9a-f-]+)",
        "validation": {
          "pattern": "^[A-Fa-f0-9-]{36}$"
        }
      }
    ])JSON");

  // Act
  std::optional<OrderExtractionSelectors> order_extraction_selectors =
      MaybeParseSelectorList(list);
  ASSERT_TRUE(order_extraction_selectors);

  // Assert
  EXPECT_THAT(*order_extraction_selectors,
              ::testing::ElementsAre(::testing::FieldsAre(
                  "script:not([src])", /*attribute_name=*/std::nullopt,
                  /*pattern=*/"(?i)xvpn:sub:([0-9a-f-]+)",
                  /*validation_pattern=*/"^[A-Fa-f0-9-]{36}$")));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     TreatsEmptyValidationObjectAsAbsent) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "[data-order-id]",
        "validation": {}
      }
    ])JSON");

  // Act
  std::optional<OrderExtractionSelectors> order_extraction_selectors =
      MaybeParseSelectorList(list);
  ASSERT_TRUE(order_extraction_selectors);

  // Assert
  EXPECT_THAT(
      *order_extraction_selectors,
      ::testing::ElementsAre(::testing::Field(
          &OrderExtractionSelectorInfo::validation_pattern, std::nullopt)));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryMissingSelectorKey) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "attributeName": "data-order-id"
      }
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryWithEmptySelector) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": ""
      }
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryWithEmptyAttributeName) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "[data-order-id]",
        "attributeName": ""
      }
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryWithEmptyPattern) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "script:not([src])",
        "pattern": ""
      }
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryWithNonCompilingPattern) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "script:not([src])",
        "pattern": "(unclosed"
      }
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryWithEmptyValidationPattern) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "script:not([src])",
        "validation": {
          "pattern": ""
        }
      }
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryWithNonCompilingValidationPattern) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "script:not([src])",
        "validation": {
          "pattern": "(unclosed"
        }
      }
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorListEntryThatIsNotADict) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      "not a dict"
    ])JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorList(list));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     DoesNotSetAttributeNameIfMissing) {
  // Arrange
  const base::ListValue list = base::test::ParseJsonList(R"JSON(
    [
      {
        "selector": "[data-testid=\"orderNumber\"]"
      }
    ])JSON");

  // Act
  std::optional<OrderExtractionSelectors> order_extraction_selectors =
      MaybeParseSelectorList(list);
  ASSERT_TRUE(order_extraction_selectors);

  // Assert
  EXPECT_THAT(*order_extraction_selectors,
              ::testing::ElementsAre(::testing::Field(
                  &OrderExtractionSelectorInfo::attribute_name, std::nullopt)));
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     ParsesSelectorsByPageType) {
  // Arrange
  const base::DictValue dict = base::test::ParseJsonDict(R"JSON(
    {
      "checkout": [
        {
          "selector": "[data-shopping-cart-id]",
          "attributeName": "data-shopping-cart-id"
        }
      ],
      "thankYou": [
        {
          "selector": "[data-order-id]",
          "attributeName": "data-order-id"
        }
      ]
    })JSON");

  // Act
  std::optional<
      base::flat_map<OrderExtractionPageType, OrderExtractionSelectors>>
      selectors_by_page_type = MaybeParseSelectorsByPageType(dict);
  ASSERT_TRUE(selectors_by_page_type);

  // Assert
  EXPECT_EQ("[data-shopping-cart-id]",
            selectors_by_page_type->at(OrderExtractionPageType::kCheckout)[0]
                .selector);
  EXPECT_EQ("[data-order-id]",
            selectors_by_page_type->at(OrderExtractionPageType::kThankYou)[0]
                .selector);
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     IgnoresUnrecognizedPageTypeKey) {
  // Arrange
  const base::DictValue dict = base::test::ParseJsonDict(R"JSON(
    {
      "cart": [
        {
          "selector": "[data-order-id]"
        }
      ]
    })JSON");

  // Act
  std::optional<
      base::flat_map<OrderExtractionPageType, OrderExtractionSelectors>>
      selectors_by_page_type = MaybeParseSelectorsByPageType(dict);
  ASSERT_TRUE(selectors_by_page_type);

  // Assert
  EXPECT_TRUE(selectors_by_page_type->empty());
}

TEST(BraveAdsOrderExtractionPatternsJsonReaderUtilTest,
     RejectsSelectorsByPageTypeWhenRecognizedKeyValueIsNotAList) {
  // Arrange
  const base::DictValue dict = base::test::ParseJsonDict(R"JSON(
    {
      "checkout": "not a list"
    })JSON");

  // Act & Assert
  EXPECT_FALSE(MaybeParseSelectorsByPageType(dict));
}

}  // namespace brave_ads::json::reader
