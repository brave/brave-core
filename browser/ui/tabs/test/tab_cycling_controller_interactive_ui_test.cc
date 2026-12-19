/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/test/run_until.h"
#include "brave/browser/ui/tabs/public/tab_cycling_controller.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "ui/aura/window.h"
#include "ui/base/base_window.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/test/event_generator.h"

// Covers only what needs real input or window activation. Cycling order, the
// pref gate and the tab strip bookkeeping don't, so they live in
// tab_cycling_browsertest.cc.
class TabCyclingControllerInteractiveUITest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kCtrlTabMru, true);
    // A cycle needs something to cycle to, so start with two tabs.
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(browser()));
  }

  TabCyclingController& controller() {
    return *TabCyclingController::From(browser());
  }

  TabStripModel* tab_strip_model() { return browser()->GetTabStripModel(); }

  ui::test::EventGenerator CreateEventGenerator() {
    aura::Window* window = browser()->GetWindow()->GetNativeWindow();
    return ui::test::EventGenerator(window->GetRootWindow(), window);
  }

  // Taps Ctrl+Tab, which starts a cycling session on the first tap and steps
  // one further on each later one. Press Ctrl first and hold it; releasing it
  // is what ends the session.
  void TapCtrlTab(ui::test::EventGenerator& generator) {
    generator.PressAndReleaseKey(ui::VKEY_TAB, ui::EF_CONTROL_DOWN);
  }

  // A real key press reaches the command through the accelerator table and the
  // renderer's input pipeline, which isn't guaranteed to be synchronous, so
  // poll rather than asserting on the state right away.
  [[nodiscard]] bool WaitForCycling(bool cycling) {
    return base::test::RunUntil(
        [&]() { return controller().is_cycling() == cycling; });
  }

  [[nodiscard]] bool WaitForActiveTab(int index) {
    return base::test::RunUntil(
        [&]() { return tab_strip_model()->active_index() == index; });
  }
};

// Each trigger is checked in sequence rather than in its own test, since
// spinning up a browser per interactive test is expensive. Assertions are fatal
// so a failing trigger doesn't leave the next one starting from bad state.
// Deactivation goes last because the generator's events stop reaching the
// window once another one is in front.
IN_PROC_BROWSER_TEST_F(TabCyclingControllerInteractiveUITest,
                       EndsOnCtrlReleaseMousePressOrDeactivation) {
  auto generator = CreateEventGenerator();

  // Releasing Ctrl. The Tab key-up within each tap must not end the session,
  // only the Ctrl key-up.
  generator.PressKey(ui::VKEY_CONTROL, ui::EF_NONE);
  TapCtrlTab(generator);
  ASSERT_TRUE(WaitForCycling(true));
  ASSERT_TRUE(WaitForActiveTab(0));
  TapCtrlTab(generator);
  ASSERT_TRUE(WaitForActiveTab(1));
  ASSERT_TRUE(controller().is_cycling());
  generator.ReleaseKey(ui::VKEY_CONTROL, ui::EF_NONE);
  ASSERT_TRUE(WaitForCycling(false));

  // Pressing the mouse.
  generator.PressKey(ui::VKEY_CONTROL, ui::EF_NONE);
  TapCtrlTab(generator);
  ASSERT_TRUE(WaitForCycling(true));
  generator.PressLeftButton();
  ASSERT_TRUE(WaitForCycling(false));
  generator.ReleaseLeftButton();
  generator.ReleaseKey(ui::VKEY_CONTROL, ui::EF_NONE);

  // Deactivating the window. Last, because the generator's events stop
  // reaching this window once another one is in front of it.
  generator.PressKey(ui::VKEY_CONTROL, ui::EF_NONE);
  TapCtrlTab(generator);
  ASSERT_TRUE(WaitForCycling(true));
  BrowserWindowInterface* second_browser =
      CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(second_browser));
  EXPECT_TRUE(WaitForCycling(false));
}

// Releasing Ctrl promotes only the tab the cycle landed on. The ones it
// stepped through keep their place, so they aren't the next cycle's first
// stop. Needs a real Ctrl release, which is the only way to end a cycle
// without also changing the tabs.
IN_PROC_BROWSER_TEST_F(TabCyclingControllerInteractiveUITest,
                       PromotesOnlyTheTabTheCycleEndsOn) {
  auto generator = CreateEventGenerator();

  // SetUpOnMainThread() already added one tab; two more makes four.
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_EQ(tab_strip_model()->count(), 4);
  ASSERT_EQ(tab_strip_model()->active_index(), 3);
  // MRU is 3 > 2 > 1 > 0

  // Step twice within one cycle, passing through tab 2 and landing on tab 1.
  generator.PressKey(ui::VKEY_CONTROL, ui::EF_NONE);
  TapCtrlTab(generator);
  ASSERT_TRUE(WaitForActiveTab(2));
  TapCtrlTab(generator);
  ASSERT_TRUE(WaitForActiveTab(1));

  generator.ReleaseKey(ui::VKEY_CONTROL, ui::EF_NONE);
  ASSERT_TRUE(WaitForCycling(false));
  // MRU is 1 > 3 > 2 > 0. Had tab 2 been promoted on the way through, it would
  // now sit ahead of tab 3 and the next step would land there instead.

  generator.PressKey(ui::VKEY_CONTROL, ui::EF_NONE);
  TapCtrlTab(generator);
  EXPECT_TRUE(WaitForActiveTab(3))
      << "landed on tab " << tab_strip_model()->active_index();
}
