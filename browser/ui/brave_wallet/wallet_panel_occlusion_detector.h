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
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;

namespace brave_wallet {

// Tells whether another browser window of any type, such as a popup that a web
// page opened, is over the wallet panel. `PictureInPictureOcclusionTracker`
// only knows about picture-in-picture windows, which leaves popups free to hide
// the panel.
//
// The panel is either a whole window, like the popup bubble, or a view inside
// the window of the browser, like the side panel. For a view only the part of
// the window that the view takes up counts, so a popup over the page does not.
//
// Any overlap counts, not only a full cover: a page can leave a single button
// visible. Where the platform can tell the stacking order, windows beneath the
// panel are ignored. Elsewhere, a window that was activated before the panel's
// window is assumed to be beneath it, because activating a window raises it.
// Any other overlapping window is assumed to be above.
class WalletPanelOcclusionDetector : public BrowserCollectionObserver,
                                     public views::WidgetObserver,
                                     public views::ViewObserver {
 public:
  using OcclusionChangedCallback = base::RepeatingCallback<void(bool occluded)>;

  // The panel is all of `panel_widget`'s window. `callback` runs whenever
  // `occluded()` changes, never from the constructor.
  WalletPanelOcclusionDetector(views::Widget* panel_widget,
                               OcclusionChangedCallback callback);
  // The panel is `panel_view`, a part of the window of the widget it is in,
  // which it has to be in. Create a new detector if it moves to another widget.
  WalletPanelOcclusionDetector(views::View* panel_view,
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

  // views::ViewObserver:
  void OnViewVisibilityChanged(views::View* observed_view,
                               views::View* starting_view,
                               bool visible) override;
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

 private:
  // `panel_view` is null when the panel is all of `panel_widget`'s window.
  WalletPanelOcclusionDetector(views::Widget* panel_widget,
                               views::View* panel_view,
                               OcclusionChangedCallback callback);

  // Stops observing everything, because the panel is going away.
  void Stop();
  // Starts observing the windows of browsers that were not observed yet and
  // recomputes `occluded()`.
  void Refresh();
  void ObserveBrowserWidgets();
  // Whether the panel is on screen, so that it can be covered.
  bool IsPanelShown() const;
  gfx::Rect GetPanelBoundsInScreen() const;
  bool ComputeOccluded() const;
  // `activated_after_panel_window` is whether `widget`'s window was activated
  // more recently than the panel's window.
  bool IsOverPanel(const views::Widget* widget,
                   bool activated_after_panel_window) const;

  // The widget whose window the panel is, or is in.
  raw_ptr<views::Widget> panel_widget_;
  // Null when the panel is all of `panel_widget_`'s window.
  raw_ptr<views::View> panel_view_;
  const OcclusionChangedCallback callback_;
  bool occluded_ = false;

  base::ScopedObservation<views::Widget, views::WidgetObserver>
      panel_widget_observation_{this};
  base::ScopedObservation<views::View, views::ViewObserver>
      panel_view_observation_{this};
  base::ScopedMultiSourceObservation<views::Widget, views::WidgetObserver>
      other_widget_observations_{this};
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browser_collection_observation_{this};

  base::WeakPtrFactory<WalletPanelOcclusionDetector> weak_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_UI_BRAVE_WALLET_WALLET_PANEL_OCCLUSION_DETECTOR_H_
