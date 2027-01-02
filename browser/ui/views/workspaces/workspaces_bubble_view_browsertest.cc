/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/workspaces/workspaces_bubble_view.h"

#include <optional>
#include <string>
#include <utility>

#include "base/location.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "brave/browser/ui/views/frame/brave_tab_strip_region_view.h"
#include "brave/browser/ui/views/workspaces/workspace_row_view.h"
#include "brave/browser/workspaces/features.h"
#include "brave/browser/workspaces/workspace_metadata.h"
#include "brave/browser/workspaces/workspace_service.h"
#include "brave/browser/workspaces/workspace_service_factory.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/tab_strip_control_button.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/sessions/core/session_id.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/views/controls/label.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/any_widget_observer.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace {

BraveHorizontalTabStripRegionView* GetHorizontalTabStripRegion(
    BrowserWindowInterface* browser) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  return views::AsViewClass<BraveHorizontalTabStripRegionView>(
      browser_view->tab_strip_view());
}

WorkspaceMetadata MakeMeta(const std::string& name, int tabs) {
  return {.id = base::Uuid::GenerateRandomV4(),
          .name = name,
          .modified_at = base::Time::Now(),
          .saved_tab_count = tabs};
}

template <typename Pred>
bool AnyDescendantMatches(views::View* view, Pred pred) {
  if (pred(view)) {
    return true;
  }
  for (views::View* child : view->children()) {
    if (AnyDescendantMatches(child, pred)) {
      return true;
    }
  }
  return false;
}

// Predicate for AnyDescendantMatches(): a views::Label showing |text|.
auto LabelWithText(std::u16string text) {
  return [text = std::move(text)](views::View* view) {
    auto* label = views::AsViewClass<views::Label>(view);
    return label && label->GetText() == text;
  };
}

template <typename ViewType>
int CountDescendants(views::View* view) {
  int count = views::AsViewClass<ViewType>(view) ? 1 : 0;
  for (views::View* child : view->children()) {
    count += CountDescendants<ViewType>(child);
  }
  return count;
}

void ClickButton(views::Button* button) {
  const ui::MouseEvent event(ui::EventType::kMousePressed, gfx::Point(),
                             gfx::Point(), ui::EventTimeForNow(),
                             ui::EF_LEFT_MOUSE_BUTTON,
                             ui::EF_LEFT_MOUSE_BUTTON);
  views::test::ButtonTestApi(button).NotifyClick(event);
}

}  // namespace

class WorkspacesBubbleBrowserTest : public InProcessBrowserTest {
 public:
  WorkspacesBubbleBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kWorkspaces);
  }
  ~WorkspacesBubbleBrowserTest() override = default;

  TabStripControlButton* GetWorkspacesButton() {
    auto* region = GetHorizontalTabStripRegion(browser());
    return region ? region->workspaces_button_for_testing() : nullptr;
  }

  WorkspaceService* GetWorkspaceService() {
    return WorkspaceServiceFactory::GetForProfile(browser()->GetProfile());
  }

  // Returns the window hosting |id|, or nullptr when it has none.
  BrowserWindowInterface* WindowFor(const base::Uuid& id) {
    std::optional<SessionID> window_id =
        GetWorkspaceService()->GetWindowForWorkspace(id);
    return window_id ? BrowserWindowInterface::FromSessionID(*window_id)
                     : nullptr;
  }

  // Clicks the workspaces button and returns the bubble's contents view, or
  // nullptr if no bubble was shown. |location| is the caller's source location
  // so failures in this helper point at the test that called it.
  views::View* OpenBubble(
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());

    views::NamedWidgetShownWaiter waiter(views::test::AnyWidgetTestPasskey{},
                                         WorkspacesBubbleView::kWidgetName);

    auto* button = GetWorkspacesButton();
    // ASSERT_* can't be used here since this helper returns non-void; report a
    // non-fatal failure and bail so the caller sees a null bubble.
    EXPECT_TRUE(button) << "Workspaces button not found in the tab strip";
    if (!button) {
      return nullptr;
    }
    ClickButton(button);

    views::Widget* widget = waiter.WaitIfNeededAndGet();
    if (!widget) {
      return nullptr;
    }
    // The bubble delegate is not a View; its contents live in a separate View
    // installed via SetContentsView().
    return widget->widget_delegate()->GetContentsView();
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

