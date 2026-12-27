// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/command_line.h"
#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/synchronization/lock.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/thread_annotations.h"
#include "brave/browser/brave_shields/ad_block_service_browsertest.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/brave_shields/brave_shields_web_contents_observer.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom.h"
#include "build/build_config.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/browser/tab_list/tab_list_interface_observer.h"
#include "components/blocked_content/popup_blocker_tab_helper.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/initiator_navigation_state.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/hit_test_region_observer.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/test_utils.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "third_party/blink/public/common/switches.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/point_f.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/brave_shields/brave_shields_tab_helper.h"
#endif

using blocked_content::PopupBlockerTabHelper;
using brave_shields::BraveShieldsWebContentsObserver;
using brave_shields::features::kBraveAdblockPopupBlocking;
using brave_shields::mojom::AdBlockMode;
using brave_shields::prefs::kAdsBlocked;

namespace {

class CommitObserver : public content::WebContentsObserver {
 public:
  explicit CommitObserver(content::WebContents* web_contents)
      : content::WebContentsObserver(web_contents) {}

  bool committed() const { return committed_; }

 private:
  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (handle->IsInPrimaryMainFrame() && handle->HasCommitted() &&
        handle->GetURL().SchemeIsHTTPOrHTTPS()) {
      committed_ = true;
    }
  }

  bool committed_ = false;
};

// Waits until `popup` either commits an http(s) page or is closed, and returns
// true if it was closed.
bool WaitForBlocked(
    content::WebContents* popup,
    const base::Location& location = base::Location::Current()) {
  SCOPED_TRACE(location.ToString());
  content::WebContentsDestroyedWatcher destroyed(popup);
  CommitObserver commit(popup);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return destroyed.IsDestroyed() || commit.committed(); }));
  return destroyed.IsDestroyed();
}

// Waits for a tab to be added to `tab_list`.
class TabAddedWaiter : public TabListInterfaceObserver {
 public:
  explicit TabAddedWaiter(TabListInterface* tab_list) {
    observation_.Observe(tab_list);
  }

  content::WebContents* Wait() {
    run_loop_.Run();
    return tab_->GetContents();
  }

 private:
  // TabListInterfaceObserver:
  void OnTabAdded(TabListInterface& tab_list,
                  tabs::TabInterface* tab,
                  int index) override {
    if (!tab_) {
      tab_ = tab;
      run_loop_.Quit();
    }
  }

  base::RunLoop run_loop_;
  base::ScopedObservation<TabListInterface, TabListInterfaceObserver>
      observation_{this};
  raw_ptr<tabs::TabInterface> tab_ = nullptr;
};

void CloseTab(TabListInterface* tab_list, content::WebContents* contents) {
  content::WebContentsDestroyedWatcher destroyed(contents);
  tab_list->CloseTab(
      tabs::TabInterface::GetFromContents(contents)->GetHandle());
  destroyed.Wait();
}

// The modifier that opens a link in a background tab.
constexpr int kNewTabModifier =
#if BUILDFLAG(IS_MAC)
    blink::WebInputEvent::kMetaKey;
#else
    blink::WebInputEvent::kControlKey;
#endif

}  // namespace

