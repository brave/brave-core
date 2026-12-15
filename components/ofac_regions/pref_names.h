// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_OFAC_REGIONS_PREF_NAMES_H_
#define BRAVE_COMPONENTS_OFAC_REGIONS_PREF_NAMES_H_

namespace ofac_regions::prefs {

// Local State list pref storing the last valid OFAC sanctioned country codes
// delivered by the component updater.
inline constexpr char kSanctionedCountries[] =
    "brave.ofac_regions.sanctioned_countries";

}  // namespace ofac_regions::prefs

#endif  // BRAVE_COMPONENTS_OFAC_REGIONS_PREF_NAMES_H_
