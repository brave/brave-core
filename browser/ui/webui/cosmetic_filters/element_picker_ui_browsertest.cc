// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <string>
#include <string_view>

#include "base/path_service.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/cosmetic_filters/cosmetic_filters_tab_helper.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/constants/webui_url_constants.h"
#include "build/build_config.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_frame_navigation_observer.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "ui/base/page_transition_types.h"
#include "ui/events/keycodes/dom/dom_code.h"
#include "ui/events/keycodes/dom/dom_key.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "url/gurl.h"

namespace cosmetic_filters {

namespace {

// Mirrors how the renderer creates the picker frame: from the cosmetic filters
// isolated world, not from page script.
constexpr int32_t kIsolatedWorldId = ISOLATED_WORLD_ID_BRAVE_INTERNAL;

constexpr char kCreateFrame[] = R"(
  const frame = document.createElement('iframe')
  frame.id = 'picker'
  document.documentElement.appendChild(frame)
)";

// The card's frame starts out zero sized: the page agent only gives it a box
// once the card has reported the size it rendered at.
constexpr char kWaitForViewport[] = R"(
  new Promise((resolve) => {
    if (window.innerHeight > 0) {
      resolve(window.innerHeight)
      return
    }
    window.addEventListener('resize', () => {
      if (window.innerHeight > 0) {
        resolve(window.innerHeight)
      }
    })
  })
)";

// Two boxes to point the picker at. The page is laid out at device width,
// because a mobile viewport otherwise lays out wider than the device and
// scales down to fit, which would put CSS pixels and the coordinates the
// simulated input uses in different scales. The boxes sit in the top half of
// the viewport, clear of the card.
constexpr char kAddTargets[] = R"(
  const meta = document.createElement('meta')
  meta.name = 'viewport'
  meta.content = 'width=device-width,minimum-scale=1'
  document.head.appendChild(meta)

  const add = (id, top) => {
    const elem = document.createElement('div')
    elem.id = id
    elem.style.cssText =
      `position:fixed;left:10%;top:${top};width:80%;height:15%`
    document.body.appendChild(elem)
  }
  add('picker-target-a', '5%')
  add('picker-target-b', '25%')
)";

constexpr char kTargetA[] = "picker-target-a";
constexpr char kTargetB[] = "picker-target-b";

// Records what the page agent hit tests and what it reports to the card. Both
// run in this world, so hooking them here sees every call the agent makes.
constexpr char kInstrumentPicker[] = R"(
  window.hits = []
  window.reports = []
  const hitTest = Document.prototype.elementFromPoint
  Document.prototype.elementFromPoint = function (x, y) {
    const elem = hitTest.call(this, x, y)
    window.hits.push(elem === null ? '' : elem.id)
    return elem
  }
  const report = cf_worker.onTargetSelected
  cf_worker.onTargetSelected = (isValid, selector) => {
    window.reports.push(selector)
    report.call(cf_worker, isValid, selector)
  }
)";

#if !BUILDFLAG(IS_ANDROID)
constexpr char kWaitForHit[] = R"(
  new Promise((resolve) => {
    const check = () => {
      if (window.hits.includes($1)) {
        resolve(true)
      } else {
        setTimeout(check, 10)
      }
    }
    check()
  })
)";
#endif  // BUILDFLAG(IS_ANDROID)

constexpr char kWaitForReport[] = R"(
  new Promise((resolve) => {
    const check = () => {
      const last = window.reports.at(-1)
      if (last !== undefined && last.includes('#' + $1)) {
        resolve(true)
      } else {
        setTimeout(check, 10)
      }
    }
    check()
  })
)";

#if !BUILDFLAG(IS_ANDROID)
// Mouse moves are dispatched at the start of a frame, so anything sent before
// this has been handled by the second one.
constexpr char kSettleAndCountHits[] = R"(
  new Promise((resolve) => {
    requestAnimationFrame(() =>
      requestAnimationFrame(() => resolve(window.hits.length)))
  })
)";

constexpr char kLastReport[] = "window.reports.at(-1)";
#endif  // BUILDFLAG(IS_ANDROID)

