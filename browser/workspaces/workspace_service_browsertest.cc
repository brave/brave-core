/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/workspaces/workspace_service.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/uuid.h"
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/sidebar/sidebar_web_panel_controller.h"
#include "brave/browser/ui/tabs/public/web_panel_marker.h"
#include "brave/browser/workspaces/features.h"
#include "brave/browser/workspaces/workspace_metadata.h"
#include "brave/browser/workspaces/workspace_service_factory.h"
#include "brave/browser/workspaces/workspace_session_utils.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "brave/components/sidebar/common/features.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_init_state.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/desktop_browser_window_capabilities.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/download_close_type.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/window_close/download_close_helper.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/download/public/common/download_item.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/session_id.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/download_test_observer.h"
#include "content/public/test/slow_download_http_response.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/base_window.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"

// Covers the behaviour a workspace switch has to get right: tabs are never
// rebuilt or lost, a workspace is released when it leaves the screen, and
// workspace windows stay out of Chromium's session.
class WorkspaceServiceBrowserTest : public InProcessBrowserTest {
 public:
  WorkspaceServiceBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kWorkspaces);
  }
  ~WorkspaceServiceBrowserTest() override = default;

  WorkspaceService* service() {
    return WorkspaceServiceFactory::GetForProfile(browser()->GetProfile());
  }

  // Returns the window hosting |id|, or nullptr when it has none.
  BrowserWindowInterface* WindowFor(const base::Uuid& id) {
    std::optional<SessionID> window_id = service()->GetWindowForWorkspace(id);
    return window_id ? BrowserWindowInterface::FromSessionID(*window_id)
                     : nullptr;
  }

  bool IsVisible(BrowserWindowInterface* window) {
    return window->GetWindow()->IsVisible();
  }

  // Runs every task posted so far, such as the ones OnBrowserClosed() posts.
  void FlushPostedTasks() {
    base::RunLoop run_loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, run_loop.QuitClosure());
    run_loop.Run();
  }

  // Expects |window| to lead back to the unmanaged window |unmanaged_id|.
  // Call through ASSERT_NO_FATAL_FAILURE.
  void ExpectLeadsBackTo(WorkspaceService* workspaces,
                         BrowserWindowInterface* window,
                         SessionID unmanaged_id) {
    std::optional<SessionID> way_back =
        workspaces->GetUnmanagedWindowFor(window->GetSessionID());
    ASSERT_TRUE(way_back.has_value())
        << "The space lost its way back to its unmanaged window";
    EXPECT_EQ(*way_back, unmanaged_id)
        << "The space leads back to the wrong window";
  }

  // Opens space A from |unmanaged_window|, then space B from A. That leaves B
  // on screen, the other two put away, and both spaces leading back to
  // |unmanaged_window|. Call through ASSERT_NO_FATAL_FAILURE.
  void OpenTwoSpaces(WorkspaceService* workspaces,
                     BrowserWindowInterface* unmanaged_window,
                     base::Uuid* a_id,
                     BrowserWindowInterface** a_window,
                     BrowserWindowInterface** b_window) {
    WorkspaceMetadata a =
        workspaces->CreateWorkspaceInWindow("A", unmanaged_window);
    *a_id = a.id;
    *a_window = WindowFor(a.id);
    ASSERT_TRUE(*a_window);
    WorkspaceMetadata b = workspaces->CreateWorkspaceInWindow("B", *a_window);
    *b_window = WindowFor(b.id);
    ASSERT_TRUE(*b_window);
    ASSERT_FALSE(IsVisible(*a_window));
    ASSERT_NO_FATAL_FAILURE(ExpectLeadsBackTo(
        workspaces, *b_window, unmanaged_window->GetSessionID()));
  }

  // Expects the unmanaged window |unmanaged_id| to still be open and not
  // closing, with |b_window| on screen and still leading back to it. Call
  // through ASSERT_NO_FATAL_FAILURE.
  void ExpectUnmanagedWindowKept(WorkspaceService* workspaces,
                                 SessionID unmanaged_id,
                                 BrowserWindowInterface* b_window) {
    BrowserWindowInterface* unmanaged_window =
        BrowserWindowInterface::FromSessionID(unmanaged_id);
    ASSERT_TRUE(unmanaged_window) << "The unmanaged window was closed";
    EXPECT_FALSE(unmanaged_window->capabilities()->IsAttemptingToCloseBrowser())
        << "The unmanaged window started closing";
    EXPECT_TRUE(IsVisible(b_window));
    ASSERT_NO_FATAL_FAILURE(
        ExpectLeadsBackTo(workspaces, b_window, unmanaged_id));
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Switching between spaces must not rebuild tabs. The whole point of swapping
// window visibility rather than moving tabs is that a tab keeps its live
// state -- scroll position, media, form contents -- which only holds while the
// same WebContents stays alive.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       SwitchingKeepsTheSameWebContents) {
  ASSERT_TRUE(service());
  content::WebContents* unmanaged_tab =
      browser()->GetTabStripModel()->GetWebContentsAt(0);
  ASSERT_TRUE(unmanaged_tab);

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  content::WebContents* workspace_tab =
      workspace_window->GetTabStripModel()->GetWebContentsAt(0);
  ASSERT_TRUE(workspace_tab);

  // Back to the unmanaged window, then into the workspace again.
  service()->SwitchWindowToUnmanaged(workspace_window);
  service()->SwitchWindowToWorkspace(workspace.id, browser());

  EXPECT_EQ(browser()->GetTabStripModel()->GetWebContentsAt(0), unmanaged_tab)
      << "The unmanaged tab was rebuilt instead of being kept alive";
  EXPECT_EQ(workspace_window->GetTabStripModel()->GetWebContentsAt(0),
            workspace_tab)
      << "The workspace tab was rebuilt instead of being kept alive";
}

