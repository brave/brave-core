// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ofac_regions/ofac_regions_parser.h"

#include <vector>

#include "base/json/json_reader.h"
#include "base/strings/string_util.h"
#include "base/values.h"

namespace ofac_regions {

namespace {

constexpr int kSupportedSchemaVersion = 1;
constexpr char kVersionKey[] = "version";
constexpr char kCountriesKey[] = "countries";

}  // namespace

std::optional<base::flat_set<std::string>> ParseOfacRegionsJson(
    std::string_view json) {
  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!dict) {
    return std::nullopt;
  }

  std::optional<int> version = dict->FindInt(kVersionKey);
  if (!version || *version != kSupportedSchemaVersion) {
    return std::nullopt;
  }

  const base::ListValue* countries = dict->FindList(kCountriesKey);
  if (!countries || countries->empty()) {
    return std::nullopt;
  }

  std::vector<std::string> parsed_codes;
  parsed_codes.reserve(countries->size());
  for (const base::Value& entry : *countries) {
    if (!entry.is_string()) {
      return std::nullopt;
    }
    const std::string& code = entry.GetString();
    if (code.empty() || !base::IsStringASCII(code)) {
      return std::nullopt;
    }
    parsed_codes.push_back(base::ToUpperASCII(code));
  }

  return base::flat_set<std::string>(std::move(parsed_codes));
}

}  // namespace ofac_regions
