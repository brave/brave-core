/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_H_
#define BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_H_

#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BraveToolbarView;
class BrowserView;

namespace little_brave {

// Keeps a Little Brave window opened by the global hotkey collapsed to just
// its omnibox, like a launcher, until the user navigates. Then the window
// expands to its regular size. Closing or leaving the collapsed window (or
// pressing Esc in an empty omnibox) closes it.
class LittleBraveLauncher
    : public content::WebContentsObserver,
      public content::WebContentsUserData<LittleBraveLauncher>,
      public views::WidgetObserver,
      public ui::AcceleratorTarget {
 public:
  ~LittleBraveLauncher() override;

  // Collapses `browser_view`'s window, shows it and focuses the omnibox.
  static void Start(BrowserView* browser_view);

  bool is_collapsed() const { return collapsed_; }

  // Expands the window to its regular size and stops the launcher.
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
  friend class content::WebContentsUserData<LittleBraveLauncher>;

  LittleBraveLauncher(content::WebContents* contents,
                      BrowserView* browser_view);

  BraveToolbarView* GetToolbar() const;
  void Collapse();
  void CloseWindow();
  // Unregisters everything; `this` is deleted right after.
  void Stop();

  raw_ptr<BrowserView> browser_view_;
  gfx::Rect expanded_bounds_;
  // The saved Little Brave window placement from before collapsing, restored
  // if the window closes while collapsed so the next window isn't tiny.
  std::optional<base::DictValue> saved_placement_;
  bool collapsed_ = false;
  bool was_active_ = false;
  const ui::Accelerator escape_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace little_brave

#endif  // BRAVE_BROWSER_UI_VIEWS_LITTLE_BRAVE_LITTLE_BRAVE_LAUNCHER_H_
