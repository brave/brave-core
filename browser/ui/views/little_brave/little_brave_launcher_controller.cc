/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/little_brave/little_brave_launcher_controller.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/types/to_address.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/omnibox/omnibox_popup_view.h"
#include "chrome/browser/ui/omnibox/omnibox_view.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/accelerators/accelerator_manager.h"
#include "ui/base/base_window.h"
#include "ui/display/screen.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/controls/separator.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_utils.h"
#include "ui/views/window/non_client_view.h"

namespace little_brave {

namespace {

constexpr int kCollapsedWidth = 680;

}  // namespace

LittleBraveLauncherController::LittleBraveLauncherController(
    BrowserWindowInterface& browser)
    : LittleBraveLauncher(browser),
      browser_(browser),
      browser_view_(BrowserView::GetBrowserViewForBrowser(&browser)),
      escape_(ui::VKEY_ESCAPE, ui::EF_NONE) {
  CHECK(browser_view_);
}

LittleBraveLauncherController::~LittleBraveLauncherController() {
  // The window is going away while still collapsed.
  Stop(/*window_closing=*/collapsed_);
}

BraveToolbarView* LittleBraveLauncherController::GetToolbar() const {
  return browser_view_
             ? views::AsViewClass<BraveToolbarView>(browser_view_->toolbar())
             : nullptr;
}

void LittleBraveLauncherController::ShowCollapsed() {
  BraveToolbarView* toolbar = GetToolbar();
  content::WebContents* contents =
      browser_->GetTabStripModel()->GetActiveWebContents();
  if (collapsed_ || !toolbar || !contents) {
    return;
  }

  views::Widget* widget = browser_view_->GetWidget();
  expanded_bounds_ = widget->GetWindowBoundsInScreen();
  if (const auto& placement =
          browser_->GetProfile()->GetPrefs()->GetDict(prefs::kWindowPlacement);
      !placement.empty()) {
    saved_placement_ = placement.Clone();
  }

  collapsed_ = true;
  Observe(contents);
  widget_observation_.Observe(widget);
  browser_view_->GetFocusManager()->RegisterAccelerator(
      escape_, ui::AcceleratorManager::kNormalPriority, this);
  accelerator_registered_ = true;
  toolbar->SetCollapsedToLocationBar(true);
  // The minimum window size depends on whether the window is collapsed.
  widget->OnSizeConstraintsChanged();

  // Only the toolbar (and the 1px the contents can shrink to) stays visible.
  const gfx::Rect work_area =
      display::Screen::Get()->GetDisplayForNewWindows().work_area();
  const int width = std::min(kCollapsedWidth, work_area.width());
  const int client_height =
      toolbar->GetPreferredSize().height() + views::Separator::kThickness + 1;
  gfx::Rect bounds = widget->non_client_view()->GetWindowBoundsForClientBounds(
      gfx::Rect(width, client_height));
  bounds.set_origin(
      gfx::Point(work_area.x() + (work_area.width() - bounds.width()) / 2,
                 work_area.y() + work_area.height() / 4));
  widget->SetBounds(bounds);

  browser_->GetWindow()->Show();
  FocusOmnibox(/*clear_text=*/true);
}

void LittleBraveLauncherController::Activate() {
  if (!collapsed_) {
    return;
  }
  browser_->GetWindow()->Activate();
  // Keep what the user already typed.
  FocusOmnibox(/*clear_text=*/false);
}

bool LittleBraveLauncherController::IsCollapsed() const {
  return collapsed_;
}

void LittleBraveLauncherController::FocusOmnibox(bool clear_text) {
  chrome::FocusLocationBar(base::to_address(browser_));
  // The blank page's URL isn't useful as the starting text.
  if (OmniboxView* omnibox =
          browser_view_->GetLocationBarView()->GetOmniboxView();
      omnibox && clear_text) {
    omnibox->SetUserText(std::u16string());
  }
}

void LittleBraveLauncherController::Expand() {
  if (!collapsed_ || !browser_view_) {
    return;
  }
  collapsed_ = false;
  if (BraveToolbarView* toolbar = GetToolbar()) {
    toolbar->SetCollapsedToLocationBar(false);
  }

  // Grow from where the collapsed bar is, keeping it horizontally centered.
  views::Widget* widget = browser_view_->GetWidget();
  widget->OnSizeConstraintsChanged();
  const gfx::Rect collapsed_bounds = widget->GetWindowBoundsInScreen();
  gfx::Rect bounds = expanded_bounds_;
  bounds.set_origin(
      gfx::Point(collapsed_bounds.CenterPoint().x() - bounds.width() / 2,
                 collapsed_bounds.y()));
  bounds.AdjustToFit(
      display::Screen::Get()->GetDisplayMatching(collapsed_bounds).work_area());
  widget->SetBounds(bounds);

  Stop(/*window_closing=*/false);
}

void LittleBraveLauncherController::CloseWindow() {
  if (collapsed_) {
    browser_->GetWindow()->Close();
  }
}

void LittleBraveLauncherController::Stop(bool window_closing) {
  if (window_closing) {
    // Don't let the collapsed bounds become the next window's size.
    PrefService* prefs = browser_->GetProfile()->GetPrefs();
    if (saved_placement_) {
      prefs->SetDict(prefs::kWindowPlacement, std::move(*saved_placement_));
    } else {
      prefs->ClearPref(prefs::kWindowPlacement);
    }
    saved_placement_.reset();
    collapsed_ = false;
  }
  if (accelerator_registered_ && browser_view_) {
    if (views::FocusManager* focus_manager = browser_view_->GetFocusManager()) {
      focus_manager->UnregisterAccelerator(escape_, this);
    }
  }
  accelerator_registered_ = false;
  widget_observation_.Reset();
  Observe(nullptr);
}

void LittleBraveLauncherController::DidStartNavigation(
    content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || handle->IsSameDocument() ||
      handle->GetURL().IsAboutBlank()) {
    return;
  }
  Expand();
}

void LittleBraveLauncherController::OnWidgetActivationChanged(
    views::Widget* widget,
    bool active) {
  if (active) {
    was_active_ = true;
    return;
  }
  // Clicking elsewhere dismisses the launcher, as does a new-tab navigation
  // that opened in the normal window.
  if (was_active_) {
    CloseWindow();
  }
}

void LittleBraveLauncherController::OnWidgetDestroying(views::Widget* widget) {
  Stop(/*window_closing=*/collapsed_);
  // The BrowserView goes away with its widget.
  browser_view_ = nullptr;
}

bool LittleBraveLauncherController::AcceleratorPressed(
    const ui::Accelerator& accelerator) {
  if (!collapsed_ || !browser_view_) {
    return false;
  }
  // Esc first closes the suggestions and clears the text, as usual. Once there
  // is nothing left to dismiss, it closes the launcher.
  LocationBarView* location_bar = browser_view_->GetLocationBarView();
  OmniboxView* omnibox = location_bar->GetOmniboxView();
  OmniboxPopupView* popup = location_bar->GetOmniboxPopupView();
  if (!omnibox || !omnibox->GetText().empty() || (popup && popup->IsOpen())) {
    return false;
  }
  CloseWindow();
  return true;
}

bool LittleBraveLauncherController::CanHandleAccelerators() const {
  return collapsed_;
}

}  // namespace little_brave
