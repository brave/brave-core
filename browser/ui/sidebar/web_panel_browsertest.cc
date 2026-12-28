/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/rtl.h"
#include "base/i18n/test/scoped_rtl_for_testing.h"
#include "base/location.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/values_test_util.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/sidebar/sidebar_browsertest_base.h"
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#include "brave/browser/ui/sidebar/sidebar_utils.h"
#include "brave/browser/ui/sidebar/sidebar_web_panel_controller.h"
#include "brave/browser/ui/tabs/brave_tab_menu_model.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/tabs/public/pinned_tab_reset_utils.h"
#include "brave/browser/ui/views/animations/web_panel_animations.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/frame/split_view/brave_multi_contents_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_container_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_item_view.h"
#include "brave/browser/ui/views/sidebar/sidebar_items_contents_view.h"
#include "brave/browser/ui/views/tabs/brave_browser_tab_strip_controller.h"
#include "brave/common/pref_names.h"
#include "brave/components/brave_talk/buildflags/buildflags.h"
#include "brave/components/sidebar/browser/pref_names.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "brave/components/sidebar/common/features.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/animation/browser_animation_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/side_panel/side_panel_entry.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_scope.h"
#include "chrome/browser/ui/side_panel/side_panel_registry.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_menu_model_delegate.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view_mini_toolbar.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "chrome/browser/ui/views/tabs/tab/tab_context_menu_controller.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/autofill/content/browser/content_autofill_client.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_utils.h"
#include "ui/base/models/list_selection_model.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_container.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_TALK)
#include "brave/components/brave_talk/constants.h"
#endif

using ContextMenuIDs = SidebarItemsContentsView::ContextMenuIDs;

namespace sidebar {

namespace {

// Shared by the PRE_/main restore pairs, which run in separate processes.
constexpr char kTestWebPanelURL[] = "https://brave.com/";
// A WebUI URL commits reliably without a test server and is distinguishable
// from the tabs a launch creates on its own.
constexpr char kRegularTabURL[] = "chrome://version/";
// A tab the user pinned themselves, as opposed to the web panel's pinned tab.
// Like kRegularTabURL this has to commit without redirecting, since the pinned
// tab pref records the last committed URL.
constexpr char kUserPinnedTabURL[] = "chrome://gpu/";
// Target of the right-clicked link in the context menu tests. Never loaded.
constexpr char kLinkURL[] = "https://example.com/";

}  // namespace

class WebPanelBrowserTest : public SidebarBrowserTest {
 public:
  WebPanelBrowserTest() {
    scoped_features_.InitAndEnableFeature(features::kSidebarWebPanel);
  }
  ~WebPanelBrowserTest() override = default;

  SidebarWebPanelController* web_panel_controller() {
    return controller()->GetWebPanelController();
  }

  void OpenWebPanel(const GURL& url,
                    const base::Location& location = FROM_HERE) {
    SCOPED_TRACE(location.ToString());

    auto* service =
        SidebarServiceFactory::GetForProfile(browser()->GetProfile());
    service->AddItem(SidebarItem::CreateWebPanelItem(url, u"title"));
    controller()->OnItemPressed(model()->GetAllSidebarItems().size() - 1);
    ASSERT_TRUE(web_panel_controller()->HasOpenPanel());
  }

  // Clicks the close button on the mini toolbar drawn over the panel.
  void PressWebPanelCloseButton(const base::Location& location = FROM_HERE) {
    SCOPED_TRACE(location.ToString());

    auto* container = views::AsViewClass<ContentsContainerView>(
        GetBraveMultiContentsView()->GetWebPanelContainerForTesting());
    ASSERT_TRUE(container);
    auto* close_button = container->mini_toolbar()->close_button_for_testing();
    ASSERT_TRUE(close_button->GetVisible());

    const gfx::Point origin(0, 0);
    views::test::ButtonTestApi(close_button)
        .NotifyClick(ui::MouseEvent(ui::EventType::kMousePressed, origin,
                                    origin, ui::EventTimeForNow(),
                                    ui::EF_LEFT_MOUSE_BUTTON, 0));
  }

  bool ShouldUseRoundedCorners() const {
    return BraveBrowserView::ShouldUseBraveWebViewRoundedCornersForContents(
        browser());
  }

  gfx::RoundedCornersF ContentsRadii() {
    // The panel's tab is added in the background, so the active contents are
    // still the regular ones.
    return browser_view()
        ->GetActiveContentsContainerView()
        ->contents_view()
        ->GetBackgroundRadii();
  }

  gfx::RoundedCornersF WebPanelRadii() {
    auto* contents_view = views::AsViewClass<ContentsWebView>(
        GetBraveMultiContentsView()->GetWebPanelContentsViewForTesting());
    CHECK(contents_view);
    return contents_view->GetBackgroundRadii();
  }

 private:
  base::test::ScopedFeatureList scoped_features_;
};

class WebPanelDisabledBrowserTest : public SidebarBrowserTest {
 public:
  WebPanelDisabledBrowserTest() {
    scoped_features_.InitAndDisableFeature(features::kSidebarWebPanel);
  }
  ~WebPanelDisabledBrowserTest() override = default;

 private:
  base::test::ScopedFeatureList scoped_features_;
};

IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       OpeningWebPanelDoesNotRecordPinnedUrl) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_TRUE(panel_contents);
  content::WaitForLoadStopWithoutSuccessCheck(panel_contents);
  EXPECT_FALSE(pinned_tab_reset::GetPinnedUrl(panel_contents));
}

// Setting the startup preference to LAST makes the relaunch in the non-PRE_
// test restore the previous session.
class WebPanelSessionRestoreBrowserTest : public WebPanelBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    WebPanelBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  }
};

#if BUILDFLAG(ENABLE_BRAVE_TALK)
// Brave Talk is the only built-in item declared as a web panel.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, BraveTalkOpensWebPanel) {
  const auto talk_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBraveTalk);
  ASSERT_TRUE(talk_index);
  const auto talk_item = model()->GetAllSidebarItems()[*talk_index];
  EXPECT_EQ(GURL(brave_talk::kBraveTalkURL), talk_item.url);
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel, talk_item.panel_type);
  EXPECT_TRUE(talk_item.is_web_panel_type());
  EXPECT_TRUE(talk_item.opens_in_panel());
  // A web panel item has no side panel entry to resolve.
  EXPECT_FALSE(talk_item.is_side_panel_type());

  auto* tab_strip_model = browser()->tab_strip_model();
  ASSERT_EQ(1, tab_strip_model->count());
  const GURL initial_url =
      tab_strip_model->GetActiveWebContents()->GetVisibleURL();

  // Pressing opens Talk in the web panel's own pinned tab and leaves the
  // active tab alone.
  controller()->OnItemPressed(*talk_index);
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  ASSERT_EQ(2, tab_strip_model->count());
  auto* panel_contents = tab_strip_model->GetTabAtIndex(0)->GetContents();
  EXPECT_TRUE(tab_strip_model->GetTabAtIndex(0)->IsPinned());
  EXPECT_EQ(panel_contents, web_panel_controller()->panel_contents());
  EXPECT_EQ(GURL(brave_talk::kBraveTalkURL), panel_contents->GetVisibleURL());
  EXPECT_EQ(initial_url,
            tab_strip_model->GetActiveWebContents()->GetVisibleURL());
  EXPECT_EQ(talk_index, model()->active_index());

  // Pressing the active item toggles the panel off.
  controller()->OnItemPressed(*talk_index);
  EXPECT_FALSE(web_panel_controller()->panel_contents());
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(1, tab_strip_model->count());
  EXPECT_FALSE(model()->active_index());
}

// Without the feature, Talk keeps its declared type but behaves like a
// shortcut item.
IN_PROC_BROWSER_TEST_F(WebPanelDisabledBrowserTest, BraveTalkOpensInTab) {
  const auto talk_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBraveTalk);
  ASSERT_TRUE(talk_index);
  const auto talk_item = model()->GetAllSidebarItems()[*talk_index];
  EXPECT_EQ(SidebarItem::PanelType::kWebPanel, talk_item.panel_type);
  EXPECT_FALSE(talk_item.is_web_panel_type());
  EXPECT_FALSE(talk_item.is_side_panel_type());
  EXPECT_FALSE(talk_item.opens_in_panel());

  // There is no web panel to open into.
  EXPECT_FALSE(
      GetBraveMultiContentsView()->GetWebPanelContentsViewForTesting());

  auto* tab_strip_model = browser()->tab_strip_model();
  ASSERT_EQ(1, tab_strip_model->count());
  ASSERT_NE(GURL(brave_talk::kBraveTalkURL),
            tab_strip_model->GetActiveWebContents()->GetVisibleURL());

  controller()->OnItemPressed(*talk_index);
  EXPECT_EQ(GURL(brave_talk::kBraveTalkURL),
            tab_strip_model->GetActiveWebContents()->GetVisibleURL());
  EXPECT_EQ(1, tab_strip_model->count());
  EXPECT_FALSE(model()->active_index());
}

// Hiding Talk puts a web panel item into the hidden built-in list, which
// AddItemForSidePanelIdIfNeeded() walks on every side panel show. It must not
// be mistaken for a side panel item there, which would terminate in
// SidePanelIdFromSideBarItemType().
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, SidePanelAfterHidingBraveTalk) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  const auto talk_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBraveTalk);
  ASSERT_TRUE(talk_index);
  ASSERT_TRUE(model()->GetAllSidebarItems()[*talk_index].is_web_panel_type());

  service->RemoveItemAt(*talk_index);
  ASSERT_FALSE(model()->GetIndexOf(SidebarItem::BuiltInItemType::kBraveTalk));
  ASSERT_FALSE(service->GetHiddenDefaultSidebarItems().empty());

  const auto bookmarks_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  ASSERT_TRUE(bookmarks_index);
  SidePanelUI::From(browser())->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return GetSidePanel()->GetVisible(); }));
  EXPECT_EQ(bookmarks_index, model()->active_index());
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
}
#endif  // BUILDFLAG(ENABLE_BRAVE_TALK)

// A chrome:// url creates its WebUI controller synchronously from the panel's
// LoadURLWithParams(), so the panel's contents has to be a fully set up tab by
// then. SettingsUI, for one, dereferences the tab's autofill client.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, WebUIUrlOpensWebPanel) {
  const GURL panel_url("chrome://settings/");
  OpenWebPanel(panel_url);

  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());
  EXPECT_TRUE(tabs::TabInterface::MaybeGetFromContents(panel_contents));
  EXPECT_TRUE(autofill::ContentAutofillClient::FromWebContents(panel_contents));

  ASSERT_TRUE(content::WaitForLoadStop(panel_contents));
  EXPECT_EQ(panel_url, panel_contents->GetLastCommittedURL());
}

IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, WebPanelForcesRoundedCornersTest) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(kWebViewRoundedCorners,
                                                  false);
  RunScheduledLayouts();

  ASSERT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_FALSE(ShouldUseRoundedCorners());
  EXPECT_TRUE(ContentsRadii().IsEmpty());

  OpenWebPanel(GURL(kTestWebPanelURL));
  RunScheduledLayouts();
  ASSERT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());

  EXPECT_TRUE(ShouldUseRoundedCorners());
  EXPECT_FALSE(ContentsRadii().IsEmpty());
  EXPECT_FALSE(WebPanelRadii().IsEmpty());

  web_panel_controller()->CloseWebPanel();
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !GetBraveMultiContentsView()->IsWebPanelVisible(); }));
  RunScheduledLayouts();

  EXPECT_FALSE(ShouldUseRoundedCorners());
  EXPECT_TRUE(ContentsRadii().IsEmpty());
}

