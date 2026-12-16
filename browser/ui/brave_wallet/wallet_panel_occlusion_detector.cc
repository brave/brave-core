// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/brave_wallet/wallet_panel_occlusion_detector.h"

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "ui/gfx/geometry/rect.h"

namespace brave_wallet {

namespace {

views::Widget* GetBrowserWidget(const BrowserWindowInterface* browser) {
  // Null while the browser is still being constructed.
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  return browser_view ? browser_view->GetWidget() : nullptr;
}

}  // namespace

WalletPanelOcclusionDetector::WalletPanelOcclusionDetector(
    views::Widget* panel_widget,
    OcclusionChangedCallback callback)
    : WalletPanelOcclusionDetector(panel_widget,
                                   /*panel_view=*/nullptr,
                                   std::move(callback)) {}

WalletPanelOcclusionDetector::WalletPanelOcclusionDetector(
    views::View* panel_view,
    OcclusionChangedCallback callback)
    : WalletPanelOcclusionDetector(CHECK_DEREF(panel_view).GetWidget(),
                                   panel_view,
                                   std::move(callback)) {}

WalletPanelOcclusionDetector::WalletPanelOcclusionDetector(
    views::Widget* panel_widget,
    views::View* panel_view,
    OcclusionChangedCallback callback)
    : panel_widget_(panel_widget),
      panel_view_(panel_view),
      callback_(std::move(callback)) {
  CHECK(panel_widget_);
  panel_widget_observation_.Observe(panel_widget_);
  if (panel_view_) {
    panel_view_observation_.Observe(panel_view_);
  }
  browser_collection_observation_.Observe(
      GlobalBrowserCollection::GetInstance());
  ObserveBrowserWidgets();
  occluded_ = ComputeOccluded();
}

WalletPanelOcclusionDetector::~WalletPanelOcclusionDetector() = default;

void WalletPanelOcclusionDetector::Update() {
  const bool occluded = ComputeOccluded();
  if (occluded == occluded_) {
    return;
  }
  occluded_ = occluded;
  callback_.Run(occluded_);
}

void WalletPanelOcclusionDetector::OnBrowserCreated(
    BrowserWindowInterface* browser) {
  // The window of a browser that was just created may not exist yet.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&WalletPanelOcclusionDetector::Refresh,
                                weak_factory_.GetWeakPtr()));
}

void WalletPanelOcclusionDetector::OnBrowserClosed(
    BrowserWindowInterface* browser) {
  Update();
}

void WalletPanelOcclusionDetector::OnBrowserActivated(
    BrowserWindowInterface* browser) {
  Refresh();
}

void WalletPanelOcclusionDetector::OnBrowserDeactivated(
    BrowserWindowInterface* browser) {
  Update();
}

void WalletPanelOcclusionDetector::OnWidgetDestroying(views::Widget* widget) {
  if (widget == panel_widget_) {
    Stop();
    return;
  }
  other_widget_observations_.RemoveObservation(widget);
  Update();
}

void WalletPanelOcclusionDetector::OnWidgetVisibilityChanged(
    views::Widget* widget,
    bool visible) {
  Update();
}

void WalletPanelOcclusionDetector::OnWidgetActivationChanged(
    views::Widget* widget,
    bool active) {
  // Activating a window raises it, which is how a popup ends up above the
  // panel without moving.
  Update();
}

void WalletPanelOcclusionDetector::OnWidgetBoundsChanged(
    views::Widget* widget,
    const gfx::Rect& new_bounds) {
  Update();
}

void WalletPanelOcclusionDetector::OnWidgetShowStateChanged(
    views::Widget* widget) {
  Update();
}

void WalletPanelOcclusionDetector::OnViewVisibilityChanged(
    views::View* observed_view,
    views::View* starting_view,
    bool visible) {
  // Also fires when an ancestor or the widget is shown or hidden, which is how
  // the side panel opens and closes.
  Update();
}

void WalletPanelOcclusionDetector::OnViewBoundsChanged(
    views::View* observed_view) {
  Update();
}

void WalletPanelOcclusionDetector::OnViewIsDeleting(
    views::View* observed_view) {
  Stop();
}

void WalletPanelOcclusionDetector::Stop() {
  // Nothing is left to cover. Stay quiet: the panel is going away.
  panel_widget_observation_.Reset();
  panel_view_observation_.Reset();
  other_widget_observations_.RemoveAllObservations();
  browser_collection_observation_.Reset();
  panel_widget_ = nullptr;
  panel_view_ = nullptr;
}

void WalletPanelOcclusionDetector::Refresh() {
  if (!panel_widget_) {
    return;
  }
  ObserveBrowserWidgets();
  Update();
}

void WalletPanelOcclusionDetector::ObserveBrowserWidgets() {
  GlobalBrowserCollection::GetInstance()->ForEach(
      [this](BrowserWindowInterface* browser) {
        views::Widget* widget = GetBrowserWidget(browser);
        if (widget &&
            widget->GetPrimaryWindowWidget() !=
                panel_widget_->GetPrimaryWindowWidget() &&
            !other_widget_observations_.IsObservingSource(widget)) {
          other_widget_observations_.AddObservation(widget);
        }
        return true;
      });
}

bool WalletPanelOcclusionDetector::IsPanelShown() const {
  if (!panel_widget_->IsVisible()) {
    return false;
  }
  // A view that was moved to another widget is not on screen where it was.
  return !panel_view_ ||
         (panel_view_->GetWidget() == panel_widget_ && panel_view_->IsDrawn());
}

gfx::Rect WalletPanelOcclusionDetector::GetPanelBoundsInScreen() const {
  return panel_view_ ? panel_view_->GetBoundsInScreen()
                     : panel_widget_->GetWindowBoundsInScreen();
}

bool WalletPanelOcclusionDetector::ComputeOccluded() const {
  if (!panel_widget_ || !IsPanelShown()) {
    return false;
  }
  bool occluded = false;
  // Most recently activated first, so every window is more recent than the
  // panel's window until the panel's window is reached. If it is never reached,
  // every window is treated as more recent.
  bool activated_after_panel_window = true;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [this, &occluded,
       &activated_after_panel_window](BrowserWindowInterface* browser) {
        const views::Widget* widget = GetBrowserWidget(browser);
        if (!widget) {
          return true;
        }
        // The window the panel belongs to is never above it.
        if (widget->GetPrimaryWindowWidget() ==
            panel_widget_->GetPrimaryWindowWidget()) {
          activated_after_panel_window = false;
          return true;
        }
        occluded = IsOverPanel(widget, activated_after_panel_window);
        return !occluded;
      },
      BrowserCollection::Order::kActivation);
  return occluded;
}

bool WalletPanelOcclusionDetector::IsOverPanel(
    const views::Widget* widget,
    [[maybe_unused]] bool activated_after_panel_window) const {
  if (!widget->IsVisible() || widget->IsMinimized()) {
    return false;
  }
  if (!widget->GetWindowBoundsInScreen().Intersects(GetPanelBoundsInScreen())) {
    return false;
  }
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
  return !panel_widget_->IsStackedAbove(widget->GetNativeView());
#else
  // `Widget::IsStackedAbove()` is not implemented on other platforms. Without
  // it, two overlapping browser windows would always count as covering each
  // other, even when the panel's window is the one in front.
  return activated_after_panel_window;
#endif  // BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
}

}  // namespace brave_wallet
