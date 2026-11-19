/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_PEEK_COMMON_FEATURES_H_
#define BRAVE_COMPONENTS_PEEK_COMMON_FEATURES_H_

#include "base/component_export.h"
#include "base/feature_list.h"

namespace peek::features {

// Shared by the browser and the renderer.
COMPONENT_EXPORT(PEEK_FEATURES) BASE_DECLARE_FEATURE(kBravePeek);

}  // namespace peek::features

#endif  // BRAVE_COMPONENTS_PEEK_COMMON_FEATURES_H_
