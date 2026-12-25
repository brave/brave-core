/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <memory>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/playlist/playlist_service_factory.h"
#include "brave/browser/ui/views/location_bar/brave_location_bar_view.h"
#include "brave/browser/ui/views/playlist/playlist_add_bubble_view.h"
#include "brave/browser/ui/views/playlist/playlist_bubble_view.h"
#include "brave/browser/ui/views/playlist/playlist_bubbles_controller.h"
#include "brave/browser/ui/views/side_panel/playlist/playlist_side_panel_coordinator.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/playlist/content/browser/media_detector_component_manager.h"
#include "brave/components/playlist/content/browser/playlist_constants.h"
#include "brave/components/playlist/content/browser/playlist_media_handler.h"
#include "brave/components/playlist/content/browser/playlist_service.h"
#include "brave/components/playlist/content/browser/playlist_tab_helper.h"
#include "brave/components/playlist/core/common/features.h"
#include "brave/components/playlist/core/common/mojom/playlist.mojom.h"
#include "brave/components/playlist/core/common/pref_names.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_source.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/page_action/page_action_view.h"
#include "chrome/browser/ui/views/page_action/test_support/page_action_test_accessor.h"
#include "chrome/browser/ui/views/tabs/tab.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/dns/mock_host_resolver.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/page_transition_types.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/view_utils.h"

#if BUILDFLAG(ENABLE_SIDEBAR)
#include "brave/browser/ui/sidebar/sidebar_service_factory.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

namespace playlist {
class PlaylistBrowserTest : public PlatformBrowserTest {
 public:
  PlaylistBrowserTest() {
    scoped_feature_list_.InitAndEnableFeature(playlist::features::kPlaylist);
  }
  ~PlaylistBrowserTest() override = default;

  auto* https_server() { return https_server_.get(); }

  GURL GetURL(const std::string& path) { return https_server()->GetURL(path); }

  content::WebContents* GetActiveWebContents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  page_actions::PageActionTestAccessor GetPlaylistIcon() {
    return page_actions::PageActionTestAccessor(browser(),
                                                kActionShowPlaylistPageAction);
  }

  PlaylistBubbleView* GetBubble() {
    auto* web_contents = GetActiveWebContents();
    if (!web_contents) {
      return nullptr;
    }

    auto* controller = PlaylistBubblesController::FromWebContents(web_contents);
    return controller ? controller->GetBubble() : nullptr;
  }

  void WaitUntil(base::RepeatingCallback<bool()> condition) {
    if (condition.Run()) {
      return;
    }

    base::RepeatingTimer scheduler;
    scheduler.Start(FROM_HERE, base::Milliseconds(100),
                    base::BindLambdaForTesting([this, &condition] {
                      if (condition.Run()) {
                        run_loop_->Quit();
                      }
                    }));
    Run();
  }

  void Run() {
    run_loop_ = std::make_unique<base::RunLoop>();
    run_loop_->Run();
  }

  playlist::PlaylistService* GetService() {
    return playlist::PlaylistServiceFactory::GetForBrowserContext(
        browser()->GetProfile());
  }

  void ActivatePlaylistSidePanel() {
    auto* side_panel_ui = SidePanelUI::From(browser());
    ASSERT_TRUE(side_panel_ui);
    side_panel_ui->Show(SidePanelEntryId::kPlaylist);
  }

  content::WebContents* GetPlaylistWebContents() {
    content::WebContents* contents = nullptr;

    // Wrap routine with lambda as ASSERT_FOO has return type internally.
    ([&]() {
      auto* coordinator = PlaylistSidePanelCoordinator::From(browser());
      ASSERT_TRUE(coordinator);

      auto* contents_wrapper = coordinator->contents_wrapper();
      ASSERT_TRUE(contents_wrapper);

      contents = contents_wrapper->web_contents();
      ASSERT_TRUE(contents);
    })();

    return contents;
  }

  virtual void SetUpHTTPSServer() {
    base::FilePath test_data_dir;
    ASSERT_TRUE(base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir));

