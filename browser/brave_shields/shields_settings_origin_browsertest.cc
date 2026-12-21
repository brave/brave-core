/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/command_line.h"
#include "base/containers/map_util.h"
#include "base/files/file_path.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/path_service.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/browser/brave_shields/brave_shields_web_contents_observer.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "content/public/browser/back_forward_cache.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_entry_restore_context.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/test/back_forward_cache_util.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/commit_message_delayer.h"
#include "content/public/test/hit_test_region_observer.h"
#include "content/public/test/navigation_handle_observer.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/test_utils.h"
#include "extensions/buildflags/buildflags.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/default_handlers.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

#if !BUILDFLAG(IS_ANDROID)
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#endif  // !BUILDFLAG(IS_ANDROID)

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "extensions/common/extension.h"
#include "extensions/test/test_extension_dir.h"
#endif  // BUILDFLAG(ENABLE_EXTENSIONS_CORE)

// These tests check which origin's Shields settings each top-level document
// is given.

namespace brave_shields {

namespace {

GURL KeyOf(content::RenderFrameHost* frame) {
  return ShieldsSettingsOrigin::ForFrame(*frame).GetURL();
}

GURL KeyOf(content::WebContents* contents) {
  return KeyOf(contents->GetPrimaryMainFrame());
}

// Records the order in which navigations start and finish.
class NavigationOrderRecorder : public content::WebContentsObserver {
 public:
  explicit NavigationOrderRecorder(content::WebContents* contents)
      : WebContentsObserver(contents) {}

  const std::vector<std::string>& events() const { return events_; }

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* handle) override {
    events_.push_back("start " + handle->GetURL().spec());
  }
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    events_.push_back("finish " + handle->GetURL().spec());
  }

 private:
  std::vector<std::string> events_;
};

class ReusedFrameCommitObserver : public content::WebContentsObserver {
 public:
  ReusedFrameCommitObserver(content::WebContents* contents,
                            const GURL& initial_key,
                            const GURL& destination)
      : WebContentsObserver(contents),
        initial_key_(initial_key),
        destination_(destination) {}

  bool observed() const { return observed_; }

  void ReadyToCommitNavigation(content::NavigationHandle* handle) override {
    ASSERT_EQ(destination_, handle->GetURL());
    content::RenderFrameHost* frame = handle->GetRenderFrameHost();
    ASSERT_EQ(handle->GetPreviousRenderFrameHostId(), frame->GetGlobalId());
    EXPECT_EQ(initial_key_, KeyOf(frame));
    EXPECT_EQ(url::Origin::Create(destination_).GetURL(),
              ShieldsSettingsOrigin::ForCommittingDocument(*handle).GetURL());
    // Reading the committing key must preserve the initial document's key.
    EXPECT_EQ(initial_key_, KeyOf(frame));
    observed_ = true;
  }

 private:
  const GURL initial_key_;
  const GURL destination_;
  bool observed_ = false;
};

// Checks, at ReadyToCommit and after Brave's observer, the key that the
// factories for the committing document get. Content creates them after
// ReadyToCommit and before the document commits.
class CommittingDocumentRequestsObserver : public content::WebContentsObserver {
 public:
  explicit CommittingDocumentRequestsObserver(content::WebContents* contents)
      : WebContentsObserver(contents) {}

  bool reused_frame() const { return reused_frame_; }
  const GURL& outgoing_key() const { return outgoing_key_; }
  const GURL& document_requests_key() const { return document_requests_key_; }

  void ReadyToCommitNavigation(content::NavigationHandle* handle) override {
    content::RenderFrameHost* frame = handle->GetRenderFrameHost();
    reused_frame_ =
        handle->GetPreviousRenderFrameHostId() == frame->GetGlobalId();
    outgoing_key_ = KeyOf(frame);
    document_requests_key_ =
        ShieldsSettingsOrigin::ForDocumentRequests(*frame).GetURL();
    EXPECT_EQ(ShieldsSettingsOrigin::ForCommittingDocument(*handle).GetURL(),
              document_requests_key_);
  }

 private:
  bool reused_frame_ = false;
  GURL outgoing_key_;
  GURL document_requests_key_;
};

// Returns the session data that `entry` saves under `key`, after a round trip
// through session serialization.
std::string RestoredSessionValue(content::NavigationEntry* entry,
                                 content::BrowserContext* browser_context,
                                 std::string_view key) {
  const auto saved =
      sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(0,
                                                                        entry);
  const auto restore_context = content::NavigationEntryRestoreContext::Create();
  const auto restored =
      sessions::ContentSerializedNavigationBuilder::ToNavigationEntry(
          &saved, browser_context, restore_context.get());
  const auto resaved =
      sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
          0, restored.get());
  const std::string* value =
      base::FindOrNull(resaved.extended_info_map(), std::string(key));
  return value ? *value : std::string();
}

}  // namespace

