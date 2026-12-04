// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_VIEWS_FRAME_VERTICAL_TAB_STRIP_REGION_VIEW_H_
#define BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_VIEWS_FRAME_VERTICAL_TAB_STRIP_REGION_VIEW_H_

#include <chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h>  // IWYU pragma: export

#include <optional>

#include "base/callback_list.h"
#include "base/scoped_observation.h"
#include "brave/browser/ui/focus_mode/focus_mode_controller.h"

class VerticalTabStripRegionView
    : public VerticalTabStripRegionView_ChromiumImpl,
      public FocusModeController::Observer {
  METADATA_HEADER(VerticalTabStripRegionView,
                  VerticalTabStripRegionView_ChromiumImpl)

 public:
  explicit VerticalTabStripRegionView(
      tabs::VerticalTabStripStateController* state_controller,
      actions::ActionItem* root_action_item,
      BrowserView* browser_view);
  ~VerticalTabStripRegionView() override;

  void HandleMouseMoveEvent(const gfx::PointF& point_int_screen);
  // Returns true if the strip is at the leading edge in layout coordinates.
  // Since layout coordinates are mirrored in RTL, this is inverted in RTL and
  // does not name the physical side set by kVerticalTabsOnRight. Layout, resize
  // and drop-arrow code depend on this.
  bool IsVerticalTabStripLeading() const;

  // VerticalTabStripRegionView_ChromiumImpl:
  gfx::Size GetMinimumSize() const override;
  void OnAnimationProgressed(const BrowserAnimationController* controller,
                             BrowserAnimationUpdate status) override;
  void Layout(PassKey) override;
  void OnResize(int resize_amount, bool done_resizing) override;
  gfx::Point GetLinkDropArrowPosition(
      const BrowserRootView::DropIndex& drop_index,
      DropArrow::Direction* direction) override;

  // FocusModeController::Observer:
  void OnFocusModeToggled(bool enabled) override;

 private:
  void ObserveFloatingMode();
  void UpdateFloatingMode();
  void ObserveHideCompletelyPref();
  void OnHideCompletelyPrefChanged();
  bool IsMouseInHotCorner() const;

  void ObserveVerticalTabOnRightPref();
  void OnVerticalTabOnRightPrefChanged();

  void ObserveShowToggleButtonPref();
  void OnShowToggleButtonPrefChanged();

  PrefChangeRegistrar hide_completely_pref_registrar_;
  PrefChangeRegistrar vertical_tab_on_right_pref_registrar_;
  PrefChangeRegistrar show_toggle_button_pref_registrar_;

  // Collapsed state to restore when the strip stops floating (focus mode or
  // browser fullscreen).
  std::optional<bool> collapsed_before_floating_;
  base::ScopedObservation<FocusModeController, FocusModeController::Observer>
      focus_mode_observation_{this};
  base::CallbackListSubscription fullscreen_subscription_;
};

#endif  // BRAVE_CHROMIUM_SRC_CHROME_BROWSER_UI_VIEWS_FRAME_VERTICAL_TAB_STRIP_REGION_VIEW_H_
