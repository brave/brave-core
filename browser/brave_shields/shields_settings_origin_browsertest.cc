/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/files/file_path.h"
#include "base/functional/callback_helpers.h"
#include "base/path_service.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "brave/components/constants/brave_paths.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/back_forward_cache.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/back_forward_cache_util.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/hit_test_region_observer.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/default_handlers.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

// These tests check which origin's Shields settings each top-level document
// is given. See docs/specs/shields-settings-origin.md.

namespace brave_shields {

namespace {

GURL KeyOf(content::RenderFrameHost* frame) {
  return ShieldsSettingsOrigin::ForFrame(*frame).GetURL();
}

GURL KeyOf(content::WebContents* contents) {
  return KeyOf(contents->GetPrimaryMainFrame());
}

}  // namespace

class ShieldsSettingsOriginBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    base::FilePath test_data_dir;
    ASSERT_TRUE(base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dir));
    embedded_test_server()->ServeFilesFromDirectory(test_data_dir);
    net::test_server::RegisterDefaultHandlers(embedded_test_server());
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  GURL Page(std::string_view host) {
    return embedded_test_server()->GetURL(host, "/simple.html");
  }

  GURL Site(std::string_view host) {
    return embedded_test_server()->GetURL(host, "/");
  }

  void NavigateTo(const GURL& url) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  }

  // Adds an iframe loading `url` to `parent` and returns it. An empty
  // `sandbox` leaves the frame unsandboxed.
  content::RenderFrameHost* AddFrameTo(
      const content::ToRenderFrameHost& parent,
      const GURL& url,
      const std::string& sandbox = std::string()) {
    content::RenderFrameHost* parent_frame = parent.render_frame_host();
    size_t index = 0;
    while (ChildFrameAt(parent_frame, index)) {
      ++index;
    }
    EXPECT_TRUE(ExecJs(parent_frame, content::JsReplace(R"(
      new Promise(resolve => {
        const frame = document.createElement('iframe');
        if ($2) {
          frame.sandbox = $2;
        }
        frame.onload = () => resolve(true);
        frame.src = $1;
        document.body.appendChild(frame);
      }))",
                                                        url, sandbox)));
    return ChildFrameAt(parent_frame, index);
  }

  // Opens a popup at `url` from `opener` and waits for it to load.
  content::WebContents* OpenPopup(const content::ToRenderFrameHost& opener,
                                  const std::string& url,
                                  const std::string& features = std::string()) {
    content::WebContentsAddedObserver popup_observer;
    EXPECT_TRUE(ExecJs(
        opener,
        content::JsReplace("window.open($1, '_blank', $2)", url, features)));
    content::WebContents* popup = popup_observer.GetWebContents();
    EXPECT_TRUE(content::WaitForLoadStop(popup));
    return popup;
  }

  // Opens an about:blank popup from a b.com frame in an a.com page. The popup
  // has the b.com origin.
  content::WebContents* OpenAboutBlankPopupFromSubFrame() {
    NavigateTo(Page("a.com"));
    content::RenderFrameHost* frame = AddFrameTo(web_contents(), Page("b.com"));
    EXPECT_TRUE(frame);
    if (!frame) {
      return nullptr;
    }
    content::WebContents* popup = OpenPopup(frame, "about:blank");
    EXPECT_EQ("b.com",
              popup->GetPrimaryMainFrame()->GetLastCommittedOrigin().host());
    return popup;
  }

  // Opens an about:blank popup from a sandboxed b.com frame in an a.com page.
  // The popup's origin is opaque, derived from b.com.
  content::WebContents* OpenPopupFromSandboxedFrame(
      const std::string& features = std::string()) {
    NavigateTo(Page("a.com"));
    content::RenderFrameHost* frame =
        AddFrameTo(web_contents(), Page("b.com"), "allow-scripts allow-popups");
    EXPECT_TRUE(frame && frame->GetLastCommittedOrigin().opaque());
    if (!frame) {
      return nullptr;
    }
    content::WebContents* popup = OpenPopup(frame, "about:blank", features);
    const url::Origin& origin =
        popup->GetPrimaryMainFrame()->GetLastCommittedOrigin();
    EXPECT_TRUE(origin.opaque());
    EXPECT_EQ("b.com", origin.GetTupleOrPrecursorTupleIfOpaque().host());
    return popup;
  }

  // Commits `about:blank?history` in `popup`, navigates away, waits for the
  // inherited document to be destroyed, runs `while_away`, and then goes Back.
  void LeaveAndReturnToInheritedEntry(
      content::WebContents* popup,
      base::OnceClosure while_away = base::DoNothing()) {
    const GURL inherited("about:blank?history");
    ASSERT_TRUE(content::NavigateToURLFromRenderer(popup, inherited));
    auto& controller = popup->GetController();
    const int entry = controller.GetLastCommittedEntry()->GetUniqueID();
    const auto document = popup->GetPrimaryMainFrame()->GetWeakDocumentPtr();
    ASSERT_TRUE(content::NavigateToURL(popup, Page("c.com")));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !document.AsRenderFrameHostIfValid(); }));
    std::move(while_away).Run();
    ASSERT_TRUE(content::HistoryGoBack(popup));
    ASSERT_EQ(entry, controller.GetLastCommittedEntry()->GetUniqueID());
    ASSERT_EQ(inherited, popup->GetLastCommittedURL());
    ASSERT_FALSE(popup->GetPrimaryMainFrame()->IsErrorDocument());
  }

  // Adds a link to `url` to `contents` and clicks it.
  void ClickLinkTo(content::WebContents* contents, const GURL& url) {
    ASSERT_TRUE(ExecJs(contents, content::JsReplace(R"(
      const link = document.createElement('a');
      link.id = 'link';
      link.href = $1;
      link.textContent = 'link';
      document.body.appendChild(link);
    )",
                                                    url)));
    // A click is dropped until the new document can be hit tested.
    content::WaitForHitTestData(contents->GetPrimaryMainFrame());
    content::TestNavigationObserver navigation(contents);
    content::SimulateMouseClickOrTapElementWithId(contents, "link");
    navigation.Wait();
    ASSERT_TRUE(navigation.last_navigation_succeeded());
    ASSERT_EQ(url, contents->GetLastCommittedURL());
  }

  net::EmbeddedTestServer dynamic_server_;
};