// Creating a space must not disturb the tabs already open. They stay in the
// window they were in, which is hidden rather than emptied.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       CreatingASpaceKeepsTheTabsAlreadyOpen) {
  ASSERT_TRUE(service());
  chrome::AddTabAt(browser(), GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  chrome::AddTabAt(browser(), GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  const int tabs_before = browser()->GetTabStripModel()->count();
  ASSERT_EQ(tabs_before, 3);

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());

  EXPECT_EQ(browser()->GetTabStripModel()->count(), tabs_before)
      << "Creating a space took tabs away from the window it was made from";
  EXPECT_FALSE(IsVisible(browser()));

  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  EXPECT_TRUE(IsVisible(workspace_window));
  EXPECT_EQ(workspace_window->GetTabStripModel()->count(), 1)
      << "A new space should start with a single tab";
}

// A workspace is held only while it is on screen. Once the window showing it
// is hidden, another window has to be able to pick it up again.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       SwitchingAwayReleasesTheWorkspace) {
  ASSERT_TRUE(service());
  const SessionID unmanaged_id = browser()->GetSessionID();

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  ASSERT_TRUE(
      service()->IsWorkspaceOnScreenElsewhere(workspace.id, unmanaged_id));

  service()->SwitchWindowToUnmanaged(workspace_window);

  EXPECT_FALSE(
      service()->IsWorkspaceOnScreenElsewhere(workspace.id, unmanaged_id))
      << "A workspace that is no longer on screen is still being held";
}

// A space on screen in one window cannot be taken by another, even if asked
// directly rather than through the bubble, which disables it.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       ASpaceOnScreenCannotBeTakenByAnotherWindow) {
  ASSERT_TRUE(service());
  BrowserWindowInterface* other_window = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(other_window);

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", other_window);
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  ASSERT_TRUE(IsVisible(workspace_window));
  ASSERT_TRUE(IsVisible(browser()));

  service()->SwitchWindowToWorkspace(workspace.id, browser());

  EXPECT_TRUE(IsVisible(browser()))
      << "The window asking was hidden for a space it cannot have";
  EXPECT_TRUE(IsVisible(workspace_window));
  ASSERT_NO_FATAL_FAILURE(ExpectLeadsBackTo(service(), workspace_window,
                                            other_window->GetSessionID()));
}

// Closing the last tab of a space closes its window. That must not be read as
// a request to quit: the window the space was opened from comes back instead.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       ClosingTheLastTabOfASpaceReturnsToTheUnmanagedWindow) {
  ASSERT_TRUE(service());
  const SessionID unmanaged_id = browser()->GetSessionID();

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  ASSERT_FALSE(IsVisible(browser()));

  // Closing the only tab takes the window with it.
  ui_test_utils::BrowserDestroyedObserver destroyed(workspace_window);
  workspace_window->GetTabStripModel()->CloseAllTabs();
  destroyed.Wait();

  // Looked up by id on each poll rather than held across the close: if this
  // regresses the unmanaged window is destroyed, and a stale pointer would
  // read as a crash instead of a failure. Waiting on the condition also
  // covers the retire-everything task OnBrowserClosed posts.
  EXPECT_TRUE(base::test::RunUntil([&] {
    BrowserWindowInterface* home =
        BrowserWindowInterface::FromSessionID(unmanaged_id);
    return home && home->GetWindow()->IsVisible();
  })) << "Closing a space should hand the screen back to the window it was "
         "opened from, not close it and quit the browser";
}

