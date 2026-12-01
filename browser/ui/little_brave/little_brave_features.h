/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_FEATURES_H_
#define BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_FEATURES_H_

#include "base/feature_list.h"

namespace little_brave::features {

// Enables Little Brave: a single-tab window for links opened from other apps
// and for the global Little Brave hotkey.
BASE_DECLARE_FEATURE(kLittleBrave);

}  // namespace little_brave::features

#endif  // BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_FEATURES_H_