class AdBlockPopupTestBase : public AdBlockServiceTest {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    AdBlockServiceTest::SetUpCommandLine(command_line);
    // Otherwise clicks sent while a page is still loading are dropped.
    command_line->AppendSwitch(blink::switches::kAllowPreCommitInput);
  }

  GURL Url(const std::string& host) {
    return embedded_test_server()->GetURL(host, "/simple.html");
  }

  // A URL on `host` that redirects to `target`.
  GURL RedirectUrl(const std::string& host, const std::string& target) {
    return embedded_test_server()->GetURL(
        host, base::StrCat({"/cross-site/", target, "/simple.html"}));
  }

  brave_shields::BraveShieldsSettingsService* settings() {
    return BraveShieldsSettingsServiceFactory::GetForProfile(profile());
  }

  // Runs `open`, which must make `opener` open a window, and returns true if
  // that window was closed before it committed a page. Otherwise closes it.
  bool OpensBlockedPopup(
      content::WebContents* opener,
      base::OnceClosure open,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    PopupBlockerTabHelper* popup_blocker =
        PopupBlockerTabHelper::FromWebContents(opener);
    const size_t blocked_count = popup_blocker->GetBlockedPopupsCount();
    const int tab_count = GetTabListInterface()->GetTabCount();

    content::WebContents* popup = WaitForPopup(opener, std::move(open));
    const bool blocked = WaitForBlocked(popup);

    if (!blocked) {
      EXPECT_EQ(blocked_count, popup_blocker->GetBlockedPopupsCount());
      content::WebContentsDestroyedWatcher destroyed(popup);
      popup->Close();
      destroyed.Wait();
    }

    EXPECT_EQ(tab_count, GetTabListInterface()->GetTabCount());
    return blocked;
  }

  bool OpensBlockedPopup(
      const content::ToRenderFrameHost& opener,
      const std::string& script,
      const base::Location& location = base::Location::Current()) {
    return OpensBlockedPopup(
        content::WebContents::FromRenderFrameHost(opener.render_frame_host()),
        base::BindLambdaForTesting(
            [&] { content::ExecuteScriptAsync(opener, script); }),
        location);
  }

  bool OpensBlockedPopup(
      const std::string& script,
      const base::Location& location = base::Location::Current()) {
    return OpensBlockedPopup(web_contents(), script, location);
  }

  bool WindowOpenIsBlocked(
      const content::ToRenderFrameHost& opener,
      const GURL& url,
      const base::Location& location = base::Location::Current()) {
    return OpensBlockedPopup(opener, content::JsReplace("window.open($1)", url),
                             location);
  }

  bool WindowOpenIsBlocked(
      const GURL& url,
      const base::Location& location = base::Location::Current()) {
    return WindowOpenIsBlocked(web_contents(), url, location);
  }

  content::WebContents* ReopenBlockedPopup() {
    auto* blocker = PopupBlockerTabHelper::FromWebContents(web_contents());
    const auto requests = blocker->GetBlockedPopupRequests();
    if (requests.size() != 1u) {
      ADD_FAILURE() << "Expected one blocked popup";
      return nullptr;
    }
    TabAddedWaiter added(GetTabListInterface());
#if BUILDFLAG(IS_ANDROID)
    blocker->ShowAllBlockedPopups();
#else
    blocker->ShowBlockedPopup(requests.begin()->first,
                              WindowOpenDisposition::kNewForegroundTab);
#endif  // BUILDFLAG(IS_ANDROID)
    auto* popup = added.Wait();
    return WaitForBlocked(popup) ? nullptr : popup;
  }

  bool NavigateBlankPopup(const content::ToRenderFrameHost& opener,
                          const GURL& target,
                          const std::string& initial = "about:blank") {
    auto* popup = WaitForPopup(
        content::WebContents::FromRenderFrameHost(opener.render_frame_host()),
        base::BindLambdaForTesting([&] {
          content::ExecuteScriptAsync(
              opener,
              content::JsReplace("window.w = window.open($1)", initial));
        }));
    EXPECT_TRUE(base::test::RunUntil([&] {
      return !popup->GetController()
                  .GetLastCommittedEntry()
                  ->GetTimestamp()
                  .is_null();
    }));
    content::ExecuteScriptAsync(opener,
                                content::JsReplace("w.location = $1", target));
    if (WaitForBlocked(popup)) {
      return true;
    }
    CloseTab(GetTabListInterface(), popup);
    return false;
  }

  // Makes `opener` open a window for `url`, and returns it once it has loaded.
  content::WebContents* OpenPopup(const content::ToRenderFrameHost& opener,
                                  const GURL& url) {
    content::WebContents* popup = WaitForPopup(
        content::WebContents::FromRenderFrameHost(opener.render_frame_host()),
        base::BindLambdaForTesting([&] {
          content::ExecuteScriptAsync(
              opener, content::JsReplace("window.open($1)", url));
        }));
    if (WaitForBlocked(popup)) {
      ADD_FAILURE() << "Unexpectedly blocked " << url;
      return nullptr;
    }
    return popup;
  }

  // Makes `popup` navigate itself to `url`, and returns true if it was closed.
  bool NavigatesItselfIsBlocked(
      content::WebContents* popup,
      const GURL& url,
      const base::Location& location = base::Location::Current()) {
    if (!popup) {
      return false;
    }
    content::ExecuteScriptAsync(popup,
                                content::JsReplace("location = $1", url));
    return WaitForBlocked(popup, location);
  }

  // Loads a page with a link to `url` with the id `link`.
  void LoadPageWithLink(const GURL& url,
                        const std::string& rel = "",
                        const std::string& target = "_blank") {
    NavigateToURL(Url("a.com"));
    AddLink(url, rel, target);
  }

  void AddLink(const GURL& url,
               const std::string& rel,
               const std::string& target) {
    ASSERT_TRUE(
        content::ExecJs(web_contents(), content::JsReplace(R"(
          // Match page coordinates to input coordinates on Android.
          const viewport = document.createElement('meta');
          viewport.name = 'viewport';
          viewport.content = 'width=device-width,minimum-scale=1';
          document.head.appendChild(viewport);
          const a = document.createElement('a');
          a.id = 'link';
          a.href = $1;
          a.rel = $2;
          a.target = $3;
          a.textContent = 'link';
          document.body.appendChild(a);
        )",
                                                           url, rel, target)));
  }

  // Sends a real click to the center of the element with the id `id`.
  void Click(
      const std::string& id,
      blink::WebMouseEvent::Button button = blink::WebMouseEvent::Button::kLeft,
      int modifiers = 0) {
    content::WaitForHitTestData(web_contents()->GetPrimaryMainFrame());
    content::SimulateMouseClickAt(
        web_contents(), modifiers, button,
        gfx::ToFlooredPoint(
            content::GetCenterCoordinatesOfElementWithId(web_contents(), id)));
  }

  // Clicks the element with the id `id` and returns whether the window it
  // opened was blocked.
  bool ClickIsBlocked(
      const std::string& id,
      const base::Location& location = base::Location::Current()) {
    return OpensBlockedPopup(web_contents(),
                             base::BindLambdaForTesting([&] { Click(id); }),
                             location);
  }

  // Adds a frame to the active tab and returns it once it has loaded.
  content::RenderFrameHost* AddFrame(const GURL& url,
                                     const std::string& sandbox) {
    const std::string script = R"(
      new Promise(resolve => {
        const e = document.createElement('iframe');
        if ($2) {
          e.sandbox = $2;
        }
        e.src = $1;
        e.onload = () => resolve(document.querySelectorAll('iframe').length);
        document.body.appendChild(e);
      })
    )";
    const int count = content::EvalJs(web_contents(),
                                      content::JsReplace(script, url, sandbox))
                          .ExtractInt();
    return content::ChildFrameAt(web_contents()->GetPrimaryMainFrame(),
                                 count - 1);
  }

  // The URL of the last popup listed in `opener`'s blocked-popup UI.
  GURL LastBlockedPopupUrl(content::WebContents* opener) {
    auto requests = PopupBlockerTabHelper::FromWebContents(opener)
                        ->GetBlockedPopupRequests();
    return requests.empty() ? GURL() : requests.rbegin()->second;
  }

 protected:
  // Runs `open` and returns the window it makes `opener` open.
  content::WebContents* WaitForPopup(content::WebContents* opener,
                                     base::OnceClosure open) {
    content::WebContents* popup = nullptr;
    base::RunLoop run_loop;
    // Not WebContentsAddedObserver, which takes a WebContents the browser
    // creates for something else.
    base::CallbackListSubscription subscription =
        content::RegisterWebContentsCreationCallback(
            base::BindLambdaForTesting([&](content::WebContents* contents) {
              if (!popup &&
                  contents->GetFirstWebContentsInLiveOriginalOpenerChain() ==
                      opener) {
                popup = contents;
                run_loop.Quit();
              }
            }));
    std::move(open).Run();
    run_loop.Run();
    return popup;
  }
};

class AdBlockPopupTest : public AdBlockPopupTestBase {
 public:
  AdBlockPopupTest() {
    feature_list_.InitAndEnableFeature(kBraveAdblockPopupBlocking);
  }