// Regression test for a crash caused by BraveMultiContentsView's web-panel
// container never being registered in
// MultiContentsView::container_focusable_map_, which left
// BrowserView::MaybeUpdateStoredFocusForWebContents() dereferencing a null
// FocusableViewMap*.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       ReactivatingWebPanelTabAfterFocusLossDoesNotCrash) {
  // Avoid the "item added" feedback bubble interfering with the test.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      kSidebarItemAddedFeedbackBubbleShowCount, 3);

  // Add the current tab as a web panel sidebar item.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(CanAddCurrentActiveTabToSidebar(browser()));
  controller()->AddItemWithCurrentTab();
  const size_t web_panel_item_index = model()->GetAllSidebarItems().size() - 1;
  ASSERT_TRUE(
      model()->GetAllSidebarItems()[web_panel_item_index].is_web_panel_type());

  // Give ourselves another regular tab to switch to later.
  chrome::AddTabAt(browser(), GURL("about:blank"), -1,
                   /*foreground*/ true);

  auto* tab_strip_model = browser()->tab_strip_model();

  // Open the web panel. This creates a pinned tab for it at index 0, without
  // making it the active/foreground tab.
  controller()->OnItemPressed(web_panel_item_index);
  ASSERT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  ASSERT_EQ(3, tab_strip_model->count());
  ASSERT_EQ(tab_strip_model->GetTabAtIndex(0)->GetContents(),
            web_panel_controller()->panel_contents());

  // First activation of the web panel's pinned tab: this alone doesn't
  // trigger the crash because the panel's WebContents has never held focus
  // yet (matches the existing WebPanelTest coverage).
  tab_strip_model->ActivateTabAt(0);
  ASSERT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());

  // Force real UI focus onto the panel's contents view.
  GetBraveMultiContentsView()->GetActiveContentsView()->RequestFocus();
  ASSERT_TRUE(GetBraveMultiContentsView()->GetActiveContentsView()->HasFocus());

  // Switch to another tab. This stores the focused view against the panel's
  // WebContents via ChromeWebContentsViewFocusHelper::StoreFocus().
  tab_strip_model->ActivateTabAt(1);

  // Re-activate the web panel's pinned tab a second time. Pre-fix, this
  // dereferenced a null FocusableViewMap* and crashed the browser process.
  tab_strip_model->ActivateTabAt(0);

  // If we get here, the crash didn't happen. Sanity-check the panel still
  // works correctly afterwards.
  EXPECT_EQ(0, tab_strip_model->active_index());
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(
      web_panel_controller()->panel_contents(),
      GetBraveMultiContentsView()->GetActiveContentsView()->GetWebContents());
}

// Dragging the resize area between the contents area and the panel changes
// the panel's width.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, WebPanelResize) {
  // To prevent item added bubble launching.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      kSidebarItemAddedFeedbackBubbleShowCount, 3);

  // The panel's pinned tab opens in the background, so the active contents
  // container stays the regular contents area.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(CanAddCurrentActiveTabToSidebar(browser()));
  controller()->AddItemWithCurrentTab();
  const size_t web_panel_item_index = model()->GetAllSidebarItems().size() - 1;
  ASSERT_TRUE(
      model()->GetAllSidebarItems()[web_panel_item_index].is_web_panel_type());
  controller()->OnItemPressed(web_panel_item_index);

  auto* multi_contents_view = GetBraveMultiContentsView();
  ASSERT_TRUE(multi_contents_view->IsWebPanelVisible());

  auto* resize_area = multi_contents_view->web_panel_resize_area_for_testing();
  ASSERT_TRUE(resize_area);
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return resize_area->GetVisible() && resize_area->width() > 0; }));

  auto* contents_container =
      multi_contents_view->GetActiveContentsContainerView();

  auto resize_area_is_between = [&](bool panel_on_left) {
    const int panel_width = multi_contents_view->web_panel_width_for_testing();
    const auto resize_bounds = resize_area->bounds();
    return panel_on_left
               ? (resize_bounds.x() == panel_width &&
                  resize_bounds.right() == contents_container->bounds().x())
               : (resize_bounds.x() == contents_container->bounds().right() &&
                  resize_bounds.right() ==
                      multi_contents_view->width() - panel_width);
  };

  const bool on_left = IsSidebarUIOnLeft();
  EXPECT_TRUE(resize_area_is_between(on_left));

  // ResizeArea reports positive amounts toward the trailing edge of the
  // locale, so dragging away from the edge the panel is docked to widens it.
  const int widen = on_left ? 50 : -50;
  const int initial_width = multi_contents_view->web_panel_width_for_testing();

  // Both the panel and the contents area keep a usable width, so the two
  // clamps together always leave room for the other side plus the resize area.
  multi_contents_view->OnWebPanelResize(widen * 1000, /*done_resizing=*/true);
  const int max_width = multi_contents_view->web_panel_width_for_testing();
  multi_contents_view->OnWebPanelResize(-widen * 1000, /*done_resizing=*/true);
  const int min_width = multi_contents_view->web_panel_width_for_testing();
  EXPECT_GT(min_width, 0);
  EXPECT_LT(min_width, max_width);
  EXPECT_EQ(multi_contents_view->width(),
            min_width + resize_area->width() + max_width);

  // The exact widths below only hold clear of both clamps.
  multi_contents_view->SetWebPanelWidth(initial_width);
  ASSERT_GT(initial_width, min_width);
  ASSERT_LT(initial_width + 150, max_width);

  multi_contents_view->OnWebPanelResize(widen, /*done_resizing=*/true);
  EXPECT_EQ(initial_width + 50,
            multi_contents_view->web_panel_width_for_testing());
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return resize_area_is_between(on_left); }));

  // Cumulative within a gesture, so updates don't stack on each other.
  multi_contents_view->OnWebPanelResize(widen, /*done_resizing=*/false);
  multi_contents_view->OnWebPanelResize(widen * 2, /*done_resizing=*/false);
  EXPECT_EQ(initial_width + 150,
            multi_contents_view->web_panel_width_for_testing());
  multi_contents_view->OnWebPanelResize(widen * 2, /*done_resizing=*/true);
  EXPECT_EQ(initial_width + 150,
            multi_contents_view->web_panel_width_for_testing());

  multi_contents_view->OnWebPanelResize(-widen, /*done_resizing=*/true);
  EXPECT_EQ(initial_width + 100,
            multi_contents_view->web_panel_width_for_testing());

  multi_contents_view->SetWebPanelOnLeft(!on_left);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return resize_area_is_between(!on_left); }));

  // Closing gives the whole width back to the contents area.
  controller()->OnItemPressed(web_panel_item_index);
  ASSERT_FALSE(multi_contents_view->IsWebPanelVisible());
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !resize_area->GetVisible() &&
           contents_container->width() == multi_contents_view->width();
  }));
}

// Shrinking the host after a drag must not push the resize area outside it.
// Only the layout-time clamp catches this; the stored width is left alone.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, WebPanelResizeThenShrinkHost) {
  // To prevent item added bubble launching.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      kSidebarItemAddedFeedbackBubbleShowCount, 3);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(CanAddCurrentActiveTabToSidebar(browser()));
  controller()->AddItemWithCurrentTab();
  const size_t web_panel_item_index = model()->GetAllSidebarItems().size() - 1;
  ASSERT_TRUE(
      model()->GetAllSidebarItems()[web_panel_item_index].is_web_panel_type());
  controller()->OnItemPressed(web_panel_item_index);

  auto* multi_contents_view = GetBraveMultiContentsView();
  ASSERT_TRUE(multi_contents_view->IsWebPanelVisible());
  auto* resize_area = multi_contents_view->web_panel_resize_area_for_testing();
  ASSERT_TRUE(resize_area);
  auto* contents_container =
      multi_contents_view->GetActiveContentsContainerView();
  const bool on_left = IsSidebarUIOnLeft();

  // Known sizes, so the clamping doesn't depend on the test window's size.
  constexpr int kHostWidth = 1200;
  constexpr int kShrunkHostWidth = 700;
  constexpr int kHostHeight = 800;
  multi_contents_view->SetSize(gfx::Size(kHostWidth, kHostHeight));

  // What's on screen, as opposed to the stored width.
  auto displayed_panel_width = [&]() {
    return on_left
               ? resize_area->bounds().x()
               : multi_contents_view->width() - resize_area->bounds().right();
  };

  multi_contents_view->OnWebPanelResize(on_left ? kHostWidth : -kHostWidth,
                                        /*done_resizing=*/true);
  // Re-applying the same size lays out synchronously, flushing the invalidation
  // from OnWebPanelResize().
  multi_contents_view->SetSize(gfx::Size(kHostWidth, kHostHeight));
  const int wide_width = multi_contents_view->web_panel_width_for_testing();
  ASSERT_GT(wide_width, kShrunkHostWidth);
  ASSERT_EQ(wide_width, displayed_panel_width());

  // Narrower than the panel alone was using.
  multi_contents_view->SetSize(gfx::Size(kShrunkHostWidth, kHostHeight));

  // The requested width is kept, but the panel lays out narrower.
  EXPECT_EQ(wide_width, multi_contents_view->web_panel_width_for_testing());
  EXPECT_LT(displayed_panel_width(), wide_width);
  EXPECT_GE(resize_area->bounds().x(), 0);
  EXPECT_LE(resize_area->bounds().right(), kShrunkHostWidth);
  EXPECT_GT(contents_container->width(), 0);
  if (on_left) {
    EXPECT_EQ(contents_container->bounds().x(), resize_area->bounds().right());
  } else {
    EXPECT_EQ(contents_container->width(), resize_area->bounds().x());
  }

  // The next gesture starts from the displayed width, not the stored one.
  const int displayed_before_drag = displayed_panel_width();
  multi_contents_view->OnWebPanelResize(on_left ? -10 : 10,
                                        /*done_resizing=*/true);
  multi_contents_view->SetSize(gfx::Size(kShrunkHostWidth, kHostHeight));
  EXPECT_LT(multi_contents_view->web_panel_width_for_testing(),
            displayed_before_drag);
}

// The alignment pref names the visual side, but the panel is laid out in stored
// coordinates, which Views mirrors on paint. Both the placement and the resize
// direction have to be flipped in RTL for the panel to stay on the side the
// user chose. Companion to SidebarBrowserTest.SidebarLayoutInRTLTest.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, WebPanelPositionInRTLTest) {
  base::i18n::ScopedRTLForTesting scoped_rtl(/*rtl=*/true);

  OpenWebPanel(GURL(kTestWebPanelURL));

  auto* multi_contents_view = GetBraveMultiContentsView();
  ASSERT_TRUE(multi_contents_view->IsWebPanelVisible());
  auto* panel_contents_view =
      multi_contents_view->GetWebPanelContentsViewForTesting();
  ASSERT_TRUE(panel_contents_view);
  auto* resize_area = multi_contents_view->web_panel_resize_area_for_testing();
  ASSERT_TRUE(resize_area);
  auto* contents_container =
      multi_contents_view->GetActiveContentsContainerView();
  ASSERT_NE(contents_container->contents_view(), panel_contents_view);

  const int default_panel_width =
      multi_contents_view->web_panel_width_for_testing();
  auto* prefs = browser()->GetProfile()->GetPrefs();

  for (const bool right_aligned : {false, true}) {
    SCOPED_TRACE(right_aligned ? "right aligned" : "left aligned");
    prefs->SetBoolean(prefs::kSidePanelHorizontalAlignment, right_aligned);
    multi_contents_view->SetWebPanelWidth(default_panel_width);
    RunScheduledLayouts();
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return resize_area->GetVisible() && resize_area->width() > 0;
    }));
    ASSERT_EQ(right_aligned, !IsSidebarUIOnLeft());

    // Screen coordinates are visual, so these hold in both directions.
    const auto panel_bounds = panel_contents_view->GetBoundsInScreen();
    const auto contents_bounds = contents_container->GetBoundsInScreen();
    ASSERT_FALSE(panel_bounds.IsEmpty());
    if (IsSidebarUIOnLeft()) {
      EXPECT_LE(panel_bounds.right(), contents_bounds.x());
    } else {
      EXPECT_LE(contents_bounds.right(), panel_bounds.x());
    }

    // The resize area has to stay between the panel and the contents.
    const bool leading =
        resize_area->bounds().x() < contents_container->bounds().x();
    if (leading) {
      EXPECT_EQ(resize_area->bounds().right(),
                contents_container->bounds().x());
    } else {
      EXPECT_EQ(resize_area->bounds().x(),
                contents_container->bounds().right());
    }

    // Dragging away from the edge the panel is docked to widens it.
    const int widen = leading ? 50 : -50;
    multi_contents_view->OnWebPanelResize(widen, /*done_resizing=*/true);
    const int widened_width =
        multi_contents_view->web_panel_width_for_testing();
    EXPECT_GT(widened_width, default_panel_width);
    multi_contents_view->OnWebPanelResize(-widen, /*done_resizing=*/true);
    EXPECT_LT(multi_contents_view->web_panel_width_for_testing(),
              widened_width);
  }
}

