/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/public/tab_cycling_controller.h"

#include <algorithm>
#include <ranges>
#include <vector>

#include "base/check_deref.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "ui/base/base_window.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/event_monitor.h"

DEFINE_USER_DATA(TabCyclingController);

TabCyclingController::TabCyclingController(BrowserWindowInterface& browser)
    : browser_(browser),
      scoped_unowned_user_data_(browser.GetUnownedUserDataHost(), *this) {
  // Constructed from `BrowserWindowInterface`'s constructor, before the tab
  // strip has any tabs, so `OnTabStripModelChanged` sees every insertion and
  // `mru_tabs_` needs no seeding.
  browser.GetTabStripModel()->AddObserver(this);
}

TabCyclingController::~TabCyclingController() = default;

// static
TabCyclingController* TabCyclingController::From(
    BrowserWindowInterface* browser) {
  return Get(browser->GetUnownedUserDataHost());
}

tabs::TabInterface* TabCyclingController::AdvanceCycle(Direction direction) {
  std::erase_if(mru_tabs_,
                [](tabs::TabHandle handle) { return !handle.Get(); });
  if (mru_tabs_.size() <= 1) {
    Stop();
    return nullptr;
  }

  if (!is_cycling()) {
    Start();
  }

  const size_t count = mru_tabs_.size();
  mru_cycle_offset_ = direction == Direction::kNext
                          ? (mru_cycle_offset_ + 1) % count
                          : (mru_cycle_offset_ + count - 1) % count;

  return mru_tabs_[mru_cycle_offset_].Get();
}

void TabCyclingController::Start() {
  CHECK(!is_cycling());
  CHECK(!mru_tabs_.empty());

  // Ensure the currently active tab sits strictly at index 0 before stepping.
  if (tabs::TabInterface* active = browser_->GetTabStripModel()->GetActiveTab();
      active && mru_tabs_.front() != active->GetHandle()) {
    PromoteTabInMRU(active->GetHandle());
  }
  mru_cycle_offset_ = 0;

  const gfx::NativeWindow native_window =
      browser_->GetWindow()->GetNativeWindow();
  monitor_ = views::EventMonitor::CreateWindowMonitor(
      this, native_window,
      {ui::EventType::kMousePressed, ui::EventType::kKeyReleased});
  widget_observation_.Observe(
      &CHECK_DEREF(views::Widget::GetWidgetForNativeWindow(native_window)));
}

void TabCyclingController::Stop() {
  if (!is_cycling()) {
    return;
  }

  monitor_.reset();
  widget_observation_.Reset();
  mru_cycle_offset_ = 0;

  // Commit the final landing tab to the front of MRU. The tab that was active
  // when Start() began was at index 0, so it naturally shifts to index 1.
  if (tabs::TabInterface* active =
          browser_->GetTabStripModel()->GetActiveTab()) {
    PromoteTabInMRU(active->GetHandle());
  }
}

void TabCyclingController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (change.type() == TabStripModelChange::kInserted) {
    // Appended as least recently used. Nothing a tab arrives with distinguishes
    // one that has been used from one that has not: a never-shown background
    // tab, a reopened tab and a tab moved in from another window all report the
    // time their contents was constructed. So only the activations this
    // controller sees count as use, and anything that left a window's working
    // set by being closed or moved starts again at the back. Iterate in reverse
    // so that, within one insertion, a tab appended later sits ahead of earlier
    // ones in mru_tabs_.
    for (const auto& contents :
         std::views::reverse(change.GetInsert()->contents)) {
      const tabs::TabHandle handle = contents.tab->GetHandle();
      if (!std::ranges::contains(mru_tabs_, handle)) {
        mru_tabs_.push_back(handle);
      }
    }
  } else if (change.type() == TabStripModelChange::kRemoved) {
    for (const auto& removed : change.GetRemove()->contents) {
      std::erase(mru_tabs_, removed.tab->GetHandle());
    }
  }

  // A tab can be closed/opened/moved while cycling (e.g. Ctrl+F4), after
  // which the current cycle ends and the next Ctrl+Tab starts a fresh cycle.
  if (is_cycling() && change.type() != TabStripModelChange::kSelectionOnly) {
    // An insertion that activates its tab has already moved the active tab
    // on, so the tab the cycle was sitting on is no longer the one Stop()
    // commits. Promote it first, leaving Stop() to put the inserted tab ahead
    // of it.
    if (change.type() == TabStripModelChange::kInserted &&
        selection.active_tab_changed() && selection.old_state.active_tab()) {
      PromoteTabInMRU(selection.old_state.active_tab()->GetHandle());
    }
    Stop();
    return;
  }

  // Ignore intermediate preview activations while cycling.
  if (!is_cycling() && selection.active_tab_changed() &&
      selection.new_state.active_tab()) {
    PromoteTabInMRU(selection.new_state.active_tab()->GetHandle());
  }
}

void TabCyclingController::OnEvent(const ui::Event& event) {
  if (event.type() == ui::EventType::kMousePressed ||
      (event.type() == ui::EventType::kKeyReleased &&
       event.AsKeyEvent()->key_code() == ui::VKEY_CONTROL)) {
    Stop();
  }
}

void TabCyclingController::OnWidgetActivationChanged(views::Widget* widget,
                                                     bool active) {
  if (!active) {
    Stop();
  }
}

void TabCyclingController::OnWidgetClosing(views::Widget* widget) {
  Stop();
}

void TabCyclingController::PromoteTabInMRU(tabs::TabHandle handle) {
  if (!handle.Get()) {
    return;
  }
  std::erase(mru_tabs_, handle);
  mru_tabs_.insert(mru_tabs_.begin(), handle);
}
