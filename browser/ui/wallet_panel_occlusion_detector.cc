// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/wallet_panel_occlusion_detector.h"

#include <utility>

#include "base/check.h"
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
    : panel_widget_(panel_widget), callback_(std::move(callback)) {
  CHECK(panel_widget_);
  panel_widget_observation_.Observe(panel_widget_);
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
    // Nothing is left to cover. Stay quiet: the panel is going away.
    panel_widget_observation_.Reset();
    other_widget_observations_.RemoveAllObservations();
    browser_collection_observation_.Reset();
    panel_widget_ = nullptr;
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

bool WalletPanelOcclusionDetector::ComputeOccluded() const {
  if (!panel_widget_ || !panel_widget_->IsVisible()) {
    return false;
  }
  bool occluded = false;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [this, &occluded](BrowserWindowInterface* browser) {
        const views::Widget* widget = GetBrowserWidget(browser);
        // The window the panel belongs to is never above it.
        if (!widget || widget->GetPrimaryWindowWidget() ==
                           panel_widget_->GetPrimaryWindowWidget()) {
          return true;
        }
        occluded = IsOverPanel(widget);
        return !occluded;
      });
  return occluded;
}

bool WalletPanelOcclusionDetector::IsOverPanel(
    const views::Widget* widget) const {
  if (!widget->IsVisible() || widget->IsMinimized()) {
    return false;
  }
  if (!widget->GetWindowBoundsInScreen().Intersects(
          panel_widget_->GetWindowBoundsInScreen())) {
    return false;
  }
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
  // `Widget::IsStackedAbove()` is not implemented on other platforms.
  return !panel_widget_->IsStackedAbove(widget->GetNativeView());
#else
  return true;
#endif
}

}  // namespace brave_wallet