  void SetUpOnMainThread() override {
    embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
        [](const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          const GURL url = request.GetURL();
          if (url.path() != "/popup-redirect") {
            return nullptr;
          }
          auto response =
              std::make_unique<net::test_server::BasicHttpResponse>();
          response->set_code(net::HTTP_FOUND);
          response->AddCustomHeader("Location", std::string(url.query()));
          response->AddCustomHeader("Referrer-Policy", "no-referrer");
          return response;
        }));
    embedded_test_server()->RegisterRequestMonitor(base::BindRepeating(
        &AdBlockPopupTest::OnRequest, base::Unretained(this)));
    AdBlockPopupTestBase::SetUpOnMainThread();
  }

  // Whether the test server got a request for `host`.
  bool WasRequested(const std::string& host) {
    base::AutoLock lock(lock_);
    return std::ranges::any_of(
        requests_, [&](const auto& item) { return item.first.host() == host; });
  }

  struct Request {
    net::test_server::HttpMethod method;
    std::string content;
    std::string content_type;
    std::string referrer;
  };

  std::vector<Request> RequestsFor(const GURL& url) {
    base::AutoLock lock(lock_);
    const auto* found = base::FindOrNull(requests_, url.GetWithoutRef());
    return found ? *found : std::vector<Request>();
  }

  bool PostForm(
      const GURL& url,
      const std::string& value = "blue",
      const std::string& encoding = "application/x-www-form-urlencoded") {
    return OpensBlockedPopup(content::JsReplace(R"(
      {
        const form = document.createElement('form');
        form.action = $1;
        form.method = 'post';
        form.target = '_blank';
        form.enctype = $3;
        const input = document.createElement('input');
        input.name = 'choice';
        input.value = $2;
        form.appendChild(input);
        document.body.appendChild(form);
        form.submit();
      }
    )",
                                                url, value, encoding));
  }

  void ExpectOneFormSubmission(const GURL& url, const std::string& value) {
    auto requests = RequestsFor(url);
    ASSERT_EQ(1u, requests.size());
    EXPECT_EQ(net::test_server::METHOD_POST, requests[0].method);
    EXPECT_EQ("choice=" + value, requests[0].content);
    EXPECT_EQ("application/x-www-form-urlencoded", requests[0].content_type);
  }

  // Middle-clicks or modifier-clicks the element with the id `id`, and returns
  // the tab it opened once it has loaded.
  content::WebContents* OpenInNewTab(const std::string& id,
                                     blink::WebMouseEvent::Button button,
                                     int modifiers) {
    TabAddedWaiter added(GetTabListInterface());
    Click(id, button, modifiers);
    content::WebContents* tab = added.Wait();
    EXPECT_TRUE(content::WaitForLoadStop(tab));
    return tab;
  }

 private:
  void OnRequest(const net::test_server::HttpRequest& request) {
    const auto* host = base::FindOrNull(request.headers, "Host");
    if (!host) {
      return;
    }

    const GURL url(
        base::StrCat({url::kHttpScheme, url::kStandardSchemeSeparator, *host,
                      request.relative_url}));
    const auto header = [&](const char* name) {
      const auto* value = base::FindOrNull(request.headers, name);
      return value ? *value : std::string();
    };
    base::AutoLock lock(lock_);
    requests_[url].push_back({request.method, request.content,
                              header("Content-Type"), header("Referer")});
  }

  base::test::ScopedFeatureList feature_list_;
  base::Lock lock_;
  std::map<GURL, std::vector<Request>> requests_ GUARDED_BY(lock_);
};

class AdBlockPopupDisabledTest : public AdBlockPopupTestBase {
 public:
  AdBlockPopupDisabledTest() {
    feature_list_.InitAndDisableFeature(kBraveAdblockPopupBlocking);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, WindowOpen) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));

  const uint64_t ads_blocked_count =
      profile()->GetPrefs()->GetUint64(kAdsBlocked);
  EXPECT_TRUE(WindowOpenIsBlocked(Url("b.com")));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked),
            ads_blocked_count + 1);
  EXPECT_EQ(Url("b.com"), LastBlockedPopupUrl(web_contents()));

  // Two retries, one origin in Shields.
  const GURL other = Url("b.com").Resolve("/other.html");
  EXPECT_TRUE(WindowOpenIsBlocked(other));
  EXPECT_EQ(other, LastBlockedPopupUrl(web_contents()));
  EXPECT_EQ(2u, PopupBlockerTabHelper::FromWebContents(web_contents())
                    ->GetBlockedPopupsCount());
  EXPECT_EQ(ads_blocked_count + 1,
            profile()->GetPrefs()->GetUint64(kAdsBlocked));
#if !BUILDFLAG(IS_ANDROID)
  auto* helper = brave_shields::BraveShieldsTabHelper::From(
      tabs::TabInterface::GetFromContents(web_contents()));
  ASSERT_TRUE(helper);
  EXPECT_EQ(std::vector<GURL>{url::Origin::Create(other).GetURL()},
            helper->GetBlockedAdsList());
#endif  // !BUILDFLAG(IS_ANDROID)
  EXPECT_FALSE(WasRequested("b.com"));

  EXPECT_FALSE(WindowOpenIsBlocked(Url("c.com")));
  EXPECT_TRUE(WasRequested("c.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, UntypedRule) {
  UpdateAdBlockInstanceWithRules("/simple.html");
  NavigateToURL(Url("a.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("b.com")));
  EXPECT_TRUE(WasRequested("b.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, WindowOpenNoopener) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  EXPECT_TRUE(OpensBlockedPopup(content::JsReplace(
      "window.open($1, '_blank', 'noopener')", Url("b.com"))));
  EXPECT_EQ(Url("b.com"), LastBlockedPopupUrl(web_contents()));
  EXPECT_FALSE(WasRequested("b.com"));
  auto* reopened = ReopenBlockedPopup();
  ASSERT_TRUE(reopened);
  EXPECT_EQ(true, content::EvalJs(reopened, "window.opener === null"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, WindowOpenPopupWindow) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  EXPECT_TRUE(OpensBlockedPopup(
      content::JsReplace("window.open($1, '_blank', 'popup')", Url("b.com"))));
  EXPECT_EQ(Url("b.com"), LastBlockedPopupUrl(web_contents()));
  EXPECT_FALSE(WasRequested("b.com"));
}

// The page gets a window that closes, as it does when uBO closes a popup.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ReturnsClosedWindow) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));

  EXPECT_TRUE(OpensBlockedPopup(content::JsReplace(R"(
    window.w = window.open($1);
    window.ok = w !== null && !navigator.userActivation.isActive;
  )",
                                                   Url("b.com"))));
  EXPECT_EQ(true, content::EvalJs(web_contents(), "ok"));

  EXPECT_EQ(true, content::EvalJs(web_contents(), R"(
    new Promise(resolve => {
      const id = setInterval(() => {
        if (w.closed) {
          clearInterval(id);
          resolve(true);
        }
      }, 10);
    })
  )"));
}

// The user can open a blocked popup from the blocked-popup UI.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, OpenFromBlockedPopupUI) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  const GURL target = Url("b.com").Resolve("?choice=blue#section");
  ASSERT_TRUE(WindowOpenIsBlocked(target));
  ASSERT_FALSE(WasRequested("b.com"));

  content::WebContents* popup = ReopenBlockedPopup();
  ASSERT_TRUE(popup);
  EXPECT_EQ(target, popup->GetLastCommittedURL());
  const auto requests = RequestsFor(target);
  ASSERT_EQ(1u, requests.size());
  EXPECT_EQ(net::test_server::METHOD_GET, requests[0].method);
  EXPECT_EQ(url::Origin::Create(Url("a.com")).GetURL().spec(),
            requests[0].referrer);
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ReopenGetFormWithoutReferrer) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  ASSERT_TRUE(OpensBlockedPopup(content::JsReplace(R"(
    const form = document.createElement('form');
    form.action = $1;
    form.target = '_blank';
    form.rel = 'noreferrer';
    form.innerHTML = '<input name="choice" value="blue">';
    document.body.appendChild(form);
    form.submit();
  )",
                                                   Url("b.com"))));
  ASSERT_FALSE(WasRequested("b.com"));
  auto* popup = ReopenBlockedPopup();
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::WaitForLoadStop(popup));
  EXPECT_EQ(Url("b.com").Resolve("?choice=blue"), popup->GetLastCommittedURL());
  const auto requests = RequestsFor(Url("b.com").Resolve("?choice=blue"));
  ASSERT_EQ(1u, requests.size());
  EXPECT_EQ(net::test_server::METHOD_GET, requests[0].method);
  EXPECT_TRUE(requests[0].referrer.empty());
  EXPECT_EQ("", content::EvalJs(popup, "document.referrer"));
  EXPECT_EQ(true, content::EvalJs(popup, "window.opener === null"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupDisabledTest, WindowOpen) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("b.com")));
}