// Closing a space's window while another window stays open also closes the
// unmanaged window it was opened from. Left alone, that window would stay
// hidden with nothing pointing back to it, holding tabs nobody can reach.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       ClosingASpaceWindowAlsoClosesItsUnmanagedWindow) {
  // Held from the start: this test closes browser(), after which service()
  // would read a destroyed window. The service belongs to the profile, which
  // outlives it.
  WorkspaceService* workspaces = service();
  ASSERT_TRUE(workspaces);

  // A second window keeps the browser reachable, so closing the space's
  // window is not a quit.
  BrowserWindowInterface* other_window = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(other_window);
  const SessionID other_window_id = other_window->GetSessionID();

  BrowserWindowInterface* unmanaged_window = browser();
  WorkspaceMetadata workspace =
      workspaces->CreateWorkspaceInWindow("Work", unmanaged_window);
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  ASSERT_FALSE(IsVisible(unmanaged_window));

  // What BraveBrowserView::OnWindowCloseRequested() reports when the user
  // closes the window themselves: the tabs are still present at that point.
  ASSERT_GT(workspace_window->GetTabStripModel()->count(), 0);
  workspaces->NoteWindowCloseRequested(workspace_window);

  ui_test_utils::BrowserDestroyedObserver workspace_destroyed(workspace_window);
  ui_test_utils::BrowserDestroyedObserver unmanaged_destroyed(unmanaged_window);
  workspace_window->GetTabStripModel()->CloseAllTabs();
  workspace_destroyed.Wait();
  unmanaged_destroyed.Wait();

  // The other window is untouched and the browser keeps running.
  BrowserWindowInterface* still_open =
      BrowserWindowInterface::FromSessionID(other_window_id);
  ASSERT_TRUE(still_open);
  EXPECT_TRUE(IsVisible(still_open));
  EXPECT_FALSE(workspaces->GetWindowForWorkspace(workspace.id));
}