    https_server_ = std::make_unique<net::EmbeddedTestServer>(
        net::test_server::EmbeddedTestServer::TYPE_HTTPS);

    https_server_->ServeFilesFromDirectory(test_data_dir);
    ASSERT_TRUE(https_server_->Start());
  }

  // PlatformBrowserTest:
  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();

    host_resolver()->AddRule("*", "127.0.0.1");
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    SetUpHTTPSServer();

    auto* service = GetService();
    ASSERT_TRUE(service);
    service->SetUpForTesting();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    PlatformBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    PlatformBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    PlatformBrowserTest::TearDownInProcessBrowserTestFixture();
  }

 protected:
  std::unique_ptr<net::EmbeddedTestServer> https_server_;

 private:
  std::unique_ptr<base::RunLoop> run_loop_;

  base::test::ScopedFeatureList scoped_feature_list_;

  content::ContentMockCertVerifier mock_cert_verifier_;
};

// Check toggling playlist panel while playing doesn't make crash.
IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, PanelToggleTestWhilePlaying) {
  auto* panel_ui = SidePanelUI::From(browser());

  // Open playlist panel.
  panel_ui->Show(SidePanelEntryId::kPlaylist);
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return panel_ui->IsSidePanelShowing(); }));
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return panel_ui->IsSidePanelShowing(); }));

  auto* coordinator = PlaylistSidePanelCoordinator::From(browser());
  ASSERT_TRUE(coordinator);
  coordinator->is_audible_for_testing_ = true;

  // Close playlist panel check cached instances are still live.
  panel_ui->Close();
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !panel_ui->IsSidePanelShowing(); }));
  EXPECT_TRUE(coordinator->contents_wrapper_);

  // Re-open playlist panel.
  panel_ui->Show(SidePanelEntryId::kPlaylist);
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return panel_ui->IsSidePanelShowing(); }));

  // Not audible. Check cached webview/contents are destroyed.
  coordinator->is_audible_for_testing_ = false;

  // Close playlist panel. Check cached instances are all freed.
  panel_ui->Close();
  ASSERT_TRUE(
      base::test::RunUntil([&]() { return !panel_ui->IsSidePanelShowing(); }));
  EXPECT_FALSE(coordinator->contents_wrapper_);
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, ShowPlaylistBubbleCommand) {
  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(),
                                     GetURL("/playlist/site_with_video.html")));

  auto playlist_icon = GetPlaylistIcon();
  WaitUntil(
      base::BindLambdaForTesting([&]() { return playlist_icon.GetVisible(); }));

  chrome::BrowserCommandController::From(browser())->ExecuteCommand(
      IDC_SHOW_PLAYLIST_BUBBLE);
  WaitUntil(base::BindLambdaForTesting([&]() { return !!GetBubble(); }));
  EXPECT_TRUE(views::IsViewClass<PlaylistAddBubbleView>(GetBubble()));
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, AddItemsToList) {
  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(),
                                     GetURL("/playlist/site_with_video.html")));

  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* location_bar_view = views::AsViewClass<BraveLocationBarView>(
      browser_view->GetLocationBarView());
  auto playlist_icon = GetPlaylistIcon();
  // Checks if the page action icon shows up on a site with videos.
  WaitUntil(
      base::BindLambdaForTesting([&]() { return playlist_icon.GetVisible(); }));

  // The test page is simple video url. So we expect it to be found without
  // necessity of extracting media from background web contents.
  auto* tab_helper = playlist::PlaylistTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(tab_helper);
  ASSERT_EQ(tab_helper->found_items().size(), 1u);
  ASSERT_FALSE(tab_helper->found_items()[0]->is_blob_from_media_source);

  // Show up bubble and add all found items.
  location_bar_view->ShowPlaylistBubble();
  PlaylistBubbleView* action_bubble = nullptr;
  WaitUntil(base::BindLambdaForTesting([&]() {
    action_bubble = GetBubble();
    return !!action_bubble;
  }));

  auto* add_bubble = views::AsViewClass<PlaylistAddBubbleView>(action_bubble);
  ASSERT_TRUE(add_bubble);
  // As we don't have to extract media from background web contents, spinner
  // shouldn't appear and items should be visible right away.
  EXPECT_FALSE(add_bubble->loading_spinner_->GetVisible());
  EXPECT_TRUE(add_bubble->scroll_view_->GetVisible());
  auto selected_items = add_bubble->list_view_->GetSelected();
  EXPECT_EQ(selected_items.size(), tab_helper->found_items().size());
  ASSERT_EQ(selected_items.size(), 1u);
  EXPECT_EQ(selected_items.front()->media_source,
            tab_helper->found_items().front()->media_source);

  action_bubble->Accept();

  // Checks if the added items are shown on playlist web ui.
  ASSERT_NO_FATAL_FAILURE(ActivatePlaylistSidePanel());
  auto* playlist_web_contents = GetPlaylistWebContents();
  ASSERT_TRUE(playlist_web_contents);
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !playlist_web_contents->IsLoading(); }));

  ASSERT_TRUE(content::ExecJs(
      playlist_web_contents,
      "document.querySelector(`[class^='PlaylistCard']`).click();"));

  WaitUntil(base::BindLambdaForTesting([&]() {
    return content::EvalJs(
               playlist_web_contents,
               "!!document.querySelector(`[class^='PlaylistItemContainer']`);")
        .ExtractBool();
  }));
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, DISABLED_RemoveItemFromList) {
  // TODO(sko) Test the actual UI, once the spec and the implementation for it
  // are done https://github.com/brave/brave-browser/issues/25829.
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, DISABLED_ThumbnailFailed) {
  // TODO(sko) Test the actual UI, once the spec and the implementation for it
  // are done https://github.com/brave/brave-browser/issues/25829.
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, DISABLED_MediaDownloadFailed) {
  // TODO(sko) Test the actual UI, once the spec and the implementation for it
  // are done https://github.com/brave/brave-browser/issues/25829.
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, DISABLED_ApiFunctions) {
  // TODO(sko) Test the actual UI, once the spec and the implementation for it
  // are done https://github.com/brave/brave-browser/issues/25829.
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, DISABLED_CreateAndRemovePlaylist) {
  // TODO(sko) Test the actual UI, once the spec and the implementation for it
  // are done https://github.com/brave/brave-browser/issues/25829.
}

