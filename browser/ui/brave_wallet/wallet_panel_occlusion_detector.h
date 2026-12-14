// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_BRAVE_WALLET_WALLET_PANEL_OCCLUSION_DETECTOR_H_
#define BRAVE_BROWSER_UI_BRAVE_WALLET_WALLET_PANEL_OCCLUSION_DETECTOR_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;

namespace brave_wallet {

// Tells whether another browser window of any type, such as a popup that a web
// page opened, is over the wallet panel. `PictureInPictureOcclusionTracker`
// only knows about picture-in-picture windows, which leaves popups free to hide
// the panel.
//
// Any overlap counts, not only a full cover: a page can leave a single button
// visible. Where the platform can tell the stacking order, windows beneath the
// panel are ignored. Elsewhere, a window that was activated before the panel's
// window is assumed to be beneath it, because activating a window raises it.
// Any other overlapping window is assumed to be above.
class WalletPanelOcclusionDetector : public BrowserCollectionObserver,
                                     public views::WidgetObserver {
 public:
  using OcclusionChangedCallback = base::RepeatingCallback<void(bool occluded)>;

  // `callback` runs whenever `occluded()` changes, never from the constructor.
  WalletPanelOcclusionDetector(views::Widget* panel_widget,
                               OcclusionChangedCallback callback);
  WalletPanelOcclusionDetector(const WalletPanelOcclusionDetector&) = delete;
  WalletPanelOcclusionDetector& operator=(const WalletPanelOcclusionDetector&) =
      delete;
  ~WalletPanelOcclusionDetector() override;

  bool occluded() const { return occluded_; }

  // Recomputes `occluded()` now. Needed when the panel becomes visible.
  void Update();

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override;
  void OnBrowserClosed(BrowserWindowInterface* browser) override;
  void OnBrowserActivated(BrowserWindowInterface* browser) override;
  void OnBrowserDeactivated(BrowserWindowInterface* browser) override;

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override;
  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override;
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;
  void OnWidgetShowStateChanged(views::Widget* widget) override;

 private:
  // Starts observing the windows of browsers that were not observed yet and
  // recomputes `occluded()`.
  void Refresh();
  void ObserveBrowserWidgets();
  bool ComputeOccluded() const;
  // `activated_after_panel_window` is whether `widget`'s window was activated
  // more recently than the panel's window.
  bool IsOverPanel(const views::Widget* widget,
                   bool activated_after_panel_window) const;

  raw_ptr<views::Widget> panel_widget_;
  const OcclusionChangedCallback callback_;
  bool occluded_;

  base::ScopedObservation<views::Widget, views::WidgetObserver>
      panel_widget_observation_{this};
  base::ScopedMultiSourceObservation<views::Widget, views::WidgetObserver>
      other_widget_observations_{this};
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browser_collection_observation_{this};

  base::WeakPtrFactory<WalletPanelOcclusionDetector> weak_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_UI_BRAVE_WALLET_WALLET_PANEL_OCCLUSION_DETECTOR_H_