// Navigations and frames

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       OutgoingDocumentKeepsKeyDuringNavigation) {
  NavigateTo(Page("a.com"));
  auto* tab = web_contents();
  content::TestNavigationManager navigation(tab, Page("b.com"));
  ASSERT_TRUE(content::BeginNavigateToURLFromRenderer(tab, Page("b.com")));
  ASSERT_TRUE(navigation.WaitForRequestStart());
  ASSERT_EQ(Page("a.com"), tab->GetLastCommittedURL());
  EXPECT_EQ(Site("a.com"), KeyOf(tab));
  ASSERT_TRUE(navigation.WaitForNavigationFinished());
  ASSERT_TRUE(navigation.was_committed());
  EXPECT_EQ(Site("b.com"), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NestedFramesUseOutermostPage) {
  NavigateTo(Page("a.com"));
  auto* b = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(b);
  auto* c = AddFrameTo(b, Page("c.com"));
  ASSERT_TRUE(c);
  EXPECT_EQ(Site("a.com"), KeyOf(b));
  EXPECT_EQ(Site("a.com"), KeyOf(c));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       SandboxedMainFrameUsesUrlOrigin) {
  NavigateTo(embedded_test_server()->GetURL("a.com",
                                            "/csp_sandboxed_main_frame.html"));
  ASSERT_TRUE(
      web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(Site("a.com"), KeyOf(web_contents()));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       TabWithoutOpenerNavigatesToAboutBlank) {
  NavigateTo(Page("a.com"));
  auto* tab = web_contents();
  ASSERT_TRUE(content::NavigateToURLFromRenderer(tab, GURL("about:blank")));
  EXPECT_EQ(GURL(), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       SandboxedPageWithoutOpenerNavigatesToAboutBlank) {
  NavigateTo(embedded_test_server()->GetURL("a.com",
                                            "/csp_sandboxed_main_frame.html"));
  auto* tab = web_contents();
  ASSERT_TRUE(content::NavigateToURLFromRenderer(tab, GURL("about:blank")));
  EXPECT_EQ(GURL(), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       SandboxedChildNavigatesTopWithoutOpenerToAboutBlank) {
  NavigateTo(Page("a.com"));
  auto* tab = web_contents();
  auto* child =
      AddFrameTo(tab, Page("b.com"), "allow-scripts allow-top-navigation");
  ASSERT_TRUE(child);
  ASSERT_TRUE(child->GetLastCommittedOrigin().opaque());
  content::TestNavigationObserver navigation(tab);
  ASSERT_TRUE(ExecJs(child, "top.location = 'about:blank'"));
  navigation.Wait();
  ASSERT_TRUE(navigation.last_navigation_succeeded());
  ASSERT_EQ(GURL("about:blank"), tab->GetLastCommittedURL());
  EXPECT_EQ(GURL(), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       ContextMenuTabFromSandboxedFrameUsesPage) {
  NavigateTo(Page("a.com"));
  auto* frame =
      AddFrameTo(web_contents(), Page("b.com"), "allow-scripts allow-popups");
  ASSERT_TRUE(frame);
  ASSERT_TRUE(frame->GetLastCommittedOrigin().opaque());

  content::WebContentsAddedObserver tab_observer;
  content::ContextMenuParams params;
  params.page_url = web_contents()->GetLastCommittedURL();
  params.frame_url = frame->GetLastCommittedURL();
  params.link_url = GURL("about:blank");
  TestRenderViewContextMenu menu(*frame, params);
  menu.Init();
  menu.ExecuteCommand(IDC_CONTENT_CONTEXT_OPENLINKNEWTAB, 0);
  content::WebContents* tab = tab_observer.GetWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(tab));
  ASSERT_TRUE(tab->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(Site("a.com"), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       BrowserInitiatedDataPageUsesDefaults) {
  NavigateTo(Page("a.com"));
  NavigateTo(GURL("data:text/html,<body></body>"));
  auto* frame = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(frame);
  EXPECT_EQ(GURL(), KeyOf(frame));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       HistoryRedirectCommitsDestination) {
  const GURL c = Page("c.com");
  dynamic_server_.RegisterRequestHandler(base::BindLambdaForTesting(
      [c](const net::test_server::HttpRequest& request)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->AddCustomHeader("Cache-Control", "no-store");
        if (request.headers.contains("Cookie")) {
          response->set_code(net::HTTP_FOUND);
          response->AddCustomHeader("Location", c.spec());
        } else {
          response->set_content_type("text/html");
          response->set_content("<body>first visit</body>");
        }
        return response;
      }));
  ASSERT_TRUE(dynamic_server_.Start());
  auto* tab = web_contents();
  content::DisableBackForwardCacheForTesting(
      tab, content::BackForwardCache::TEST_REQUIRES_NO_CACHING);
  const GURL b = dynamic_server_.GetURL("b.com", "/history");
  ASSERT_TRUE(content::NavigateToURL(tab, b));
  ASSERT_TRUE(ExecJs(tab, "document.cookie = 'redirect=1'"));
  ASSERT_TRUE(content::NavigateToURL(tab, Page("a.com")));
  ASSERT_TRUE(content::HistoryGoBack(tab));
  ASSERT_EQ(c, tab->GetLastCommittedURL());
  EXPECT_EQ(Site("c.com"), KeyOf(tab));
}

// Popup creation

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InitialEmptyPopupUsesOpenerPage) {
  NavigateTo(Page("a.com"));
  auto* opener = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(opener);
  content::WebContentsAddedObserver popup_observer;
  ASSERT_TRUE(ExecJs(opener, content::JsReplace("window.open($1)",
                                                embedded_test_server()->GetURL(
                                                    "c.com", "/hung"))));
  content::WebContents* popup = popup_observer.GetWebContents();
  ASSERT_TRUE(popup->GetController().GetLastCommittedEntry()->IsInitialEntry());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
  popup->Stop();
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       AboutBlankPopupFromSubFrameUsesOpenerPage) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
  auto* frame = AddFrameTo(popup, Page("c.com"));
  ASSERT_TRUE(frame);
  EXPECT_EQ(Site("a.com"), KeyOf(frame));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       CrossSitePopupFromSubFrameUsesOwnSite) {
  NavigateTo(Page("a.com"));
  auto* frame = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(frame);
  auto* popup = OpenPopup(frame, Page("c.com").spec());
  ASSERT_EQ(url::Origin::Create(Page("c.com")),
            popup->GetPrimaryMainFrame()->GetLastCommittedOrigin());
  EXPECT_EQ(Site("c.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupSwitchesToCommittedSite) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(popup, Page("c.com")));
  EXPECT_EQ(Site("c.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupUrlBarNavigationUsesDestination) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_EQ(popup, web_contents());
  NavigateTo(Page("c.com"));
  EXPECT_EQ(Site("c.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupUrlBarToAboutBlankUsesDefaults) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_EQ(popup, web_contents());
  NavigateTo(GURL("about:blank?typed"));
  EXPECT_EQ(GURL(), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupLinkClickUsesDestination) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_NO_FATAL_FAILURE(ClickLinkTo(popup, Page("c.com")));
  EXPECT_EQ(Site("c.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupLinkToAboutBlankKeepsKey) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  const auto prior = popup->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_NO_FATAL_FAILURE(ClickLinkTo(popup, GURL("about:blank?link")));
  ASSERT_NE(prior.AsRenderFrameHostIfValid(), popup->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       PopupJavascriptRedirectKeepsOpenerPage) {
  dynamic_server_.RegisterRequestHandler(base::BindRepeating(
      [](const net::test_server::HttpRequest& request)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_code(net::HTTP_FOUND);
        response->AddCustomHeader("Location", "javascript:void(0)");
        return response;
      }));
  ASSERT_TRUE(dynamic_server_.Start());
  const GURL redirect = dynamic_server_.GetURL("d.com", "/to-javascript");
  NavigateTo(Page("a.com"));
  auto* opener = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(opener);

  content::TestNavigationObserver navigation(
      redirect, content::MessageLoopRunner::QuitMode::IMMEDIATE,
      /*ignore_uncommitted_navigations=*/false);
  navigation.StartWatchingNewWebContents();
  content::WebContentsAddedObserver popup_observer;
  ASSERT_TRUE(ExecJs(opener, content::JsReplace("window.open($1)", redirect)));
  content::WebContents* popup = popup_observer.GetWebContents();
  navigation.Wait();
  ASSERT_FALSE(navigation.last_navigation_succeeded());
  ASSERT_TRUE(popup->GetController().GetLastCommittedEntry()->IsInitialEntry());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       OpaquePopupUsesOpenerPage) {
  auto* popup = OpenPopupFromSandboxedFrame();
  ASSERT_TRUE(popup);
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       OpaqueNoopenerPopupUsesOpenerPage) {
  auto* popup = OpenPopupFromSandboxedFrame("noopener");
  ASSERT_TRUE(popup);
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       OpaquePopupFromOpaquePopupUsesOriginalPage) {
  auto* first = OpenPopupFromSandboxedFrame();
  ASSERT_TRUE(first);
  auto* popup = OpenPopup(first, "about:blank");
  ASSERT_TRUE(popup->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       PopupCopiesDefaultsFromOpeningPage) {
  NavigateTo(GURL("data:text/html,<body></body>"));
  auto* frame = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(frame);
  auto* popup = OpenPopup(frame, "about:blank");
  ASSERT_EQ(url::Origin::Create(Page("b.com")),
            popup->GetPrimaryMainFrame()->GetLastCommittedOrigin());
  EXPECT_EQ(GURL(), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       BrowserNavigatesPopupToDataUsesDefaults) {
  NavigateTo(Page("a.com"));
  auto* popup = OpenPopup(web_contents(), "/simple.html");
  ASSERT_TRUE(content::NavigateToURL(popup, GURL("data:text/html,<body>")));
  ASSERT_TRUE(popup->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(GURL(), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NonOpaquePopupNavigatesItselfToInheritedBlank) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  const auto prior = popup->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(popup, GURL("about:blank?new")));
  ASSERT_NE(prior.AsRenderFrameHostIfValid(), popup->GetPrimaryMainFrame());
  ASSERT_EQ("b.com",
            popup->GetPrimaryMainFrame()->GetLastCommittedOrigin().host());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

// Popup lifetime. In each case the popup inherited a.com and finished loading
// before the change.

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterOpenerCrossSiteCommit) {
  auto* opener = web_contents();
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  auto document = popup->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(content::NavigateToURL(opener, Page("c.com")));
  ASSERT_EQ(document.AsRenderFrameHostIfValid(), popup->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterOpenerSameSiteCommit) {
  auto* opener = web_contents();
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::NavigateToURL(
      opener, embedded_test_server()->GetURL("a.com", "/title1.html")));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterOpenerFragmentChange) {
  auto* opener = web_contents();
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  auto document = opener->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      opener, GURL(Page("a.com").spec() + "#new")));
  ASSERT_EQ(document.AsRenderFrameHostIfValid(), opener->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterOpenerPushState) {
  auto* opener = web_contents();
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(ExecJs(opener, "history.pushState(null, '', '/new-path')"));
  ASSERT_EQ("/new-path", opener->GetLastCommittedURL().path());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterOpenerDestruction) {
  auto* opener = OpenPopup(web_contents(), Page("a.com").spec());
  auto* frame = AddFrameTo(opener, Page("b.com"));
  ASSERT_TRUE(frame);
  auto* popup = OpenPopup(frame, "about:blank");
  content::WebContentsDestroyedWatcher destroyed(opener);
  opener->ClosePage();
  destroyed.Wait();
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterOpeningFrameNavigation) {
  auto* opener = web_contents();
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(ChildFrameAt(opener, 0),
                                                 Page("c.com")));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterOpeningFrameRemoval) {
  auto* opener = web_contents();
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  content::RenderFrameDeletedObserver deleted(ChildFrameAt(opener, 0));
  ASSERT_TRUE(ExecJs(opener, "document.querySelector('iframe').remove()"));
  ASSERT_TRUE(deleted.WaitUntilDeleted());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterIntermediateOpenerDestruction) {
  auto* intermediate = OpenPopupFromSandboxedFrame();
  ASSERT_TRUE(intermediate);
  auto* popup = OpenPopup(intermediate, "about:blank");
  content::WebContentsDestroyedWatcher destroyed(intermediate);
  intermediate->ClosePage();
  destroyed.Wait();
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupAfterIntermediateOpenerNavigation) {
  auto* intermediate = OpenPopupFromSandboxedFrame();
  ASSERT_TRUE(intermediate);
  auto* popup = OpenPopup(intermediate, "about:blank");
  ASSERT_TRUE(content::NavigateToURL(intermediate, Page("c.com")));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       OpaquePopupKeepsKeyAfterOpenerNavigates) {
  auto* opener = web_contents();
  auto* popup = OpenPopupFromSandboxedFrame();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::NavigateToURL(opener, Page("d.com")));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
  auto* frame = AddFrameTo(popup, Page("c.com"));
  ASSERT_TRUE(frame);
  EXPECT_EQ(Site("a.com"), KeyOf(frame));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupKeepsKeyAcrossOwnFragmentNavigation) {
  auto* popup = OpenPopupFromSandboxedFrame();
  ASSERT_TRUE(popup);
  auto document = popup->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(popup, GURL("about:blank#section")));
  ASSERT_EQ("section", popup->GetLastCommittedURL().ref());
  ASSERT_EQ(document.AsRenderFrameHostIfValid(), popup->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPopupKeepsKeyDuringCanceledNavigation) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  auto document = popup->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  content::TestNavigationManager navigation(popup, Page("c.com"));
  ASSERT_TRUE(content::BeginNavigateToURLFromRenderer(popup, Page("c.com")));
  ASSERT_TRUE(navigation.WaitForRequestStart());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
  popup->Stop();
  ASSERT_TRUE(navigation.WaitForNavigationFinished());
  ASSERT_FALSE(navigation.was_committed());
  ASSERT_EQ(document.AsRenderFrameHostIfValid(), popup->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       PopupOnOtherSiteUsesOpenerForAboutBlank) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(popup, Page("c.com")));
  ASSERT_EQ(Site("c.com"), KeyOf(popup));
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(popup, GURL("about:blank?after")));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       PopupUsesOpenerForAboutBlankAfterOpenerDestruction) {
  auto* opener = OpenPopup(web_contents(), Page("a.com").spec());
  auto* frame = AddFrameTo(opener, Page("b.com"));
  ASSERT_TRUE(frame);
  auto* popup = OpenPopup(frame, Page("c.com").spec());
  ASSERT_EQ(Site("c.com"), KeyOf(popup));
  content::WebContentsDestroyedWatcher destroyed(opener);
  opener->ClosePage();
  destroyed.Wait();
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(popup, GURL("about:blank?after")));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

// History

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RetainedSandboxedDocumentKeepsKeyOnBack) {
  NavigateTo(embedded_test_server()->GetURL("a.com",
                                            "/csp_sandboxed_main_frame.html"));
  auto* tab = web_contents();
  auto document = tab->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(tab->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  ASSERT_TRUE(content::NavigateToURL(tab, Page("c.com")));
  ASSERT_TRUE(document.AsRenderFrameHostIfValid());
  ASSERT_TRUE(document.AsRenderFrameHostIfValid()->IsInLifecycleState(
      content::RenderFrameHost::LifecycleState::kInBackForwardCache));
  ASSERT_TRUE(content::HistoryGoBack(tab));
  ASSERT_EQ(document.AsRenderFrameHostIfValid(), tab->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RecreatedInheritedPageKeepsKeyOnBack) {
  auto* opener = web_contents();
  auto* popup = OpenPopupFromSandboxedFrame();
  ASSERT_TRUE(popup);
  content::DisableBackForwardCacheForTesting(
      popup, content::BackForwardCache::TEST_REQUIRES_NO_CACHING);
  ASSERT_NO_FATAL_FAILURE(LeaveAndReturnToInheritedEntry(
      popup, base::BindLambdaForTesting([&] {
        ASSERT_TRUE(content::NavigateToURL(opener, Page("d.com")));
      })));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RecreatedInheritedPageAfterOpenerDestruction) {
  auto* opener = OpenPopup(web_contents(), Page("a.com").spec());
  auto* frame = AddFrameTo(opener, Page("b.com"), "allow-scripts allow-popups");
  ASSERT_TRUE(frame);
  auto* popup = OpenPopup(frame, "about:blank");
  // Leave BFCache enabled. Chromium excludes non-HTTP(S) main documents.
  ASSERT_NO_FATAL_FAILURE(LeaveAndReturnToInheritedEntry(
      popup, base::BindLambdaForTesting([&] {
        content::WebContentsDestroyedWatcher destroyed(opener);
        opener->ClosePage();
        destroyed.Wait();
      })));
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RecreatedInheritedPageRestoresDefaults) {
  NavigateTo(GURL("data:text/html,<body></body>"));
  auto* opener = web_contents();
  auto* frame = AddFrameTo(opener, Page("b.com"), "allow-scripts allow-popups");
  ASSERT_TRUE(frame);
  auto* popup = OpenPopup(frame, "about:blank");
  content::DisableBackForwardCacheForTesting(
      popup, content::BackForwardCache::TEST_REQUIRES_NO_CACHING);
  ASSERT_NO_FATAL_FAILURE(LeaveAndReturnToInheritedEntry(
      popup, base::BindLambdaForTesting([&] {
        ASSERT_TRUE(content::NavigateToURL(opener, Page("b.com")));
      })));
  EXPECT_EQ(GURL(), KeyOf(popup));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InheritedPageKeepsKeyOnReload) {
  auto* popup = OpenAboutBlankPopupFromSubFrame();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(popup, GURL("about:blank?reload")));
  ASSERT_EQ(Site("a.com"), KeyOf(popup));
  popup->GetController().Reload(content::ReloadType::NORMAL, false);
  ASSERT_TRUE(content::WaitForLoadStop(popup));
  ASSERT_EQ(GURL("about:blank?reload"), popup->GetLastCommittedURL());
  EXPECT_EQ(Site("a.com"), KeyOf(popup));
}

// Session restore. The test server's port changes across the restart, so the
// restored key is compared by scheme and host.

class ShieldsSettingsOriginRestartBrowserTest
    : public ShieldsSettingsOriginBrowserTest {
 protected:
  void LeaveInheritedPopupForRestart(const GURL& opener_url) {
    SessionStartupPref::SetStartupPref(
        browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
    NavigateTo(opener_url);
    auto* opener = web_contents();
    auto* frame = AddFrameTo(opener, Page("b.com"));
    ASSERT_TRUE(frame);
    auto* popup = OpenPopup(frame, "about:blank");
    ASSERT_TRUE(
        content::NavigateToURLFromRenderer(popup, GURL("about:blank?restore")));
    ASSERT_EQ("b.com",
              popup->GetPrimaryMainFrame()->GetLastCommittedOrigin().host());
    content::WebContentsDestroyedWatcher destroyed(opener);
    opener->ClosePage();
    destroyed.Wait();
    ASSERT_EQ(1, browser()->tab_strip_model()->count());
  }

  // Besides the restored popup, the test browser opens about:blank at launch.
  content::WebContents* LoadRestoredPopup() {
    auto* popup = browser()->tab_strip_model()->GetWebContentsAt(0);
    EXPECT_EQ(GURL("about:blank?restore"),
              popup->GetController().GetVisibleEntry()->GetURL());
    popup->GetController().LoadIfNecessary();
    EXPECT_TRUE(content::WaitForLoadStop(popup));
    EXPECT_EQ(GURL("about:blank?restore"), popup->GetLastCommittedURL());
    EXPECT_FALSE(popup->GetPrimaryMainFrame()->IsErrorDocument());
    return popup;
  }
};

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       PRE_RestoresInheritedSiteAfterRestart) {
  LeaveInheritedPopupForRestart(Page("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       RestoresInheritedSiteAfterRestart) {
  const GURL key = KeyOf(LoadRestoredPopup());
  EXPECT_TRUE(key.SchemeIs(url::kHttpScheme));
  EXPECT_EQ("a.com", key.host());
  EXPECT_EQ("/", key.path());
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       PRE_RestoredPopupUsesOpenerForNewDocuments) {
  LeaveInheritedPopupForRestart(Page("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       RestoredPopupUsesOpenerForNewDocuments) {
  auto* popup = LoadRestoredPopup();
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(popup, GURL("about:blank?after")));
  const GURL key = KeyOf(popup);
  EXPECT_TRUE(key.SchemeIs(url::kHttpScheme));
  EXPECT_EQ("a.com", key.host());
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       PRE_RestoresInheritedDefaultsAfterRestart) {
  LeaveInheritedPopupForRestart(GURL("data:text/html,<body></body>"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       RestoresInheritedDefaultsAfterRestart) {
  EXPECT_EQ(GURL(), KeyOf(LoadRestoredPopup()));
}

}  // namespace brave_shields
