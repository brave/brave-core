// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_PARSER_H_
#define BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_PARSER_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/containers/flat_set.h"

namespace ofac_regions {

// Parses an OFAC regions JSON payload into a normalized set of uppercase
// country codes. Returns `std::nullopt` if the payload is malformed or empty.
std::optional<base::flat_set<std::string>> ParseOfacRegionsJson(
    std::string_view json);

}  // namespace ofac_regions

#endif  // BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_PARSER_H_