// A web panel item is the active sidebar item while its panel is open, and
// active state is mutually exclusive with the side panel's.
// See https://github.com/brave/brave-browser/issues/33533.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, WebPanelItemActiveStateTest) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto items_contents_view = GetSidebarItemsContentsView(controller());
  auto* sidebar = GetSidebarContainerView();
  auto* panel_ui = SidePanelUI::From(browser());
  GetSidePanel()->DisableAnimationsForTesting();

  // To prevent item added bubble launching.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      kSidebarItemAddedFeedbackBubbleShowCount, 3);

  auto ink_drop_state_at = [&](size_t index) {
    auto* item_view = views::AsViewClass<SidebarItemView>(
        items_contents_view->children()[index].get());
    CHECK(item_view);
    return views::InkDrop::Get(item_view)
        ->GetInkDrop()
        ->GetTargetInkDropState();
  };

  // Add two web panel type items.
  const GURL url_a("https://brave.com/");
  const GURL url_b("https://basicattentiontoken.com/");
  for (const auto& url : {url_a, url_b}) {
    service->AddItem(SidebarItem::CreateWebPanelItem(url, u"title"));
  }
  const size_t index_b = model()->GetAllSidebarItems().size() - 1;
  const size_t index_a = index_b - 1;
  RunScheduledLayouts();

  ASSERT_TRUE(sidebar->IsSidebarVisible());

  // Activating a web panel item highlights it.
  SimulateSidebarItemClickAt(index_a);
  EXPECT_EQ(model()->active_index(), index_a);
  EXPECT_EQ(views::InkDropState::ACTIVATED, ink_drop_state_at(index_a));
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());

  // Switching panels moves the highlight.
  SimulateSidebarItemClickAt(index_b);
  EXPECT_EQ(model()->active_index(), index_b);
  EXPECT_EQ(views::InkDropState::HIDDEN, ink_drop_state_at(index_a));
  EXPECT_EQ(views::InkDropState::ACTIVATED, ink_drop_state_at(index_b));

  // Clicking the active web panel item toggles it off.
  SimulateSidebarItemClickAt(index_b);
  EXPECT_FALSE(model()->active_index());
  EXPECT_FALSE(web_panel_controller()->panel_contents());
  EXPECT_EQ(views::InkDropState::HIDDEN, ink_drop_state_at(index_b));

  // Closing the panel's pinned tab clears the highlight.
  SimulateSidebarItemClickAt(index_b);
  ASSERT_EQ(views::InkDropState::ACTIVATED, ink_drop_state_at(index_b));
  tab_model()->GetTabAtIndex(0)->Close();
  EXPECT_FALSE(model()->active_index());
  EXPECT_EQ(views::InkDropState::HIDDEN, ink_drop_state_at(index_b));

  // Showing a side panel closes the web panel and takes over the active state.
  SimulateSidebarItemClickAt(index_b);
  ASSERT_EQ(model()->active_index(), index_b);
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return panel_ui->IsSidePanelShowing(); }));
  EXPECT_FALSE(web_panel_controller()->panel_contents());
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(views::InkDropState::HIDDEN, ink_drop_state_at(index_b));
  const auto side_panel_item_index =
      model()->GetIndexOf(SidebarItem::BuiltInItemType::kBookmarks);
  ASSERT_TRUE(side_panel_item_index);
  EXPECT_EQ(model()->active_index(), side_panel_item_index);

  // And the other way around.
  SimulateSidebarItemClickAt(index_b);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !panel_ui->IsSidePanelShowing(); }));
  EXPECT_EQ(model()->active_index(), index_b);
  EXPECT_EQ(views::InkDropState::ACTIVATED, ink_drop_state_at(index_b));
  EXPECT_EQ(views::InkDropState::HIDDEN,
            ink_drop_state_at(*side_panel_item_index));

  // The highlight survives hiding and re-showing the sidebar.
  service->SetSidebarShowOption(SidebarService::ShowSidebarOption::kShowNever);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !sidebar->IsSidebarVisible(); }));
  EXPECT_EQ(views::InkDropState::HIDDEN, ink_drop_state_at(index_b));
  controller()->ToggleSidebarPinning();
  ASSERT_TRUE(sidebar->IsSidebarVisible());
  EXPECT_EQ(views::InkDropState::ACTIVATED, ink_drop_state_at(index_b));
}

IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       UpdateItemFromWebPanelToTabClosesOpenPanel) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());

  const GURL url(kTestWebPanelURL);
  const std::u16string title(u"title");
  OpenWebPanel(url);
  const size_t index = model()->GetAllSidebarItems().size() - 1;
  ASSERT_EQ(model()->active_index(), index);

  // This is what the sidebar item's context menu's "Open in tab" entry does
  // when toggled on an open web panel.
  service->UpdateItem(SidebarItem::CreateWebPanelItem(url, title),
                      SidebarItem::CreateWebTabItem(url, title));

  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !web_panel_controller()->HasOpenPanel(); }));
  EXPECT_FALSE(model()->active_index());
}

IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       TogglingMobileUserAgentReloadsOpenPanelInPlace) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());

  const GURL url(kTestWebPanelURL);
  const std::u16string title(u"title");
  OpenWebPanel(url);
  const size_t index = model()->GetAllSidebarItems().size() - 1;
  ASSERT_EQ(model()->active_index(), index);

  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());

  // Navigate within the panel, away from the item's original url.
  const GURL navigated_url(kRegularTabURL);
  ASSERT_TRUE(content::NavigateToURL(panel_contents, navigated_url));

  auto new_item = SidebarItem::CreateWebPanelItem(url, title);
  new_item.use_mobile_user_agent = true;
  service->UpdateItem(SidebarItem::CreateWebPanelItem(url, title), new_item);

  // The panel stays open, on the same WebContents - not recreated.
  EXPECT_TRUE(web_panel_controller()->HasOpenPanel());
  EXPECT_EQ(model()->active_index(), index);
  EXPECT_EQ(panel_contents, tab_model()->GetTabAtIndex(0)->GetContents());
  EXPECT_EQ(panel_contents, web_panel_controller()->panel_contents());

  // The in-panel navigation survived the reload - it wasn't reset back to
  // the item's original url.
  ASSERT_TRUE(content::WaitForLoadStop(panel_contents));
  EXPECT_EQ(navigated_url, panel_contents->GetLastCommittedURL());

  auto* entry = panel_contents->GetController().GetLastCommittedEntry();
  ASSERT_TRUE(entry);
  EXPECT_TRUE(entry->GetIsOverridingUserAgent());
}

// Both the "Open in panel"/"Open in tab" and the "Show mobile version"/"Show
// desktop version" menu entries are for user-added web items only.
// is_web_panel_type() alone isn't enough to exclude built-ins - a built-in
// item can be PanelType::kWebPanel too (e.g. Brave Talk) - so
// IsCommandIdVisible() must additionally require is_web_type() for both.
// Fabricate a built-in item that's also a web panel directly, rather than
// relying on Brave Talk, so this test doesn't need
// BUILDFLAG(ENABLE_BRAVE_TALK). The open-in-panel entry differs in that it must
// also show for a plain web-tab item, since that's what switches it to a panel
// in the first place.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       MenuEntriesExcludeBuiltInWebPanelItems) {
  // To prevent item added bubble launching.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      kSidebarItemAddedFeedbackBubbleShowCount, 3);

  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  auto items_contents_view = GetSidebarItemsContentsView(controller());

  // A real built-in item (kBookmarks) reused with a fabricated, otherwise
  // impossible PanelType::kWebPanel + url combination - just enough to
  // exercise the built-in exclusion without depending on Brave Talk. Added
  // first: built-in items are inserted among the other built-ins rather than
  // appended at the end, which would shift web_panel_index and web_tab_index
  // if they were captured before this item is added.
  const SidebarItem builtin_web_panel_item = SidebarItem::CreateBuiltInItem(
      SidebarItem::BuiltInItemType::kBookmarks, u"fake built-in web panel",
      SidebarItem::PanelType::kWebPanel,
      GURL("https://builtin-web-panel.test/"));
  service->AddItem(builtin_web_panel_item);
  const auto builtin_index = model()->GetIndexOf(builtin_web_panel_item);
  ASSERT_TRUE(builtin_index);
  ASSERT_TRUE(
      model()->GetAllSidebarItems()[*builtin_index].is_web_panel_type());

  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"title"));
  const size_t web_panel_index = model()->GetAllSidebarItems().size() - 1;
  service->AddItem(
      SidebarItem::CreateWebTabItem(GURL(kRegularTabURL), u"title"));
  const size_t web_tab_index = model()->GetAllSidebarItems().size() - 1;

  EXPECT_TRUE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[web_panel_index].get(),
      ContextMenuIDs::kItemToggleOpenInPanel));
  EXPECT_TRUE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[web_tab_index].get(),
      ContextMenuIDs::kItemToggleOpenInPanel));
  EXPECT_FALSE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[*builtin_index].get(),
      ContextMenuIDs::kItemToggleOpenInPanel));

  EXPECT_TRUE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[web_panel_index].get(),
      ContextMenuIDs::kItemToggleMobileUserAgent));
  EXPECT_FALSE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[web_tab_index].get(),
      ContextMenuIDs::kItemToggleMobileUserAgent));
  EXPECT_FALSE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[*builtin_index].get(),
      ContextMenuIDs::kItemToggleMobileUserAgent));
}

// The "Mute tab" entry only makes sense while there's an open tab to mute, so
// it should only show for the item whose panel is currently open. Toggling it
// is what the context menu's "Mute tab"/"Unmute tab" entry does.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, MuteTabMenuEntryTest) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"title"));
  const size_t index = model()->GetAllSidebarItems().size() - 1;
  auto items_contents_view = GetSidebarItemsContentsView(controller());

  EXPECT_FALSE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[index].get(),
      ContextMenuIDs::kItemToggleMuteTab));

  controller()->OnItemPressed(index);
  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());
  EXPECT_TRUE(items_contents_view->IsMenuEntryVisibleForTesting(
      items_contents_view->children()[index].get(),
      ContextMenuIDs::kItemToggleMuteTab));

  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());
  ASSERT_FALSE(panel_contents->IsAudioMuted());
  ASSERT_FALSE(web_panel_controller()->IsWebPanelMuted());

  web_panel_controller()->ToggleWebPanelAudioMute();
  EXPECT_TRUE(panel_contents->IsAudioMuted());
  EXPECT_TRUE(web_panel_controller()->IsWebPanelMuted());

  web_panel_controller()->ToggleWebPanelAudioMute();
  EXPECT_FALSE(panel_contents->IsAudioMuted());
  EXPECT_FALSE(web_panel_controller()->IsWebPanelMuted());
}

// The mini toolbar's close button has to dismiss the panel the same way the
// sidebar item does. It is the another way out once the user has removed the
// item.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, CloseButtonClosesWebPanel) {
  auto* profile = browser()->GetProfile();
  auto* tab_restore_service = TabRestoreServiceFactory::GetForProfile(profile);
  ASSERT_TRUE(tab_restore_service);

  ASSERT_EQ(1, tab_model()->count());
  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_EQ(2, tab_model()->count());

  // The panel's navigation has to commit, or the tab restore service would have
  // nothing to record even on the wrong close path. The load itself fails -
  // there is no network - but the error page still commits the URL.
  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());
  content::WaitForLoadStopWithoutSuccessCheck(panel_contents);

  // Removing the item leaves the panel open with nothing in the sidebar to
  // toggle it off.
  SidebarServiceFactory::GetForProfile(profile)->RemoveItemAt(
      model()->GetAllSidebarItems().size() - 1);
  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());

  RunScheduledLayouts();
  PressWebPanelCloseButton();

  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !web_panel_controller()->HasOpenPanel(); }));
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(1, tab_model()->count());
  EXPECT_TRUE(tab_restore_service->entries().empty())
      << "the web panel's pinned tab is restorable";
}