class ShieldsSettingsOriginBrowserTest : public PlatformBrowserTest {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    PlatformBrowserTest::SetUpCommandLine(command_line);
    // Android doesn't isolate every site by default, and the tests expect
    // cross-site documents to use separate renderers.
    content::IsolateAllSitesForTesting(command_line);
  }

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_test_server()->ServeFilesFromDirectory(
        base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT)
            .AppendASCII("brave")
            .AppendASCII("test")
            .AppendASCII("data"));
    net::test_server::RegisterDefaultHandlers(embedded_test_server());
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  GURL Page(std::string_view host) {
    return embedded_test_server()->GetURL(host, "/simple.html");
  }

  GURL Site(std::string_view host) {
    return embedded_test_server()->GetURL(host, "/");
  }

  void NavigateTo(const GURL& url) {
    ASSERT_TRUE(content::NavigateToURL(web_contents(), url));
  }

  // Adds an iframe loading `url` to `parent` and returns it. An empty
  // `sandbox` leaves the frame unsandboxed.
  content::RenderFrameHost* AddFrameTo(
      const content::ToRenderFrameHost& parent,
      const GURL& url,
      const std::string& sandbox = std::string(),
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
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

  // Opens a new window at `url` from `opener` and waits for it to load.
  content::WebContents* OpenNewWindow(
      const content::ToRenderFrameHost& opener,
      const std::string& url,
      const std::string& features = std::string(),
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    content::WebContentsAddedObserver new_window_observer;
    EXPECT_TRUE(ExecJs(
        opener,
        content::JsReplace("window.open($1, '_blank', $2)", url, features)));
    content::WebContents* new_window = new_window_observer.GetWebContents();
    EXPECT_TRUE(content::WaitForLoadStop(new_window));
    return new_window;
  }

  // Opens an about:blank new window from a b.com frame in an a.com page. The
  // new window has the b.com origin.
  content::WebContents* OpenAboutBlankNewWindowFromSubFrame(
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    NavigateTo(Page("a.com"));
    content::RenderFrameHost* frame = AddFrameTo(web_contents(), Page("b.com"));
    EXPECT_TRUE(frame);
    if (!frame) {
      return nullptr;
    }
    content::WebContents* new_window = OpenNewWindow(frame, "about:blank");
    EXPECT_EQ(
        "b.com",
        new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin().host());
    return new_window;
  }

  // Opens an about:blank new window from a sandboxed b.com frame in an a.com
  // page. The new window's security origin is opaque, derived from b.com.
  content::WebContents* OpenNewWindowFromSandboxedFrame(
      const std::string& features = std::string(),
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    NavigateTo(Page("a.com"));
    content::RenderFrameHost* frame =
        AddFrameTo(web_contents(), Page("b.com"), "allow-scripts allow-popups");
    EXPECT_TRUE(frame && frame->GetLastCommittedOrigin().opaque());
    if (!frame) {
      return nullptr;
    }
    content::WebContents* new_window =
        OpenNewWindow(frame, "about:blank", features);
    const url::Origin& origin =
        new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin();
    EXPECT_TRUE(origin.opaque());
    EXPECT_EQ("b.com", origin.GetTupleOrPrecursorTupleIfOpaque().host());
    return new_window;
  }

  // Commits `about:blank?history` in `new window`, navigates away, waits for
  // the about:blank document to be destroyed, runs `while_away`, and then goes
  // Back.
  void LeaveAndReturnToAboutBlankEntry(
      content::WebContents* new_window,
      base::OnceClosure while_away = base::DoNothing()) {
    const GURL about_blank("about:blank?history");
    ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window, about_blank));
    auto& controller = new_window->GetController();
    const int entry = controller.GetLastCommittedEntry()->GetUniqueID();
    const auto document =
        new_window->GetPrimaryMainFrame()->GetWeakDocumentPtr();
    ASSERT_TRUE(content::NavigateToURL(new_window, Page("c.com")));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !document.AsRenderFrameHostIfValid(); }));
    std::move(while_away).Run();
    ASSERT_TRUE(content::HistoryGoBack(new_window));
    ASSERT_EQ(entry, controller.GetLastCommittedEntry()->GetUniqueID());
    ASSERT_EQ(about_blank, new_window->GetLastCommittedURL());
    ASSERT_FALSE(new_window->GetPrimaryMainFrame()->IsErrorDocument());
  }

  // Adds a link to `url` with the id "link" to `contents`. The viewport is
  // set to the device width so that, on Android, the link's coordinates match
  // the coordinates of input events.
  [[nodiscard]] bool AddLinkTo(content::WebContents* contents,
                               const GURL& url) {
    if (!ExecJs(contents, content::JsReplace(R"(
          const viewport = document.createElement('meta');
          viewport.name = 'viewport';
          viewport.content = 'width=device-width';
          document.head.appendChild(viewport);
          const link = document.createElement('a');
          link.id = 'link';
          link.href = $1;
          link.textContent = 'link';
          document.body.appendChild(link);
        )",
                                             url))) {
      return false;
    }
    // A click is dropped until the new document can be hit tested.
    content::WaitForHitTestData(contents->GetPrimaryMainFrame());
    return true;
  }

  // Adds a link to `url` to `contents` and clicks it.
  void ClickLinkTo(content::WebContents* contents, const GURL& url) {
    ASSERT_TRUE(AddLinkTo(contents, url));
    content::TestNavigationObserver navigation(contents);
    content::SimulateMouseClickOrTapElementWithId(contents, "link");
    navigation.Wait();
    ASSERT_TRUE(navigation.last_navigation_succeeded());
    ASSERT_EQ(url, contents->GetLastCommittedURL());
  }

  // Adds a link to `url` to `contents`, middle-clicks it, and returns the tab
  // it opens once that tab has loaded.
  content::WebContents* MiddleClickLinkTo(
      content::WebContents* contents,
      const GURL& url,
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_TRUE(AddLinkTo(contents, url));
    const gfx::Point point = gfx::ToFlooredPoint(
        content::GetCenterCoordinatesOfElementWithId(contents, "link"));
    content::WebContentsAddedObserver added;
    content::SimulateMouseClickAt(contents, 0,
                                  blink::WebMouseEvent::Button::kMiddle, point);
    content::WebContents* tab = added.GetWebContents();
    EXPECT_TRUE(content::WaitForLoadStop(tab));
    EXPECT_EQ(url, tab->GetLastCommittedURL());
    return tab;
  }

  // Lets `host`'s Shields settings allow referrers.
  void AllowReferrers(std::string_view host) {
    HostContentSettingsMapFactory::GetForProfile(
        chrome_test_utils::GetProfile(this))
        ->SetContentSettingCustomScope(
            brave_shields::GetPatternFromURL(Site(host)),
            ContentSettingsPattern::Wildcard(),
            ContentSettingsType::BRAVE_REFERRERS, CONTENT_SETTING_ALLOW);
  }

  // Makes `frame`'s document send full referrers, so that Brave capping one to
  // its origin is visible.
  void SendFullReferrers(const content::ToRenderFrameHost& frame) {
    ASSERT_TRUE(ExecJs(frame, R"(
        const meta = document.createElement('meta');
        meta.name = 'referrer';
        meta.content = 'unsafe-url';
        document.head.appendChild(meta);)"));
  }

  GURL EchoReferer(std::string_view host) {
    return embedded_test_server()->GetURL(host, "/echoheader?Referer");
  }

  // Expects `frame`'s document, loaded from `EchoReferer()`, to have received
  // `referrer` in its Referer header and as document.referrer.
  void ExpectReferrer(const content::ToRenderFrameHost& frame,
                      const GURL& referrer,
                      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    EXPECT_EQ(referrer.spec(), EvalJs(frame, "document.body.textContent"));
    EXPECT_EQ(referrer.spec(), EvalJs(frame, "document.referrer"));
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
                       SandboxedPageNavigatesItselfToAboutBlank) {
  NavigateTo(embedded_test_server()->GetURL("a.com",
                                            "/csp_sandboxed_main_frame.html"));
  auto* tab = web_contents();
  ASSERT_TRUE(content::NavigateToURLFromRenderer(tab, GURL("about:blank")));
  ASSERT_TRUE(tab->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(GURL(), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       SandboxedChildNavigatesTopToAboutBlank) {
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
  ASSERT_TRUE(tab->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(GURL(), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       ChildNavigatesTopToOtherSite) {
  NavigateTo(Page("a.com"));
  auto* tab = web_contents();
  auto* child = AddFrameTo(tab, Page("b.com"));
  ASSERT_TRUE(child);
  content::TestNavigationObserver navigation(tab);
  ASSERT_TRUE(
      ExecJs(child, content::JsReplace("top.location = $1", Page("c.com"))));
  navigation.Wait();
  ASSERT_TRUE(navigation.last_navigation_succeeded());
  ASSERT_EQ(Page("c.com"), tab->GetLastCommittedURL());
  EXPECT_EQ(Site("c.com"), KeyOf(tab));
}

#if !BUILDFLAG(IS_ANDROID)
// The context menu opens the tab from the browser, so it has no opener
// value.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       ContextMenuTabFromSandboxedFrameUsesDefaults) {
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
  EXPECT_EQ(GURL(), KeyOf(tab));
}

// A web page cannot navigate to chrome://, so the History page's origin is not
// a key.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       ContextMenuTabFromHistoryPageUsesDefaults) {
  NavigateTo(GURL("chrome://history/"));
  content::RenderFrameHost* page = web_contents()->GetPrimaryMainFrame();
  ASSERT_EQ("chrome", page->GetLastCommittedOrigin().scheme());
  EXPECT_EQ(GURL(), KeyOf(page));

  const GURL data_url("data:text/html,<body></body>");
  content::WebContentsAddedObserver tab_observer;
  content::ContextMenuParams params;
  params.page_url = page->GetLastCommittedURL();
  params.frame_url = page->GetLastCommittedURL();
  params.link_url = data_url;
  TestRenderViewContextMenu menu(*page, params);
  menu.Init();
  menu.ExecuteCommand(IDC_CONTENT_CONTEXT_OPENLINKNEWTAB, 0);
  content::WebContents* tab = tab_observer.GetWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(tab));
  ASSERT_EQ(data_url, tab->GetLastCommittedURL());
  ASSERT_FALSE(tab->GetPrimaryMainFrame()->IsErrorDocument());
  EXPECT_EQ(GURL(), KeyOf(tab));
}
#endif  // !BUILDFLAG(IS_ANDROID)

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

// New window creation

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       InitialEmptyNewWindowUsesOpenerPage) {
  NavigateTo(Page("a.com"));
  auto* opener = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(opener);
  content::WebContentsAddedObserver new_window_observer;
  ASSERT_TRUE(ExecJs(opener, content::JsReplace("window.open($1)",
                                                embedded_test_server()->GetURL(
                                                    "c.com", "/hung"))));
  content::WebContents* new_window = new_window_observer.GetWebContents();
  ASSERT_TRUE(
      new_window->GetController().GetLastCommittedEntry()->IsInitialEntry());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
  new_window->Stop();
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowFromCoopPageUsesOpenerPage) {
  // Chromium applies COOP only to secure pages.
  net::EmbeddedTestServer https_server(net::EmbeddedTestServer::TYPE_HTTPS);
  https_server.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
  net::test_server::RegisterDefaultHandlers(&https_server);
  ASSERT_TRUE(https_server.Start());
  const GURL page = https_server.GetURL(
      "a.test", "/set-header?Cross-Origin-Opener-Policy: same-origin");
  NavigateTo(page);
  auto* new_window = OpenNewWindow(web_contents(), "about:blank");
  EXPECT_EQ(url::Origin::Create(page).GetURL(), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       AboutBlankNewWindowFromSubFrameUsesOpenerPage) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
  auto* frame = AddFrameTo(new_window, Page("c.com"));
  ASSERT_TRUE(frame);
  EXPECT_EQ(Site("a.com"), KeyOf(frame));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       CrossSiteNewWindowFromSubFrameUsesOwnSite) {
  NavigateTo(Page("a.com"));
  auto* frame = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(frame);
  auto* new_window = OpenNewWindow(frame, Page("c.com").spec());
  ASSERT_EQ(url::Origin::Create(Page("c.com")),
            new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin());
  EXPECT_EQ(Site("c.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RedirectedSandboxedNewWindowUsesUrlOrigin) {
  NavigateTo(Page("a.com"));
  auto* opener = web_contents();
  const GURL destination =
      embedded_test_server()->GetURL("c.com", "/csp_sandboxed_main_frame.html");
  const GURL redirect = embedded_test_server()->GetURL(
      "b.com", "/server-redirect-302?" + destination.spec());
  auto* new_window = OpenNewWindow(opener, redirect.spec());
  ASSERT_TRUE(new_window);
  ASSERT_EQ(destination, new_window->GetLastCommittedURL());
  auto* frame = new_window->GetPrimaryMainFrame();
  ASSERT_FALSE(frame->IsErrorDocument());
  ASSERT_TRUE(frame->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(Site("c.com"), KeyOf(frame));
  EXPECT_EQ(Site("a.com"), KeyOf(opener));
  EXPECT_EQ(
      Site("a.com").spec(),
      RestoredSessionValue(new_window->GetController().GetLastCommittedEntry(),
                           new_window->GetBrowserContext(),
                           kShieldsSettingsOriginOpenerSessionKey));
}

// A blob: URL carries the origin of the page that created it, so the new
// window's URL origin is b.com and is not opaque.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       BlobNewWindowFromSubFrameUsesOwnSite) {
  NavigateTo(Page("a.com"));
  auto* frame = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(frame);
  const std::string url =
      EvalJs(frame,
             "URL.createObjectURL(new Blob(['<p>tab 2</p>'], "
             "{type: 'text/html'}))")
          .ExtractString();
  auto* new_window = OpenNewWindow(frame, url);
  ASSERT_EQ(GURL(url), new_window->GetLastCommittedURL());
  ASSERT_TRUE(new_window->GetLastCommittedURL().SchemeIsBlob());
  EXPECT_EQ(Site("b.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowSwitchesToCommittedSite) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window, Page("c.com")));
  EXPECT_EQ(Site("c.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowUrlBarNavigationUsesDestination) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_EQ(new_window, web_contents());
  NavigateTo(Page("c.com"));
  EXPECT_EQ(Site("c.com"), KeyOf(new_window));
}

// Chromium keeps a new window that hasn't committed a navigation in its
// browsing context group when a URL is typed, so it keeps its opener value.
IN_PROC_BROWSER_TEST_F(
    ShieldsSettingsOriginBrowserTest,
    NewWindowUrlBarNavigationFromInitialDocumentKeepsOpener) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_EQ(new_window, web_contents());
  NavigateTo(Page("c.com"));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window,
                                                 GURL("about:blank?after")));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowUrlBarToAboutBlankKeepsOpenerPage) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_EQ(new_window, web_contents());
  NavigateTo(GURL("about:blank?typed"));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowUrlBarToSameAboutBlankKeepsOpenerPage) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_EQ(new_window, web_contents());
  ASSERT_EQ(GURL("about:blank"), new_window->GetLastCommittedURL());
  ASSERT_EQ(Site("a.com"), KeyOf(new_window));
  NavigateTo(GURL("about:blank"));
  ASSERT_EQ(GURL("about:blank"), new_window->GetLastCommittedURL());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

// Chromium doesn't move a tab to a new browsing context group for a typed URL
// on the same site.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowSameSiteUrlBarNavigationKeepsOpener) {
  NavigateTo(Page("a.com"));
  auto* frame = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(frame);
  auto* new_window = OpenNewWindow(frame, Page("b.com").spec());
  ASSERT_EQ(Site("b.com"), KeyOf(new_window));
  ASSERT_TRUE(content::NavigateToURL(
      new_window, embedded_test_server()->GetURL("b.com", "/title1.html")));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window,
                                                 GURL("about:blank?after")));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowLinkClickUsesDestination) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_NO_FATAL_FAILURE(ClickLinkTo(new_window, Page("c.com")));
  EXPECT_EQ(Site("c.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowLinkToAboutBlankKeepsKey) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  const auto prior = new_window->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_NO_FATAL_FAILURE(ClickLinkTo(new_window, GURL("about:blank?link")));
  ASSERT_NE(prior.AsRenderFrameHostIfValid(),
            new_window->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowJavascriptRedirectKeepsOpenerPage) {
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

  std::unique_ptr<content::NavigationHandleObserver> navigation;
  auto subscription = content::RegisterWebContentsCreationCallback(
      base::BindLambdaForTesting([&](content::WebContents* contents) {
        ASSERT_FALSE(navigation);
        navigation = std::make_unique<content::NavigationHandleObserver>(
            contents, redirect);
      }));
  content::WebContentsAddedObserver new_window_observer;
  ASSERT_TRUE(ExecJs(opener, content::JsReplace("window.open($1)", redirect)));
  content::WebContents* new_window = new_window_observer.GetWebContents();
  ASSERT_TRUE(navigation);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return navigation->has_committed() || navigation->is_error(); }));
  ASSERT_FALSE(navigation->has_committed());
  ASSERT_TRUE(
      new_window->GetController().GetLastCommittedEntry()->IsInitialEntry());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowFromSandboxedFrameUsesOpenerPage) {
  auto* new_window = OpenNewWindowFromSandboxedFrame();
  ASSERT_TRUE(new_window);
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NoopenerNewWindowFromSandboxedFrameUsesOpenerPage) {
  auto* new_window = OpenNewWindowFromSandboxedFrame("noopener");
  ASSERT_TRUE(new_window);
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowFromNewWindowUsesOriginalPage) {
  auto* first = OpenNewWindowFromSandboxedFrame();
  ASSERT_TRUE(first);
  auto* new_window = OpenNewWindow(first, "about:blank");
  ASSERT_TRUE(
      new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowCopiesDefaultsFromOpeningPage) {
  NavigateTo(GURL("data:text/html,<body></body>"));
  auto* frame = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(frame);
  auto* new_window = OpenNewWindow(frame, "about:blank");
  ASSERT_EQ(url::Origin::Create(Page("b.com")),
            new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin());
  EXPECT_EQ(GURL(), KeyOf(new_window));
}

// Chromium doesn't move a tab to a new browsing context group for a typed
// data: URL.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       BrowserNavigatesNewWindowToDataKeepsOpenerPage) {
  NavigateTo(Page("a.com"));
  auto* new_window = OpenNewWindow(web_contents(), "/simple.html");
  ASSERT_TRUE(
      content::NavigateToURL(new_window, GURL("data:text/html,<body>")));
  ASSERT_TRUE(
      new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowNavigatesItselfToAboutBlank) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  const auto prior = new_window->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(new_window, GURL("about:blank?new")));
  ASSERT_NE(prior.AsRenderFrameHostIfValid(),
            new_window->GetPrimaryMainFrame());
  ASSERT_EQ("b.com",
            new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin().host());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