// A workspace is written when its window goes off screen, not only when the
// window closes. Without this a space switched away from holds nothing on
// disk until it is closed, and these windows are excluded from Chromium's
// session restore, so a crash in between loses every tab.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       SwitchingAwayFromASpaceSavesIt) {
  ASSERT_TRUE(service());

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);

  chrome::AddTabAt(workspace_window, GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  chrome::AddTabAt(workspace_window, GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  ASSERT_EQ(workspace_window->GetTabStripModel()->count(), 3);

  // Nothing has been written yet: the space was created empty and has not
  // left the screen.
  std::optional<WorkspaceMetadata> before =
      service()->GetWorkspace(workspace.id);
  ASSERT_TRUE(before);
  ASSERT_EQ(before->saved_tab_count, 0);

  service()->SwitchWindowToUnmanaged(workspace_window);

  std::optional<WorkspaceMetadata> after =
      service()->GetWorkspace(workspace.id);
  ASSERT_TRUE(after);
  EXPECT_EQ(after->saved_tab_count, 3)
      << "Switching away from a space should have written its tabs";
}

// A space with no window open is rebuilt from disk when switched to. Its tabs
// come back as they were saved: in order, with the same active tab, pinned
// state, history and group, and without the blank tab the new window starts
// with.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       ReopeningAClosedSpaceRestoresItsTabs) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL pinned_url = embedded_test_server()->GetURL("/title1.html");
  const GURL back_url = embedded_test_server()->GetURL("/title2.html");
  const GURL forward_url = embedded_test_server()->GetURL("/title3.html");
  const GURL grouped_url = embedded_test_server()->GetURL("/simple.html");

  WorkspaceService* workspaces = service();
  ASSERT_TRUE(workspaces);
  WorkspaceMetadata workspace =
      workspaces->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  TabStripModel* tabs = workspace_window->GetTabStripModel();
  ASSERT_EQ(tabs->count(), 1);

  // Tab 0: pinned.
  ASSERT_TRUE(content::NavigateToURL(tabs->GetWebContentsAt(0), pinned_url));
  tabs->SetTabPinned(0, true);

  // Tab 1: two entries, with the earlier one current, so the saved index is
  // not simply the last entry.
  content::WebContents* history_tab = chrome::AddAndReturnTabAt(
      workspace_window, back_url, /*index=*/-1, /*foreground=*/false);
  ASSERT_TRUE(content::WaitForLoadStop(history_tab));
  ASSERT_TRUE(content::NavigateToURL(history_tab, forward_url));
  history_tab->GetController().GoBack();
  ASSERT_TRUE(content::WaitForLoadStop(history_tab));

  // Tab 2: in a named, colored group.
  content::WebContents* grouped_tab = chrome::AddAndReturnTabAt(
      workspace_window, grouped_url, /*index=*/-1, /*foreground=*/false);
  ASSERT_TRUE(content::WaitForLoadStop(grouped_tab));
  tab_groups::TabGroupId group = tabs->AddToNewGroup({2});
  tabs->ChangeTabGroupVisuals(
      group, tab_groups::TabGroupVisualData(
                 u"Group", tab_groups::TabGroupColorId::kBlue));

  // The middle tab is active, so neither end of the strip is assumed.
  tabs->ActivateTabAt(1);
  ASSERT_EQ(tabs->count(), 3);

  // Switching away saves the space. Closing its window then leaves only what
  // is on disk; the close saves it again, to the same effect.
  workspaces->SwitchWindowToUnmanaged(workspace_window);
  ui_test_utils::BrowserDestroyedObserver destroyed(workspace_window);
  tabs->CloseAllTabs();
  destroyed.Wait();
  ASSERT_FALSE(workspaces->GetWindowForWorkspace(workspace.id));

  // The read is queued behind the writes, on the same sequence, so it sees
  // them.
  workspaces->SwitchWindowToWorkspace(workspace.id, browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return WindowFor(workspace.id); }))
      << "The space was not reopened from disk";
  BrowserWindowInterface* restored_window = WindowFor(workspace.id);
  EXPECT_TRUE(IsVisible(restored_window));
  TabStripModel* restored = restored_window->GetTabStripModel();

  // Restored tabs may not have loaded yet, so read what the navigation
  // controller holds rather than what has been committed.
  auto current_url = [&](int index) {
    content::NavigationController& controller =
        restored->GetWebContentsAt(index)->GetController();
    return controller.GetEntryAtIndex(controller.GetCurrentEntryIndex())
        ->GetURL();
  };

  ASSERT_EQ(restored->count(), 3)
      << "Tabs were lost, or the new window's blank tab was left behind";
  EXPECT_EQ(current_url(0), pinned_url);
  EXPECT_EQ(current_url(1), back_url);
  EXPECT_EQ(current_url(2), grouped_url);

  EXPECT_TRUE(restored->IsTabPinned(0));
  EXPECT_FALSE(restored->IsTabPinned(1));
  EXPECT_FALSE(restored->IsTabPinned(2));

  EXPECT_EQ(restored->active_index(), 1);

  content::NavigationController& history =
      restored->GetWebContentsAt(1)->GetController();
  ASSERT_EQ(history.GetEntryCount(), 2);
  EXPECT_EQ(history.GetCurrentEntryIndex(), 0);
  EXPECT_EQ(history.GetEntryAtIndex(1)->GetURL(), forward_url);

  EXPECT_FALSE(restored->GetTabGroupForTab(1).has_value());
  std::optional<tab_groups::TabGroupId> restored_group =
      restored->GetTabGroupForTab(2);
  ASSERT_TRUE(restored_group.has_value());
  const TabGroup* restored_tab_group =
      restored->group_model()->GetTabGroup(*restored_group);
  ASSERT_TRUE(restored_tab_group);
  EXPECT_EQ(restored_tab_group->visual_data()->title(), u"Group");
  EXPECT_EQ(restored_tab_group->visual_data()->color(),
            tab_groups::TabGroupColorId::kBlue);
}

