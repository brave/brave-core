/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/window_feature_controller/window_feature_controller.h"

#include "build/build_config.h"

// Forward declared to avoid adding a compile-time dependency.
// impl target is //brave/browser/ui/window_feature_controller:chromium_impl.
bool BraveDisablesImmersiveFullscreenMode(const ui::UnownedUserDataHost& host);
bool BraveShouldShowTitlebar(const ui::UnownedUserDataHost& host);

#include <chrome/browser/ui/window_feature_controller/window_feature_controller.cc>
