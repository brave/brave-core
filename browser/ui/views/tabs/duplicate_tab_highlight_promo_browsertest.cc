/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <string_view>

#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "chrome/test/base/ui_test_utils.h"
#include "chrome/test/user_education/interactive_feature_promo_test.h"
#include "components/feature_engagement/public/feature_constants.h"
#include "components/prefs/pref_service.h"
#include "components/user_education/views/help_bubble_view.h"
#include "content/public/test/browser_test.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/interaction/polling_state_observer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/controls/label.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

DEFINE_LOCAL_STATE_IDENTIFIER_VALUE(ui::test::PollingStateObserver<bool>,
                                    kPreviewPlaying);

class DuplicateTabHighlightPromoTest : public InteractiveFeaturePromoTest {
 public:
  DuplicateTabHighlightPromoTest()
      : InteractiveFeaturePromoTest(UseDefaultTrackerAllowingPromos(
            {feature_engagement::kIPHBraveDuplicateTabHighlightFeature})) {
    feature_list_.InitAndEnableFeature(tabs::kBraveDuplicateTabShimmer);
  }

  void SetUpOnMainThread() override {
    InteractiveFeaturePromoTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  BraveTab* tab_view_at(int index) {
    return views::AsViewClass<BraveTab>(
        BraveBrowserView::GetBrowserViewForBrowser(browser())
            ->horizontal_tab_strip_for_testing()
            ->tab_at(index));
  }

  // Opens a page in the first tab, then the same page in a new tab.
  void OpenDuplicate() {
    const GURL url = embedded_test_server()->GetURL("/title1.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    ui_test_utils::NavigateToURLWithDisposition(
        browser(), url, WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
    ASSERT_EQ(2, browser()->tab_strip_model()->count());
  }

  auto CheckBodyMentionsCloseDuplicateTabs() {
    return CheckViewProperty(
        user_education::HelpBubbleView::kBodyTextIdForTesting,
        &views::Label::GetText, testing::Truly([](std::u16string_view text) {
          return text.find(l10n_util::GetStringUTF16(
                     IDS_TAB_CXMENU_CLOSE_DUPLICATE_TABS)) !=
                 std::u16string_view::npos;
        }));
  }

 private:
  base::test::ScopedFeatureList feature_list_;
  // Keeps the highlight preview running long enough to be observed.
  gfx::ScopedAnimationDurationScaleMode slow_animations_{
      gfx::ScopedAnimationDurationScaleMode::SLOW_DURATION};
};

IN_PROC_BROWSER_TEST_F(DuplicateTabHighlightPromoTest,
                       TurnOnEnablesHighlighting) {
  ASSERT_FALSE(prefs()->GetBoolean(brave_tabs::kDuplicateTabShimmerEnabled));
  OpenDuplicate();

  RunTestSequence(
      WaitForPromo(feature_engagement::kIPHBraveDuplicateTabHighlightFeature),
      CheckBodyMentionsCloseDuplicateTabs(),
      // Anchored to the existing tab, which previews the highlight.
      CheckResult(
          [this] {
            return tab_view_at(0)->is_duplicate_highlight_promo_anchor();
          },
          true),
      // The preview starts once the promo has shown.
      PollState(kPreviewPlaying,
                [this] { return tab_view_at(0)->IsDuplicateShimmerPlaying(); }),
      WaitForState(kPreviewPlaying, true),
      CheckResult(
          [this] { return tab_view_at(1)->IsDuplicateShimmerPlaying(); },
          false),
      PressDefaultPromoButton(),
      CheckResult(
          [this] {
            return prefs()->GetBoolean(brave_tabs::kDuplicateTabShimmerEnabled);
          },
          true),
      CheckResult(
          [this] {
            return tab_view_at(0)->is_duplicate_highlight_promo_anchor();
          },
          false));
}

IN_PROC_BROWSER_TEST_F(DuplicateTabHighlightPromoTest,
                       NoThanksKeepsHighlightingOff) {
  OpenDuplicate();

  RunTestSequence(
      WaitForPromo(feature_engagement::kIPHBraveDuplicateTabHighlightFeature),
      PressNonDefaultPromoButton(),
      CheckResult(
          [this] {
            return prefs()->GetBoolean(brave_tabs::kDuplicateTabShimmerEnabled);
          },
          false));

  // The promo doesn't come back, and duplicates aren't highlighted.
  tab_view_at(0)->duplicate_shimmer_animation_for_test().End();
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), embedded_test_server()->GetURL("/title1.html"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  RunTestSequence(
      CheckPromoRequested(
          feature_engagement::kIPHBraveDuplicateTabHighlightFeature, false),
      CheckResult(
          [this] { return tab_view_at(0)->IsDuplicateShimmerPlaying(); },
          false),
      CheckResult(
          [this] { return tab_view_at(1)->IsDuplicateShimmerPlaying(); },
          false));
}