// A popup rule doesn't block loading the same URL in the current tab.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, NotAPopup) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("b.com"));
  EXPECT_EQ(Url("b.com"), web_contents()->GetLastCommittedURL());

  NavigateToURL(Url("a.com"));
  EXPECT_TRUE(content::NavigateToURLFromRenderer(web_contents(), Url("b.com")));
  EXPECT_EQ(Url("b.com"), web_contents()->GetLastCommittedURL());
}

// `third-party` and `domain=` are checked against the page that opened the
// popup.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, OpenerIsSource) {
  UpdateAdBlockInstanceWithRules(
      "||b.com^$popup,third-party\n||c.com^$popup,domain=a.com");

  NavigateToURL(Url("a.com"));
  EXPECT_TRUE(WindowOpenIsBlocked(Url("b.com")));
  EXPECT_TRUE(WindowOpenIsBlocked(Url("c.com")));

  NavigateToURL(Url("b.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("b.com")));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("c.com")));
}

// A popup opened from a cross-site frame is checked against the frame.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, OpenedFromFrame) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup,domain=b.com");
  NavigateToURL(Url("a.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("c.com")));
  auto* frame = AddFrame(Url("b.com"), "");
  ASSERT_TRUE(WindowOpenIsBlocked(frame, Url("c.com")));
  EXPECT_EQ(Url("c.com"), LastBlockedPopupUrl(web_contents()));

  auto* popup_blocker = PopupBlockerTabHelper::FromWebContents(web_contents());
  const auto requests = popup_blocker->GetBlockedPopupRequests();
  ASSERT_EQ(1u, requests.size());
  content::RenderFrameDeletedObserver deleted(frame);
  ASSERT_TRUE(content::ExecJs(web_contents(),
                              "document.querySelector('iframe').remove()"));
  ASSERT_TRUE(deleted.WaitUntilDeleted());
  const int tab_count = GetTabListInterface()->GetTabCount();
  popup_blocker->ShowBlockedPopup(requests.begin()->first,
                                  WindowOpenDisposition::kNewForegroundTab);
  EXPECT_EQ(tab_count, GetTabListInterface()->GetTabCount());
  EXPECT_EQ(0u, popup_blocker->GetBlockedPopupsCount());
}

// A sandboxed frame has an opaque origin, which matches no `domain=`, so only
// rules without one apply.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, OpenedFromSandboxedFrame) {
  UpdateAdBlockInstanceWithRules(
      "||c.com^$popup,domain=b.com\n"
      "||d.com^$popup\n"
      "@@||d.com^$popup,domain=b.com");
  NavigateToURL(Url("a.com"));
  content::RenderFrameHost* frame =
      AddFrame(Url("b.com"), "allow-scripts allow-popups");
  ASSERT_TRUE(frame->GetLastCommittedOrigin().opaque());
  EXPECT_FALSE(WindowOpenIsBlocked(frame, Url("c.com")));
  EXPECT_TRUE(WindowOpenIsBlocked(frame, Url("d.com")));
  EXPECT_FALSE(WasRequested("d.com"));
}

// A popup opened by a blank window uses the site that opened the blank window,
// which the blank window's origin comes from.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, OpenedFromBlankWindow) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup,domain=a.com");
  NavigateToURL(Url("a.com"));
  content::WebContents* blank = WaitForPopup(
      web_contents(), base::BindLambdaForTesting([&] {
        content::ExecuteScriptAsync(web_contents(), "window.open()");
      }));
  EXPECT_TRUE(WindowOpenIsBlocked(blank, Url("b.com")));
}

// In standard mode third-party popups are blocked and first-party popups are
// left alone, like other first-party requests.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, StandardMode) {
  UpdateAdBlockInstanceWithRules("||a.com^$popup\n||b.com^$popup");
  settings()->SetAdBlockMode(AdBlockMode::STANDARD, Url("a.com"));
  NavigateToURL(Url("a.com"));
  EXPECT_TRUE(WindowOpenIsBlocked(Url("b.com")));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("a.com")));

  settings()->SetAdBlockMode(AdBlockMode::AGGRESSIVE, Url("a.com"));
  EXPECT_TRUE(WindowOpenIsBlocked(Url("a.com")));
}

