/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_UTIL_H_
#define BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_UTIL_H_

#include "base/containers/span.h"

class GURL;

namespace brave_ads {

struct TabInfo;

bool IsSameDomainOrHost(const TabInfo& tab, const GURL& extracted_for_url);

// Whether the tab retains order extraction results, including unsuccessful
// extraction attempts.
bool HasOrderExtractionActivity(const TabInfo& tab);

bool ShouldClearExtractedOrder(bool does_exist,
                               const TabInfo& tab,
                               base::span<const GURL> new_redirect_chain);

}  // namespace brave_ads

#endif  // BRAVE_COMPONENTS_BRAVE_ADS_CORE_INTERNAL_TABS_TAB_UTIL_H_
