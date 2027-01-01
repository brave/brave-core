/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_TABS_PUBLIC_TAB_CYCLING_CONTROLLER_H_
#define BRAVE_BROWSER_UI_TABS_PUBLIC_TAB_CYCLING_CONTROLLER_H_

#include <cstddef>
#include <memory>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/events/event_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;

namespace views {
class EventMonitor;
}  // namespace views

// Cycles through tabs in most recently used order while Ctrl+Tab is held. The
// session ends once Ctrl is released, the mouse is pressed, the window is
// deactivated or closed, or the tabs change.
class TabCyclingController : public TabStripModelObserver,
                             public ui::EventObserver,
                             public views::WidgetObserver {
 public:
  enum class Direction { kNext, kPrevious };

  DECLARE_USER_DATA(TabCyclingController);

  explicit TabCyclingController(BrowserWindowInterface& browser);
  TabCyclingController(const TabCyclingController&) = delete;
  TabCyclingController& operator=(const TabCyclingController&) = delete;
  ~TabCyclingController() override;

  // Returns the instance owned by `browser`, or nullptr.
  static TabCyclingController* From(BrowserWindowInterface* browser);

  // Advances the cycling session one step through the most recently used order
  // and returns the tab to activate, or nullptr if there's nothing to cycle
  // to. The first call starts the session; later calls keep walking until it
  // ends. Stepping doesn't reorder the list, so a cycle can pass over tabs
  // without making them the next cycle's first stop; only the tab the session
  // ends on is promoted.
  tabs::TabInterface* AdvanceCycle(Direction direction);

  bool is_cycling() const { return !!monitor_; }

 private:
  void Start();
  void Stop();

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override;

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetClosing(views::Widget* widget) override;

  // Moves `handle` to the front of `mru_tabs_`, inserting it if absent.
  void PromoteTabInMRU(tabs::TabHandle handle);

  const raw_ref<BrowserWindowInterface> browser_;

  // Every tab in the window, most recently used first. Maintained across the
  // window's lifetime, not just while cycling. Order is positional: an
  // activation moves its tab to the front and an insertion appends, so only
  // the activations this controller has seen count as use.
  std::vector<tabs::TabHandle> mru_tabs_;

  // How far the current session has stepped from the front of `mru_tabs_`.
  size_t mru_cycle_offset_ = 0;

  std::unique_ptr<views::EventMonitor> monitor_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  ui::ScopedUnownedUserData<TabCyclingController> scoped_unowned_user_data_;
};

#endif  // BRAVE_BROWSER_UI_TABS_PUBLIC_TAB_CYCLING_CONTROLLER_H_
