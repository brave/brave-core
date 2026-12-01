/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/little_brave/little_brave_launcher.h"

#include <algorithm>

#include "base/check.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "brave/browser/ui/little_brave/little_brave_utils.h"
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
#include "ui/views/window/non_client_view.h"
#include "url/url_constants.h"

namespace little_brave {

namespace {

constexpr int kCollapsedWidth = 680;

}  // namespace

// Defined here, declared in little_brave_window.cc, so the non-views
// //brave/browser/ui/little_brave target can start the launcher.
void StartLittleBraveLauncher(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  CHECK(browser_view);
  LittleBraveLauncher::Start(browser_view);
}

// static
void LittleBraveLauncher::Start(BrowserView* browser_view) {
  CHECK(IsLittleBrowser(browser_view->browser()));
  content::WebContents* contents =
      browser_view->browser()->GetTabStripModel()->GetActiveWebContents();
  CHECK(contents);
  CreateForWebContents(contents, browser_view);
  auto* launcher = FromWebContents(contents);
  launcher->Collapse();

  browser_view->browser()->GetWindow()->Show();
  chrome::FocusLocationBar(browser_view->browser());
  // The blank page's URL isn't useful as the starting text.
  if (OmniboxView* omnibox =
          browser_view->GetLocationBarView()->GetOmniboxView()) {
    omnibox->SetUserText(std::u16string());
  }
}

LittleBraveLauncher::LittleBraveLauncher(content::WebContents* contents,
                                         BrowserView* browser_view)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<LittleBraveLauncher>(*contents),
      browser_view_(browser_view),
      escape_(ui::VKEY_ESCAPE, ui::EF_NONE) {
  widget_observation_.Observe(browser_view_->GetWidget());
  browser_view_->GetFocusManager()->RegisterAccelerator(
      escape_, ui::AcceleratorManager::kNormalPriority, this);
}

LittleBraveLauncher::~LittleBraveLauncher() = default;

BraveToolbarView* LittleBraveLauncher::GetToolbar() const {
  return static_cast<BraveToolbarView*>(browser_view_->toolbar());
}

void LittleBraveLauncher::Collapse() {
  views::Widget* widget = browser_view_->GetWidget();
  expanded_bounds_ = widget->GetWindowBoundsInScreen();
  if (const auto& placement =
          browser_view_->browser()->GetProfile()->GetPrefs()->GetDict(
              prefs::kWindowPlacement);
      !placement.empty()) {
    saved_placement_ = placement.Clone();
  }

  GetToolbar()->SetCollapsedToLocationBar(true);
  collapsed_ = true;

  // Only the toolbar (and the 1px the contents can shrink to) stays visible.
  const gfx::Rect work_area =
      display::Screen::Get()->GetDisplayForNewWindows().work_area();
  const int width = std::min(kCollapsedWidth, work_area.width());
  const int client_height = GetToolbar()->GetPreferredSize().height() +
                            views::Separator::kThickness + 1;
  gfx::Rect bounds = widget->non_client_view()->GetWindowBoundsForClientBounds(
      gfx::Rect(width, client_height));
  bounds.set_origin(
      gfx::Point(work_area.x() + (work_area.width() - bounds.width()) / 2,
                 work_area.y() + work_area.height() / 4));
  widget->SetBounds(bounds);
}

void LittleBraveLauncher::Expand() {
  if (!collapsed_) {
    return;
  }
  collapsed_ = false;
  GetToolbar()->SetCollapsedToLocationBar(false);

  // Grow from where the collapsed bar is, keeping it horizontally centered.
  views::Widget* widget = browser_view_->GetWidget();
  const gfx::Rect collapsed_bounds = widget->GetWindowBoundsInScreen();
  gfx::Rect bounds = expanded_bounds_;
  bounds.set_origin(
      gfx::Point(collapsed_bounds.CenterPoint().x() - bounds.width() / 2,
                 collapsed_bounds.y()));
  bounds.AdjustToFit(
      display::Screen::Get()->GetDisplayMatching(collapsed_bounds).work_area());
  widget->SetBounds(bounds);

  content::WebContents& contents = GetWebContents();
  Stop();
  // Deletes `this`.
  contents.RemoveUserData(UserDataKey());
}

void LittleBraveLauncher::CloseWindow() {
  if (!collapsed_) {
    return;
  }
  browser_view_->browser()->GetWindow()->Close();
}

void LittleBraveLauncher::Stop() {
  if (browser_view_) {
    if (views::FocusManager* focus_manager = browser_view_->GetFocusManager()) {
      focus_manager->UnregisterAccelerator(escape_, this);
    }
  }
  widget_observation_.Reset();
  Observe(nullptr);
}

void LittleBraveLauncher::DidStartNavigation(
    content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || handle->IsSameDocument() ||
      handle->GetURL().IsAboutBlank()) {
    return;
  }
  Expand();
}

void LittleBraveLauncher::OnWidgetActivationChanged(views::Widget* widget,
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

void LittleBraveLauncher::OnWidgetDestroying(views::Widget* widget) {
  if (collapsed_) {
    // Don't let the collapsed bounds become the next window's size.
    PrefService* prefs = browser_view_->browser()->GetProfile()->GetPrefs();
    if (saved_placement_) {
      prefs->SetDict(prefs::kWindowPlacement, std::move(*saved_placement_));
    } else {
      prefs->ClearPref(prefs::kWindowPlacement);
    }
  }
  Stop();
  collapsed_ = false;
  // The BrowserView goes away with its widget.
  browser_view_ = nullptr;
}

bool LittleBraveLauncher::AcceleratorPressed(
    const ui::Accelerator& accelerator) {
  if (!browser_view_) {
    return false;
  }
  // Esc first closes the suggestions and clears the text, as usual. Once there
  // is nothing left to dismiss, it closes the launcher.
  LocationBarView* location_bar = browser_view_->GetLocationBarView();
  OmniboxView* omnibox = location_bar->GetOmniboxView();
  OmniboxPopupView* popup = location_bar->GetOmniboxPopupView();
  if (!collapsed_ || !omnibox || !omnibox->GetText().empty() ||
      (popup && popup->IsOpen())) {
    return false;
  }
  CloseWindow();
  return true;
}

bool LittleBraveLauncher::CanHandleAccelerators() const {
  return collapsed_;
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(LittleBraveLauncher);

}  // namespace little_brave
