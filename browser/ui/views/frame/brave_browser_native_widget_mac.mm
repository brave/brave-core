/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/frame/brave_browser_native_widget_mac.h"

#include "base/feature_list.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/pinned_tab_reset_controller.h"
#include "brave/browser/ui/tabs/public/vertical_tab_controller.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/browser/ui/views/web_apps/frame_toolbar/web_app_frame_toolbar_utils.h"
#include "components/prefs/pref_service.h"
#include "components/remote_cocoa/common/native_widget_ns_window_host.mojom.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"

BraveBrowserNativeWidgetMac::BraveBrowserNativeWidgetMac(
    BrowserWidget* browser_widget,
    BrowserView* browser_view)
    : BrowserNativeWidgetMac(browser_widget, browser_view),
      browser_view_(browser_view->GetAsWeakPtr()) {}

BraveBrowserNativeWidgetMac::~BraveBrowserNativeWidgetMac() {}

void BraveBrowserNativeWidgetMac::GetWindowFrameTitlebarHeight(
    bool* override_titlebar_height,
    float* titlebar_height) {
  if (BrowserView* browser_view = browser_view_.get()) {
    BrowserWindowInterface* browser = browser_view->browser();
    auto* vtc = VerticalTabController::From(browser);
    if (vtc->ShouldShowWindowTitleForVerticalTabs()) {
      // Don't override titlebar height when showing the window title with
      // vertical tabs (both Brave's and upstream's). The frame reserves the
      // title bar area above the toolbar (see BraveBrowserFrameViewMac::
      // GetTopInset()), and the native titlebar with its default height fits
      // into it. Otherwise, upstream would extend the titlebar height to cover
      // the toolbar, making the title and window controls overlap it.
      return;
    }

    if (vtc->ShouldShowBraveVerticalTabs()) {
      // In this case, titlebar height should be the same as toolbar height.
      *titlebar_height = browser_view->toolbar()->GetPreferredSize().height();
      *override_titlebar_height = true;
      return;
    }
  }

  BrowserNativeWidgetMac::GetWindowFrameTitlebarHeight(override_titlebar_height,
                                                       titlebar_height);

  if (*override_titlebar_height && !browser_view_->ShouldDrawTabStrip()) {
    if (tabs::UseCompactHorizontalTabs()) {
      // Upstream always adds kWebAppMenuMargin * 2 (14px) to the titlebar
      // height. In Compact mode use a tighter 5px of vertical padding
      // instead.
      constexpr int kCompactWebAppTitlebarPadding = 5;
      *titlebar_height -=
          (kWebAppMenuMargin * 2) - kCompactWebAppTitlebarPadding;
    }
  }
}

void BraveBrowserNativeWidgetMac::ValidateUserInterfaceItem(
    int32_t tag,
    remote_cocoa::mojom::ValidateUserInterfaceItemResult* result) {
  BrowserNativeWidgetMac::ValidateUserInterfaceItem(tag, result);

  if (tag != IDC_TOGGLE_TAB_MUTE || !result->enable) {
    return;
  }

  // Update toggle state for tab mute menu bar entry.
  if (BrowserView* browser_view = browser_view_.get()) {
    BrowserWindowInterface* browser = browser_view->browser();
    TabStripModel* model = browser->GetTabStripModel();
    result->set_toggle_state = true;
    result->new_toggle_state = !model->empty() &&
                               model->GetActiveWebContents() &&
                               model->GetActiveWebContents()->IsAudioMuted();
  }
}

bool BraveBrowserNativeWidgetMac::ExecuteCommand(
    int32_t command,
    ui::mojom::WindowOpenDisposition window_open_disposition,
    bool is_before_first_responder) {
  // is_before_first_responder is true for the Cmd+W shortcut and false for
  // File -> Close Tab, so only the shortcut resets pinned tabs.
  if (command == IDC_CLOSE_TAB && is_before_first_responder &&
      base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs)) {
    if (BrowserView* browser_view = browser_view_.get()) {
      auto* controller =
          PinnedTabResetController::From(browser_view->browser());
      if (controller && controller->HandleCloseTabShortcut()) {
        return true;
      }
    }
  }

  if (base::FeatureList::IsEnabled(tabs::kBraveSharedPinnedTabs)) {
    // is_before_first_responder tells whether or not the app/window was in
    // focus while the keyboard command was fired. In current method, it helps
    // in distinguishing the 'file -> close tab' (false, as toolbar was in
    // focus) command from 'ctrl + w' (true, as tab was in focus) command.
    if (BrowserView* browser_view = browser_view_.get()) {
      BrowserWindowInterface* browser = browser_view->browser();
      if (browser->GetProfile()->GetPrefs()->GetBoolean(
              brave_tabs::kSharedPinnedTab) &&
          command == IDC_CLOSE_TAB && is_before_first_responder &&
          browser->tab_strip_model()->IsTabPinned(
              browser->tab_strip_model()->active_index())) {
        // Ignoring the ctrl+w command when the active tab is shared pinned
        return true;
      }
    }
  }

  return BrowserNativeWidgetMac::ExecuteCommand(
      command, window_open_disposition, is_before_first_responder);
}