// Deleting a space always takes its window with it. A workspace window left
// open after being unbound is saved by nobody -- it is excluded from
// Chromium's session restore, and unbinding drops the service as its saver --
// so the user is handed an ordinary window instead.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       DeletingTheSpaceYouAreViewingLeavesAnOrdinaryWindow) {
  ASSERT_TRUE(service());

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);
  const SessionID workspace_window_id = workspace_window->GetSessionID();
  ASSERT_TRUE(IsVisible(workspace_window));

  service()->DeleteWorkspace(workspace.id);

  EXPECT_TRUE(base::test::RunUntil([&] {
    return BrowserWindowInterface::FromSessionID(workspace_window_id) ==
           nullptr;
  })) << "The deleted space's window should not be left open";

  // Whatever the user is left looking at has to be a window something will
  // persist, which a workspace window is not.
  bool has_tracked_window = false;
  ProfileBrowserCollection::GetForProfile(browser()->GetProfile())
      ->ForEach([&](BrowserWindowInterface* browser_window) {
        if (browser_window->GetType() ==
                BrowserWindowInterface::Type::TYPE_NORMAL &&
            browser_window->GetWindow()->IsVisible() &&
            !BrowserInitState::From(browser_window)
                 ->omit_from_session_restore()) {
          has_tracked_window = true;
          return false;
        }
        return true;
      });
  EXPECT_TRUE(has_tracked_window)
      << "Deleting a space should leave a window that session restore saves";
}

// Deleting a space nobody is looking at leaves the screen alone. Its
// unmanaged window can be shared with the space on screen -- here both spaces
// were opened from it -- so it must stay, along with that space's way back.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       DeletingAHiddenSpaceKeepsItsUnmanagedWindow) {
  // Held from the start: nothing here should close browser(), but if it did,
  // service() would read a destroyed window.
  WorkspaceService* workspaces = service();
  ASSERT_TRUE(workspaces);
  const SessionID unmanaged_id = browser()->GetSessionID();
  base::Uuid a_id;
  BrowserWindowInterface* a_window = nullptr;
  BrowserWindowInterface* b_window = nullptr;
  ASSERT_NO_FATAL_FAILURE(
      OpenTwoSpaces(workspaces, browser(), &a_id, &a_window, &b_window));

  ui_test_utils::BrowserDestroyedObserver a_destroyed(a_window);
  workspaces->DeleteWorkspace(a_id);
  a_destroyed.Wait();
  FlushPostedTasks();

  ASSERT_NO_FATAL_FAILURE(
      ExpectUnmanagedWindowKept(workspaces, unmanaged_id, b_window));
}

// A hidden space losing its last tab, say to an extension, closes its window
// without the user seeing anything. The screen must stay as it is: the
// unmanaged window it was opened from stays hidden and open, since the space
// on screen still leads back to it.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       AHiddenSpaceLosingItsLastTabLeavesTheScreenAlone) {
  WorkspaceService* workspaces = service();
  ASSERT_TRUE(workspaces);
  const SessionID unmanaged_id = browser()->GetSessionID();
  base::Uuid a_id;
  BrowserWindowInterface* a_window = nullptr;
  BrowserWindowInterface* b_window = nullptr;
  ASSERT_NO_FATAL_FAILURE(
      OpenTwoSpaces(workspaces, browser(), &a_id, &a_window, &b_window));

  ui_test_utils::BrowserDestroyedObserver a_destroyed(a_window);
  a_window->GetTabStripModel()->CloseAllTabs();
  a_destroyed.Wait();
  FlushPostedTasks();

  ASSERT_NO_FATAL_FAILURE(
      ExpectUnmanagedWindowKept(workspaces, unmanaged_id, b_window));
  EXPECT_FALSE(IsVisible(BrowserWindowInterface::FromSessionID(unmanaged_id)))
      << "The unmanaged window was shown on top of the space on screen";
}

// Confirming a deletion answers anything closing the window would ask, so a
// page that would normally hold the window open does not get to refuse. This
// matters most for a space that is off screen, where the prompt would be
// about a page nobody can see -- but both paths behave the same way.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       DeletingASpaceIsNotBlockedByBeforeUnload) {
  ASSERT_TRUE(service());

  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);

  // A page that would otherwise prompt before being closed.
  content::WebContents* contents =
      workspace_window->GetTabStripModel()->GetWebContentsAt(0);
  ASSERT_TRUE(contents);
  ASSERT_TRUE(content::NavigateToURL(
      contents,
      GURL("data:text/html,<html><body><script>window.onbeforeunload = "
           "function() { return 'stay'; };</script></body></html>")));
  // Without this the handler is skipped as not having been interacted with.
  content::PrepContentsForBeforeUnloadTest(contents);

  service()->DeleteWorkspace(workspace.id);

  // If a dialog were raised the close would stall here and the workspace
  // would outlive this wait.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !service()->GetWorkspace(workspace.id).has_value();
  })) << "A beforeunload handler should not keep a deleted space alive";
}