// New window lifetime. In each case the new window has key A (a.com) and has
// finished loading before the change.

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterOpenerCrossSiteCommit) {
  auto* opener = web_contents();
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  auto document = new_window->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(content::NavigateToURL(opener, Page("c.com")));
  ASSERT_EQ(document.AsRenderFrameHostIfValid(),
            new_window->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterOpenerSameSiteCommit) {
  auto* opener = web_contents();
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(content::NavigateToURL(
      opener, embedded_test_server()->GetURL("a.com", "/title1.html")));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterOpenerFragmentChange) {
  auto* opener = web_contents();
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  auto document = opener->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      opener, GURL(Page("a.com").spec() + "#new")));
  ASSERT_EQ(document.AsRenderFrameHostIfValid(), opener->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterOpenerPushState) {
  auto* opener = web_contents();
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(ExecJs(opener, "history.pushState(null, '', '/new-path')"));
  ASSERT_EQ("/new-path", opener->GetLastCommittedURL().path());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterOpenerDestruction) {
  auto* opener = OpenNewWindow(web_contents(), Page("a.com").spec());
  auto* frame = AddFrameTo(opener, Page("b.com"));
  ASSERT_TRUE(frame);
  auto* new_window = OpenNewWindow(frame, "about:blank");
  content::WebContentsDestroyedWatcher destroyed(opener);
  opener->ClosePage();
  destroyed.Wait();
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterOpeningFrameNavigation) {
  auto* opener = web_contents();
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(ChildFrameAt(opener, 0),
                                                 Page("c.com")));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterOpeningFrameRemoval) {
  auto* opener = web_contents();
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  content::RenderFrameDeletedObserver deleted(ChildFrameAt(opener, 0));
  ASSERT_TRUE(ExecJs(opener, "document.querySelector('iframe').remove()"));
  ASSERT_TRUE(deleted.WaitUntilDeleted());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterIntermediateOpenerDestruction) {
  auto* intermediate = OpenNewWindowFromSandboxedFrame();
  ASSERT_TRUE(intermediate);
  auto* new_window = OpenNewWindow(intermediate, "about:blank");
  content::WebContentsDestroyedWatcher destroyed(intermediate);
  intermediate->ClosePage();
  destroyed.Wait();
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowAfterIntermediateOpenerNavigation) {
  auto* intermediate = OpenNewWindowFromSandboxedFrame();
  ASSERT_TRUE(intermediate);
  auto* new_window = OpenNewWindow(intermediate, "about:blank");
  ASSERT_TRUE(content::NavigateToURL(intermediate, Page("c.com")));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(
    ShieldsSettingsOriginBrowserTest,
    NewWindowFromSandboxedFrameKeepsKeyAfterOpenerNavigates) {
  auto* opener = web_contents();
  auto* new_window = OpenNewWindowFromSandboxedFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(content::NavigateToURL(opener, Page("d.com")));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
  auto* frame = AddFrameTo(new_window, Page("c.com"));
  ASSERT_TRUE(frame);
  EXPECT_EQ(Site("a.com"), KeyOf(frame));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowKeepsKeyAcrossOwnFragmentNavigation) {
  auto* new_window = OpenNewWindowFromSandboxedFrame();
  ASSERT_TRUE(new_window);
  auto document = new_window->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window,
                                                 GURL("about:blank#section")));
  ASSERT_EQ("section", new_window->GetLastCommittedURL().ref());
  ASSERT_EQ(document.AsRenderFrameHostIfValid(),
            new_window->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowKeepsKeyDuringCanceledNavigation) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  auto document = new_window->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  content::TestNavigationManager navigation(new_window, Page("c.com"));
  ASSERT_TRUE(
      content::BeginNavigateToURLFromRenderer(new_window, Page("c.com")));
  ASSERT_TRUE(navigation.WaitForRequestStart());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
  new_window->Stop();
  ASSERT_TRUE(navigation.WaitForNavigationFinished());
  ASSERT_FALSE(navigation.was_committed());
  ASSERT_EQ(document.AsRenderFrameHostIfValid(),
            new_window->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowOnOtherSiteNavigatesItselfToAboutBlank) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window, Page("c.com")));
  ASSERT_EQ(Site("c.com"), KeyOf(new_window));
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(new_window, GURL("about:blank?self")));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