// Shields down on the opener's page or for the popup's URL lets it through.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ShieldsSettings) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));

  settings()->SetBraveShieldsEnabled(false, Url("b.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("b.com")));

  settings()->SetBraveShieldsEnabled(true, Url("b.com"));
  settings()->SetBraveShieldsEnabled(false, Url("a.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("b.com")));

  // With Shields up on both sites, only the opener's ad-block mode applies.
  settings()->SetBraveShieldsEnabled(true, Url("a.com"));
  settings()->SetAdBlockMode(AdBlockMode::ALLOW, Url("b.com"));
  EXPECT_TRUE(WindowOpenIsBlocked(Url("b.com")));

  settings()->SetAdBlockMode(AdBlockMode::STANDARD, Url("b.com"));
  settings()->SetAdBlockMode(AdBlockMode::ALLOW, Url("a.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("b.com")));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, PopupPermissionForTopLevelPage) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* frame = AddFrame(Url("b.com"), "");
  auto* map = HostContentSettingsMapFactory::GetForProfile(profile());
  map->SetContentSettingDefaultScope(
      Url("b.com"), GURL(), ContentSettingsType::POPUPS, CONTENT_SETTING_ALLOW);
  EXPECT_TRUE(WindowOpenIsBlocked(frame, Url("c.com")));

  // The blocked-popup UI grants permission to the top-level page.
  map->SetNarrowestContentSetting(Url("a.com"), Url("a.com"),
                                  ContentSettingsType::POPUPS,
                                  CONTENT_SETTING_ALLOW);
  EXPECT_FALSE(WindowOpenIsBlocked(frame, Url("c.com")));
  EXPECT_TRUE(WasRequested("c.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, GlobalPopupPermission) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* map = HostContentSettingsMapFactory::GetForProfile(profile());
  map->SetDefaultContentSetting(ContentSettingsType::POPUPS,
                                CONTENT_SETTING_ALLOW);
  EXPECT_FALSE(WindowOpenIsBlocked(RedirectUrl("c.com", "b.com")));
  EXPECT_TRUE(WasRequested("b.com"));
  EXPECT_TRUE(LastBlockedPopupUrl(web_contents()).is_empty());

  map->SetContentSettingDefaultScope(
      Url("a.com"), GURL(), ContentSettingsType::POPUPS, CONTENT_SETTING_BLOCK);
  EXPECT_TRUE(WindowOpenIsBlocked(Url("b.com")));
}

// Each hop is checked with the Shields setting of its own URL.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, RedirectTargetShieldsDown) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  settings()->SetBraveShieldsEnabled(false, Url("b.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(RedirectUrl("c.com", "b.com")));
  EXPECT_TRUE(WasRequested("b.com"));

  settings()->SetBraveShieldsEnabled(true, Url("b.com"));
  settings()->SetBraveShieldsEnabled(false, Url("c.com"));
  EXPECT_TRUE(WindowOpenIsBlocked(RedirectUrl("c.com", "b.com")));
}

// A frame navigating the window it opened is checked against the frame, not its
// tab.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, FrameNavigatesPopup) {
  UpdateAdBlockInstanceWithRules(
      "||c.com^$popup,domain=b.com\n||d.com^$popup,domain=a.com");
  NavigateToURL(Url("a.com"));
  content::RenderFrameHost* frame = AddFrame(Url("b.com"), "");
  EXPECT_TRUE(NavigateBlankPopup(frame, Url("c.com")));
  EXPECT_FALSE(NavigateBlankPopup(frame, Url("d.com")));
  EXPECT_FALSE(WasRequested("c.com"));
}

// A popup navigating itself is checked against the frame that opened it.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, NavigatesItselfOpenedFromFrame) {
  UpdateAdBlockInstanceWithRules(
      "||c.com^$popup,domain=b.com\n||d.com^$popup,domain=a.com");
  NavigateToURL(Url("a.com"));
  content::WebContents* tab = web_contents();
  content::RenderFrameHost* frame = AddFrame(Url("b.com"), "");
  EXPECT_TRUE(
      NavigatesItselfIsBlocked(OpenPopup(frame, Url("e.com")), Url("c.com")));
  EXPECT_TRUE(LastBlockedPopupUrl(tab).is_empty());
  EXPECT_FALSE(WasRequested("c.com"));
  EXPECT_FALSE(
      NavigatesItselfIsBlocked(OpenPopup(frame, Url("e.com")), Url("d.com")));
}

// A popup navigating itself is checked against the page that opened it, with
// that site's current settings, after the opener tab has gone to another site.
// The other site doesn't get the blocked-popup UI.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, NavigatesItselfAfterOpenerNavigates) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup,domain=a.com");
  // The popups open as the active tab.
  content::WebContents* tab = web_contents();

  ASSERT_TRUE(content::NavigateToURL(tab, Url("a.com")));
  content::WebContents* popup = OpenPopup(tab, Url("e.com"));
  ASSERT_TRUE(content::NavigateToURL(tab, Url("f.com")));
  const auto count = profile()->GetPrefs()->GetUint64(kAdsBlocked);
  EXPECT_TRUE(NavigatesItselfIsBlocked(popup, Url("b.com")));
  EXPECT_EQ(count, profile()->GetPrefs()->GetUint64(kAdsBlocked));
  EXPECT_FALSE(WasRequested("b.com"));
  EXPECT_EQ(
      0u, PopupBlockerTabHelper::FromWebContents(tab)->GetBlockedPopupsCount());

  ASSERT_TRUE(content::NavigateToURL(tab, Url("a.com")));
  popup = OpenPopup(tab, Url("e.com"));
  ASSERT_TRUE(content::NavigateToURL(tab, Url("f.com")));
  settings()->SetBraveShieldsEnabled(false, Url("a.com"));
  EXPECT_FALSE(NavigatesItselfIsBlocked(popup, Url("b.com")));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, SameOriginReplacement) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* tab = web_contents();
  auto* popup = OpenPopup(tab, Url("c.com"));
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::NavigateToURL(tab, Url("a.com").Resolve("?page=2")));
  const auto count = profile()->GetPrefs()->GetUint64(kAdsBlocked);
  EXPECT_TRUE(NavigatesItselfIsBlocked(popup, Url("b.com")));
  EXPECT_EQ(count, profile()->GetPrefs()->GetUint64(kAdsBlocked));
  EXPECT_TRUE(LastBlockedPopupUrl(tab).is_empty());
  auto* observer = BraveShieldsWebContentsObserver::FromWebContents(tab);
  ASSERT_TRUE(observer);
  EXPECT_FALSE(observer->IsBlockedSubresource(
      url::Origin::Create(Url("b.com")).GetURL().spec()));
}

// A popup navigating itself is still checked after its opener tab is closed.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, NavigatesItselfAfterOpenerClosed) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup,domain=a.com");
  NavigateToURL(Url("a.com"));
  content::WebContents* tab =
      GetTabListInterface()->OpenTab(Url("a.com"), -1)->GetContents();
  ASSERT_TRUE(content::WaitForLoadStop(tab));
  content::WebContents* popup = OpenPopup(tab, Url("e.com"));
  CloseTab(GetTabListInterface(), tab);
  EXPECT_TRUE(NavigatesItselfIsBlocked(popup, Url("b.com")));
  EXPECT_FALSE(WasRequested("b.com"));
}

// A blank window that its opener fills with a script, which then navigates it,
// is checked against the frame that opened it.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, BlankWindowNavigatesItself) {
  UpdateAdBlockInstanceWithRules(
      "||c.com^$popup,domain=b.com\n||d.com^$popup,domain=a.com");
  NavigateToURL(Url("a.com"));
  content::RenderFrameHost* frame = AddFrame(Url("b.com"), "");
  const std::string script = R"(
    {
      const w = window.open();
      const script = w.document.createElement('script');
      script.textContent = 'location = ' + JSON.stringify($1);
      w.document.body.appendChild(script);
    }
  )";
  EXPECT_TRUE(
      OpensBlockedPopup(frame, content::JsReplace(script, Url("c.com"))));
  EXPECT_FALSE(WasRequested("c.com"));
  EXPECT_FALSE(
      OpensBlockedPopup(frame, content::JsReplace(script, Url("d.com"))));
  EXPECT_TRUE(OpensBlockedPopup(content::JsReplace(script, Url("d.com"))));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, BlankThenNavigate) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  EXPECT_TRUE(OpensBlockedPopup(content::JsReplace(
      "{ const w = window.open(); w.location = $1; }", Url("b.com"))));
  EXPECT_TRUE(NavigateBlankPopup(web_contents(), Url("b.com")));
  EXPECT_FALSE(WasRequested("b.com"));
}