// Waits for the frame to be resized down to the minimized card, then reports
// the frame's box together with where the card ended up in it.
constexpr char kWaitForMinimizedCard[] = R"(
  new Promise((resolve) => {
    const check = () => {
      if (window.innerWidth > 0 && window.innerWidth <= 100) {
        requestAnimationFrame(() => {
          const rect = document
            .getElementById('element-picker-card')
            .getBoundingClientRect()
          resolve(
            `frame ${window.innerWidth}x${window.innerHeight}`
            + ` card ${Math.round(rect.height)}`
            + `+${Math.round(rect.left)}+${Math.round(rect.top)}`,
          )
        })
      } else {
        setTimeout(check, 10)
      }
    }
    check()
  })
)";

// The minimized card's size, which the page agent sizes the frame to.
#if BUILDFLAG(IS_ANDROID)
constexpr char kMinimizedCardInFrame[] = "frame 30x30 card 30+0+0";
#else   // BUILDFLAG(IS_ANDROID)
constexpr char kMinimizedCardInFrame[] = "frame 56x56 card 56+0+0";
#endif  // BUILDFLAG(IS_ANDROID)

// Waits for the card's frame to stop changing size, then reports how much of
// the frame is left over above and below the card itself.
constexpr char kWaitForSettledCard[] = R"(
  new Promise((resolve) => {
    let previous = ''
    const check = () => {
      const rect = document
        .getElementById('element-picker-card')
        .getBoundingClientRect()
      // The reported height is rounded up, so allow the card's bottom edge the
      // same slack; anything clipped off still reads as a negative gap.
      const state = `above ${Math.round(rect.top)}`
        + ` below ${Math.floor(window.innerHeight - rect.bottom)}`
      if (window.innerHeight > 0 && state === previous) {
        resolve(state)
      } else {
        previous = state
        setTimeout(check, 50)
      }
    }
    check()
  })
)";

// The mobile card's collapse handle is centred on its top edge, so the frame
// has to be 16px taller than the card to fit the half that hangs above it. The
// desktop card has no handle and fills its frame.
#if BUILDFLAG(IS_ANDROID)
constexpr char kCardInFrame[] = "above 16 below 0";
#else   // BUILDFLAG(IS_ANDROID)
constexpr char kCardInFrame[] = "above 0 below 0";
#endif  // BUILDFLAG(IS_ANDROID)

}  // namespace

class ElementPickerUIBrowserTest : public PlatformBrowserTest {
 public:
  ElementPickerUIBrowserTest() {
    feature_list_.InitAndEnableFeature(
        brave_shields::features::kBraveShieldsElementPicker);
  }