class WorkspacesFeatureDisabledBrowserTest : public InProcessBrowserTest {
 public:
  WorkspacesFeatureDisabledBrowserTest() {
    feature_list_.InitAndDisableFeature(features::kWorkspaces);
  }
  ~WorkspacesFeatureDisabledBrowserTest() override = default;

 private:
  base::test::ScopedFeatureList feature_list_;
};

// No workspaces button is created when the feature is disabled.
IN_PROC_BROWSER_TEST_F(WorkspacesFeatureDisabledBrowserTest,
                       ButtonAbsentWhenDisabled) {
  auto* region = GetHorizontalTabStripRegion(browser());
  ASSERT_TRUE(region);
  EXPECT_EQ(region->workspaces_button_for_testing(), nullptr);
}

// No workspaces button is created for private browsing windows, even when the
// feature is enabled (the button is present in normal windows of the same
// profile, so this verifies the private-window guard specifically).
IN_PROC_BROWSER_TEST_F(WorkspacesBubbleBrowserTest,
                       ButtonAbsentInPrivateBrowsing) {
  // Sanity-check: the normal window already has the button.
  ASSERT_TRUE(GetWorkspacesButton()) << "Workspaces button should exist in a "
                                        "normal window with the feature on";

  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());
  auto* region = GetHorizontalTabStripRegion(incognito_browser);
  ASSERT_TRUE(region);
  EXPECT_EQ(region->workspaces_button_for_testing(), nullptr);
}

// No workspaces button is created in a guest window, even when the feature is
// enabled. Guest profiles are off-the-record (IsOffTheRecord() == true), so
// they hit the same guard as private browsing windows.
IN_PROC_BROWSER_TEST_F(WorkspacesBubbleBrowserTest, ButtonAbsentInGuest) {
  ASSERT_TRUE(GetWorkspacesButton()) << "Workspaces button should exist in a "
                                        "normal window with the feature on";

  auto* guest_browser = CreateGuestBrowser();
  auto* region = GetHorizontalTabStripRegion(guest_browser);
  ASSERT_TRUE(region);
  EXPECT_EQ(region->workspaces_button_for_testing(), nullptr);
}

// Clicking the workspaces button shows a WorkspacesBubbleView.
IN_PROC_BROWSER_TEST_F(WorkspacesBubbleBrowserTest, BubbleOpensOnClick) {
  EXPECT_TRUE(OpenBubble());
}

// With no saved workspaces, the bubble shows the empty-state title label.
IN_PROC_BROWSER_TEST_F(WorkspacesBubbleBrowserTest, EmptyStateLabelShown) {
  ASSERT_TRUE(GetWorkspaceService());
  ASSERT_TRUE(GetWorkspaceService()->ListWorkspaces().empty());

  auto* bubble = OpenBubble();
  ASSERT_TRUE(bubble);

  const std::u16string expected =
      l10n_util::GetStringUTF16(IDS_WORKSPACES_BUBBLE_EMPTY_TITLE);
  EXPECT_TRUE(AnyDescendantMatches(bubble, LabelWithText(expected)))
      << "Expected empty-state label '" << base::UTF16ToUTF8(expected)
      << "' not found among bubble descendants";
}

// The bubble renders one WorkspaceRowView per saved workspace.
IN_PROC_BROWSER_TEST_F(WorkspacesBubbleBrowserTest, OneRowPerWorkspace) {
  auto* service = GetWorkspaceService();
  ASSERT_TRUE(service);
  service->SaveWorkspaceMetadata(MakeMeta("Alpha", 3));
  service->SaveWorkspaceMetadata(MakeMeta("Beta", 5));

  auto* bubble = OpenBubble();
  ASSERT_TRUE(bubble);

  // The window's own unmanaged space leads the list, so the saved workspaces
  // account for every row after the first.
  EXPECT_EQ(CountDescendants<WorkspaceRowView>(bubble), 3)
      << "Bubble should render one WorkspaceRowView per saved workspace, "
         "plus one for the window's unmanaged space";
}