// Discarding a tab replaces its contents, which the tab helper follows and
// detects the media of.
IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, FollowsDiscardedContents) {
  TabStripModel* const tab_strip_model = browser()->tab_strip_model();
  tabs::TabInterface* const tab = tab_strip_model->GetActiveTab();
  auto* const tab_helper = playlist::PlaylistTabHelper::From(tab);
  ASSERT_TRUE(tab_helper);

  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  auto* const lifecycle_unit =
      resource_coordinator::TabLifecycleUnitSource::GetTabLifecycleUnitExternal(
          tab->GetContents());
  ASSERT_TRUE(lifecycle_unit);
  ASSERT_TRUE(
      lifecycle_unit->DiscardTab(::mojom::LifecycleUnitDiscardReason::URGENT));

  EXPECT_EQ(playlist::PlaylistTabHelper::From(tab), tab_helper);
  EXPECT_EQ(&tab_helper->GetWebContents(), tab->GetContents());
  EXPECT_TRUE(tab_helper->found_items().empty());
  EXPECT_TRUE(
      playlist::PlaylistMediaHandler::FromWebContents(tab->GetContents()));
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, RemoveAndRestoreLocalData) {
  // TODO(sko) Test the actual UI, once the spec and the implementation for it
  // are done https://github.com/brave/brave-browser/issues/25829.
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, DISABLED_PlayWithoutLocalCache) {
  // TODO(sko) This test is disabled for now. We haven't decide what the UI or
  // flow should be for this action.
  // Create an item and wait for it to be cached.
  ASSERT_TRUE(content::NavigateToURL(
      GetActiveWebContents(),
      https_server()->GetURL("test.googlevideo.com",
                             "/playlist/site_with_video.html")));

  ActivatePlaylistSidePanel();
  auto* playlist_web_contents = GetPlaylistWebContents();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return !playlist_web_contents->IsLoading(); }));

  ASSERT_TRUE(content::ExecJs(
      playlist_web_contents,
      "document.querySelector('#download-from-active-tab-btn').click();"));

  WaitUntil(base::BindLambdaForTesting([&]() {
    auto result = content::EvalJs(playlist_web_contents,
                                  R"-js(
          const item = document.querySelector(`[class^='PlaylistItemContainer']`);
          item && item.parentElement.parentElement
              .querySelector('.playlist-item-cached-state')
              .textContent == 'Cached';
        )-js");

    return !result.is_bool() && result.ExtractBool();
  }));

  // Remove cache
  ASSERT_TRUE(content::ExecJs(playlist_web_contents,
                              R"-js(
          const item = document.querySelector(`[class^='PlaylistItemContainer']`);
          item.parentElement.parentElement
              .querySelector('.playlist-item-cache-btn').click();
        )-js"));
  WaitUntil(base::BindLambdaForTesting([&]() {
    auto result = content::EvalJs(playlist_web_contents,
                                  R"-js(
          const item = document.querySelector(`[class^='PlaylistItemContainer']`);
          item && item.parentElement.parentElement
              .querySelector('.playlist-item-cached-state')
              .textContent != 'Cached';
       )-js");

    return !result.is_bool() && result.ExtractBool();
  }));

  // Try playing the item
  ASSERT_TRUE(content::ExecJs(playlist_web_contents,
                              R"-js(
          document.querySelector(`[class^='StyledThumbnail'], [class^='DefaultThumbnail']`).click();
        )-js"));

  WaitUntil(base::BindLambdaForTesting([&]() {
    return content::EvalJs(playlist_web_contents,
                           R"-js(
          document.querySelector(`#player`)
          .getAttribute('data-playing') === 'true';
        )-js")
        .ExtractBool();
  }));
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, UIHiddenWhenDisabled) {
#if BUILDFLAG(ENABLE_SIDEBAR)
  auto* sidebar_service =
      sidebar::SidebarServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(sidebar_service);
#endif  // BUILDFLAG(ENABLE_SIDEBAR)
  auto* prefs = browser()->GetProfile()->GetPrefs();

  prefs->SetBoolean(playlist::kPlaylistEnabledPref, false);

#if BUILDFLAG(ENABLE_SIDEBAR)
  const auto visible_items = sidebar_service->items();
  const auto playlist_iter = std::ranges::find(
      visible_items, sidebar::SidebarItem::BuiltInItemType::kPlaylist,
      &sidebar::SidebarItem::built_in_item_type);
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(),
                                     GetURL("/playlist/site_with_video.html")));
  base::RunLoop run_loop;
  base::OneShotTimer timer;
  timer.Start(FROM_HERE, base::Milliseconds(500), run_loop.QuitClosure());
  run_loop.Run();

  auto playlist_icon = GetPlaylistIcon();
  EXPECT_FALSE(playlist_icon.GetVisible());