// Tab 2's opener value is b.com, the key of the page that opened it.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       OpenerNavigatesNewWindowToAboutBlank) {
  NavigateTo(Page("b.com"));
  auto* opener = web_contents();
  content::WebContentsAddedObserver added;
  ASSERT_TRUE(ExecJs(
      opener, content::JsReplace("window.w = window.open($1)", Page("c.com"))));
  auto* new_window = added.GetWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(new_window));
  ASSERT_EQ(Site("c.com"), KeyOf(new_window));
  content::TestNavigationObserver navigation(new_window);
  ASSERT_TRUE(ExecJs(opener, "w.location = 'about:blank'"));
  navigation.Wait();
  ASSERT_EQ(GURL("about:blank"), new_window->GetLastCommittedURL());
  EXPECT_EQ(Site("b.com"), KeyOf(new_window));
}

// An address bar navigation commits in the new window while the opener's
// navigation of it waits for beforeunload. The opener's navigation keeps the
// opener value of the document that was current when it was created.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NavigationKeepsOpenerValueFromCreation) {
  NavigateTo(Page("b.com"));
  auto* opener = web_contents();
  content::WebContents* new_window = nullptr;
  {
    content::WebContentsAddedObserver added;
    ASSERT_TRUE(ExecJs(opener, content::JsReplace("window.w = window.open($1)",
                                                  Page("c.com"))));
    new_window = added.GetWebContents();
  }
  ASSERT_TRUE(content::WaitForLoadStop(new_window));
  ASSERT_EQ(Site("c.com"), KeyOf(new_window));
  // The new window's renderer answers beforeunload late, so the opener's
  // navigation waits for the beforeunload timeout.
  ASSERT_TRUE(ExecJs(new_window, R"(
      addEventListener('beforeunload', () => {
        const end = Date.now() + 1000;
        while (Date.now() < end) {}
      });)"));

  const GURL typed = Page("d.com");
  const GURL blank("about:blank?created");
  NavigationOrderRecorder order(new_window);
  content::TestNavigationObserver blank_navigation(blank);
  blank_navigation.WatchExistingWebContents();
  // While the address bar navigation waits to commit, the opener navigates the
  // new window.
  content::CommitMessageDelayer delayer(
      new_window, typed,
      base::BindLambdaForTesting([&](content::RenderFrameHost*) {
        EXPECT_TRUE(
            ExecJs(opener, content::JsReplace("w.location = $1", blank)));
      }));
  new_window->GetController().LoadURL(typed, content::Referrer(),
                                      ui::PAGE_TRANSITION_TYPED, std::string());
  delayer.Wait();
  blank_navigation.Wait();
  ASSERT_EQ(blank, new_window->GetLastCommittedURL());
  // The d.com document, which has no opener value, committed before the
  // about:blank navigation started.
  ASSERT_THAT(
      order.events(),
      testing::ElementsAre("start " + typed.spec(), "finish " + typed.spec(),
                           "start " + blank.spec(), "finish " + blank.spec()));
  EXPECT_EQ(Site("b.com"), KeyOf(new_window));
}