// Every window has an unmanaged space holding whatever tabs are not part of a
// named one, and the bubble has to offer a way back to it. Nothing here
// persists those tabs, so unlike a named space its row is counted off the
// window every time the bubble is built.
IN_PROC_BROWSER_TEST_F(WorkspacesBubbleBrowserTest, UnmanagedSpaceRowShown) {
  auto* service = GetWorkspaceService();
  ASSERT_TRUE(service);
  // Saved with a count the unmanaged row cannot be confused with, so the
  // unmanaged row's stats label (2 tabs) cannot be matched by Alpha's row.
  service->SaveWorkspaceMetadata(MakeMeta("Alpha", 3));

  chrome::AddTabAt(browser(), GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  ASSERT_EQ(browser()->GetTabStripModel()->count(), 2);

  auto* bubble = OpenBubble();
  ASSERT_TRUE(bubble);

  const std::u16string name =
      l10n_util::GetStringUTF16(IDS_WORKSPACE_UNMANAGED_SPACE_NAME);
  EXPECT_TRUE(AnyDescendantMatches(bubble, LabelWithText(name)))
      << "Expected a row labelled '" << base::UTF16ToUTF8(name)
      << "' for the window's unmanaged space";

  const std::u16string stats =
      l10n_util::GetPluralStringFUTF16(IDS_WORKSPACE_ROW_STATS_TABS, 2);
  EXPECT_TRUE(AnyDescendantMatches(bubble, LabelWithText(stats)))
      << "Expected the unmanaged row to read '" << base::UTF16ToUTF8(stats)
      << "', counted off the window";
}

// A row shows whichever count can actually describe its space. One with no
// window open has no tab strip to count, so it falls back to the count saved
// with it. One with a window is counted off that window, because the saved
// count stops moving the moment the space is written: it describes the session
// on disk, not the tabs the window has gone on to collect.
IN_PROC_BROWSER_TEST_F(WorkspacesBubbleBrowserTest, SpaceRowTabCounts) {
  auto* service = GetWorkspaceService();
  ASSERT_TRUE(service);

  // A space that has not been opened in this session, so only its saved count
  // can speak for it.
  const WorkspaceMetadata closed = MakeMeta("Closed", 5);
  service->SaveWorkspaceMetadata(closed);
  ASSERT_FALSE(service->GetWindowForWorkspace(closed.id));

  // A space with a window: it starts with that window's one blank tab, and a
  // second makes two.
  const WorkspaceMetadata open =
      service->CreateWorkspaceInWindow("Open", browser());
  BrowserWindowInterface* open_window = WindowFor(open.id);
  ASSERT_TRUE(open_window);
  chrome::AddTabAt(open_window, GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  ASSERT_EQ(open_window->GetTabStripModel()->count(), 2);

  // Switching away writes those two, and hands the screen back to the window
  // the bubble is opened from. The space keeps its window.
  service->SwitchWindowToUnmanaged(open_window);
  ASSERT_EQ(WindowFor(open.id), open_window);

  // A third tab the save knows nothing about, which is what makes the live and
  // saved counts disagree.
  chrome::AddTabAt(open_window, GURL("about:blank"), /*index=*/-1,
                   /*foreground=*/false);
  ASSERT_EQ(open_window->GetTabStripModel()->count(), 3);
  std::optional<WorkspaceMetadata> written = service->GetWorkspace(open.id);
  ASSERT_TRUE(written);
  ASSERT_EQ(written->saved_tab_count, 2)
      << "The saved count should still describe what was written";

  auto* bubble = OpenBubble();
  ASSERT_TRUE(bubble);

  // 5, 3, 2 and the unmanaged row's 1 are all distinct, so no stats-label check
  // can be satisfied by the wrong row.
  auto stats = [](int tab_count) {
    return l10n_util::GetPluralStringFUTF16(IDS_WORKSPACE_ROW_STATS_TABS,
                                            tab_count);
  };

  EXPECT_TRUE(AnyDescendantMatches(bubble, LabelWithText(stats(5))))
      << "The closed space's row should fall back to its saved count";
  EXPECT_TRUE(AnyDescendantMatches(bubble, LabelWithText(stats(3))))
      << "The open space's row should be counted off its window";
  EXPECT_FALSE(AnyDescendantMatches(bubble, LabelWithText(stats(2))))
      << "The open space's row showed its saved count instead of its tabs";
}