// Only the redirect target matches, so the first hop is requested and the
// redirect isn't followed. uBO also checks after a redirect.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, WindowOpenRedirect) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  const GURL target = Url("b.com").Resolve("?destination=marker");
  const GURL redirect = embedded_test_server()->GetURL(
      "c.com", base::StrCat({"/popup-redirect?", target.spec()}));
  EXPECT_TRUE(
      OpensBlockedPopup(content::JsReplace("window.open($1)", redirect)));
  EXPECT_TRUE(WasRequested("c.com"));
  EXPECT_FALSE(WasRequested("b.com"));
  EXPECT_EQ(redirect, LastBlockedPopupUrl(web_contents()));
  auto* observer =
      BraveShieldsWebContentsObserver::FromWebContents(web_contents());
  ASSERT_TRUE(observer);
  EXPECT_TRUE(observer->IsBlockedSubresource(
      url::Origin::Create(Url("b.com")).GetURL().spec()));
  EXPECT_FALSE(observer->IsBlockedSubresource(target.spec()));
  EXPECT_FALSE(observer->IsBlockedSubresource(redirect.spec()));
  ASSERT_EQ(1u, RequestsFor(redirect).size());
  auto* reopened = ReopenBlockedPopup();
  ASSERT_TRUE(reopened);
  EXPECT_EQ(target, reopened->GetLastCommittedURL());
  const auto requests = RequestsFor(redirect);
  ASSERT_EQ(2u, requests.size());
  EXPECT_EQ(net::test_server::METHOD_GET, requests.back().method);
  EXPECT_FALSE(requests.front().referrer.empty());
  EXPECT_EQ(requests.front().referrer, requests.back().referrer);
  const auto final_requests = RequestsFor(target);
  ASSERT_EQ(1u, final_requests.size());
  EXPECT_TRUE(final_requests[0].referrer.empty());
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ClickedLinkRedirect) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  LoadPageWithLink(RedirectUrl("c.com", "b.com"));
  EXPECT_TRUE(ClickIsBlocked("link"));
  EXPECT_TRUE(WasRequested("c.com"));
  EXPECT_FALSE(WasRequested("b.com"));
}