// A tab that the new window opened navigates the new window to about:blank.
// The document uses the new window's opener value, not the other tab's key.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       OtherTabNavigatesNewWindowToAboutBlank) {
  NavigateTo(Page("a.com"));
  content::WebContents* new_window = nullptr;
  {
    content::WebContentsAddedObserver added;
    ASSERT_TRUE(
        ExecJs(web_contents(),
               content::JsReplace("window.open($1, 'target')", Page("b.com"))));
    new_window = added.GetWebContents();
  }
  ASSERT_TRUE(content::WaitForLoadStop(new_window));
  auto* other = OpenNewWindow(new_window, Page("c.com").spec());
  ASSERT_EQ(Site("c.com"), KeyOf(other));
  content::TestNavigationObserver navigation(new_window);
  ASSERT_TRUE(ExecJs(other, "window.open('about:blank', 'target')"));
  navigation.Wait();
  ASSERT_EQ(GURL("about:blank"), new_window->GetLastCommittedURL());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

// A typed URL on another site moves the new window to a new browsing context
// group, which disconnects it from its opener for later navigations. Entries
// already in its history keep their values.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowUrlBarNavigationDisconnectsOpener) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_EQ(new_window, web_contents());
  content::DisableBackForwardCacheForTesting(
      new_window, content::BackForwardCache::TEST_REQUIRES_NO_CACHING);
  const GURL before("about:blank?before");
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window, before));
  ASSERT_EQ(Site("a.com"), KeyOf(new_window));
  NavigateTo(Page("c.com"));
  ASSERT_EQ(Site("c.com"), KeyOf(new_window));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window,
                                                 GURL("about:blank?after")));
  EXPECT_EQ(GURL(), KeyOf(new_window));
  ASSERT_TRUE(content::HistoryGoBack(new_window));
  ASSERT_TRUE(content::HistoryGoBack(new_window));
  ASSERT_EQ(before, new_window->GetLastCommittedURL());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
