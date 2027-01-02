/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/order_extraction_patterns_util.h"

#include <string>
#include <vector>

#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/component_order_id_extraction_patterns_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/component_order_value_extraction_patterns_info.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_page_type.h"
#include "brave/components/brave_ads/core/internal/creatives/conversions/order/resource/order_extraction_selector_info.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// pnpm test brave_unit_tests --filter=BraveAds*

namespace brave_ads {

TEST(BraveAdsOrderExtractionPatternsUtilTest, BuildsSiteCandidatesForBareHost) {
  // Act & Assert
  EXPECT_EQ((std::vector<std::string>{"brave.com"}),
            BuildSiteCandidates(GURL("https://brave.com/checkout")));
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     BuildsSiteCandidatesWalkingFromFullHostToRegistrableDomain) {
  // Act & Assert
  EXPECT_EQ(
      (std::vector<std::string>{"a.b.brave.com", "b.brave.com", "brave.com"}),
      BuildSiteCandidates(GURL("https://a.b.brave.com/checkout")));
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ResolvesSiteForCandidatesPicksMostSpecificSiteOverriddenInEitherField) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .validation_pattern_overrides["fred.example"] = "^[A-Za-z0-9]{8}$";

  ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;
  component_order_value_extraction_patterns
      .number_of_ancestor_levels_to_search_overrides["checkout.fred.example"] =
      7;

  const std::vector<std::string> site_candidates = {"checkout.fred.example",
                                                    "fred.example"};

  // Act & Assert