// The retry belongs to the popup's document, even after its tab is gone.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ReopenSelfNavigation) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup,domain=a.com");
  NavigateToURL(Url("a.com"));
  auto* opener = web_contents();
  auto* popup = OpenPopup(opener, Url("b.com"));
  ASSERT_TRUE(popup);
  const auto token = popup->GetPrimaryMainFrame()->GetGlobalFrameToken();
  const auto target = Url("c.com");
  content::ExecuteScriptAsyncWithoutUserGesture(
      popup, content::JsReplace("location.replace($1)", target));
  ASSERT_TRUE(WaitForBlocked(popup));
  EXPECT_FALSE(WasRequested("c.com"));
  ASSERT_EQ(target, LastBlockedPopupUrl(opener));

  class RetryObserver : public content::TestNavigationObserver {
   public:
    using TestNavigationObserver::TestNavigationObserver;

    void NavigationOfInterestDidFinish(
        content::NavigationHandle* handle) override {
      EXPECT_TRUE(handle->GetInitiatorNavigationState());
      EXPECT_TRUE(handle->IsRendererInitiated());
    }
  };
  RetryObserver navigation(target);
  navigation.StartWatchingNewWebContents();
  auto* reopened = ReopenBlockedPopup();
  ASSERT_TRUE(reopened);
  ASSERT_EQ(target, reopened->GetLastCommittedURL());
  navigation.Wait();
  EXPECT_EQ(url::Origin::Create(Url("b.com")),
            navigation.last_initiator_origin());
  ASSERT_TRUE(navigation.last_initiator_frame_token());
  EXPECT_EQ(token, content::GlobalRenderFrameHostToken(
                       navigation.last_initiator_process_id(),
                       *navigation.last_initiator_frame_token()));
  EXPECT_TRUE(LastBlockedPopupUrl(opener).is_empty());
  EXPECT_EQ(true, content::EvalJs(reopened, "window.opener === null"));
  EXPECT_EQ("", content::EvalJs(reopened, "document.referrer"));
  const auto requests = RequestsFor(target);
  ASSERT_EQ(1u, requests.size());
  EXPECT_EQ(net::test_server::METHOD_GET, requests[0].method);
  EXPECT_TRUE(requests[0].referrer.empty());
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ReopenLinkClickedInsidePopup) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* opener = web_contents();
  auto* popup = OpenPopup(opener, Url("b.com"));
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::WaitForLoadStop(popup));
  ASSERT_EQ(popup, web_contents());
  const auto target = Url("c.com");
  ASSERT_NO_FATAL_FAILURE(AddLink(target, "", "_self"));
  content::WebContentsDestroyedWatcher closed(popup);
  Click("link");
  closed.Wait();
  EXPECT_FALSE(WasRequested("c.com"));
  ASSERT_EQ(target, LastBlockedPopupUrl(opener));
  auto* reopened = ReopenBlockedPopup();
  ASSERT_TRUE(reopened);
  EXPECT_EQ(target, reopened->GetLastCommittedURL());
  EXPECT_EQ(1u, RequestsFor(target).size());
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest,
                       SelfNavigationWithoutOpenerHasNoRetry) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* opener = web_contents();
  auto* popup = OpenPopup(opener, Url("b.com"));
  ASSERT_TRUE(popup);
  ASSERT_TRUE(content::ExecJs(popup, "window.opener = null;"));
  EXPECT_TRUE(NavigatesItselfIsBlocked(popup, Url("c.com")));
  EXPECT_TRUE(LastBlockedPopupUrl(opener).is_empty());
  EXPECT_FALSE(WasRequested("c.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, RedirectedSelfNavigationHasNoRetry) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* opener = web_contents();
  EXPECT_TRUE(NavigatesItselfIsBlocked(OpenPopup(opener, Url("b.com")),
                                       RedirectUrl("d.com", "c.com")));
  EXPECT_TRUE(WasRequested("d.com"));
  EXPECT_FALSE(WasRequested("c.com"));
  EXPECT_TRUE(LastBlockedPopupUrl(opener).is_empty());
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest,
                       SandboxedPopupHasNoSelfNavigationRetry) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* opener = web_contents();
  // Keep a non-opaque origin so only the sandbox rules out a retry.
  const auto url = embedded_test_server()->GetURL(
      "b.com",
      "/set-header?Content-Security-Policy: sandbox allow-scripts "
      "allow-same-origin");
  auto* popup = OpenPopup(opener, url);
  ASSERT_TRUE(popup);
  ASSERT_FALSE(popup->GetPrimaryMainFrame()->GetLastCommittedOrigin().opaque());
  EXPECT_TRUE(NavigatesItselfIsBlocked(popup, Url("c.com")));
  EXPECT_TRUE(LastBlockedPopupUrl(opener).is_empty());
  EXPECT_FALSE(WasRequested("c.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, PopupSubframeCannotQueueRetry) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* opener = web_contents();
  auto* popup = OpenPopup(opener, Url("b.com"));
  ASSERT_TRUE(popup);
  ASSERT_EQ(popup, web_contents());
  auto* child = AddFrame(Url("b.com"), "");
  ASSERT_TRUE(child);
  content::ExecuteScriptAsync(
      child, content::JsReplace("top.location = $1", Url("c.com")));
  EXPECT_TRUE(WaitForBlocked(popup));
  EXPECT_TRUE(LastBlockedPopupUrl(opener).is_empty());
  EXPECT_FALSE(WasRequested("c.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, FormInsidePopupHasNoRetry) {
  UpdateAdBlockInstanceWithRules("||c.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* opener = web_contents();
  for (const auto* method : {"get", "post"}) {
    SCOPED_TRACE(method);
    auto* popup = OpenPopup(opener, Url("b.com"));
    ASSERT_TRUE(popup);
    content::ExecuteScriptAsync(popup,
                                content::JsReplace(R"(
      const form = document.createElement('form');
      form.action = $1;
      form.method = $2;
      document.body.appendChild(form);
      form.submit();
    )",
                                                   Url("c.com"), method));
    ASSERT_TRUE(WaitForBlocked(popup));
    EXPECT_TRUE(LastBlockedPopupUrl(opener).is_empty());
    EXPECT_FALSE(WasRequested("c.com"));
  }
}

// Keep query strings and fragments from the popup out of the opener's UI.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, NavigatesItself) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  auto* tab = web_contents();
  auto* observer = BraveShieldsWebContentsObserver::FromWebContents(tab);
  ASSERT_TRUE(observer);
  for (const auto* suffix : {"?test=value", "#marker"}) {
    const GURL target = Url("b.com").Resolve(suffix);
    SCOPED_TRACE(target);
    EXPECT_TRUE(NavigatesItselfIsBlocked(OpenPopup(tab, Url("c.com")), target));
    EXPECT_FALSE(WasRequested("b.com"));
    EXPECT_TRUE(LastBlockedPopupUrl(tab).is_empty());
    EXPECT_TRUE(observer->IsBlockedSubresource(
        url::Origin::Create(target).GetURL().spec()));
    EXPECT_FALSE(observer->IsBlockedSubresource(target.spec()));
    EXPECT_FALSE(observer->IsBlockedSubresource(target.GetWithoutRef().spec()));
  }
}

// A blank window is checked when its opener navigates it after it has opened,
// like uBO.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, BlankWindowNavigatedLater) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  EXPECT_TRUE(NavigateBlankPopup(web_contents(), Url("b.com"), ""));
  EXPECT_FALSE(WasRequested("b.com"));
}

// `method=` is checked against the method of the popup's request.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, RequestMethod) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup,method=post");
  NavigateToURL(Url("a.com"));
  EXPECT_FALSE(WindowOpenIsBlocked(Url("b.com")));
  for (const bool filter_post : {true, false}) {
    if (!filter_post) {
      UpdateAdBlockInstanceWithRules("||b.com^$popup,method=get");
    }
    for (const std::string code : {"301", "302", "303", "307", "308"}) {
      const bool preserves_post = code == "307" || code == "308";
      const GURL target = Url("b.com").Resolve(
          base::StrCat({"?", code, filter_post ? "post" : "get"}));
      SCOPED_TRACE(target.spec());
      const GURL redirect = embedded_test_server()->GetURL(
          "c.com",
          base::StrCat({"/server-redirect-", code, "?", target.spec()}));
      const bool blocked = preserves_post == filter_post;
      EXPECT_EQ(blocked, PostForm(redirect));
      ExpectOneFormSubmission(redirect, "blue");
      // Even a GET after a redirect must never offer the original POST.
      EXPECT_TRUE(LastBlockedPopupUrl(web_contents()).is_empty());
      if (blocked) {
        EXPECT_TRUE(RequestsFor(target).empty());
      } else if (preserves_post) {
        ExpectOneFormSubmission(target, "blue");
      } else {
        const auto requests = RequestsFor(target);
        ASSERT_EQ(1u, requests.size());
        EXPECT_EQ(net::test_server::METHOD_GET, requests[0].method);
        EXPECT_TRUE(requests[0].content.empty());
      }
    }
  }

  UpdateAdBlockInstanceWithRules("||d.com^$popup,method=post");
  const GURL direct = Url("d.com").Resolve("?retry");
  auto* opener = web_contents();
  const auto count = profile()->GetPrefs()->GetUint64(kAdsBlocked);
  ASSERT_TRUE(PostForm(direct));
  EXPECT_EQ(count + 1, profile()->GetPrefs()->GetUint64(kAdsBlocked));
  ASSERT_FALSE(WasRequested("d.com"));
  ASSERT_EQ(direct, LastBlockedPopupUrl(opener));
  auto* reopened = ReopenBlockedPopup();
  ASSERT_TRUE(reopened);
  ASSERT_TRUE(content::WaitForLoadStop(reopened));
  EXPECT_TRUE(LastBlockedPopupUrl(opener).is_empty());
  ExpectOneFormSubmission(direct, "blue");
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ReopenMultipartForm) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  const GURL target = Url("b.com");
  ASSERT_TRUE(PostForm(target, "blue", "multipart/form-data"));
  ASSERT_FALSE(WasRequested("b.com"));
  ASSERT_TRUE(ReopenBlockedPopup());
  const auto requests = RequestsFor(target);
  ASSERT_EQ(1u, requests.size());
  const auto& request = requests[0];
  EXPECT_EQ(net::test_server::METHOD_POST, request.method);
  const std::string prefix = "multipart/form-data; boundary=";
  ASSERT_TRUE(request.content_type.starts_with(prefix));
  const auto boundary = request.content_type.substr(prefix.size());
  ASSERT_FALSE(boundary.empty());
  EXPECT_EQ(base::StrCat({"--", boundary,
                          "\r\nContent-Disposition: form-data; "
                          "name=\"choice\"\r\n\r\nblue\r\n--",
                          boundary, "--\r\n"}),
            request.content);
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, SensitiveFormHasNoRetry) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  ASSERT_TRUE(OpensBlockedPopup(content::JsReplace(R"(
    const form = document.createElement('form');
    form.action = $1;
    form.target = '_blank';
    form.method = 'post';
    form.innerHTML = '<input type="password" name="dummy" value="marker">';
    document.body.appendChild(form);
    form.submit();
  )",
                                                   Url("b.com"))));
  EXPECT_TRUE(LastBlockedPopupUrl(web_contents()).is_empty());
  EXPECT_FALSE(WasRequested("b.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ShowAllBlockedPopups) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  const auto get = Url("b.com").Resolve("?get");
  const auto first = Url("b.com").Resolve("?first");
  const auto second = Url("b.com").Resolve("?second");
  auto* opener = web_contents();
  auto* blocker = PopupBlockerTabHelper::FromWebContents(opener);
  ASSERT_TRUE(WindowOpenIsBlocked(get));
  ASSERT_TRUE(PostForm(first, "blue"));
  ASSERT_TRUE(PostForm(second, "green"));
  ASSERT_EQ(3u, blocker->GetBlockedPopupsCount());
  ASSERT_FALSE(WasRequested("b.com"));

  auto* tabs = GetTabListInterface();
  const int before = tabs->GetTabCount();
  blocker->ShowAllBlockedPopups();
  EXPECT_EQ(0u, blocker->GetBlockedPopupsCount());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return tabs->GetTabCount() == before + 3; }));
  for (int i = 0; i < tabs->GetTabCount(); ++i) {
    auto* tab = tabs->GetTab(i)->GetContents();
    if (tab != opener) {
      ASSERT_TRUE(content::WaitForLoadStop(tab));
    }
  }
  const auto requests = RequestsFor(get);
  ASSERT_EQ(1u, requests.size());
  EXPECT_EQ(net::test_server::METHOD_GET, requests[0].method);
  ExpectOneFormSubmission(first, "blue");
  ExpectOneFormSubmission(second, "green");
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, NavigationClearsFormRetry) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  ASSERT_TRUE(PostForm(Url("b.com")));
  auto* blocker = PopupBlockerTabHelper::FromWebContents(web_contents());
  ASSERT_EQ(1u, blocker->GetBlockedPopupsCount());
  NavigateToURL(Url("a.com").Resolve("?replacement"));
  EXPECT_EQ(0u, blocker->GetBlockedPopupsCount());
  EXPECT_FALSE(WasRequested("b.com"));
}