// Brave on Android only loads extensions with its Android extensions feature.
class ShieldsSettingsOriginExtensionBrowserTest
    : public ShieldsSettingsOriginBrowserTest {
#if BUILDFLAG(IS_ANDROID)
 public:
  ShieldsSettingsOriginExtensionBrowserTest() {
    feature_list_.InitAndEnableFeature(features::kBraveAndroidExtensions);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
#endif  // BUILDFLAG(IS_ANDROID)
};

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginExtensionBrowserTest,
                       ExtensionPageUsesExtensionOrigin) {
  extensions::TestExtensionDir extension_dir;
  extension_dir.WriteManifest(R"({
    "name": "Test",
    "manifest_version": 3,
    "version": "0.1"
  })");
  extension_dir.WriteFile(FILE_PATH_LITERAL("page.html"), "<body></body>");
  extensions::ChromeTestExtensionLoader loader(
      chrome_test_utils::GetProfile(this));
  scoped_refptr<const extensions::Extension> extension =
      loader.LoadExtension(extension_dir.UnpackedPath());
  ASSERT_TRUE(extension);
  NavigateTo(extension->ResolveExtensionURL("/page.html"));
  EXPECT_EQ(extension->origin().GetURL(), KeyOf(web_contents()));
}
#endif  // BUILDFLAG(ENABLE_EXTENSIONS_CORE)

// On Android, the new tab's renderer-initiated about:blank navigation has no
// source SiteInstance, which fails a DCHECK in content's NavigationRequest.
#if !BUILDFLAG(IS_ANDROID)
// A middle click opens the link in a new tab without an opener, which still
// uses the key of the page it was opened from.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       MiddleClickAboutBlankTabUsesOpeningPage) {
  NavigateTo(Page("a.com"));
  auto* tab = MiddleClickLinkTo(web_contents(), GURL("about:blank?clicked"));
  ASSERT_NE(web_contents(), tab);
  ASSERT_EQ(false, EvalJs(tab, "!!window.opener"));
  EXPECT_EQ(Site("a.com"), KeyOf(tab));
}
#endif  // !BUILDFLAG(IS_ANDROID)

// Chrome creates a middle-clicked tab's first navigation before
// DidOpenRequestedURL, so that navigation records the opener value itself.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       MiddleClickTabKeepsOpenerValueForLaterDocuments) {
  NavigateTo(Page("a.com"));
  auto* tab = MiddleClickLinkTo(web_contents(), Page("c.com"));
  ASSERT_EQ(Site("c.com"), KeyOf(tab));
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(tab, GURL("about:blank?self")));
  EXPECT_EQ(Site("a.com"), KeyOf(tab));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       CommittingKeyBeforeObserverOnReusedFrame) {
  NavigateTo(Page("a.com"));
  const GURL destination = Page("c.com");
  std::unique_ptr<ReusedFrameCommitObserver> observer;
  // Register before tab helpers so the accessor runs before Brave's observer.
  auto subscription = content::RegisterWebContentsCreationCallback(
      base::BindLambdaForTesting([&](content::WebContents* contents) {
        ASSERT_FALSE(observer);
        ASSERT_FALSE(
            BraveShieldsWebContentsObserver::FromWebContents(contents));
        observer = std::make_unique<ReusedFrameCommitObserver>(
            contents, Site("a.com"), destination);
      }));
  auto* tab = MiddleClickLinkTo(web_contents(), destination);
  ASSERT_TRUE(observer);
  EXPECT_TRUE(observer->observed());
  EXPECT_EQ(Site("c.com"), KeyOf(tab));
}