// Workspaces persist themselves. Letting Chromium record their windows too
// means "continue where you left off" restores a workspace as loose tabs.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       WorkspaceWindowsAreOmittedFromSessionRestore) {
  ASSERT_TRUE(service());
  WorkspaceMetadata workspace =
      service()->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);

  EXPECT_TRUE(
      BrowserInitState::From(workspace_window)->omit_from_session_restore())
      << "Workspace windows must not be tracked by session restore";
  EXPECT_FALSE(BrowserInitState::From(browser())->omit_from_session_restore())
      << "The unmanaged window is what session restore should bring back";
}

// A sidebar web panel is backed by a pinned tab, but it is not one of the
// user's tabs. Chromium's own persistence paths already drop it --
// pinned_tab_codec.cc filters it out of prefs::kPinnedTabs, and
// UnloadController::OnWindowClosing() closes it before the session service
// sees the window -- but neither covers this service, which saves a space when
// its window merely goes off screen, with the panel still open.
class WorkspaceServiceWebPanelBrowserTest : public WorkspaceServiceBrowserTest {
 public:
  WorkspaceServiceWebPanelBrowserTest() {
    web_panel_feature_list_.InitAndEnableFeature(
        sidebar::features::kSidebarWebPanel);
  }

  // Opens |url| as a web panel in |window|. Call through
  // ASSERT_NO_FATAL_FAILURE.
  void OpenWebPanel(BrowserWindowInterface* window, const GURL& url) {
    auto* sidebar_controller = sidebar::SidebarController::From(window);
    ASSERT_TRUE(sidebar_controller);
    auto* sidebar_service =
        sidebar::SidebarServiceFactory::GetForProfile(window->GetProfile());
    ASSERT_TRUE(sidebar_service);

    sidebar_service->AddItem(
        sidebar::SidebarItem::CreateWebPanelItem(url, u"Panel"));
    sidebar_controller->OnItemPressed(
        sidebar_controller->model()->GetAllSidebarItems().size() - 1);
    ASSERT_TRUE(sidebar_controller->GetWebPanelController()->HasOpenPanel());
  }

  // The panel's own tab, found by the same marker the code under test uses to
  // tell it apart from the user's.
  content::WebContents* PanelContents(BrowserWindowInterface* window) {
    TabStripModel* tabs = window->GetTabStripModel();
    for (int i = 0; i < tabs->count(); ++i) {
      content::WebContents* contents = tabs->GetWebContentsAt(i);
      if (WebPanelMarker::FromWebContents(contents)) {
        return contents;
      }
    }
    return nullptr;
  }

  // The URL of |tabs|' active tab, read off the navigation controller because
  // a restored tab may not have loaded yet.
  GURL ActiveURL(TabStripModel* tabs) {
    content::NavigationController& controller =
        tabs->GetActiveWebContents()->GetController();
    content::NavigationEntry* entry =
        controller.GetEntryAtIndex(controller.GetCurrentEntryIndex());
    return entry ? entry->GetURL() : GURL();
  }

  bool HasTabWithURL(TabStripModel* tabs, const GURL& url) {
    for (int i = 0; i < tabs->count(); ++i) {
      content::NavigationController& controller =
          tabs->GetWebContentsAt(i)->GetController();
      content::NavigationEntry* entry =
          controller.GetEntryAtIndex(controller.GetCurrentEntryIndex());
      if (entry && entry->GetURL() == url) {
        return true;
      }
    }
    return false;
  }

 private:
  base::test::ScopedFeatureList web_panel_feature_list_;
};

// The count a space reports is the count of the user's tabs, so opening a
// panel in its window must not change it.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceWebPanelBrowserTest,
                       WebPanelIsNotOneOfASpacesTabs) {
  WorkspaceService* workspaces = service();
  ASSERT_TRUE(workspaces);

  WorkspaceMetadata workspace =
      workspaces->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);

  chrome::AddTabAt(workspace_window, GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  TabStripModel* tabs = workspace_window->GetTabStripModel();
  ASSERT_EQ(tabs->count(), 2);
  ASSERT_EQ(workspaces->GetTabCountForWorkspace(workspace.id), 2);

  ASSERT_NO_FATAL_FAILURE(
      OpenWebPanel(workspace_window, GURL("https://brave.com/")));

  // The panel put a pinned tab in the strip; it gave the user nothing.
  ASSERT_EQ(tabs->count(), 3);
  EXPECT_EQ(workspaces->GetTabCountForWorkspace(workspace.id), 2)
      << "The web panel was counted as one of the space's tabs";
  EXPECT_EQ(workspaces->GetTabCountForWindow(workspace_window), 2)
      << "The web panel was counted among the window's own tabs";
}

