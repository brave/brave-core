/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_FEATURES_H_
#define BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_FEATURES_H_

#include "base/feature_list.h"

namespace mini_brave::features {

// Enables Mini Brave: a single-tab window for links opened from other apps
// and for the global Mini Brave hotkey.
BASE_DECLARE_FEATURE(kMiniBrave);

}  // namespace mini_brave::features

#endif  // BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_FEATURES_H_