#if BUILDFLAG(ENABLE_SIDEBAR)
  EXPECT_EQ(playlist_iter, visible_items.end())
      << "Playlist item should not be visible when disabled";
#endif  // BUILDFLAG(ENABLE_SIDEBAR)
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTest, PlaylistTabHelper) {
  auto* playlist_tab_helper = playlist::PlaylistTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(playlist_tab_helper);
  EXPECT_TRUE(playlist_tab_helper->found_items().empty());

  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(),
                                     GetURL("/playlist/site_with_video.html")));

  WaitUntil(base::BindLambdaForTesting(
      [&]() { return playlist_tab_helper->found_items().size() > 0; }));

  ASSERT_TRUE(content::NavigateToURL(
      GetActiveWebContents(), GetURL("/playlist/site_without_video.html")));
  // items should be cleared right away.
  EXPECT_TRUE(playlist_tab_helper->found_items().empty());

  // 'Back' should be observed
  chrome::BrowserCommandController::From(browser())->ExecuteCommand(IDC_BACK);
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return playlist_tab_helper->found_items().size() > 0; }));

  // Newly added items should be observed
  std::vector<playlist::mojom::PlaylistItemPtr> items_to_add;
  items_to_add.push_back(playlist_tab_helper->found_items().front()->Clone());
  GetService()->AddMediaFiles(std::move(items_to_add),
                              playlist::kDefaultPlaylistID,
                              /* can_cache= */ false, base::DoNothing());
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return playlist_tab_helper->saved_items().size() > 0; }));

  // Removed items should be observed
  GetService()->ResetAll();
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return playlist_tab_helper->saved_items().size() == 0; }));

  // 'Forward' should be observed
  chrome::BrowserCommandController::From(browser())->ExecuteCommand(
      IDC_FORWARD);
  WaitUntil(base::BindLambdaForTesting(
      [&]() { return playlist_tab_helper->found_items().size() == 0; }));
}

