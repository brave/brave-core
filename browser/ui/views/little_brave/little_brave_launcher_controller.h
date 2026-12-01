/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_CONTROLLER_H_
#define BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_CONTROLLER_H_

#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "brave/browser/ui/little_brave/little_brave_launcher.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BraveToolbarView;
class BrowserView;
class BrowserWindowInterface;

namespace little_brave {

// Views implementation of LittleBraveLauncher, owned by the window's
// BraveBrowserWindowFeatures. While collapsed, the window only shows the
// toolbar's location bar. Navigating the window's tab expands it to its
// regular size; leaving the collapsed window, or pressing Esc in an empty
// omnibox, closes it.
class LittleBraveLauncherController : public LittleBraveLauncher,
                                      public content::WebContentsObserver,
                                      public views::WidgetObserver,
                                      public ui::AcceleratorTarget {
 public:
  explicit LittleBraveLauncherController(BrowserWindowInterface& browser);
  ~LittleBraveLauncherController() override;

  // LittleBraveLauncher:
  void ShowCollapsed() override;
  void Activate() override;
  bool IsCollapsed() const override;

  // Expands the window to its regular size, ending the launcher.
  void Expand();

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* handle) override;

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetDestroying(views::Widget* widget) override;

  // ui::AcceleratorTarget:
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override;
  bool CanHandleAccelerators() const override;

 private:
  BraveToolbarView* GetToolbar() const;
  void FocusOmnibox(bool clear_text);
  void CloseWindow();
  // Stops observing the window and its tab. If the window is closing while
  // collapsed, also restores the saved window placement.
  void Stop(bool window_closing);

  const raw_ref<BrowserWindowInterface> browser_;
  // Null once the window's widget is destroyed.
  raw_ptr<BrowserView> browser_view_ = nullptr;
  gfx::Rect expanded_bounds_;
  // The saved Little Brave window placement from before collapsing, restored
  // if the window closes while collapsed so the next window isn't tiny.
  std::optional<base::DictValue> saved_placement_;
  bool collapsed_ = false;
  bool was_active_ = false;
  bool accelerator_registered_ = false;
  const ui::Accelerator escape_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
};

}  // namespace little_brave

#endif  // BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_CONTROLLER_H_
