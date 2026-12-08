/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/tabs/vertical_tab_utils.h"

#include "base/callback_list.h"
#include "base/check_deref.h"
#include "base/functional/callback.h"
#include "base/numerics/safe_conversions.h"
#include "brave/browser/ui/focus_mode/focus_mode_controller.h"
#include "brave/browser/ui/focus_mode/focus_mode_utils.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "ui/base/base_window.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"

namespace tabs::utils {

std::pair<int, int> GetLeadingTrailingCaptionButtonWidth(
    const BrowserWidget* frame) {
#if BUILDFLAG(IS_MAC)
  // On Mac, frame_view->GetBrowserLayoutParams() gives more wider width than
  // we want.
  return {80, 0};
#elif BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
  auto* frame_view = frame->GetFrameView();
  if (!frame_view) {
    return {};
  }
  const BrowserLayoutParams params = frame_view->GetBrowserLayoutParams();
  return {
      base::ClampCeil(params.leading_exclusion.ContentWithPadding().width()),
      base::ClampCeil(params.trailing_exclusion.ContentWithPadding().width())};
#else
#error "not handled platform"
#endif
}

bool IsVerticalTabToggleEnabled(BrowserWindowInterface* browser) {
#if BUILDFLAG(IS_MAC)
  // Vertical tabs can't be switched in place while the window is fullscreen.
  // BraveBrowserCommandController defers IDC_TOGGLE_VERTICAL_TABS until the
  // window leaves fullscreen.
  return !browser || !browser->GetWindow() ||
         !browser->GetWindow()->IsFullscreen();
#else
  return true;
#endif
}

// Hooks declared (but not defined) in chromium_src overrides so that those
// overrides don't need to depend on Brave targets. Resolved at link time.

// Returns true when the vertical tab strip should float, i.e. be collapsed and
// completely hidden, and be revealed on hover: in focus mode and in browser
// fullscreen. On macOS, the strip stays as is in browser fullscreen when
// "Always show toolbar in Fullscreen" is on.
bool BraveIsVerticalTabFloatingModeForced(BrowserWindowInterface* browser) {
  if (!browser) {
    return false;
  }
  if (IsFocusModeEnabled(browser)) {
    return true;
  }

  // Could be null in tests
  auto* exclusive_access_manager = ExclusiveAccessManager::From(browser);
  auto* fullscreen_controller =
      exclusive_access_manager && exclusive_access_manager->context()
          ? exclusive_access_manager->fullscreen_controller()
          : nullptr;
  if (fullscreen_controller &&
      fullscreen_controller->IsFullscreenForBrowser()) {
#if BUILDFLAG(IS_MAC)
    return !browser->GetProfile()->GetPrefs()->GetBoolean(
        prefs::kShowFullscreenToolbar);
#else
    return true;
#endif
  }

  return false;
}

}  // namespace tabs::utils

// Notifies `closure` when Focus Mode is toggled for `browser`. Declared (but
// not defined) in chromium_src overrides so that those overrides don't need to
// depend on Brave targets. Resolved at link time.
base::CallbackListSubscription BraveObserveVerticalTabFloatingMode(
    BrowserWindowInterface* browser,
    base::RepeatingClosure closure) {
  FocusModeController* controller =
      browser ? FocusModeController::From(browser) : nullptr;
  if (controller) {
    return controller->RegisterOnFocusModeToggled(std::move(closure));
  }
  return {};
}

// Notifies `closure` when the fullscreen state of `browser` changes. The
// fullscreen controller doesn't exist yet while the vertical tab strip is being
// constructed, so this goes through VerticalTabController, which relays the
// notifications once the window is constructed.
base::CallbackListSubscription BraveObserveVerticalTabFullscreen(
    BrowserWindowInterface* browser,
    base::RepeatingClosure closure) {
  auto* controller = browser ? VerticalTabController::From(browser) : nullptr;
  return CHECK_DEREF(controller)
      .RegisterOnFullscreenStateChanged(std::move(closure));
}

bool BraveIsInVerticalTabHotCorner(const gfx::PointF& point_in_screen,
                                   BrowserView* browser_view,
                                   bool is_on_right) {
  auto* brave_browser_view = BraveBrowserView::From(browser_view);
  if (!brave_browser_view) {
    // Could be still in construction
    return false;
  }

  gfx::RectF hot_corner(
      brave_browser_view->GetBoundingBoxInScreenForMouseOverHandling());
  constexpr int kHotCornerWidth = 16;
  if (is_on_right) {
    hot_corner.set_x(hot_corner.right() - kHotCornerWidth);
  }
  hot_corner.set_width(kHotCornerWidth);
  return hot_corner.Contains(point_in_screen);
}