class PlaylistBrowserTestWithSitesUsingMediaSource
    : public PlaylistBrowserTest {
 public:
  void SetHTMLContents(const std::string& contents) { contents_ = contents; }

  // PlaylistBrowserTest:
  void SetUpHTTPSServer() override {
    https_server_ = std::make_unique<net::EmbeddedTestServer>(
        net::test_server::EmbeddedTestServer::TYPE_HTTPS);
    https_server_->RegisterRequestHandler(base::BindRepeating(
        &PlaylistBrowserTestWithSitesUsingMediaSource::Serve,
        base::Unretained(this)));
    ASSERT_TRUE(https_server_->Start());
  }

 private:
  std::unique_ptr<net::test_server::HttpResponse> Serve(
      const net::test_server::HttpRequest& request) {
    GURL absolute_url = https_server_->GetURL(request.relative_url);
    auto response = std::make_unique<net::test_server::BasicHttpResponse>();
    response->set_code(net::HTTP_OK);
    response->set_content(contents_);
    response->set_content_type("text/html; charset=utf-8");
    return response;
  }

  std::string contents_;
};

IN_PROC_BROWSER_TEST_F(
    PlaylistBrowserTestWithSitesUsingMediaSource,
    MediaShouldBeExtractedFromBackground_SucceedInExtracting) {
  SetHTMLContents(R"html(
        <html>
        <meta property="og:image" content="/img.jpg">
        <body>
          <video id="vid"/>
        </body>
        <script>
          if (window.MediaSource) {
            const videoElement = document.querySelector('#vid');
            videoElement.src = URL.createObjectURL(new MediaSource());
          } else {
            const videoElement = document.querySelector('#vid');
            videoElement.src = '/test.mp4';
          }
        </script>
        </html>
      )html");

  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* location_bar_view = views::AsViewClass<BraveLocationBarView>(
      browser_view->GetLocationBarView());
  auto playlist_icon = GetPlaylistIcon();
  auto* playlist_tab_helper = playlist::PlaylistTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(playlist_tab_helper);

  EXPECT_FALSE(playlist_icon.GetVisible());
  const GURL url = https_server()->GetURL("www.youtube.com", "/watch?v=12345");
  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(), url));
  WaitUntil(
      base::BindLambdaForTesting([&] { return playlist_icon.GetVisible(); }));

  ASSERT_EQ(playlist_tab_helper->found_items().size(), 1u);
  EXPECT_TRUE(playlist_tab_helper->found_items()[0]->is_blob_from_media_source);

  location_bar_view->ShowPlaylistBubble();
  auto* add_bubble = views::AsViewClass<PlaylistAddBubbleView>(GetBubble());
  ASSERT_TRUE(add_bubble);
  add_bubble->Accept();

  WaitUntil(base::BindLambdaForTesting([&] {
    auto* bubble = GetBubble();
    return bubble && !views::IsViewClass<PlaylistAddBubbleView>(bubble);
  }));

  ASSERT_EQ(playlist_tab_helper->saved_items().size(), 1u);
  EXPECT_FALSE(
      playlist_tab_helper->saved_items()[0]->is_blob_from_media_source);
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTestWithSitesUsingMediaSource,
                       MediaShouldBeExtractedFromBackground_FailToExtract) {
  SetHTMLContents(R"html(
        <html>
        <meta property="og:image" content="/img.jpg">
        <body>
          <video id="vid"/>
        </body>
        <script>
          if (window.MediaSource) {
            const videoElement = document.querySelector('#vid');
            videoElement.src = URL.createObjectURL(new MediaSource());
          }
        </script>
        </html>
      )html");

  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* location_bar_view = views::AsViewClass<BraveLocationBarView>(
      browser_view->GetLocationBarView());
  auto playlist_icon = GetPlaylistIcon();
  auto* playlist_tab_helper = playlist::PlaylistTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(playlist_tab_helper);

  EXPECT_FALSE(playlist_icon.GetVisible());
  const GURL url = https_server()->GetURL("www.youtube.com", "/watch?v=12345");
  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(), url));
  WaitUntil(
      base::BindLambdaForTesting([&] { return playlist_icon.GetVisible(); }));

  ASSERT_EQ(playlist_tab_helper->found_items().size(), 1u);
  EXPECT_TRUE(playlist_tab_helper->found_items()[0]->is_blob_from_media_source);

  location_bar_view->ShowPlaylistBubble();
  auto* add_bubble = views::AsViewClass<PlaylistAddBubbleView>(GetBubble());
  ASSERT_TRUE(add_bubble);
  add_bubble->Accept();
  EXPECT_TRUE(add_bubble->loading_spinner_->GetVisible());

  WaitUntil(base::BindLambdaForTesting([&] {
    auto* add_bubble = views::AsViewClass<PlaylistAddBubbleView>(GetBubble());
    return add_bubble && !add_bubble->loading_spinner_->GetVisible();
  }));

  EXPECT_TRUE(playlist_tab_helper->saved_items().empty());
}