// uBO lets a popup through when it's for the link the user clicked. Here it's
// blocked and listed in the blocked-popup UI.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ClickedLink) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  LoadPageWithLink(Url("b.com"));
  EXPECT_TRUE(ClickIsBlocked("link"));
  EXPECT_EQ(Url("b.com"), LastBlockedPopupUrl(web_contents()));
  EXPECT_FALSE(WasRequested("b.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ClickedLinkWithOpener) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  LoadPageWithLink(Url("b.com"), "opener");
  EXPECT_TRUE(ClickIsBlocked("link"));
  EXPECT_EQ(Url("b.com"), LastBlockedPopupUrl(web_contents()));
  EXPECT_FALSE(WasRequested("b.com"));
}

IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, ScriptClickedLink) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  LoadPageWithLink(Url("b.com"));
  EXPECT_TRUE(OpensBlockedPopup("link.click()"));
  LoadPageWithLink(Url("b.com"), "opener");
  EXPECT_TRUE(OpensBlockedPopup("link.click()"));
  EXPECT_FALSE(WasRequested("b.com"));
}

// An invisible link over the page, so a click anywhere opens a popup.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, InvisibleOverlayLink) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup");
  NavigateToURL(Url("a.com"));
  ASSERT_TRUE(
      content::ExecJs(web_contents(), content::JsReplace(R"(
        document.body.innerHTML =
            '<div id="box" style="width:200px;height:200px"></div>';
        const a = document.createElement('a');
        a.href = $1;
        a.target = '_blank';
        a.style = 'position:fixed;inset:0;opacity:0';
        document.body.appendChild(a);
      )",
                                                         Url("b.com"))));
  EXPECT_TRUE(ClickIsBlocked("box"));
  EXPECT_FALSE(WasRequested("b.com"));
}

// The page cancels the click on a link and opens a window itself, for the
// link's URL or another one.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, CancelledClickOpensWindow) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup\n||d.com^$popup");
  LoadPageWithLink(Url("b.com"));
  ASSERT_TRUE(content::ExecJs(web_contents(), R"(
    link.addEventListener('click', (e) => {
      e.preventDefault();
      window.open(window.target || link.href);
    });
  )"));
  EXPECT_TRUE(ClickIsBlocked("link"));
  EXPECT_EQ(Url("b.com"), LastBlockedPopupUrl(web_contents()));

  ASSERT_TRUE(content::ExecJs(
      web_contents(), content::JsReplace("window.target = $1", Url("d.com"))));
  EXPECT_TRUE(ClickIsBlocked("link"));
  EXPECT_EQ(Url("d.com"), LastBlockedPopupUrl(web_contents()));
  EXPECT_FALSE(WasRequested("b.com"));
  EXPECT_FALSE(WasRequested("d.com"));
}

// A middle-click or modifier-click opens a tab without an opener, which isn't a
// popup, even when that tab navigates itself afterwards.
IN_PROC_BROWSER_TEST_F(AdBlockPopupTest, LinkOpenedInNewTab) {
  UpdateAdBlockInstanceWithRules("||b.com^$popup\n||d.com^$popup");

  for (const char* target : {"", "_blank"}) {
    for (const auto& [button, modifiers] :
         {std::pair(blink::WebMouseEvent::Button::kMiddle, 0),
          std::pair(blink::WebMouseEvent::Button::kLeft, kNewTabModifier)}) {
      SCOPED_TRACE(testing::Message()
                   << "target=" << target << " modifiers=" << modifiers);
      LoadPageWithLink(Url("b.com"), "", target);
      content::WebContents* tab = OpenInNewTab("link", button, modifiers);
      EXPECT_EQ(Url("b.com"), tab->GetLastCommittedURL());
      EXPECT_EQ(WindowOpenDisposition::kUnknown,
                tab->GetOriginalWindowOpenDisposition());

      EXPECT_TRUE(content::NavigateToURLFromRenderer(tab, Url("d.com")));
      EXPECT_EQ(Url("d.com"), tab->GetLastCommittedURL());
      CloseTab(GetTabListInterface(), tab);
    }
  }
}