// The side panel must not animate when it swaps with the web panel, as the two
// share the same space and should exchange in a single frame.
//
// Both directions are asserted through SidePanel::state(), which outlives the
// call that starts the animation: a suppressed transition lands on kOpen /
// kClosed, an animated one on kOpening / kClosing.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       SidePanelDoesNotAnimateWhenSwappingWithWebPanel) {
  // Suppression is only observable if the side panel would otherwise animate.
  // SidebarBrowserTest force-disables rich animations, and
  // SetRichAnimationRenderMode() silently does nothing while another force is
  // in effect, so the base scoper has to be dropped first.
  animation_resetter_.reset();
  auto scoped_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(scoped_mode);

  auto* panel_ui = SidePanelUI::From(browser());
  // Resolve side panel entries synchronously, so Show() reaches
  // SidePanel::Open() before it returns.
  panel_ui->SetNoDelaysForTesting(true);

  auto* side_panel = GetSidePanel();
  SidebarServiceFactory::GetForProfile(browser()->GetProfile())
      ->AddItem(SidebarItem::CreateWebPanelItem(GURL("https://brave.com/"),
                                                u"title"));
  const size_t web_panel_index = model()->GetAllSidebarItems().size() - 1;

  // Baseline: with no web panel on screen the open animates. Having the item
  // is not enough - only a visible panel suppresses.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_EQ(SidePanel::State::kOpening, side_panel->state());
  ASSERT_TRUE(side_panel->GetVisible());

  // The web panel replaces it, so the close must not animate. An animated
  // close would land on kClosing and stay on screen instead.
  controller()->OnItemPressed(web_panel_index);
  EXPECT_EQ(SidePanel::State::kClosed, side_panel->state());
  EXPECT_FALSE(side_panel->GetVisible());
  ASSERT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());

  // The same open now skips the animation, because it replaces the web panel.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  EXPECT_EQ(SidePanel::State::kOpen, side_panel->state());
  ASSERT_TRUE(side_panel->GetVisible());
  // Showing the side panel is what closed the web panel.
  ASSERT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());
  // The panel leaves the screen in that same frame, but its tab is closed from
  // a posted task. Let that finish, as it would before the next item press
  // reaches the sidebar.
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !web_panel_controller()->HasPanelTab(); }));

  // Closing on its own animates out and stays on screen meanwhile.
  panel_ui->Close();
  ASSERT_EQ(SidePanel::State::kClosing, side_panel->state());
  ASSERT_TRUE(side_panel->GetVisible());

  // A panel already animating closed has to be forced shut rather than left
  // animating behind the new web panel - suppression also bypasses the
  // IsClosing() early return in SidePanelCoordinator::Close().
  controller()->OnItemPressed(web_panel_index);
  EXPECT_EQ(SidePanel::State::kClosed, side_panel->state());
  EXPECT_FALSE(side_panel->GetVisible());
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
}

// Activating a tab re-shows that tab's contextual side panel entry from inside
// a TabStripModel notification, and showing a side panel closes the web panel.
// The panel is a real pinned tab, so closing it there mutates the strip while
// ActivateTab() holds the re-entrancy guard.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       ContextualSidePanelRestoredOnTabActivation) {
  auto* panel_ui = SidePanelUI::From(browser());
  panel_ui->SetNoDelaysForTesting(true);

  // Only a tab-scoped entry is restored this way. Closing the side panel
  // resets the active entry of the active tab's registry and of the window's,
  // so a background tab's survives - which is what makes coming back re-show
  // it.
  auto* first_tab = tab_model()->GetActiveTab();
  auto* registry = SidePanelRegistry::From(first_tab);
  const SidePanelEntry::Key key(SidePanelEntry::Id::kBookmarks);
  ASSERT_TRUE(registry->Register(std::make_unique<SidePanelEntry>(
      key, base::BindRepeating([](SidePanelEntryScope&) {
        return std::make_unique<views::View>();
      }),
      /*default_content_width_callback=*/base::NullCallback())));
  registry->SetActiveEntry(registry->GetEntryForKey(key));

  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  ASSERT_FALSE(panel_ui->IsSidePanelShowing());

  OpenWebPanel(GURL(kTestWebPanelURL));

  // Must not trip TabStripModel's re-entrancy CHECK.
  tab_model()->ActivateTab(first_tab);

  // The panel has to be off screen in the frame the side panel takes its space,
  // even though its tab is closed from a posted task.
  EXPECT_FALSE(GetBraveMultiContentsView()->IsWebPanelVisible());

  EXPECT_TRUE(base::test::RunUntil(
      [&]() { return !web_panel_controller()->HasPanelTab(); }));
  EXPECT_TRUE(panel_ui->IsSidePanelShowing());
}

// The web panel is backed by a pinned tab, so it has to be closed while the
// window is closing - before the session service and the tab restore service
// snapshot the window - or it reappears as an ordinary pinned tab. This covers
// the UnloadController hook; quitting the browser takes a different path, see
// WebPanelIsNotRestoredAfterShutdown.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest, WebPanelClosesWithItsWindow) {
  auto* profile = browser()->GetProfile();
  auto* service = SidebarServiceFactory::GetForProfile(profile);

  const GURL panel_url(kTestWebPanelURL);
  service->AddItem(SidebarItem::CreateWebPanelItem(panel_url, u"title"));
  controller()->OnItemPressed(model()->GetAllSidebarItems().size() - 1);
  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());
  ASSERT_EQ(2, tab_model()->count());

  // The panel's navigation has to commit, or the tab restore service would have
  // no URL to compare against and this test would pass even without the
  // window-closing hook. The load itself fails - there is no network - but the
  // error page still commits |panel_url|.
  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());
  content::WaitForLoadStopWithoutSuccessCheck(panel_contents);
  ASSERT_EQ(panel_url, panel_contents->GetLastCommittedURL());

  // Keep the browser process alive so the closing window gets recorded.
  ASSERT_TRUE(CreateBrowser(profile));

  auto* tab_restore_service = TabRestoreServiceFactory::GetForProfile(profile);
  ASSERT_TRUE(tab_restore_service);
  CloseBrowserSynchronously(browser());

  ASSERT_FALSE(tab_restore_service->entries().empty());
  const auto& entry = *tab_restore_service->entries().front();
  ASSERT_EQ(sessions::tab_restore::WINDOW, entry.type);
  for (const auto& tab :
       static_cast<const sessions::tab_restore::Window&>(entry).tabs) {
    const auto& navigation =
        tab->navigations[tab->normalized_navigation_index()];
    EXPECT_NE(panel_url, navigation.virtual_url())
        << "the web panel's pinned tab is restorable";
  }
}

// Quitting shuts the session services down before any window starts closing, so
// the per-window UnloadController hook covered by WebPanelClosesWithItsWindow
// never runs too late to affect the persisted session. Leaves an open web panel
// behind for WebPanelIsNotRestoredAfterShutdown to look for after a real
// relaunch.
IN_PROC_BROWSER_TEST_F(WebPanelSessionRestoreBrowserTest,
                       PRE_WebPanelIsNotRestoredAfterShutdown) {
  // Navigate the active tab so the session records a committed entry for it.
  // WebPanelIsNotRestoredAfterShutdown looks for this URL to tell that the
  // restore has landed.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kRegularTabURL)));
  ASSERT_FALSE(web_panel_controller()->HasOpenPanel());

  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());

  const GURL panel_url(kTestWebPanelURL);
  service->AddItem(SidebarItem::CreateWebPanelItem(panel_url, u"title"));
  controller()->OnItemPressed(model()->GetAllSidebarItems().size() - 1);

  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());
  ASSERT_EQ(2, tab_model()->count());
  ASSERT_TRUE(tab_model()->GetTabAtIndex(0)->IsPinned());
  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());

  // The panel's navigation has to commit, or the session would have nothing to
  // restore and WebPanelIsNotRestoredAfterShutdown would pass even without the
  // shutdown hook. The load itself fails - there is no network - but the error
  // page still commits the panel URL.
  content::WaitForLoadStopWithoutSuccessCheck(panel_contents);
  ASSERT_EQ(panel_url, panel_contents->GetLastCommittedURL());

  // The session is written by the fixture's teardown, which quits via
  // chrome::AttemptExit() - the path under test. Don't snapshot it here.
}

IN_PROC_BROWSER_TEST_F(WebPanelSessionRestoreBrowserTest,
                       WebPanelIsNotRestoredAfterShutdown) {
  auto has_tab_with_url = [&](const GURL& url) {
    for (int i = 0; i < tab_model()->count(); ++i) {
      if (tab_model()->GetWebContentsAt(i)->GetVisibleURL() == url) {
        return true;
      }
    }
    return false;
  };

  // Session restore fills a window's tabs in one pass, so once the regular tab
  // from the previous session is here, the window's tab set is final. Don't
  // assert on the tab count instead: a launch appends its own startup tabs to
  // the restored window (see SessionRestoreImpl::AppendURLsToBrowser), so the
  // total depends on plumbing this test doesn't care about.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !SessionRestore::IsRestoring(browser()->GetProfile()) &&
           has_tab_with_url(GURL(kRegularTabURL));
  }));

  EXPECT_EQ(0, tab_model()->IndexOfFirstNonPinnedTab())
      << "nothing should have been restored as a pinned tab";
  EXPECT_FALSE(has_tab_with_url(GURL(kTestWebPanelURL)))
      << "the web panel's pinned tab was restored";

  // Only the panel's tab is dropped - the sidebar item itself persists.
  const auto& items = model()->GetAllSidebarItems();
  ASSERT_FALSE(items.empty());
  EXPECT_TRUE(items.back().is_web_panel_type());
  EXPECT_EQ(GURL(kTestWebPanelURL), items.back().url);
}

// The shutdown hooks snapshot the session on the statement right after they
// close the panel, so the panel's pinned tab has to be out of the strip by the
// time the close returns. chrome::CloseWebContents() does not guarantee that:
// CloseWebContentses() skips the detach and waits for the renderer whenever any
// frame has a beforeunload, unload, pagehide or visibilitychange handler, which
// covers most real pages. Any one of them reproduces, so this uses `pagehide`:
// unlike `beforeunload` it never puts up a dialog that could hang the test.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       CloseAllWebPanelsForShutdownIsSynchronous) {
  ASSERT_TRUE(embedded_test_server()->Start());

  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  const GURL panel_url = embedded_test_server()->GetURL("/title1.html");
  service->AddItem(SidebarItem::CreateWebPanelItem(panel_url, u"title"));
  controller()->OnItemPressed(model()->GetAllSidebarItems().size() - 1);

  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());
  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_TRUE(content::WaitForLoadStop(panel_contents));

  ASSERT_TRUE(content::ExecJs(
      panel_contents, "window.addEventListener('pagehide', () => {});"));
  // The sudden-termination-disabler state reaches the browser process on its
  // own IPC, so wait for it rather than assuming ExecJs() was enough.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return panel_contents->NeedToFireBeforeUnloadOrUnloadEvents();
  }));

  const int tab_count_before = tab_model()->count();
  CloseAllWebPanelsForShutdown();

  // Deliberately no RunLoop here - the point is that the tab is already gone.
  EXPECT_EQ(tab_count_before - 1, tab_model()->count());
  EXPECT_FALSE(web_panel_controller()->HasOpenPanel());
}

// The panel's pinned tab keeps TabStripModel::empty() false, so closing the
// last ordinary tab would otherwise fire no TabStripEmpty() at all and leave
// the window open with no real tab. The panel must not count as a tab for the
// last-tab policy.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       ClosingLastTabWithWebPanelClosesWindow) {
  // Keeps the process alive once |browser()| goes away.
  ASSERT_TRUE(CreateBrowser(browser()->GetProfile()));
  ASSERT_TRUE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      brave_tabs::kEnableClosingLastTab));

  // Held before the panel opens, so normal_contents->Close() is unambiguously
  // closing the user's own tab and can't silently become the panel's.
  auto* normal_contents = tab_model()->GetActiveWebContents();

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_EQ(2, tab_model()->count());
  auto* panel_contents = tab_model()->GetWebContentsAt(0);
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());
  ASSERT_NE(panel_contents, normal_contents);

  // Both armed before the close: the window can be gone before Wait() runs.
  content::WebContentsDestroyedWatcher panel_destroyed(panel_contents);
  ui_test_utils::BrowserDestroyedObserver browser_destroyed(browser());

  normal_contents->Close();

  // The panel's tab is closed as a consequence of the last ordinary tab going
  // away, rather than keeping the window alive.
  panel_destroyed.Wait();
  browser_destroyed.Wait();
  EXPECT_EQ(1u, GlobalBrowserCollection::GetInstance()->GetSize());
}

IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       ClosingLastTabWithWebPanelAddsNewTabWhenPrefIsOff) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kEnableClosingLastTab, false);
  // Navigated away from the new tab URL so the added tab is distinguishable.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kRegularTabURL)));
  auto* normal_contents = tab_model()->GetActiveWebContents();

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_EQ(2, tab_model()->count());
  ASSERT_NE(normal_contents, web_panel_controller()->panel_contents());

  normal_contents->Close();

  ASSERT_TRUE(base::test::RunUntil([&]() {
    return tab_model()->count() == 2 &&
           tab_model()->GetWebContentsAt(1)->GetVisibleURL() ==
               chrome::GetNewTabURL(browser());
  }));
  // The panel is window-level UI, so it outlives the tab it was opened beside.
  EXPECT_TRUE(web_panel_controller()->HasOpenPanel());
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(1u, GlobalBrowserCollection::GetInstance()->GetSize());
}

// A tab the user pinned themselves is an ordinary tab for this policy, so it
// keeps the window open exactly as it does upstream.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       UserPinnedTabKeepsWindowOpenWithWebPanel) {
  ASSERT_TRUE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      brave_tabs::kEnableClosingLastTab));

  auto* normal_contents = tab_model()->GetActiveWebContents();

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_TRUE(chrome::AddAndReturnTabAt(browser(), GURL(kUserPinnedTabURL), 1,
                                        false, std::nullopt, true));
  ASSERT_EQ(3, tab_model()->count());
  ASSERT_NE(normal_contents, web_panel_controller()->panel_contents());

  content::WebContentsDestroyedWatcher normal_destroyed(normal_contents);
  normal_contents->Close();
  normal_destroyed.Wait();

  EXPECT_FALSE(sidebar::IsWebPanelOnlyTab(browser()));

  // Checked before anything touches |browser()|: on failure the window is gone
  // and the tab_model() assertions would be reading freed memory.
  ASSERT_EQ(1u, GlobalBrowserCollection::GetInstance()->GetSize());
  ASSERT_EQ(2, tab_model()->count()) << "a new tab was added anyway";
  EXPECT_TRUE(tab_model()->GetTabAtIndex(1)->IsPinned());
  EXPECT_TRUE(web_panel_controller()->HasOpenPanel());
}

// Closing the tab behind an active panel doesn't change the active tab, so
// nothing else would refill the main pane.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       ClosingTabBehindActivePanelRefillsMainPane) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kRegularTabURL)));
  auto* tab_to_close = tab_model()->GetActiveWebContents();
  chrome::AddTabAt(browser(), GURL(kUserPinnedTabURL), -1,
                   /*foreground=*/false);
  auto* other_contents = tab_model()->GetWebContentsAt(1);
  ASSERT_NE(tab_to_close, other_contents);

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_EQ(3, tab_model()->count());
  auto* main_view = GetBraveMultiContentsView()->GetMainContentsView();
  ASSERT_EQ(tab_to_close, main_view->web_contents());

  // Simulates focusing the panel: its tab becomes active, but the main
  // pane keeps showing |tab_to_close|.
  tab_model()->ActivateTabAt(0);
  ASSERT_EQ(web_panel_controller()->panel_contents(),
            tab_model()->GetActiveWebContents());

  content::WebContentsDestroyedWatcher destroyed_watcher(tab_to_close);
  tab_to_close->Close();
  destroyed_watcher.Wait();

  // Must show the remaining tab, not go blank, with the panel still active.
  EXPECT_EQ(other_contents, main_view->web_contents());
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_EQ(web_panel_controller()->panel_contents(),
            tab_model()->GetActiveWebContents());
}

// Detaching that tab hits the same blank pane by a different route: the
// removal does change the active tab, but it lands back on the panel, so the
// refill BrowserView::OnActiveTabChanged() would normally do is skipped.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       DetachingTabBehindActivePanelRefillsMainPane) {
  auto* browser2 = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(browser2);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kRegularTabURL)));
  auto* tab_to_detach = tab_model()->GetActiveWebContents();
  chrome::AddTabAt(browser(), GURL(kUserPinnedTabURL), -1,
                   /*foreground=*/false);
  auto* other_contents = tab_model()->GetWebContentsAt(1);
  ASSERT_NE(tab_to_detach, other_contents);

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_EQ(3, tab_model()->count());
  ASSERT_EQ(tab_to_detach,
            GetBraveMultiContentsView()->GetMainContentsView()->web_contents());

  const int detach_index = tab_model()->GetIndexOfWebContents(tab_to_detach);
  ASSERT_EQ(web_panel_controller()->panel_contents(),
            tab_model()->GetWebContentsAt(0));

  // Stands in for TabDragController::Detach(), which re-adds the pre-drag
  // active tab to the selection so the strip falls back to it rather than
  // flashing a wrong tab. With the panel active before the drag, that leaves
  // the panel selected alongside the dragged tab - which is what makes the
  // panel survive the removal and become active again. Without this the panel
  // isn't in the selection and the bug doesn't reproduce.
  const size_t detach_slot = static_cast<size_t>(detach_index);
  ui::ListSelectionModel selection;
  selection.AddIndexToSelection(0u);
  selection.AddIndexToSelection(detach_slot);
  selection.set_active(detach_slot);
  selection.set_anchor(detach_slot);
  tab_model()->SetSelectionFromModel(selection);
  ASSERT_EQ(tab_to_detach, tab_model()->GetActiveWebContents());

  auto detached_tab = tab_model()->DetachTabAtForInsertion(detach_index);
  browser2->tab_strip_model()->InsertDetachedTabAt(0, std::move(detached_tab),
                                                   AddTabTypes::ADD_ACTIVE);

  // Reactivating the panel is what the drag intends, but the pane beside it
  // must show the remaining tab rather than go blank.
  ASSERT_EQ(web_panel_controller()->panel_contents(),
            tab_model()->GetActiveWebContents());
  EXPECT_EQ(other_contents,
            GetBraveMultiContentsView()->GetMainContentsView()->web_contents());
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
}

// Moving the last ordinary tab to another window has to close this one rather
// than leave it holding just the panel, even with the pref off - there is no
// tab left here to replace.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       DetachingLastTabWithWebPanelClosesWindow) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kEnableClosingLastTab, false);
  auto* browser2 = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(browser2);

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_EQ(2, tab_model()->count());

  auto detached_tab = tab_model()->DetachTabAtForInsertion(1);
  browser2->tab_strip_model()->InsertDetachedTabAt(0, std::move(detached_tab),
                                                   AddTabTypes::ADD_ACTIVE);

  EXPECT_TRUE(base::test::RunUntil(
      [] { return GlobalBrowserCollection::GetInstance()->GetSize() == 1u; }));
}

// The deferred close re-checks the strip, because tabs can come and go between
// posting and running. This is the only test that makes it give up, so it is
// what covers that guard - drop the re-check and the close here would tear out
// the panel while a real tab is present.
//
// It also pins the ordering it depends on: the pref override is set when the
// close goes ahead rather than when the detach is seen, so an abandoned
// attempt leaves nothing behind to affect a later last-tab close.
IN_PROC_BROWSER_TEST_F(WebPanelBrowserTest,
                       DeferredCloseGivesUpWhenTabArrives) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kEnableClosingLastTab, false);
  auto* browser2 = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(browser2);

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_EQ(2, tab_model()->count());

  // Detach the last ordinary tab, then rescue the window by inserting one
  // before the deferred close runs - both happen in this one task, so the
  // close sees a window that is in use again and gives up.
  auto detached_tab = tab_model()->DetachTabAtForInsertion(1);
  browser2->tab_strip_model()->InsertDetachedTabAt(0, std::move(detached_tab),
                                                   AddTabTypes::ADD_ACTIVE);
  auto* rescue_contents = chrome::AddAndReturnTabAt(
      browser(), GURL(kRegularTabURL), -1, true, std::nullopt, false);
  ASSERT_TRUE(rescue_contents);
  ASSERT_EQ(2, tab_model()->count());

  // Runs the detach's deferred close while the rescue tab is still here, which
  // is the abandoned path this test is about. The detach and the rescue-tab
  // insert are both synchronous, so without this the close would still be
  // queued when rescue_contents->Close() runs, see a panel-only strip, and
  // handle that removal instead - carrying the detach's reason, so it would
  // close the window and fail here for the wrong reason.
  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, run_loop.QuitClosure());
  run_loop.Run();

  // It gave up without touching the strip, so the window survives with its
  // panel.
  ASSERT_FALSE(sidebar::IsWebPanelOnlyTab(browser()));
  ASSERT_EQ(2, tab_model()->count()) << "the abandoned close changed the strip";
  ASSERT_EQ(2u, GlobalBrowserCollection::GetInstance()->GetSize());
  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());

  // With the pref off this must open a new tab, not close the window - the
  // abandoned detach-close must not still be in effect.
  content::WebContentsDestroyedWatcher rescue_destroyed(rescue_contents);
  rescue_contents->Close();
  rescue_destroyed.Wait();

  ASSERT_TRUE(base::test::RunUntil([&]() {
    return tab_model()->count() == 2 &&
           tab_model()->GetWebContentsAt(1)->GetVisibleURL() ==
               chrome::GetNewTabURL(browser());
  }));
  EXPECT_EQ(2u, GlobalBrowserCollection::GetInstance()->GetSize());
  EXPECT_TRUE(web_panel_controller()->HasOpenPanel());
}

// The panel isn't one of the user's tabs, so it doesn't get to veto a gesture
// aimed at them: the last-tab path removes its tab without running the page's
// unload handlers. A panel page therefore cannot keep the window alive.
class WebPanelBeforeUnloadBrowserTest : public WebPanelBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    WebPanelBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  // Returns the panel's contents, with its beforeunload handler armed.
  content::WebContents* OpenWebPanelWithBeforeUnload() {
    // beforeunload.html's handler returns a string, which is what would put up
    // a dialog if the close ran the handler at all.
    OpenWebPanel(embedded_test_server()->GetURL("/beforeunload.html"));
    if (!web_panel_controller()->HasOpenPanel()) {
      return nullptr;
    }

    auto* panel_contents = tab_model()->GetWebContentsAt(0);
    if (!content::WaitForLoadStop(panel_contents)) {
      return nullptr;
    }

    // beforeunload is ignored on a frame that never saw a user activation, so
    // without this the handler could not fire even in principle and the test
    // would pass vacuously.
    content::PrepContentsForBeforeUnloadTest(panel_contents);
    return panel_contents;
  }
};

// A prompt here would stall the close, so this test would fail by timing out in
// BrowserDestroyedObserver::Wait() rather than on an assertion.
IN_PROC_BROWSER_TEST_F(WebPanelBeforeUnloadBrowserTest,
                       PanelBeforeUnloadCannotBlockClosingLastTab) {
  // Keeps the process alive once |browser()| goes away.
  ASSERT_TRUE(CreateBrowser(browser()->GetProfile()));
  ASSERT_TRUE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      brave_tabs::kEnableClosingLastTab));

  auto* normal_contents = tab_model()->GetActiveWebContents();
  auto* panel_contents = OpenWebPanelWithBeforeUnload();
  ASSERT_TRUE(panel_contents);
  ASSERT_EQ(2, tab_model()->count());
  ASSERT_NE(panel_contents, normal_contents);
  ASSERT_TRUE(panel_contents->NeedToFireBeforeUnloadOrUnloadEvents())
      << "the panel has no handler to skip, so this proves nothing";

  content::WebContentsDestroyedWatcher panel_destroyed(panel_contents);
  ui_test_utils::BrowserDestroyedObserver browser_destroyed(browser());

  normal_contents->Close();

  panel_destroyed.Wait();
  browser_destroyed.Wait();
  EXPECT_EQ(1u, GlobalBrowserCollection::GetInstance()->GetSize());
}