IN_PROC_BROWSER_TEST_F(
    PlaylistBrowserTestWithSitesUsingMediaSource,
    MediaShouldBeExtractedFromBackground_DynamicallyAddedMedia) {
  SetHTMLContents(R"html(
        <html>
        <meta property="og:image" content="/img.jpg">
        <body>
          <video id="vid"/>
        </body>
        <script>
          if (window.MediaSource) {
            const videoElement = document.querySelector('#vid');
            videoElement.src = URL.createObjectURL(new MediaSource());
          } else {
            setTimeout(() => {
              const videoElement = document.querySelector('#vid');
              videoElement.src = '/test.mp4';
            }, 3000);
          }
        </script>
        </html>
      )html");

  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* location_bar_view = views::AsViewClass<BraveLocationBarView>(
      browser_view->GetLocationBarView());
  auto playlist_icon = GetPlaylistIcon();
  auto* playlist_tab_helper = playlist::PlaylistTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(playlist_tab_helper);

  EXPECT_FALSE(playlist_icon.GetVisible());
  const GURL url = https_server()->GetURL("www.ted.com", "/v12345");
  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(), url));
  WaitUntil(
      base::BindLambdaForTesting([&] { return playlist_icon.GetVisible(); }));

  ASSERT_EQ(playlist_tab_helper->found_items().size(), 1u);
  EXPECT_TRUE(playlist_tab_helper->found_items()[0]->is_blob_from_media_source);

  location_bar_view->ShowPlaylistBubble();
  auto* add_bubble = views::AsViewClass<PlaylistAddBubbleView>(GetBubble());
  ASSERT_TRUE(add_bubble);
  add_bubble->Accept();

  WaitUntil(base::BindLambdaForTesting([&] {
    auto* bubble = GetBubble();
    return bubble && !views::IsViewClass<PlaylistAddBubbleView>(bubble);
  }));

  ASSERT_EQ(playlist_tab_helper->saved_items().size(), 1u);
  EXPECT_FALSE(
      playlist_tab_helper->saved_items()[0]->is_blob_from_media_source);
}