// Switching away is the save that matters here: the window stays open, so the
// panel is still in its strip when the space is written. The window-close path
// closes the panel first, which is why that one never needed filtering.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceWebPanelBrowserTest,
                       SwitchingAwayLeavesOutTheWebPanel) {
  WorkspaceService* workspaces = service();
  ASSERT_TRUE(workspaces);
  WorkspaceMetadata workspace =
      workspaces->CreateWorkspaceInWindow("Work", browser());
  BrowserWindowInterface* workspace_window = WindowFor(workspace.id);
  ASSERT_TRUE(workspace_window);

  chrome::AddTabAt(workspace_window, GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  ASSERT_NO_FATAL_FAILURE(
      OpenWebPanel(workspace_window, GURL("https://brave.com/")));
  ASSERT_EQ(workspace_window->GetTabStripModel()->count(), 3);

  workspaces->SwitchWindowToUnmanaged(workspace_window);

  std::optional<WorkspaceMetadata> written =
      workspaces->GetWorkspace(workspace.id);
  ASSERT_TRUE(written);
  EXPECT_EQ(written->saved_tab_count, 2)
      << "The web panel was saved as one of the space's tabs";
}

// What a space stores is what reopening it replays, so the panel has to be
// absent from the session itself and not only from the count. Serialized and
// restored directly: every way of making the window go away saves the space
// again, which would overwrite the session under test.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceWebPanelBrowserTest,
                       SavedSessionLeavesOutTheWebPanel) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL first_url = embedded_test_server()->GetURL("/title1.html");
  const GURL pinned_url = embedded_test_server()->GetURL("/title2.html");
  const GURL panel_url = embedded_test_server()->GetURL("/title3.html");

  TabStripModel* tabs = browser()->GetTabStripModel();

  // Committed, because a tab with no navigations is dropped on restore and
  // would make the counts below agree for the wrong reason. The pinned tab is
  // the user's own, so it proves pinned-ness is not what is being filtered on.
  ASSERT_TRUE(content::NavigateToURL(tabs->GetWebContentsAt(0), first_url));
  content::WebContents* pinned =
      chrome::AddAndReturnTabAt(browser(), pinned_url, /*index=*/0,
                                /*foreground=*/false, std::nullopt,
                                /*pinned=*/true);
  ASSERT_TRUE(content::WaitForLoadStop(pinned));

  ASSERT_NO_FATAL_FAILURE(OpenWebPanel(browser(), panel_url));
  ASSERT_TRUE(content::WaitForLoadStop(PanelContents(browser())));
  ASSERT_EQ(tabs->count(), 3);

  WorkspaceMetadata workspace;
  std::vector<std::unique_ptr<sessions::SessionCommand>> commands =
      SerializeWindowForWorkspace(browser(), workspace);
  EXPECT_EQ(workspace.saved_tab_count, 2)
      << "The saved count has to describe the saved session";

  BrowserWindowInterface* restored_window =
      CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(restored_window);
  RestoreWorkspaceIntoWindow(restored_window, std::move(commands));
  TabStripModel* restored = restored_window->GetTabStripModel();

  EXPECT_EQ(restored->count(), 2)
      << "The space came back holding a tab that was never the user's";
  EXPECT_FALSE(HasTabWithURL(restored, panel_url))
      << "The web panel came back as one of the space's tabs";
  EXPECT_TRUE(HasTabWithURL(restored, first_url));
  EXPECT_TRUE(HasTabWithURL(restored, pinned_url));
  EXPECT_EQ(restored->IndexOfFirstNonPinnedTab(), 1)
      << "Only the user's own pinned tab should have come back pinned";
}