  void SetUpOnMainThread() override {
    PlatformBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_test_server()->ServeFilesFromDirectory(
        base::PathService::CheckedGet(chrome::DIR_TEST_DATA));
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  content::WebContents* web_contents() {
    return chrome_test_utils::GetActiveWebContents(this);
  }

  content::RenderFrameHost* main_frame() {
    return web_contents()->GetPrimaryMainFrame();
  }

  // Where a target ended up, in the coordinates the simulated input uses.
  gfx::Point PointOnTarget(std::string_view id) {
    return gfx::ToFlooredPoint(
        content::GetCenterCoordinatesOfElementWithId(main_frame(), id));
  }

  // Loads a page and appends an empty iframe to it, returning that iframe.
  content::RenderFrameHost* SetUpPageWithFrame() {
    EXPECT_TRUE(content::NavigateToURL(
        web_contents(),
        embedded_test_server()->GetURL("a.test", "/simple.html")));
    EXPECT_TRUE(content::ExecJs(main_frame(), kCreateFrame,
                                content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                kIsolatedWorldId));
    return content::ChildFrameAt(main_frame(), 0);
  }

  // Launches the picker on the current page the way the UI does, returning the
  // frame the card committed in.
  content::RenderFrameHost* LaunchPicker() {
    content::TestNavigationObserver observer((GURL(kElementPickerURL)));
    observer.WatchExistingWebContents();
    CosmeticFiltersTabHelper::LaunchContentPicker(web_contents());
    observer.Wait();
    EXPECT_TRUE(observer.last_navigation_succeeded());

    return content::ChildFrameAt(main_frame(), 0);
  }

  // Loads a page and launches the picker on it.
  content::RenderFrameHost* LaunchPickerOnPage() {
    EXPECT_TRUE(content::NavigateToURL(
        web_contents(),
        embedded_test_server()->GetURL("a.test", "/simple.html")));
    return LaunchPicker();
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// The browser can frame the card in a web page, and the page cannot reach into
// it.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest, BrowserCanFrameCard) {
  content::RenderFrameHost* frame = SetUpPageWithFrame();
  ASSERT_TRUE(frame);

  content::TestFrameNavigationObserver observer(frame);
  content::NavigationController::LoadURLParams params{GURL(kElementPickerURL)};
  params.frame_tree_node_id = frame->GetFrameTreeNodeId();
  params.transition_type = ui::PAGE_TRANSITION_AUTO_SUBFRAME;
  params.is_renderer_initiated = false;
  web_contents()->GetController().LoadURLWithParams(params);
  observer.Wait();

  EXPECT_TRUE(observer.last_navigation_succeeded());
  EXPECT_EQ(GURL(kElementPickerURL), observer.last_committed_url());

  content::RenderFrameHost* card = content::ChildFrameAt(main_frame(), 0);
  ASSERT_TRUE(card);
  EXPECT_EQ(GURL(kElementPickerURL), card->GetLastCommittedURL());
  EXPECT_EQ(true,
            content::EvalJs(
                card, "!!document.getElementById('element-picker-card')"));

  // The card has to live in its own process, out of the page's reach.
  EXPECT_NE(card->GetProcess(), main_frame()->GetProcess());
  EXPECT_EQ(true,
            content::EvalJs(
                main_frame(),
                "document.getElementById('picker').contentDocument === null"));
}

// A renderer cannot frame the card, not even from the isolated world: content/
// rewrites the navigation to about:blank#blocked.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest, RendererCannotFrameCard) {
  ASSERT_TRUE(SetUpPageWithFrame());

  content::TestNavigationObserver observer(web_contents());
  ASSERT_TRUE(content::ExecJs(
      main_frame(),
      content::JsReplace("document.getElementById('picker').src = $1",
                         kElementPickerURL),
      content::EXECUTE_SCRIPT_DEFAULT_OPTIONS, kIsolatedWorldId));
  observer.Wait();

  content::RenderFrameHost* frame = content::ChildFrameAt(main_frame(), 0);
  ASSERT_TRUE(frame);
  EXPECT_EQ(GURL(content::kBlockedURL), frame->GetLastCommittedURL());
}

// Launching the picker puts the card in a subframe of the page, in its own
// process, and the card's size makes it back to the page agent.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest, LaunchFramesCard) {
  content::RenderFrameHost* card = LaunchPickerOnPage();
  ASSERT_TRUE(card);

  EXPECT_EQ(GURL(kElementPickerURL), card->GetLastCommittedURL());
  EXPECT_EQ(main_frame(), card->GetParent());
  EXPECT_NE(card->GetProcess(), main_frame()->GetProcess());

  // A non-zero viewport means the full relay worked: the card bound its
  // handler, reported its size, and the page agent sized the frame to it.
  EXPECT_GT(content::EvalJs(card, kWaitForViewport).ExtractInt(), 0);
}

// Launching again while the picker is running restores the card instead of
// starting a second one.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest, RelaunchKeepsSingleCard) {
  content::RenderFrameHost* card = LaunchPickerOnPage();
  ASSERT_TRUE(card);
  ASSERT_GT(content::EvalJs(card, kWaitForViewport).ExtractInt(), 0);

  CosmeticFiltersTabHelper::LaunchContentPicker(web_contents());
  // Scripts run in the isolated world in order, so the relaunched bundle has
  // run by the time this does.
  EXPECT_EQ(true,
            content::EvalJs(main_frame(), "!!cf_worker.onElementPickerCommand",
                            content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                            kIsolatedWorldId));

  EXPECT_EQ(card, content::ChildFrameAt(main_frame(), 0));
  EXPECT_FALSE(content::ChildFrameAt(main_frame(), 1));
}

// Once an element has been picked, hovering no longer retargets: the user has
// to be able to move the pointer to the card without losing the selection.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest,
                       ClickKeepsTargetWhileHovering) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(),
      embedded_test_server()->GetURL("a.test", "/simple.html")));
  ASSERT_TRUE(content::ExecJs(main_frame(), kAddTargets));

  content::RenderFrameHost* card = LaunchPicker();
  ASSERT_TRUE(card);
  ASSERT_GT(content::EvalJs(card, kWaitForViewport).ExtractInt(), 0);
  ASSERT_TRUE(content::ExecJs(main_frame(), kInstrumentPicker,
                              content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                              kIsolatedWorldId));

