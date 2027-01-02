// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_RECAP_COMMON_CONSTANTS_H_
#define BRAVE_COMPONENTS_BRAVE_RECAP_COMMON_CONSTANTS_H_

#include <cstdint>

namespace brave_recap {

// Compared against `prefs::kNewTabPageRecapPromoDismissedVersion`; bump to show
// the NTP promo again to users who dismissed an earlier version.
inline constexpr int kCurrentRecapPromoVersion = 1;

// Combined ads and trackers blocked required before showing the NTP promo.
inline constexpr uint64_t kMinBlockedForRecapPromo = 100;

}  // namespace brave_recap

#endif  // BRAVE_COMPONENTS_BRAVE_RECAP_COMMON_CONSTANTS_H_