// prefs::kPinnedTabs is a second, independent restore path: PinnedTabService
// snapshots the live tab strips from chrome::OnClosingAllBrowsers(true), which
// fires at the very start of a quit - long before the hooks that
// WebPanelIsNotRestoredAfterShutdown covers get to close the panel. That pref
// is only replayed when the startup pref is *not* LAST, which is why these
// tests can't use WebPanelSessionRestoreBrowserTest: it would make
// GetPinnedTabsForState() discard the pref unread.
class WebPanelPinnedTabPrefBrowserTest : public WebPanelBrowserTest {
 protected:
  // Writing the startup pref here only takes effect for the *next* launch,
  // since the main run restores before SetUpOnMainThread(). That is what makes
  // it load-bearing: the PRE_ run persists DEFAULT for the main run to launch
  // with.
  void SetUpOnMainThread() override {
    WebPanelBrowserTest::SetUpOnMainThread();
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(),
        SessionStartupPref(SessionStartupPref::DEFAULT));
  }

  bool PinnedTabsPrefHasURL(const GURL& url) {
    return testing::Value(
        browser()->GetProfile()->GetPrefs()->GetList(prefs::kPinnedTabs),
        testing::Contains(
            base::test::DictionaryHasValue("url", base::Value(url.spec()))));
  }

  bool HasTabWithURL(const GURL& url) {
    for (int i = 0; i < tab_model()->count(); ++i) {
      if (tab_model()->GetWebContentsAt(i)->GetVisibleURL() == url) {
        return true;
      }
    }
    return false;
  }
};

IN_PROC_BROWSER_TEST_F(WebPanelPinnedTabPrefBrowserTest,
                       PRE_WebPanelIsNotRestoredAsPinnedTab) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kRegularTabURL)));
  ASSERT_FALSE(web_panel_controller()->HasOpenPanel());

  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());

  const GURL panel_url(kTestWebPanelURL);
  service->AddItem(SidebarItem::CreateWebPanelItem(panel_url, u"title"));
  controller()->OnItemPressed(model()->GetAllSidebarItems().size() - 1);

  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());
  ASSERT_TRUE(tab_model()->GetTabAtIndex(0)->IsPinned());
  auto* panel_contents = tab_model()->GetTabAtIndex(0)->GetContents();
  ASSERT_EQ(panel_contents, web_panel_controller()->panel_contents());

  // A pinned tab the user really did pin, which must survive the filtering that
  // drops the panel. It also keeps the main test honest: if the pinned tab
  // restore path were not running at all, the panel's absence there would prove
  // nothing.
  auto* user_pinned_contents = chrome::AddAndReturnTabAt(
      browser(), GURL(kUserPinnedTabURL), 1, false, std::nullopt, true);
  ASSERT_TRUE(content::WaitForLoadStop(user_pinned_contents));

  // EncodePinnedTabs() skips tabs with no committed entry, so without this the
  // pref would stay clean for the wrong reason. The load fails - there is no
  // network - but the error page still commits the panel URL.
  content::WaitForLoadStopWithoutSuccessCheck(panel_contents);
  ASSERT_EQ(panel_url, panel_contents->GetLastCommittedURL());

  // The pref is written by the fixture's teardown, which quits via
  // chrome::AttemptExit() - the path under test. Don't snapshot it here.
}

IN_PROC_BROWSER_TEST_F(WebPanelPinnedTabPrefBrowserTest,
                       WebPanelIsNotRestoredAsPinnedTab) {
  EXPECT_TRUE(PinnedTabsPrefHasURL(GURL(kUserPinnedTabURL)))
      << "the user's own pinned tab should still be persisted";
  EXPECT_FALSE(PinnedTabsPrefHasURL(GURL(kTestWebPanelURL)))
      << "the web panel was persisted as one of the user's pinned tabs";

  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return HasTabWithURL(GURL(kUserPinnedTabURL)); }));

  EXPECT_EQ(1, tab_model()->IndexOfFirstNonPinnedTab())
      << "only the user's own pinned tab should have been restored as pinned";
  EXPECT_FALSE(HasTabWithURL(GURL(kTestWebPanelURL)))
      << "the web panel was relaunched as a pinned tab";
}

// Drives the panel's open/close motion by hand so it can be observed part-way
// through, instead of only at its endpoints.
class WebPanelAnimationBrowserTest : public WebPanelBrowserTest {
 public:
  void SetUpOnMainThread() override {
    WebPanelBrowserTest::SetUpOnMainThread();

    // SidebarBrowserTest force-disables rich animations, and
    // SetRichAnimationRenderMode() silently does nothing while another force
    // is in effect, so the base scoper has to be dropped first.
    animation_resetter_.reset();
    animation_mode_ = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
    CHECK(animation_mode_);

    // Constructing the test API pauses the container's runner, so the motion
    // only advances when a test says so. The group's data is created on
    // demand, so this works before the panel has ever been opened.
    animation_container_ = base::MakeRefCounted<gfx::AnimationContainer>();
    animation_controller()->SetAnimationContainerForTesting(
        WebPanelAnimations::kWebPanel, animation_container_.get());
    animation_test_api_.emplace(animation_container_.get());

    // To prevent item added bubble launching. Unlike the rest of the suite
    // this fixture force-enables rich animations, so the bubble's own fade
    // would actually run here alongside the paused container. Its widget is
    // also tracked by a single observation slot in SidebarItemsContentsView,
    // so a test adding two items would trip that while the first is still up.
    browser()->GetProfile()->GetPrefs()->SetInteger(
        kSidebarItemAddedFeedbackBubbleShowCount, 3);
  }

  void TearDownOnMainThread() override {
    TearDownAnimationDriver();
    WebPanelBrowserTest::TearDownOnMainThread();
  }

 protected:
  // The test API holds a raw pointer into the container, and the container is
  // referenced by the window's animation controller, so tests that close the
  // window themselves have to drop both first.
  void TearDownAnimationDriver() {
    animation_test_api_.reset();
    animation_container_.reset();
  }

  // Swaps the fixture's forced-on rich animations for forced-off. Only one
  // force can be in effect at a time - a nested call is silently ignored - so
  // the fixture's scoper has to be dropped first.
  void ForceReducedMotion() {
    animation_mode_.reset();
    animation_mode_ = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
    CHECK(animation_mode_);
  }

  BrowserAnimationController* animation_controller() {
    return BrowserAnimationController::From(browser());
  }

  void AdvanceAnimation(base::TimeDelta delta) {
    animation_test_api_->IncrementTime(delta);
  }

  // Runs the current motion to its end.
  void FinishAnimation() { AdvanceAnimation(base::Seconds(1)); }

  bool IsPanelAnimating() {
    return animation_controller()->IsAnimating(WebPanelAnimations::kWebPanel);
  }

  std::optional<double> PanelWidthValue() {
    return animation_controller()->GetCurrentValue(
        WebPanelAnimations::kWebPanel, WebPanelAnimations::kPanelWidth);
  }

  // The width the strip actually occupies on screen, as opposed to the stored
  // target width. Zero while the panel is hidden: the layout proposes a
  // zero-width rect for it, and ApplyLayout() skips empty bounds, so the
  // container keeps whatever width it last had.
  int LaidOutPanelWidth() {
    auto* container = GetBraveMultiContentsView()
                          ->GetWebPanelContainerForTesting();  // IN-TEST
    return container && container->GetVisible() ? container->width() : 0;
  }

  int LaidOutContentsWidth() {
    return GetBraveMultiContentsView()
        ->GetActiveContentsContainerView()
        ->width();
  }

  // The panel, its resize area and the contents must always tile the host
  // exactly, on every frame of the animation.
  void ExpectStripTilesHost(const base::Location& location = FROM_HERE) {
    SCOPED_TRACE(location.ToString());
    auto* multi_contents_view = GetBraveMultiContentsView();
    auto* resize_area =
        multi_contents_view->web_panel_resize_area_for_testing();  // IN-TEST
    EXPECT_EQ(
        multi_contents_view->width(),
        LaidOutPanelWidth() + resize_area->width() + LaidOutContentsWidth());
  }

 private:
  gfx::AnimationTestApi::RenderModeResetter animation_mode_;
  scoped_refptr<gfx::AnimationContainer> animation_container_;
  std::optional<gfx::AnimationContainerTestApi> animation_test_api_;
};

// The panel is on screen from the first frame, and its strip grows into place
// rather than appearing at full width.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest, OpenGrowsTheStrip) {
  auto* multi_contents_view = GetBraveMultiContentsView();

  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"title"));
  controller()->OnItemPressed(model()->GetAllSidebarItems().size() - 1);

  // Visible immediately, so the panel's web contents starts loading right
  // away rather than waiting for the motion to finish.
  ASSERT_TRUE(multi_contents_view->IsWebPanelVisible());
  ASSERT_TRUE(IsPanelAnimating());

  const int target_width =
      multi_contents_view->web_panel_width_for_testing();  // IN-TEST
  ASSERT_GT(target_width, 0);

  RunScheduledLayouts();
  EXPECT_LT(LaidOutPanelWidth(), target_width)
      << "the panel should not start at its full width";
  ExpectStripTilesHost();

  AdvanceAnimation(base::Milliseconds(175));
  RunScheduledLayouts();
  const int midway_width = LaidOutPanelWidth();
  EXPECT_GT(midway_width, 0);
  EXPECT_LT(midway_width, target_width);
  ExpectStripTilesHost();

  FinishAnimation();
  RunScheduledLayouts();
  EXPECT_FALSE(IsPanelAnimating());
  EXPECT_EQ(target_width, LaidOutPanelWidth());
  ExpectStripTilesHost();
}

// The panel's tab outlives the close motion, so the page stays on screen while
// the strip collapses instead of the panel emptying first.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest, CloseKeepsTabUntilTheEnd) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  FinishAnimation();

  auto* multi_contents_view = GetBraveMultiContentsView();
  const int target_width =
      multi_contents_view->web_panel_width_for_testing();  // IN-TEST
  const int tab_count = tab_model()->count();
  const content::WebContents* panel_contents =
      web_panel_controller()->panel_contents();
  ASSERT_TRUE(panel_contents);

  web_panel_controller()->CloseWebPanel();
  ASSERT_TRUE(IsPanelAnimating());

  // Part-way through, the tab is still in the strip with its contents attached
  // to the still-visible panel.
  AdvanceAnimation(base::Milliseconds(175));
  RunScheduledLayouts();
  EXPECT_TRUE(multi_contents_view->IsWebPanelVisible());
  EXPECT_EQ(panel_contents, web_panel_controller()->panel_contents());
  EXPECT_EQ(tab_count, tab_model()->count());
  EXPECT_LT(LaidOutPanelWidth(), target_width);
  EXPECT_GT(LaidOutPanelWidth(), 0);
  ExpectStripTilesHost();

  // The tab only goes away once the strip has finished collapsing.
  FinishAnimation();
  EXPECT_FALSE(multi_contents_view->IsWebPanelVisible());
  EXPECT_FALSE(web_panel_controller()->HasPanelTab());
  EXPECT_EQ(tab_count - 1, tab_model()->count());

  RunScheduledLayouts();
  EXPECT_EQ(multi_contents_view->width(), LaidOutContentsWidth())
      << "the contents area should have taken the strip's width back";
}

// The mini toolbar's close button collapses the strip just like toggling the
// item does, instead of making the panel vanish in a single frame.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest,
                       CloseButtonCollapsesStrip) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  FinishAnimation();

  auto* multi_contents_view = GetBraveMultiContentsView();
  const int target_width =
      multi_contents_view->web_panel_width_for_testing();  // IN-TEST
  const int tab_count = tab_model()->count();

  RunScheduledLayouts();
  PressWebPanelCloseButton();
  ASSERT_TRUE(IsPanelAnimating());

  AdvanceAnimation(base::Milliseconds(175));
  RunScheduledLayouts();
  EXPECT_TRUE(multi_contents_view->IsWebPanelVisible());
  EXPECT_EQ(tab_count, tab_model()->count());
  EXPECT_LT(LaidOutPanelWidth(), target_width);
  EXPECT_GT(LaidOutPanelWidth(), 0);
  ExpectStripTilesHost();

  FinishAnimation();
  EXPECT_FALSE(multi_contents_view->IsWebPanelVisible());
  EXPECT_FALSE(web_panel_controller()->HasPanelTab());
  EXPECT_EQ(tab_count - 1, tab_model()->count());
}