  // `checkout.fred.example` is only overridden in the value component, but
  // selection must consider both components, not just the one being built.
  EXPECT_EQ("checkout.fred.example",
            ResolveSiteForCandidates(component_order_id_extraction_patterns,
                                     component_order_value_extraction_patterns,
                                     site_candidates));
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ResolvesSiteForCandidatesHasNoSiteIfNoneAreOverridden) {
  // Arrange
  const ComponentOrderIdExtractionPatternsInfo
      component_order_id_extraction_patterns;
  const ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;

  const std::vector<std::string> site_candidates = {"fred.example"};

  // Act & Assert
  EXPECT_FALSE(ResolveSiteForCandidates(
      component_order_id_extraction_patterns,
      component_order_value_extraction_patterns, site_candidates));
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsPrefersGlobalDefaultsOverParentDomainSite) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .default_max_combined_text_length_to_search = 500;
  component_order_id_extraction_patterns
      .default_number_of_descendant_levels_to_search = 10;
  component_order_id_extraction_patterns.default_validation_pattern =
      "^[A-Za-z0-9]{8}$";

  // Overrides the parent domain for fields the more specific site leaves
  // unset, to catch inheriting from the parent over the global default.
  component_order_id_extraction_patterns
      .number_of_descendant_levels_to_search_overrides["fred.example"] = 99;
  component_order_id_extraction_patterns
      .validation_pattern_overrides["fred.example"] = "^[A-Fa-f0-9]{24}$";

  // The more specific site only overrides one of the three fields.
  component_order_id_extraction_patterns
      .max_combined_text_length_to_search_overrides["checkout.fred.example"] =
      2048;

  const ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;

  const std::vector<std::string> site_candidates = {"checkout.fred.example",
                                                    "fred.example"};
  std::optional<std::string> resolved_site = ResolveSiteForCandidates(
      component_order_id_extraction_patterns,
      component_order_value_extraction_patterns, site_candidates);

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  ASSERT_EQ("checkout.fred.example", resolved_site);
  EXPECT_EQ(2048U,
            order_id_extraction_patterns->max_combined_text_length_to_search);
  EXPECT_EQ(
      10U, order_id_extraction_patterns->number_of_descendant_levels_to_search);
  EXPECT_EQ("^[A-Za-z0-9]{8}$",
            order_id_extraction_patterns->validation_pattern);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsOrdersDetectedLanguageFirst) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns.regexes = {
      {"en", "english regex"}, {"de", "german regex"}, {"fr", "french regex"}};

  std::optional<std::string> resolved_site;

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::string("de"));

  // Assert
  ASSERT_EQ(3U, order_id_extraction_patterns->regexes.size());
  EXPECT_EQ("german regex", order_id_extraction_patterns->regexes.front());
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsTriesAllLanguagesIfDetectedLanguageIsUnknown) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns.regexes = {{"en", "english regex"},
                                                    {"de", "german regex"}};

  std::optional<std::string> resolved_site;

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ(2U, order_id_extraction_patterns->regexes.size());
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsSelectsSelectorsOnlyForTheMatchedPageType) {
  // Arrange
  OrderExtractionSelectorInfo checkout_order_extraction_selector;
  checkout_order_extraction_selector.selector = "[data-shopping-cart-id]";
  checkout_order_extraction_selector.attribute_name = "data-shopping-cart-id";

  OrderExtractionSelectorInfo thank_you_order_extraction_selector;
  thank_you_order_extraction_selector.selector = "[data-order-id]";
  thank_you_order_extraction_selector.attribute_name = "data-order-id";

  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .selectors["waldo.example"][OrderExtractionPageType::kCheckout] = {
      checkout_order_extraction_selector};
  component_order_id_extraction_patterns
      .selectors["waldo.example"][OrderExtractionPageType::kThankYou] = {
      thank_you_order_extraction_selector};

  // Only `waldo.example` has selectors configured; `checkout.waldo.example`
  // was already ruled out as the resolved site upstream.
  std::optional<std::string> resolved_site = "waldo.example";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_THAT(order_id_extraction_patterns->selectors,
              ::testing::ElementsAre(::testing::Pointee(::testing::FieldsAre(
                  thank_you_order_extraction_selector.selector,
                  thank_you_order_extraction_selector.attribute_name,
                  /*pattern=*/::testing::_,
                  /*validation_pattern=*/::testing::_))));
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsUnionsSelectorsAcrossMatchedPageTypes) {
  // Arrange
  OrderExtractionSelectorInfo checkout_order_extraction_selector;
  checkout_order_extraction_selector.selector = "[data-shopping-cart-id]";

  OrderExtractionSelectorInfo thank_you_order_extraction_selector;
  thank_you_order_extraction_selector.selector = "[data-order-id]";

  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .selectors["waldo.example"][OrderExtractionPageType::kCheckout] = {
      checkout_order_extraction_selector};
  component_order_id_extraction_patterns
      .selectors["waldo.example"][OrderExtractionPageType::kThankYou] = {
      thank_you_order_extraction_selector};

  std::optional<std::string> resolved_site = "waldo.example";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_THAT(
      order_id_extraction_patterns->selectors,
      ::testing::ElementsAre(
          ::testing::Pointee(::testing::FieldsAre(
              checkout_order_extraction_selector.selector,
              checkout_order_extraction_selector.attribute_name,
              /*pattern=*/::testing::_, /*validation_pattern=*/::testing::_)),
          ::testing::Pointee(::testing::FieldsAre(
              thank_you_order_extraction_selector.selector,
              thank_you_order_extraction_selector.attribute_name,
              /*pattern=*/::testing::_,
              /*validation_pattern=*/::testing::_))));
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsResolvesDefaultMaxCombinedTextLength) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .default_max_combined_text_length_to_search = 4096;

  std::optional<std::string> resolved_site;

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ(4096U,
            order_id_extraction_patterns->max_combined_text_length_to_search);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsResolvesMaxCombinedTextLengthSiteOverride) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .default_max_combined_text_length_to_search = 4096;
  component_order_id_extraction_patterns
      .max_combined_text_length_to_search_overrides["fred.example"] = 16384;

  std::optional<std::string> resolved_site = "fred.example";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ(16384U,
            order_id_extraction_patterns->max_combined_text_length_to_search);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsResolvesDefaultNumberOfDescendantLevels) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .default_number_of_descendant_levels_to_search = 32;

  std::optional<std::string> resolved_site;

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ(
      32U, order_id_extraction_patterns->number_of_descendant_levels_to_search);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsResolvesNumberOfDescendantLevelsSiteOverride) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .default_number_of_descendant_levels_to_search = 32;
  component_order_id_extraction_patterns
      .number_of_descendant_levels_to_search_overrides["fred.example"] = 33;

  std::optional<std::string> resolved_site = "fred.example";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ(
      33U, order_id_extraction_patterns->number_of_descendant_levels_to_search);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsResolvesValidationPatternPrecedence) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns.default_validation_pattern =
      "^[A-Za-z0-9]{8}$";
  component_order_id_extraction_patterns
      .validation_pattern_overrides["waldo.example"] = "^[A-Fa-f0-9]{24}$";

  std::optional<std::string> resolved_site = "waldo.example";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ("^[A-Fa-f0-9]{24}$",
            order_id_extraction_patterns->validation_pattern);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsFallsBackToDefaultValidationPatternForSite) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns.default_validation_pattern =
      "^[A-Za-z0-9]{8}$";

  std::optional<std::string> resolved_site = "unconfigured.com";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ("^[A-Za-z0-9]{8}$",
            order_id_extraction_patterns->validation_pattern);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsHasNoValidationPatternIfNoDefaultOrOverride) {
  // Arrange
  const ComponentOrderIdExtractionPatternsInfo
      component_order_id_extraction_patterns;

  std::optional<std::string> resolved_site;

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_FALSE(order_id_extraction_patterns->validation_pattern);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsResolvesOverriddenPropertyIndependently) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .default_max_combined_text_length_to_search = 4096;
  component_order_id_extraction_patterns
      .default_number_of_descendant_levels_to_search = 32;
  component_order_id_extraction_patterns.default_validation_pattern =
      "^[A-Za-z0-9]{8}$";
  component_order_id_extraction_patterns
      .number_of_descendant_levels_to_search_overrides["fred.example"] = 33;

  std::optional<std::string> resolved_site = "fred.example";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_EQ(
      33U, order_id_extraction_patterns->number_of_descendant_levels_to_search);
  EXPECT_EQ(4096U,
            order_id_extraction_patterns->max_combined_text_length_to_search);
  EXPECT_EQ("^[A-Za-z0-9]{8}$",
            order_id_extraction_patterns->validation_pattern);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsHasNoSelectorsIfNoSiteCandidateMatches) {
  // Arrange
  OrderExtractionSelectorInfo order_extraction_selector;
  order_extraction_selector.selector = "[data-order-id]";

  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .selectors["waldo.example"][OrderExtractionPageType::kThankYou] = {
      order_extraction_selector};

  std::optional<std::string> resolved_site = "plugh.example";

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  EXPECT_THAT(order_id_extraction_patterns->selectors, ::testing::IsEmpty());
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderValueExtractionPatternsResolvesCurrencyKeywordAndAncestorDepth) {
  // Arrange
  ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;
  component_order_value_extraction_patterns.currency_regexes = {
      {"EUR", "eur regex"}, {"USD", "usd regex"}};
  component_order_value_extraction_patterns.keyword_regexes = {
      {"en", "english keyword regex"}, {"de", "german keyword regex"}};
  component_order_value_extraction_patterns
      .default_number_of_ancestor_levels_to_search = 6;

  std::optional<std::string> resolved_site;

  // Act
  const mojom::OrderValueExtractionPatternsInfoPtr
      order_value_extraction_patterns = ToOrderValueExtractionPatterns(
          component_order_value_extraction_patterns, resolved_site,
          {OrderExtractionPageType::kCheckout,
           OrderExtractionPageType::kThankYou},
          /*detected_language=*/std::string("de"));

  // Assert
  EXPECT_EQ(2U, order_value_extraction_patterns->currency_regexes.size());
  ASSERT_EQ(2U, order_value_extraction_patterns->keyword_regexes.size());
  EXPECT_EQ("german keyword regex",
            order_value_extraction_patterns->keyword_regexes.front());
  EXPECT_EQ(
      6U, order_value_extraction_patterns->number_of_ancestor_levels_to_search);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderValueExtractionPatternsResolvesAncestorDepthSiteOverride) {
  // Arrange
  ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;
  component_order_value_extraction_patterns
      .default_number_of_ancestor_levels_to_search = 6;
  component_order_value_extraction_patterns
      .number_of_ancestor_levels_to_search_overrides["fred.example"] = 7;

  std::optional<std::string> resolved_site = "fred.example";

  // Act
  const mojom::OrderValueExtractionPatternsInfoPtr
      order_value_extraction_patterns = ToOrderValueExtractionPatterns(
          component_order_value_extraction_patterns, resolved_site,
          {OrderExtractionPageType::kCheckout,
           OrderExtractionPageType::kThankYou},
          /*detected_language=*/std::string());

  // Assert
  EXPECT_EQ(
      7U, order_value_extraction_patterns->number_of_ancestor_levels_to_search);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderIdExtractionPatternsPrefersMostSpecificSiteSearchOverride) {
  // Arrange
  ComponentOrderIdExtractionPatternsInfo component_order_id_extraction_patterns;
  component_order_id_extraction_patterns
      .number_of_descendant_levels_to_search_overrides
          ["checkout.waldo.example"] = 40;
  component_order_id_extraction_patterns
      .number_of_descendant_levels_to_search_overrides["waldo.example"] = 32;

  const ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;

  const std::vector<std::string> site_candidates = {"checkout.waldo.example",
                                                    "waldo.example"};
  std::optional<std::string> resolved_site = ResolveSiteForCandidates(
      component_order_id_extraction_patterns,
      component_order_value_extraction_patterns, site_candidates);

  // Act
  const mojom::OrderIdExtractionPatternsInfoPtr order_id_extraction_patterns =
      ToOrderIdExtractionPatterns(component_order_id_extraction_patterns,
                                  resolved_site,
                                  {OrderExtractionPageType::kCheckout,
                                   OrderExtractionPageType::kThankYou},
                                  /*detected_language=*/std::nullopt);

  // Assert
  ASSERT_EQ("checkout.waldo.example", resolved_site);
  EXPECT_EQ(
      40U, order_id_extraction_patterns->number_of_descendant_levels_to_search);
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderValueExtractionPatternsSelectsConfiguredSiteSelectors) {
  // Arrange
  OrderExtractionSelectorInfo order_extraction_selector;
  order_extraction_selector.selector = R"([data-test="checkout-total"])";

  ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;
  component_order_value_extraction_patterns
      .selectors["fred.example"][OrderExtractionPageType::kCheckout] = {
      order_extraction_selector};

  std::optional<std::string> resolved_site = "fred.example";

  // Act
  const mojom::OrderValueExtractionPatternsInfoPtr
      order_value_extraction_patterns = ToOrderValueExtractionPatterns(
          component_order_value_extraction_patterns, resolved_site,
          {OrderExtractionPageType::kCheckout},
          /*detected_language=*/std::string());

  // Assert
  EXPECT_THAT(order_value_extraction_patterns->selectors,
              ::testing::ElementsAre(::testing::Pointee(
                  ::testing::FieldsAre(order_extraction_selector.selector,
                                       /*attribute_name=*/::testing::_,
                                       /*pattern=*/::testing::_,
                                       /*validation_pattern=*/::testing::_))));
}

TEST(BraveAdsOrderExtractionPatternsUtilTest,
     ToOrderValueExtractionPatternsHasNoSelectorsIfNoneConfiguredForSite) {
  // Arrange
  const ComponentOrderValueExtractionPatternsInfo
      component_order_value_extraction_patterns;

  std::optional<std::string> resolved_site = "brave.com";

  // Act
  const mojom::OrderValueExtractionPatternsInfoPtr
      order_value_extraction_patterns = ToOrderValueExtractionPatterns(
          component_order_value_extraction_patterns, resolved_site,
          {OrderExtractionPageType::kCheckout,
           OrderExtractionPageType::kThankYou},
          /*detected_language=*/std::string("en"));

  // Assert
  EXPECT_TRUE(order_value_extraction_patterns->selectors.empty());
}

}  // namespace brave_ads