// A new window's first navigation commits into the RenderFrameHost of its
// initial empty document when it stays in the same site. The factories for
// the committing document are created while that frame still hosts the
// initial empty document, so they must get the committing document's key.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       DocumentRequestsInReusedFrameUseCommittingDocument) {
  NavigateTo(Page("a.com"));
  auto* opener = AddFrameTo(web_contents(), Page("b.com"));
  ASSERT_TRUE(opener);
  content::WebContents* new_window = nullptr;
  {
    content::WebContentsAddedObserver added;
    ASSERT_TRUE(ExecJs(
        opener,
        content::JsReplace("window.w = window.open($1)",
                           embedded_test_server()->GetURL("c.com", "/hung"))));
    new_window = added.GetWebContents();
  }
  new_window->Stop();
  ASSERT_TRUE(
      new_window->GetController().GetLastCommittedEntry()->IsInitialEntry());
  ASSERT_EQ(Site("a.com"), KeyOf(new_window));
  auto* initial_frame = new_window->GetPrimaryMainFrame();

  CommittingDocumentRequestsObserver observer(new_window);
  content::TestNavigationObserver navigation(new_window);
  ASSERT_TRUE(
      ExecJs(opener, content::JsReplace("w.location = $1", Page("b.com"))));
  navigation.Wait();
  ASSERT_TRUE(navigation.last_navigation_succeeded());
  ASSERT_TRUE(observer.reused_frame());
  ASSERT_EQ(initial_frame, new_window->GetPrimaryMainFrame());
  EXPECT_EQ(Site("a.com"), observer.outgoing_key());
  EXPECT_EQ(Site("b.com"), observer.document_requests_key());
  EXPECT_EQ(Site("b.com"), ShieldsSettingsOrigin::ForDocumentRequests(
                               *new_window->GetPrimaryMainFrame())
                               .GetURL());
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       DocumentRequestsInNewFrameUseCommittingDocument) {
  NavigateTo(Page("a.com"));
  CommittingDocumentRequestsObserver observer(web_contents());
  NavigateTo(Page("b.com"));
  ASSERT_FALSE(observer.reused_frame());
  EXPECT_EQ(Site("b.com"), observer.document_requests_key());
}

// Referrers. Brave caps a cross-origin referrer to its origin unless the
// request's Shields settings allow referrers.

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NavigationReferrerUsesDestinationSettings) {
  AllowReferrers("b.com");
  NavigateTo(Page("a.com"));
  ASSERT_NO_FATAL_FAILURE(SendFullReferrers(web_contents()));
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(web_contents(), EchoReferer("b.com")));
  ExpectReferrer(web_contents(), Page("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NavigationReferrerIgnoresSourceSettings) {
  AllowReferrers("a.com");
  NavigateTo(Page("a.com"));
  ASSERT_NO_FATAL_FAILURE(SendFullReferrers(web_contents()));
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(web_contents(), EchoReferer("b.com")));
  ExpectReferrer(web_contents(), Site("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RedirectedNavigationReferrerUsesEachDestination) {
  AllowReferrers("b.com");
  AllowReferrers("c.com");
  NavigateTo(Page("a.com"));
  ASSERT_NO_FATAL_FAILURE(SendFullReferrers(web_contents()));
  const GURL redirect = embedded_test_server()->GetURL(
      "b.com", "/server-redirect?" + EchoReferer("c.com").spec());
  ASSERT_TRUE(content::NavigateToURLFromRenderer(web_contents(), redirect,
                                                 EchoReferer("c.com")));
  ExpectReferrer(web_contents(), Page("a.com"));
}

// A hop that caps the referrer caps it for the hops after it.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RedirectHopCapsReferrerForLaterHops) {
  AllowReferrers("a.com");
  AllowReferrers("c.com");
  NavigateTo(Page("a.com"));
  ASSERT_NO_FATAL_FAILURE(SendFullReferrers(web_contents()));
  const GURL redirect = embedded_test_server()->GetURL(
      "b.com", "/server-redirect?" + EchoReferer("c.com").spec());
  ASSERT_TRUE(content::NavigateToURLFromRenderer(web_contents(), redirect,
                                                 EchoReferer("c.com")));
  ExpectReferrer(web_contents(), Site("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       FrameNavigationReferrerUsesPageSettings) {
  AllowReferrers("a.com");
  NavigateTo(Page("a.com"));
  ASSERT_NO_FATAL_FAILURE(SendFullReferrers(web_contents()));
  auto* frame = AddFrameTo(web_contents(), EchoReferer("b.com"));
  ASSERT_TRUE(frame);
  ExpectReferrer(frame, Page("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       NewWindowReferrerUsesDestinationSettings) {
  AllowReferrers("b.com");
  NavigateTo(Page("a.com"));
  ASSERT_NO_FATAL_FAILURE(SendFullReferrers(web_contents()));
  auto* new_window = OpenNewWindow(web_contents(), EchoReferer("b.com").spec());
  ExpectReferrer(new_window, Page("a.com"));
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
                       RecreatedAboutBlankPageKeepsKeyOnBack) {
  auto* opener = web_contents();
  auto* new_window = OpenNewWindowFromSandboxedFrame();
  ASSERT_TRUE(new_window);
  content::DisableBackForwardCacheForTesting(
      new_window, content::BackForwardCache::TEST_REQUIRES_NO_CACHING);
  ASSERT_NO_FATAL_FAILURE(LeaveAndReturnToAboutBlankEntry(
      new_window, base::BindLambdaForTesting([&] {
        ASSERT_TRUE(content::NavigateToURL(opener, Page("d.com")));
      })));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RecreatedAboutBlankPageAfterOpenerDestruction) {
  auto* opener = OpenNewWindow(web_contents(), Page("a.com").spec());
  auto* frame = AddFrameTo(opener, Page("b.com"), "allow-scripts allow-popups");
  ASSERT_TRUE(frame);
  auto* new_window = OpenNewWindow(frame, "about:blank");
  // Leave BFCache enabled. Chromium excludes non-HTTP(S) main documents.
  ASSERT_NO_FATAL_FAILURE(LeaveAndReturnToAboutBlankEntry(
      new_window, base::BindLambdaForTesting([&] {
        content::WebContentsDestroyedWatcher destroyed(opener);
        opener->ClosePage();
        destroyed.Wait();
      })));
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       RecreatedAboutBlankPageRestoresDefaults) {
  NavigateTo(GURL("data:text/html,<body></body>"));
  auto* opener = web_contents();
  auto* frame = AddFrameTo(opener, Page("b.com"), "allow-scripts allow-popups");
  ASSERT_TRUE(frame);
  auto* new_window = OpenNewWindow(frame, "about:blank");
  content::DisableBackForwardCacheForTesting(
      new_window, content::BackForwardCache::TEST_REQUIRES_NO_CACHING);
  ASSERT_NO_FATAL_FAILURE(LeaveAndReturnToAboutBlankEntry(
      new_window, base::BindLambdaForTesting([&] {
        ASSERT_TRUE(content::NavigateToURL(opener, Page("b.com")));
      })));
  EXPECT_EQ(GURL(), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       AboutBlankPageKeepsKeyOnReload) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window,
                                                 GURL("about:blank?reload")));
  ASSERT_EQ(Site("a.com"), KeyOf(new_window));
  new_window->GetController().Reload(content::ReloadType::NORMAL, false);
  ASSERT_TRUE(content::WaitForLoadStop(new_window));
  ASSERT_EQ(GURL("about:blank?reload"), new_window->GetLastCommittedURL());
  EXPECT_EQ(Site("a.com"), KeyOf(new_window));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       SessionDataKeepsSiteKey) {
  NavigateTo(Page("a.com"));
  EXPECT_EQ(Site("a.com").spec(),
            RestoredSessionValue(
                web_contents()->GetController().GetLastCommittedEntry(),
                chrome_test_utils::GetProfile(this),
                kShieldsSettingsOriginSessionKey));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       SessionDataKeepsOpenerValue) {
  auto* new_window = OpenAboutBlankNewWindowFromSubFrame();
  ASSERT_TRUE(new_window);
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window, Page("c.com")));
  EXPECT_EQ(
      Site("a.com").spec(),
      RestoredSessionValue(new_window->GetController().GetLastCommittedEntry(),
                           chrome_test_utils::GetProfile(this),
                           kShieldsSettingsOriginOpenerSessionKey));
}

// A saved defaults value is restored as the defaults, not dropped.
IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginBrowserTest,
                       SessionDataKeepsDefaults) {
  NavigateTo(GURL("data:text/html,<body></body>"));
  ASSERT_EQ(GURL(), KeyOf(web_contents()));
  EXPECT_EQ(url::Origin().Serialize(),
            RestoredSessionValue(
                web_contents()->GetController().GetLastCommittedEntry(),
                chrome_test_utils::GetProfile(this),
                kShieldsSettingsOriginSessionKey));
}

