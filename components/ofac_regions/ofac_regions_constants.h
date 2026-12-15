// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_CONSTANTS_H_
#define BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_CONSTANTS_H_

#include <stdint.h>

#include <array>
#include <string_view>

#include "base/containers/fixed_flat_set.h"

namespace ofac_regions {

// Display name for the OFAC regions component.
inline constexpr char kOfacRegionsComponentName[] = "Brave OFAC Regions";

// Placeholder component ID derived from `kOfacRegionsComponentPublicKeySHA256`.
inline constexpr char kOfacRegionsComponentId[] =
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

// Placeholder SHA-256 of the component's DER SPKI public key.
inline constexpr std::array<uint8_t, 32> kOfacRegionsComponentPublicKeySHA256 =
    {};

// Filename of the JSON payload shipped inside the component package.
inline constexpr char kOfacRegionsJsonFile[] = "ofac_regions.json";

// Compiled-in fallback list of OFAC sanctioned ISO 3166-1 country codes
// (alpha-2, alpha-3, and numeric-3).
inline constexpr auto kDefaultOfacSanctionedCountryCodes =
    base::MakeFixedFlatSet<std::string_view>({
        "BY",
        "CU",
        "IR",
        "KP",
        "MD",
        "RU",
        "TZ",
        "UA",
        "VE",
        "BLR",
        "CUB",
        "IRN",
        "MDA",
        "PRK",
        "RUS",
        "TZA",
        "UKR",
        "VEN",
        "112",
        "192",
        "364",
        "408",
        "498",
        "643",
        "804",
        "834",
        "862",
    });

}  // namespace ofac_regions

#endif  // BRAVE_COMPONENTS_OFAC_REGIONS_OFAC_REGIONS_CONSTANTS_H_