// Pressing the item again mid-close keeps the same tab and reverses the
// motion, rather than tearing the panel down and building a new one.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest, ReopenMidCloseReverses) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"title"));
  const size_t item_index = model()->GetAllSidebarItems().size() - 1;
  controller()->OnItemPressed(item_index);
  FinishAnimation();

  const content::WebContents* panel_contents =
      web_panel_controller()->panel_contents();
  const int tab_count = tab_model()->count();

  controller()->OnItemPressed(item_index);
  ASSERT_TRUE(IsPanelAnimating());
  AdvanceAnimation(base::Milliseconds(175));
  const auto midway_value = PanelWidthValue();
  ASSERT_TRUE(midway_value.has_value());

  controller()->OnItemPressed(item_index);
  EXPECT_TRUE(web_panel_controller()->HasOpenPanel());
  EXPECT_EQ(panel_contents, web_panel_controller()->panel_contents())
      << "reversing the close should not have recreated the panel's tab";
  EXPECT_EQ(tab_count, tab_model()->count());

  // Picked up from where the close had got to, not restarted from closed.
  const auto reversed_value = PanelWidthValue();
  ASSERT_TRUE(reversed_value.has_value());
  EXPECT_GE(*reversed_value, *midway_value);

  FinishAnimation();
  auto* multi_contents_view = GetBraveMultiContentsView();
  RunScheduledLayouts();
  EXPECT_TRUE(multi_contents_view->IsWebPanelVisible());
  EXPECT_EQ(multi_contents_view->web_panel_width_for_testing(),  // IN-TEST
            LaidOutPanelWidth());
}

// Replacing one panel with another keeps the strip where it is: the width does
// not change, so a collapse and re-expand would just read as a flicker.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest, SwapDoesNotAnimate) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"first"));
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL("https://example.com/"), u"second"));
  const size_t items = model()->GetAllSidebarItems().size();
  controller()->OnItemPressed(items - 2);
  FinishAnimation();

  auto* multi_contents_view = GetBraveMultiContentsView();
  RunScheduledLayouts();
  const int width_before = LaidOutPanelWidth();
  ASSERT_GT(width_before, 0);

  controller()->OnItemPressed(items - 1);
  EXPECT_FALSE(IsPanelAnimating())
      << "swapping panels should not start a motion";
  ASSERT_TRUE(web_panel_controller()->HasOpenPanel());

  RunScheduledLayouts();
  EXPECT_TRUE(multi_contents_view->IsWebPanelVisible());
  EXPECT_EQ(width_before, LaidOutPanelWidth());
  ExpectStripTilesHost();
}

// The side panel and the web panel share the same space, so when one replaces
// the other they have to swap in a single frame. Neither direction animates.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest,
                       SwappingWithSidePanelDoesNotAnimate) {
  auto* panel_ui = SidePanelUI::From(browser());
  // Resolve side panel entries synchronously, so Show() reaches
  // SidePanel::Open() before it returns.
  panel_ui->SetNoDelaysForTesting(true);
  auto* side_panel = GetSidePanel();

  auto* multi_contents_view = GetBraveMultiContentsView();
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"title"));
  const size_t item_index = model()->GetAllSidebarItems().size() - 1;

  // A web panel replacing an open side panel must land at full width at once.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  ASSERT_TRUE(panel_ui->IsSidePanelShowing());

  controller()->OnItemPressed(item_index);
  EXPECT_FALSE(IsPanelAnimating())
      << "the web panel should not animate in over the side panel";
  ASSERT_TRUE(multi_contents_view->IsWebPanelVisible());
  RunScheduledLayouts();
  EXPECT_EQ(multi_contents_view->web_panel_width_for_testing(),  // IN-TEST
            LaidOutPanelWidth());
  ExpectStripTilesHost();

  // And the reverse: a side panel replacing the web panel takes the space back
  // immediately, rather than appearing over a still-collapsing strip.
  panel_ui->Show(SidePanelEntryId::kBookmarks);
  EXPECT_FALSE(IsPanelAnimating())
      << "the web panel should not animate out from under the side panel";
  EXPECT_FALSE(multi_contents_view->IsWebPanelVisible());
  EXPECT_EQ(SidePanel::State::kOpen, side_panel->state());

  // The panel leaves the screen in the same frame, but its tab is closed from
  // a posted task.
  EXPECT_TRUE(base::test::RunUntil(
      [&]() { return !web_panel_controller()->HasPanelTab(); }));

  RunScheduledLayouts();
  EXPECT_EQ(multi_contents_view->width(), LaidOutContentsWidth())
      << "the contents area should have taken the strip's width back";
}

// A side panel opening while the web panel is already animating closed still
// has to take the space in one frame - the half-collapsed panel is on screen.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest,
                       SidePanelOpeningMidCloseFinishesTheCloseAtOnce) {
  auto* panel_ui = SidePanelUI::From(browser());
  panel_ui->SetNoDelaysForTesting(true);

  OpenWebPanel(GURL(kTestWebPanelURL));
  FinishAnimation();

  auto* multi_contents_view = GetBraveMultiContentsView();
  web_panel_controller()->CloseWebPanel();
  ASSERT_TRUE(IsPanelAnimating());
  AdvanceAnimation(base::Milliseconds(175));
  ASSERT_TRUE(web_panel_controller()->HasPanelTab());

  panel_ui->Show(SidePanelEntryId::kBookmarks);
  EXPECT_FALSE(IsPanelAnimating());
  EXPECT_FALSE(multi_contents_view->IsWebPanelVisible());
  EXPECT_EQ(SidePanel::State::kOpen, GetSidePanel()->state())
      << "the side panel should not animate in over the closing web panel";
  EXPECT_TRUE(base::test::RunUntil(
      [&]() { return !web_panel_controller()->HasPanelTab(); }));

  RunScheduledLayouts();
  EXPECT_EQ(multi_contents_view->width(), LaidOutContentsWidth())
      << "the contents area should have taken the strip's width back";
}

// The panel's tab can go away on its own mid-close. The strip has to collapse
// immediately and leave nothing behind that would skew the next open.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest,
                       ExternalTabRemovalMidCloseDoesNotStickTheNextOpen) {
  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"title"));
  const size_t item_index = model()->GetAllSidebarItems().size() - 1;
  controller()->OnItemPressed(item_index);
  FinishAnimation();

  auto* multi_contents_view = GetBraveMultiContentsView();
  const int target_width =
      multi_contents_view->web_panel_width_for_testing();  // IN-TEST

  web_panel_controller()->CloseWebPanel();
  ASSERT_TRUE(IsPanelAnimating());
  AdvanceAnimation(base::Milliseconds(175));

  // The user closes the panel's pinned tab while it is still collapsing.
  ASSERT_EQ(web_panel_controller()->panel_contents(),
            tab_model()->GetTabAtIndex(0)->GetContents());
  tab_model()->GetTabAtIndex(0)->Close();

  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return !multi_contents_view->IsWebPanelVisible(); }));
  EXPECT_FALSE(web_panel_controller()->HasPanelTab());
  RunScheduledLayouts();
  EXPECT_EQ(multi_contents_view->width(), LaidOutContentsWidth())
      << "the contents area should have taken the strip's width back";

  // The abandoned motion must not leave a part-closed width behind, or this
  // open would start part-done - or skip its animation entirely.
  controller()->OnItemPressed(item_index);
  ASSERT_TRUE(IsPanelAnimating());
  RunScheduledLayouts();
  EXPECT_LT(LaidOutPanelWidth(), target_width)
      << "the next open should start from a collapsed strip";

  FinishAnimation();
  RunScheduledLayouts();
  EXPECT_EQ(target_width, LaidOutPanelWidth());
}

// Closing the window while the panel is collapsing has to take the tab with
// it, or it would be restored next launch and trip the controller's teardown
// expectation that no panel tab survives.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest,
                       WindowCloseMidCloseIsSafe) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  FinishAnimation();

  web_panel_controller()->CloseWebPanel();
  ASSERT_TRUE(IsPanelAnimating());
  AdvanceAnimation(base::Milliseconds(175));
  ASSERT_TRUE(web_panel_controller()->HasPanelTab());

  // Keep the browser process alive, so this exercises closing a window rather
  // than shutting the process down.
  ASSERT_TRUE(CreateBrowser(browser()->GetProfile()));

  // The driver's test API points into the container owned by the window's
  // animation controller, so let it go before the window does.
  TearDownAnimationDriver();
  CloseBrowserSynchronously(browser());
}

// With animations off, both directions still complete in one frame - this is
// what keeps the rest of the web panel suite synchronous.
IN_PROC_BROWSER_TEST_F(WebPanelAnimationBrowserTest,
                       ReducedMotionIsSynchronous) {
  ForceReducedMotion();

  auto* multi_contents_view = GetBraveMultiContentsView();

  auto* service = SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  service->AddItem(
      SidebarItem::CreateWebPanelItem(GURL(kTestWebPanelURL), u"title"));
  const size_t item_index = model()->GetAllSidebarItems().size() - 1;

  controller()->OnItemPressed(item_index);
  EXPECT_FALSE(IsPanelAnimating());
  ASSERT_TRUE(multi_contents_view->IsWebPanelVisible());
  RunScheduledLayouts();
  EXPECT_EQ(multi_contents_view->web_panel_width_for_testing(),  // IN-TEST
            LaidOutPanelWidth());

  controller()->OnItemPressed(item_index);
  EXPECT_FALSE(IsPanelAnimating());
  EXPECT_FALSE(multi_contents_view->IsWebPanelVisible());
  EXPECT_FALSE(web_panel_controller()->HasPanelTab());
}

// Covers the rule that the panel's tab must never join a split view. It's a
// plain pinned tab, so upstream offers to split it like any other, and putting
// it in a split is unsafe: AddToNewSplit() holds the TabStripModel re-entrancy
// guard across ShowSplitView(), whose contents attach raises a synchronous
// focus notification that the web panel delegate turns into ActivateTabAt().
class WebPanelSplitViewBrowserTest : public WebPanelBrowserTest {
 public:
  WebPanelSplitViewBrowserTest() = default;
  ~WebPanelSplitViewBrowserTest() override = default;

  // The controller holds pointers into the tab strip, so it can't outlive the
  // browser window.
  void TearDownOnMainThread() override {
    menu_controller_.reset();
    WebPanelBrowserTest::TearDownOnMainThread();
  }

 protected:
  // Builds the tab context menu for `tab_index` the way the tab strip does.
  std::unique_ptr<BraveTabMenuModel> CreateTabMenuModelAt(int tab_index) {
    auto* strip_controller = static_cast<BraveBrowserTabStripController*>(
        BrowserView::GetBrowserViewForBrowser(browser())
            ->horizontal_tab_strip_for_testing()
            ->controller());
    const tabs::TabHandle tab =
        tab_model()->GetTabAtIndex(tab_index)->GetHandle();
    menu_controller_ =
        std::make_unique<TabContextMenuController>(tab, strip_controller);
    return std::make_unique<BraveTabMenuModel>(
        menu_controller_.get(), TabMenuModelDelegate::From(browser()),
        tab_model(), tab);
  }

  static bool HasAnySplitEntry(const BraveTabMenuModel& model) {
    return model.GetIndexOfCommandId(TabStripModel::CommandAddToSplit) ||
           model.GetIndexOfCommandId(
               TabStripModel::CommandSwapWithActiveSplit) ||
           model.GetIndexOfCommandId(TabStripModel::CommandArrangeSplit);
  }

  // Builds the menu for a right-click on a link inside `contents`.
  static std::unique_ptr<TestRenderViewContextMenu> CreateLinkContextMenu(
      content::WebContents* contents) {
    content::ContextMenuParams params;
    params.page_url = contents->GetLastCommittedURL();
    params.frame_url = params.page_url;
    params.link_url = GURL(kLinkURL);
    // The link item group keys off the unfiltered URL, not link_url.
    params.unfiltered_link_url = params.link_url;
    auto menu = std::make_unique<TestRenderViewContextMenu>(
        *contents->GetPrimaryMainFrame(), params);
    menu->Init();
    return menu;
  }

  int PanelIndex() {
    return tab_model()->GetIndexOfWebContents(
        web_panel_controller()->panel_contents());
  }

  // Creates a split, then opens and activates the panel beside it. Shared
  // setup for ClosingEitherSplitTabBehindActivePanelKeepsSurvivor and
  // DetachingSplitBehindActivePanelRefillsMainPane.
  void CreateSplitAndActivatePanel(content::WebContents** main_contents,
                                   content::WebContents** other_contents,
                                   const base::Location& location = FROM_HERE) {
    SCOPED_TRACE(location.ToString());
    chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
    chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                        split_tabs::SplitTabCreatedSource::kTabContextMenu);
    *main_contents = tab_model()->GetActiveWebContents();
    ASSERT_TRUE(tab_model()->GetActiveTab()->IsSplit());

