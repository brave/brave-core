/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/workspaces/workspace_service.h"

#include <optional>

#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/uuid.h"
#include "brave/browser/workspaces/features.h"
#include "brave/browser/workspaces/workspace_metadata.h"
#include "brave/browser/workspaces/workspace_service_factory.h"
#include "chrome/browser/ui/browser_init_state.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/desktop_browser_window_capabilities.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/sessions/core/session_id.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/base_window.h"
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
  ASSERT_EQ(before->number_of_tabs, 0);

  service()->SwitchWindowToUnmanaged(workspace_window);

  std::optional<WorkspaceMetadata> after =
      service()->GetWorkspace(workspace.id);
  ASSERT_TRUE(after);
  EXPECT_EQ(after->number_of_tabs, 3)
      << "Switching away from a space should have written its tabs";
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