// A space hidden while the panel had focus has no saved tab for the panel to
// point at, so it reopens on whichever tab would have taken over had the panel
// closed. Checked against the tab that actually does take over, so the two
// saves a space can get -- one on its way off screen, one on its way out --
// agree on where it reopens.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceWebPanelBrowserTest,
                       SavedSessionActivatesTheTabTakingOverFromTheWebPanel) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL pinned_url = embedded_test_server()->GetURL("/title1.html");
  const GURL behind_url = embedded_test_server()->GetURL("/title2.html");
  const GURL last_url = embedded_test_server()->GetURL("/simple.html");
  const GURL panel_url = embedded_test_server()->GetURL("/title3.html");

  TabStripModel* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(content::NavigateToURL(tabs->GetWebContentsAt(0), behind_url));
  content::WebContents* last = chrome::AddAndReturnTabAt(
      browser(), last_url, /*index=*/-1, /*foreground=*/false);
  ASSERT_TRUE(content::WaitForLoadStop(last));

  ASSERT_NO_FATAL_FAILURE(OpenWebPanel(browser(), panel_url));
  ASSERT_TRUE(content::WaitForLoadStop(PanelContents(browser())));

  content::WebContents* pinned =
      chrome::AddAndReturnTabAt(browser(), pinned_url, /*index=*/0,
                                /*foreground=*/false, std::nullopt,
                                /*pinned=*/true);
  ASSERT_TRUE(content::WaitForLoadStop(pinned));
  ASSERT_EQ(tabs->count(), 4);
  ASSERT_EQ(tabs->GetIndexOfWebContents(PanelContents(browser())), 1);

  // Simulates focusing the panel, which makes its tab the active one.
  tabs->ActivateTabAt(1);
  ASSERT_EQ(tabs->GetActiveWebContents(), PanelContents(browser()));

  WorkspaceMetadata workspace;
  std::vector<std::unique_ptr<sessions::SessionCommand>> commands =
      SerializeWindowForWorkspace(browser(), workspace);
  ASSERT_EQ(workspace.saved_tab_count, 3);

  // The ground truth: closing the panel is what a window close does first, and
  // whatever activation lands on then is where this space has to reopen.
  // Taken from the strip rather than recomputed, so the expectation does not
  // restate the heuristic under test.
  sidebar::MaybeCloseWebPanelForShutdown(browser());
  ASSERT_FALSE(PanelContents(browser()))
      << "The panel's tab should be gone before the next statement";
  const GURL took_over = ActiveURL(tabs);
  ASSERT_NE(took_over, panel_url);

  BrowserWindowInterface* restored_window =
      CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(restored_window);
  RestoreWorkspaceIntoWindow(restored_window, std::move(commands));
  TabStripModel* restored = restored_window->GetTabStripModel();

  ASSERT_EQ(restored->count(), 3);
  EXPECT_EQ(ActiveURL(restored), took_over)
      << "The space reopened on a different tab than the one that took over "
         "from the panel";
}

// The put-away windows are hidden, so closing the space on screen ends the
// session the user sees, and must warn before cancelling its downloads.
IN_PROC_BROWSER_TEST_F(WorkspaceServiceBrowserTest,
                       PutAwayWindowsDoNotSkipTheDownloadWarning) {
  embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
      &content::SlowDownloadHttpResponse::HandleSlowDownloadRequest));
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(service());
  base::Uuid a_id;
  BrowserWindowInterface* a_window = nullptr;
  BrowserWindowInterface* b_window = nullptr;
  ASSERT_NO_FATAL_FAILURE(
      OpenTwoSpaces(service(), browser(), &a_id, &a_window, &b_window));

  content::DownloadManager* download_manager =
      b_window->GetProfile()->GetDownloadManager();
  b_window->GetProfile()->GetPrefs()->SetBoolean(prefs::kPromptForDownload,
                                                 false);
  content::DownloadTestObserverInProgress observer(download_manager, 1);
  ui_test_utils::NavigateToURLWithDisposition(
      b_window,
      embedded_test_server()->GetURL(
          content::SlowDownloadHttpResponse::kKnownSizeUrl),
      ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_NO_WAIT);
  observer.WaitForFinished();
  ASSERT_EQ(1u, observer.NumDownloadsSeenInState(
                    download::DownloadItem::IN_PROGRESS));

  int num_downloads_blocking = 0;
  EXPECT_EQ(DownloadCloseType::kBrowserShutdown,
            DownloadCloseHelper(b_window).OkToCloseWithInProgressDownloads(
                &num_downloads_blocking))
      << "The put-away windows counted as other open windows";
  EXPECT_EQ(1, num_downloads_blocking);

  content::DownloadManager::DownloadVector downloads;
  download_manager->GetAllDownloads(&downloads);
  for (download::DownloadItem* download : downloads) {
    download->Cancel(/*user_cancel=*/true);
  }
}