    std::vector<tabs::TabInterface*> split_tabs =
        tab_model()
            ->GetSplitData(tab_model()->GetActiveTab()->GetSplit().value())
            ->ListTabs();
    ASSERT_EQ(2u, split_tabs.size());
    *other_contents = split_tabs[0]->GetContents() == *main_contents
                          ? split_tabs[1]->GetContents()
                          : split_tabs[0]->GetContents();
    ASSERT_NE(*main_contents, *other_contents);

    OpenWebPanel(GURL(kTestWebPanelURL));
    tab_model()->ActivateTabAt(PanelIndex());
    ASSERT_TRUE(IsWebPanelTabActive(browser()));
    ASSERT_TRUE(GetBraveMultiContentsView()->IsInSplitView());
    ASSERT_EQ(
        *main_contents,
        GetBraveMultiContentsView()->GetMainContentsView()->web_contents());
  }

 private:
  std::unique_ptr<TabContextMenuController> menu_controller_;
};

// Right-clicking the panel's own tab offers nothing that would split it.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest, PanelTabHasNoSplitEntry) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  const int panel_index = PanelIndex();
  ASSERT_NE(TabStripModel::kNoTab, panel_index);

  EXPECT_FALSE(HasAnySplitEntry(*CreateTabMenuModelAt(panel_index)));

  // A normal tab is unaffected while the panel is merely open but inactive.
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  EXPECT_TRUE(CreateTabMenuModelAt(tab_model()->active_index())
                  ->GetIndexOfCommandId(TabStripModel::CommandAddToSplit))
      << "splitting ordinary tabs should still be offered";
}

// The second, less obvious path to the same place: CommandAddToSplit pairs the
// clicked tab with the *active* one, so with the panel active, splitting a
// normal tab would pull the panel into the split.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       NoSplitEntryWhilePanelIsActive) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  const int normal_index = tab_model()->active_index();

  tab_model()->ActivateTabAt(PanelIndex());
  ASSERT_TRUE(IsWebPanelTabActive(browser()));

  EXPECT_FALSE(CreateTabMenuModelAt(normal_index)
                   ->GetIndexOfCommandId(TabStripModel::CommandAddToSplit));
}

// The split commands Brave owns are disabled for the same reason.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       SplitCommandsDisabledWhilePanelIsActive) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  ASSERT_TRUE(brave::CanOpenNewSplitTabsWithSideBySide(browser()));

  tab_model()->ActivateTabAt(PanelIndex());
  ASSERT_TRUE(IsWebPanelTabActive(browser()));

  EXPECT_FALSE(brave::CanOpenNewSplitTabsWithSideBySide(browser()));

  // Selecting the panel's tab alongside a normal one must not enable tiling.
  tab_model()->SelectTabAt(tab_model()->count() - 1);
  ASSERT_EQ(2u, tab_model()->selection_model().size());
  EXPECT_FALSE(brave::CanSplitTabsWithSideBySide(browser()));
}

// IDC_NEW_SPLIT_TAB splits the active tab. Its enabled state is upstream's, so
// the refusal is at execute time - the accelerator must simply do nothing.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       NewSplitTabCommandIsRefusedWhilePanelIsActive) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);

  tab_model()->ActivateTabAt(PanelIndex());
  ASSERT_TRUE(IsWebPanelTabActive(browser()));
  const int count_before = tab_model()->count();

  chrome::ExecuteCommand(browser(), IDC_NEW_SPLIT_TAB);

  EXPECT_EQ(count_before, tab_model()->count())
      << "IDC_NEW_SPLIT_TAB created a split while the panel was active";
  EXPECT_FALSE(tab_model()->GetTabAtIndex(PanelIndex())->IsSplit());
}

// The command-level refusal only covers the IDC_NEW_SPLIT_TAB accelerator.
// chrome::NewSplitTab() itself refuses too, which covers every other caller
// (toolbar button, WebUI control, tab context menu, etc.), and keeps working
// normally once a regular tab is active again.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       NewSplitTabRefusedWhilePanelIsActive) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  const int normal_index = tab_model()->active_index();

  tab_model()->ActivateTabAt(PanelIndex());
  ASSERT_TRUE(IsWebPanelTabActive(browser()));
  const int count_before = tab_model()->count();

  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);

  EXPECT_EQ(count_before, tab_model()->count())
      << "NewSplitTab() created a split while the panel was active";
  EXPECT_FALSE(tab_model()->GetTabAtIndex(PanelIndex())->IsSplit());

  tab_model()->ActivateTabAt(normal_index);
  ASSERT_FALSE(IsWebPanelTabActive(browser()));

  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);

  EXPECT_EQ(count_before + 1, tab_model()->count());
  EXPECT_TRUE(tab_model()->GetActiveTab()->IsSplit());
}

// Rearranging an existing split doesn't add a tab, so it has to keep working
// while the panel is open and active beside it.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       ArrangeSplitStillOfferedWhilePanelIsActive) {
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  // Opening the panel inserts a pinned tab at index 0, so hold the contents
  // and resolve its index again afterwards.
  content::WebContents* split_contents = tab_model()->GetActiveWebContents();
  ASSERT_TRUE(tab_model()->GetActiveTab()->IsSplit());

  OpenWebPanel(GURL(kTestWebPanelURL));
  tab_model()->ActivateTabAt(PanelIndex());
  ASSERT_TRUE(IsWebPanelTabActive(browser()));

  const int split_index = tab_model()->GetIndexOfWebContents(split_contents);
  ASSERT_NE(TabStripModel::kNoTab, split_index);
  EXPECT_TRUE(CreateTabMenuModelAt(split_index)
                  ->GetIndexOfCommandId(TabStripModel::CommandArrangeSplit));
}

// Closing either half of the split while the panel is active must still
// collapse the split onto the survivor. Upstream's OnSplitTabChanged() can't
// tell on its own, since GetActiveContentsView() is redirected to the panel;
// closing the main half additionally requires OnTabWillBeRemoved() to swap
// which half is main first, or the split would collapse onto the half being
// destroyed instead.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       ClosingEitherSplitTabBehindActivePanelKeepsSurvivor) {
  // Avoid the "item added" feedback bubble interfering with the test.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      kSidebarItemAddedFeedbackBubbleShowCount, 3);

  for (const bool close_main : {false, true}) {
    SCOPED_TRACE(close_main ? "closing main half" : "closing inactive half");

    content::WebContents* main_contents = nullptr;
    content::WebContents* other_contents = nullptr;
    ASSERT_NO_FATAL_FAILURE(
        CreateSplitAndActivatePanel(&main_contents, &other_contents));

    content::WebContents* closing_contents =
        close_main ? main_contents : other_contents;
    content::WebContents* surviving_contents =
        close_main ? other_contents : main_contents;

    content::WebContentsDestroyedWatcher destroyed_watcher(closing_contents);
    closing_contents->Close();
    destroyed_watcher.Wait();

    EXPECT_FALSE(GetBraveMultiContentsView()->IsInSplitView());
    EXPECT_EQ(
        surviving_contents,
        GetBraveMultiContentsView()->GetMainContentsView()->web_contents());
    EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
    EXPECT_TRUE(IsWebPanelTabActive(browser()));
    web_panel_controller()->CloseWebPanel();
  }
}

// Dragging a split out takes both halves at once, as one collection, so the
// pane the split occupied has to fall back to a tab outside it - not to the
// other half, which is leaving too, and not to the panel.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       DetachingSplitBehindActivePanelRefillsMainPane) {
  auto* browser2 = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(browser2);

  // The only tab that will be left outside the split, so the only thing the
  // main pane can fall back to.
  auto* survivor = tab_model()->GetWebContentsAt(0);

  content::WebContents* main_contents = nullptr;
  content::WebContents* other_contents = nullptr;
  ASSERT_NO_FATAL_FAILURE(
      CreateSplitAndActivatePanel(&main_contents, &other_contents));
  ASSERT_NE(survivor, main_contents);
  ASSERT_NE(survivor, other_contents);

  // Mouse-down on the dragged half activates it, then
  // TabDragController::Detach() re-adds the pre-drag active tab - the panel -
  // to the selection. Both halves are already selected, since a split is
  // selected as a unit. See DetachingTabBehindActivePanelRefillsMainPane.
  const int main_index = tab_model()->GetIndexOfWebContents(main_contents);
  tab_model()->ActivateTabAt(main_index);
  ASSERT_FALSE(IsWebPanelTabActive(browser()));

  ui::ListSelectionModel selection;
  selection.AddIndexToSelection(static_cast<size_t>(PanelIndex()));
  selection.AddIndexToSelection(static_cast<size_t>(main_index));
  selection.AddIndexToSelection(
      static_cast<size_t>(tab_model()->GetIndexOfWebContents(other_contents)));
  selection.set_active(static_cast<size_t>(main_index));
  selection.set_anchor(static_cast<size_t>(main_index));
  tab_model()->SetSelectionFromModel(selection);
  ASSERT_EQ(main_contents, tab_model()->GetActiveWebContents());

  auto detached_split = tab_model()->DetachSplitTabForInsertion(
      tab_model()->GetActiveTab()->GetSplit().value());
  browser2->tab_strip_model()->InsertDetachedSplitTabAt(
      std::move(detached_split), 0, /*pinned=*/false);

  EXPECT_FALSE(GetBraveMultiContentsView()->IsInSplitView());
  EXPECT_EQ(survivor,
            GetBraveMultiContentsView()->GetMainContentsView()->web_contents());
  EXPECT_TRUE(GetBraveMultiContentsView()->IsWebPanelVisible());
  EXPECT_TRUE(IsWebPanelTabActive(browser()));
}

// The third command upstream can offer on the panel's tab. With a split
// active, right-clicking a tab outside it offers to swap that tab into the
// split, which would put the panel in one.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       PanelTabHasNoSwapWithActiveSplitEntry) {
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  ASSERT_TRUE(tab_model()->GetActiveTab()->IsSplit());

  // A tab outside the split, to establish that the swap is offered here at all.
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/false);
  content::WebContents* outside_contents =
      tab_model()->GetWebContentsAt(tab_model()->count() - 1);

  OpenWebPanel(GURL(kTestWebPanelURL));
  ASSERT_TRUE(tab_model()->GetActiveTab()->IsSplit())
      << "opening the panel shouldn't change the active tab";

  const int outside_index =
      tab_model()->GetIndexOfWebContents(outside_contents);
  ASSERT_NE(TabStripModel::kNoTab, outside_index);
  ASSERT_TRUE(
      CreateTabMenuModelAt(outside_index)
          ->GetIndexOfCommandId(TabStripModel::CommandSwapWithActiveSplit));

  EXPECT_FALSE(HasAnySplitEntry(*CreateTabMenuModelAt(PanelIndex())));
}

// The link context menu's "Open link in split view" pairs the new tab with the
// active one, so it has to go while the panel is active. Right-clicking inside
// the panel while a normal tab is active is fine: that splits the normal tab.
IN_PROC_BROWSER_TEST_F(WebPanelSplitViewBrowserTest,
                       LinkContextMenuHasNoSplitViewItemWhilePanelIsActive) {
  OpenWebPanel(GURL(kTestWebPanelURL));
  chrome::AddTabAt(browser(), GURL(kRegularTabURL), -1, /*foreground=*/true);
  ASSERT_FALSE(IsWebPanelTabActive(browser()));

  content::WebContents* panel_contents =
      tab_model()->GetWebContentsAt(PanelIndex());
  EXPECT_TRUE(CreateLinkContextMenu(panel_contents)
                  ->IsItemPresent(IDC_CONTENT_CONTEXT_OPENLINKSPLITVIEW));

  tab_model()->ActivateTabAt(PanelIndex());
  ASSERT_TRUE(IsWebPanelTabActive(browser()));

  EXPECT_FALSE(CreateLinkContextMenu(panel_contents)
                   ->IsItemPresent(IDC_CONTENT_CONTEXT_OPENLINKSPLITVIEW));
}

}  // namespace sidebar
