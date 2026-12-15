/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/window_feature_controller/window_feature_controller.h"

#include <optional>

#include "build/build_config.h"

// Forward declared to avoid adding a compile-time dependency.
// impl target is //brave/browser/ui/window_feature_controller:chromium_impl.
bool BraveDisablesImmersiveFullscreenMode(const ui::UnownedUserDataHost& host);
bool BraveShouldShowTitlebar(const ui::UnownedUserDataHost& host);

namespace {

#if BUILDFLAG(IS_MAC)
// Immersive is disabled when vertical tabs (or compact mode) were on at
// startup: overlay_widget_ is not created in that case, so immersive would
// crash. The first call is made while BrowserWindowFeatures::Init() creates
// the immersive mode controller, before the user can toggle vertical tabs, so
// this captures the startup state. Immersive is also incompatible with
// vertical tabs at runtime.
bool MaybeDisableImmersiveFullscreen(const ui::UnownedUserDataHost& host,
                                     std::optional<bool>& disabled_at_startup) {
  if (!disabled_at_startup.has_value()) {
    disabled_at_startup = BraveDisablesImmersiveFullscreenMode(host);
  }
  return *disabled_at_startup || BraveDisablesImmersiveFullscreenMode(host);
}
#endif  // BUILDFLAG(IS_MAC)

}  // namespace

#include <chrome/browser/ui/window_feature_controller/window_feature_controller.cc>
