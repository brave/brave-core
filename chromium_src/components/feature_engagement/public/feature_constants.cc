/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// This override allows Brave to define its own IPH features.

#include <components/feature_engagement/public/feature_constants.cc>

namespace feature_engagement {

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
BASE_FEATURE(kIPHBraveShieldsInPageInfoFeature,
             "IPH_BraveShieldsInPageInfo",
             base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kIPHBraveDuplicateTabHighlightFeature,
             "IPH_BraveDuplicateTabHighlight",
             base::FEATURE_ENABLED_BY_DEFAULT);
#endif

}  // namespace feature_engagement
