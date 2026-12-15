// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ofac_regions/ofac_regions_parser.h"

#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ofac_regions {

TEST(OfacRegionsParserTest, ParsesValidJsonAndNormalizesCase) {
  auto result = ParseOfacRegionsJson(R"json({
    "version": 1,
    "countries": ["ru", "BY", "643", "blr", "RU"]
  })json");

  ASSERT_TRUE(result.has_value());
  EXPECT_THAT(*result,
              testing::UnorderedElementsAre("RU", "BY", "643", "BLR"));
}

TEST(OfacRegionsParserTest, RejectsInvalidJson) {
  EXPECT_FALSE(ParseOfacRegionsJson("").has_value());
  EXPECT_FALSE(ParseOfacRegionsJson("{not json}").has_value());
  EXPECT_FALSE(ParseOfacRegionsJson(R"json(["RU"])json").has_value());
}

TEST(OfacRegionsParserTest, RejectsMissingOrUnsupportedVersion) {
  EXPECT_FALSE(
      ParseOfacRegionsJson(R"json({"countries": ["RU"]})json").has_value());
  EXPECT_FALSE(
      ParseOfacRegionsJson(R"json({"version": 2, "countries": ["RU"]})json")
          .has_value());
  EXPECT_FALSE(
      ParseOfacRegionsJson(R"json({"version": "1", "countries": ["RU"]})json")
          .has_value());
}

TEST(OfacRegionsParserTest, RejectsMissingOrEmptyCountries) {
  EXPECT_FALSE(ParseOfacRegionsJson(R"json({"version": 1})json").has_value());
  EXPECT_FALSE(
      ParseOfacRegionsJson(R"json({"version": 1, "countries": []})json")
          .has_value());
  EXPECT_FALSE(
      ParseOfacRegionsJson(R"json({"version": 1, "countries": "RU"})json")
          .has_value());
}

TEST(OfacRegionsParserTest, RejectsInvalidCountryEntries) {
  EXPECT_FALSE(
      ParseOfacRegionsJson(R"json({"version": 1, "countries": ["RU", 123]})json")
          .has_value());
  EXPECT_FALSE(
      ParseOfacRegionsJson(R"json({"version": 1, "countries": ["RU", ""]})json")
          .has_value());
  EXPECT_FALSE(ParseOfacRegionsJson(
                   R"json({"version": 1, "countries": ["RU", "\u00e9"]})json")
                   .has_value());
}

}  // namespace ofac_regions