#if BUILDFLAG(IS_ANDROID)
  // Clicking picks, and clicking elsewhere retargets.
  content::SimulateMouseClickAt(web_contents(), 0,
                                blink::WebMouseEvent::Button::kLeft,
                                PointOnTarget(kTargetA));
  ASSERT_EQ(true, content::EvalJs(main_frame(),
                                  content::JsReplace(kWaitForReport, kTargetA),
                                  content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                  kIsolatedWorldId));
#else   // BUILDFLAG(IS_ANDROID)
  // Hovering retargets while nothing is picked yet.
  content::SimulateMouseEvent(web_contents(),
                              blink::WebInputEvent::Type::kMouseMove,
                              PointOnTarget(kTargetA));
  ASSERT_EQ(true, content::EvalJs(main_frame(),
                                  content::JsReplace(kWaitForHit, kTargetA),
                                  content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                  kIsolatedWorldId));

  content::SimulateMouseClickAt(web_contents(), 0,
                                blink::WebMouseEvent::Button::kLeft,
                                PointOnTarget(kTargetA));
  ASSERT_EQ(true, content::EvalJs(main_frame(),
                                  content::JsReplace(kWaitForReport, kTargetA),
                                  content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                  kIsolatedWorldId));
  const std::string picked =
      content::EvalJs(main_frame(), kLastReport,
                      content::EXECUTE_SCRIPT_DEFAULT_OPTIONS, kIsolatedWorldId)
          .ExtractString();
  const int hits =
      content::EvalJs(main_frame(), "window.hits.length",
                      content::EXECUTE_SCRIPT_DEFAULT_OPTIONS, kIsolatedWorldId)
          .ExtractInt();

  // Hovering elsewhere now changes nothing: no hit test, same selector.
  content::SimulateMouseEvent(web_contents(),
                              blink::WebInputEvent::Type::kMouseMove,
                              PointOnTarget(kTargetB));
  EXPECT_EQ(hits, content::EvalJs(main_frame(), kSettleAndCountHits,
                                  content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                  kIsolatedWorldId));
  EXPECT_EQ(picked, content::EvalJs(main_frame(), kLastReport,
                                    content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                    kIsolatedWorldId));
#endif  // BUILDFLAG(IS_ANDROID)

  // Clicking still retargets, which is also what proves the steps above
  // arrived.
  content::SimulateMouseClickAt(web_contents(), 0,
                                blink::WebMouseEvent::Button::kLeft,
                                PointOnTarget(kTargetB));
  EXPECT_EQ(true, content::EvalJs(main_frame(),
                                  content::JsReplace(kWaitForReport, kTargetB),
                                  content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                                  kIsolatedWorldId));
}

// A minimized card is a square that has to sit flush in its frame: anything
// else and the bubble is clipped.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest, MinimizedCardFitsItsFrame) {
  content::RenderFrameHost* card = LaunchPickerOnPage();
  ASSERT_TRUE(card);
  ASSERT_GT(content::EvalJs(card, kWaitForViewport).ExtractInt(), 0);

  ASSERT_TRUE(content::ExecJs(main_frame(), "cf_worker.setCardMinimized(true)",
                              content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                              kIsolatedWorldId));
  EXPECT_EQ(kMinimizedCardInFrame,
            content::EvalJs(card, kWaitForMinimizedCard));
}

// The frame has to leave room for the parts of the card that are drawn outside
// its box, since the frame clips them.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest, CardFitsItsFrame) {
  content::RenderFrameHost* card = LaunchPickerOnPage();
  ASSERT_TRUE(card);
  ASSERT_GT(content::EvalJs(card, kWaitForViewport).ExtractInt(), 0);

  EXPECT_EQ(kCardInFrame, content::EvalJs(card, kWaitForSettledCard));
}

// Escape in the page tears the picker down, taking the card's frame with it.
IN_PROC_BROWSER_TEST_F(ElementPickerUIBrowserTest, EscapeClosesPicker) {
  content::RenderFrameHost* card = LaunchPickerOnPage();
  ASSERT_TRUE(card);
  ASSERT_GT(content::EvalJs(card, kWaitForViewport).ExtractInt(), 0);

  content::RenderFrameDeletedObserver card_deleted(card);
  content::SimulateKeyPress(web_contents(), ui::DomKey::ESCAPE,
                            ui::DomCode::ESCAPE, ui::VKEY_ESCAPE, false, false,
                            false, false);
  EXPECT_TRUE(card_deleted.WaitUntilDeleted());
}

}  // namespace cosmetic_filters