#if !BUILDFLAG(IS_ANDROID)
// Session restore. The test server's port changes across the restart, so the
// restored key is compared by scheme and host.

class ShieldsSettingsOriginRestartBrowserTest
    : public ShieldsSettingsOriginBrowserTest {
 protected:
  void LeaveNewWindowForRestart(const GURL& opener_url) {
    SessionStartupPref::SetStartupPref(
        chrome_test_utils::GetProfile(this),
        SessionStartupPref(SessionStartupPref::LAST));
    NavigateTo(opener_url);
    auto* opener = web_contents();
    auto* frame = AddFrameTo(opener, Page("b.com"));
    ASSERT_TRUE(frame);
    auto* new_window = OpenNewWindow(frame, "about:blank");
    ASSERT_TRUE(content::NavigateToURLFromRenderer(
        new_window, GURL("about:blank?restore")));
    ASSERT_EQ(
        "b.com",
        new_window->GetPrimaryMainFrame()->GetLastCommittedOrigin().host());
    content::WebContentsDestroyedWatcher destroyed(opener);
    opener->ClosePage();
    destroyed.Wait();
    ASSERT_EQ(1, browser()->tab_strip_model()->count());
  }

  // Besides the restored new window, the test browser opens about:blank at
  // launch.
  content::WebContents* LoadRestoredNewWindow(
      base::Location location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    auto* new_window = browser()->tab_strip_model()->GetWebContentsAt(0);
    EXPECT_EQ(GURL("about:blank?restore"),
              new_window->GetController().GetVisibleEntry()->GetURL());
    new_window->GetController().LoadIfNecessary();
    EXPECT_TRUE(content::WaitForLoadStop(new_window));
    EXPECT_EQ(GURL("about:blank?restore"), new_window->GetLastCommittedURL());
    EXPECT_FALSE(new_window->GetPrimaryMainFrame()->IsErrorDocument());
    return new_window;
  }
};

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       PRE_RestoresOpenerSiteAfterRestart) {
  LeaveNewWindowForRestart(Page("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       RestoresOpenerSiteAfterRestart) {
  const GURL key = KeyOf(LoadRestoredNewWindow());
  EXPECT_TRUE(key.SchemeIs(url::kHttpScheme));
  EXPECT_EQ("a.com", key.host());
  EXPECT_EQ("/", key.path());
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       PRE_RestoredNewWindowKeepsKeyForNewDocuments) {
  LeaveNewWindowForRestart(Page("a.com"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       RestoredNewWindowKeepsKeyForNewDocuments) {
  auto* new_window = LoadRestoredNewWindow();
  ASSERT_TRUE(content::NavigateToURLFromRenderer(new_window,
                                                 GURL("about:blank?after")));
  const GURL key = KeyOf(new_window);
  EXPECT_TRUE(key.SchemeIs(url::kHttpScheme));
  EXPECT_EQ("a.com", key.host());
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       PRE_RestoresDefaultsAfterRestart) {
  LeaveNewWindowForRestart(GURL("data:text/html,<body></body>"));
}

IN_PROC_BROWSER_TEST_F(ShieldsSettingsOriginRestartBrowserTest,
                       RestoresDefaultsAfterRestart) {
  EXPECT_EQ(GURL(), KeyOf(LoadRestoredNewWindow()));
}
#endif  // !BUILDFLAG(IS_ANDROID)

}  // namespace brave_shields
