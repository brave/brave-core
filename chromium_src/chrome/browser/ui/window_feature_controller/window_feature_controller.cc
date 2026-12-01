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

namespace {

// Little Brave windows (TYPE_LITTLE) show a title bar and a full toolbar with
// an editable location bar, but never a tab strip or bookmark bar.
bool BraveLittleBrowserSupportsWindowFeature(
    WindowFeatureController::WindowFeature feature,
    bool check_can_support,
    bool is_fullscreen) {
  switch (feature) {
    case WindowFeatureController::WindowFeature::kFeatureTitleBar:
    case WindowFeatureController::WindowFeature::kFeatureToolbar:
    case WindowFeatureController::WindowFeature::kFeatureLocationBar:
      return check_can_support || !is_fullscreen;
    case WindowFeatureController::WindowFeature::kFeatureTabStrip:
    case WindowFeatureController::WindowFeature::kFeatureBookmarkBar:
    case WindowFeatureController::WindowFeature::kFeatureNone:
      return false;
  }
}

}  // namespace

#if BUILDFLAG(IS_MAC)
#define UsesImmersiveFullscreenMode UsesImmersiveFullscreenMode_ChromiumImpl
#define UsesImmersiveFullscreenTabbedMode \
  UsesImmersiveFullscreenTabbedMode_ChromiumImpl
#endif

#include <chrome/browser/ui/window_feature_controller/window_feature_controller.cc>

#if BUILDFLAG(IS_MAC)
#undef UsesImmersiveFullscreenMode
#undef UsesImmersiveFullscreenTabbedMode

bool WindowFeatureController::UsesImmersiveFullscreenMode() const {
  // Disable immersive when vertical tabs(or compact mode) were on at startup:
  // overlay_widget_ is not created in that case, so immersive would crash. The
  // first call is made while BrowserWindowFeatures::Init() creates the
  // immersive mode controller, before the user can toggle vertical tabs, so
  // this captures the startup state. The vertical tab controller must already
  // exist then (see BrowserWindowFeatures::brave_vertical_tab_controller_).
  if (!disabled_at_startup_.has_value()) {
    disabled_at_startup_ =
        BraveDisablesImmersiveFullscreenMode(*unowned_user_data_host_);
  }

  if (*disabled_at_startup_) {
    return false;
  }

  // Immersive is also incompatible with vertical tabs at runtime.
  if (BraveDisablesImmersiveFullscreenMode(*unowned_user_data_host_)) {
    return false;
  }

  return WindowFeatureController::UsesImmersiveFullscreenMode_ChromiumImpl();
}

bool WindowFeatureController::UsesImmersiveFullscreenTabbedMode() const {
  if (BraveDisablesImmersiveFullscreenMode(*unowned_user_data_host_)) {
    return false;
  }

  return WindowFeatureController::
      UsesImmersiveFullscreenTabbedMode_ChromiumImpl();
}
#endif
