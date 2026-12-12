// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_PAGE_ACTION_WAYBACK_MACHINE_PAGE_ACTION_CONTROLLER_H_
#define BRAVE_BROWSER_UI_VIEWS_PAGE_ACTION_WAYBACK_MACHINE_PAGE_ACTION_CONTROLLER_H_

#include "base/callback_list.h"
#include "base/memory/raw_ref.h"
#include "brave/components/brave_wayback_machine/wayback_state.h"
#include "chrome/browser/ui/page_action/page_action_controller.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/views/view_tracker.h"

class WaybackMachineBubbleView;

namespace actions {
class ActionItem;
}

namespace content {
class WebContents;
}

namespace page_actions {

// Drives the Wayback Machine page action: shows an icon (badged if a snapshot
// lookup finds nothing) when the current page looks like it might be available
// on the Wayback Machine, runs automatic snapshot checks and shows a countdown
// infobar when enabled, and shows the Wayback Machine bubble when clicked or
// auto-shown.
class WaybackMachinePageActionController {
 public:
  DECLARE_USER_DATA(WaybackMachinePageActionController);

  static WaybackMachinePageActionController* From(tabs::TabInterface* tab);

  WaybackMachinePageActionController(
      tabs::TabInterface& tab,
      page_actions::PageActionController& page_action_controller);
  WaybackMachinePageActionController(
      const WaybackMachinePageActionController&) = delete;
  WaybackMachinePageActionController& operator=(
      const WaybackMachinePageActionController&) = delete;
  ~WaybackMachinePageActionController();

  void Init();

  // Shows the bubble in response to a user activating the page action.
  void ExecuteAction(actions::ActionItem* item);

  WaybackMachineBubbleView* GetBubbleViewForTesting();

 private:
  void OnWaybackStateChanged(WaybackState state);

  // Creates and shows the bubble, unless one is already showing. A bubble shown
  // without a user gesture is shown inactive, so that it doesn't take focus
  // away from the page.
  void ShowBubble(actions::ActionItem* item, bool user_gesture);
  void MaybeAutoShowBubble();
  void MaybeShowInfoBar();
  void ResetAutoCheck();

  // (Re-)registers for wayback-state updates on |contents|'
  // BraveWaybackMachineTabHelper, dropping any previous registration, since the
  // tab's contents can be swapped out (e.g. tab discarding).
  void AttachToTabHelper(content::WebContents* contents);

  void UpdatePageAction(content::WebContents* contents);

  const raw_ref<tabs::TabInterface> tab_;
  const raw_ref<page_actions::PageActionControllerImpl> page_action_controller_;

  base::CallbackListSubscription did_activate_subscription_;
  base::CallbackListSubscription will_deactivate_subscription_;
  base::CallbackListSubscription will_discard_contents_subscription_;
  base::CallbackListSubscription wayback_state_changed_subscription_;

  views::ViewTracker bubble_tracker_;
  bool is_auto_checking_ = false;

  ui::ScopedUnownedUserData<WaybackMachinePageActionController>
      scoped_unowned_user_data_;
};

}  // namespace page_actions

#endif  // BRAVE_BROWSER_UI_VIEWS_PAGE_ACTION_WAYBACK_MACHINE_PAGE_ACTION_CONTROLLER_H_