IN_PROC_BROWSER_TEST_F(PlaylistBrowserTestWithSitesUsingMediaSource,
                       AddMediaFiles_WithMediaSourceItem) {
  SetHTMLContents(R"html(
        <html>
        <meta property="og:image" content="/img.jpg">
        <body>
          <video id="vid"/>
        </body>
        <script>
          if (window.MediaSource) {
            const videoElement = document.querySelector('#vid');
            videoElement.src = URL.createObjectURL(new MediaSource());
          } else {
            const videoElement = document.querySelector('#vid');
            videoElement.src = '/test.mp4';
          }
        </script>
        </html>
      )html");

  const GURL url = https_server()->GetURL("www.youtube.com", "/watch?v=12345");
  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(), url));

  auto* playlist_tab_helper = playlist::PlaylistTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(playlist_tab_helper);
  WaitUntil(base::BindLambdaForTesting(
      [&] { return playlist_tab_helper->found_items().size() == 1; }));
  EXPECT_TRUE(playlist_tab_helper->found_items()[0]->is_blob_from_media_source);

  base::test::TestFuture<std::vector<playlist::mojom::PlaylistItemPtr>> future;

  std::vector<playlist::mojom::PlaylistItemPtr> items;
  std::ranges::transform(playlist_tab_helper->found_items(),
                         std::back_inserter(items),
                         &playlist::mojom::PlaylistItemPtr::Clone);

  auto* playlist_service = GetService();
  ASSERT_TRUE(playlist_service);
  playlist_service->AddMediaFiles(std::move(items),
                                  playlist::kDefaultPlaylistID,
                                  /* can_cache= */ false, future.GetCallback());

  auto added_items = future.Take();
  ASSERT_EQ(added_items.size(), 1u);
  EXPECT_FALSE(added_items[0]->is_blob_from_media_source);
  ASSERT_EQ(added_items[0]->parents.size(), 1u);
  EXPECT_EQ(added_items[0]->parents[0], playlist::kDefaultPlaylistID);
}

IN_PROC_BROWSER_TEST_F(
    PlaylistBrowserTestWithSitesUsingMediaSource,
    AddMediaFilesFromActiveTabToPlaylist_WithMediaSourceItem) {
  SetHTMLContents(R"html(
        <html>
        <meta property="og:image" content="/img.jpg">
        <body>
          <video id="vid"/>
        </body>
        <script>
          if (window.MediaSource) {
            const videoElement = document.querySelector('#vid');
            videoElement.src = URL.createObjectURL(new MediaSource());
          } else {
            const videoElement = document.querySelector('#vid');
            videoElement.src = '/test.mp4';
          }
        </script>
        </html>
      )html");

  const GURL url = https_server()->GetURL("www.youtube.com", "/watch?v=12345");
  ASSERT_TRUE(content::NavigateToURL(GetActiveWebContents(), url));

  auto* playlist_tab_helper = playlist::PlaylistTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  ASSERT_TRUE(playlist_tab_helper);
  WaitUntil(base::BindLambdaForTesting(
      [&] { return playlist_tab_helper->found_items().size() == 1; }));
  EXPECT_TRUE(playlist_tab_helper->found_items()[0]->is_blob_from_media_source);

  base::test::TestFuture<std::vector<playlist::mojom::PlaylistItemPtr>> future;

  auto* playlist_service = GetService();
  ASSERT_TRUE(playlist_service);
  playlist_service->AddMediaFilesFromActiveTabToPlaylist(
      playlist::kDefaultPlaylistID, false, future.GetCallback());

  auto items = future.Take();
  ASSERT_EQ(items.size(), 1u);
  EXPECT_FALSE(items[0]->is_blob_from_media_source);
  ASSERT_EQ(items[0]->parents.size(), 1u);
  EXPECT_EQ(items[0]->parents[0], playlist::kDefaultPlaylistID);
}

}  // namespace playlist
