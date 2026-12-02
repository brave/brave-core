// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/views/tabs/brave_tab.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/strings/stringprintf.h"
#include "base/test/scoped_feature_list.h"
#include "base/time/time.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/views/tabs/brave_tab_strip_layout_helper.h"
#include "brave/browser/ui/views/tabs/mock_browser_window_interface_with_vertical_tab_controller.h"
#include "brave/components/tabs/public/tree_tab_node.h"
#include "brave/components/tabs/public/tree_tab_node_id.h"
#include "brave/components/tabs/public/tree_tab_node_tab_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/browser/ui/tabs/tab_style.h"
#include "chrome/browser/ui/views/tabs/fake_tab_slot_controller.h"
#include "chrome/browser/ui/views/tabs/tab/tab_close_button.h"
#include "chrome/browser/ui/views/tabs/tab_style_views.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/views/chrome_views_test_base.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRegion.h"
#include "ui/color/color_provider.h"
#include "ui/display/screen.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/favicon_size.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/test/views_test_utils.h"

class MockTabSlotController : public FakeTabSlotController {
 public:
  MockTabSlotController() = default;
  ~MockTabSlotController() override = default;

  // FakeTabSlotController overrides:
  MOCK_METHOD(void, CloseTab, (Tab * tab, CloseTabSource source), (override));
  MOCK_METHOD(bool, IsVerticalTabsFloating, (), (const, override));
  MOCK_METHOD(bool,
              IsVerticalTabsAnimatingButNotFinalState,
              (),
              (const, override));
  MOCK_METHOD(BrowserWindowInterface*,
              GetBrowserWindowInterface,
              (),
              (override));

  MOCK_METHOD(const tabs::TreeTabNode*,
              GetTreeTabNode,
              (const tree_tab::TreeTabNodeId& id),
              (const, override));
};

class BraveTabTest : public ChromeViewsTestBase {
 public:
  BraveTabTest() = default;
  ~BraveTabTest() override = default;

  void LayoutAndCheckBorder(BraveTab* tab, const gfx::Rect& bounds) {
    tab->SetBoundsRect(bounds);
    views::test::RunScheduledLayout(tab);

    auto insets = tab->tab_style()->GetContentsInsets();
    int left_inset = insets.left();
    left_inset += BraveTab::kExtraLeftPadding;
    EXPECT_EQ(left_inset, tab->GetInsets().left());
  }

  // Paints the duplicate highlight of |tab| onto a transparent bitmap.
  SkBitmap PaintDuplicateHighlight(BraveTab* tab) {
    gfx::Canvas canvas(tab->size(), /*image_scale=*/1.0f, /*is_opaque=*/false);
    tab->PaintDuplicateShimmer(&canvas);
    return canvas.GetBitmap();
  }

  base::TimeDelta GetDuplicateHighlightDuration(BraveTab* tab) {
    return tab->GetDuplicateHighlightDuration();
  }

  // Returns the highest alpha painted by the duplicate highlight over |tab|.
  int GetMaxDuplicateHighlightAlpha(BraveTab* tab) {
    const SkBitmap bitmap = PaintDuplicateHighlight(tab);
    int max_alpha = 0;
    for (int y = 0; y < bitmap.height(); ++y) {
      for (int x = 0; x < bitmap.width(); ++x) {
        max_alpha = std::max(
            max_alpha, static_cast<int>(SkColorGetA(bitmap.getColor(x, y))));
      }
    }
    return max_alpha;
  }

  // Returns the bounds of the tab shape the duplicate highlight is drawn in.
  SkRect GetDuplicateHighlightBounds(BraveTab* tab) {
    return tab->tab_style_views()
        ->GetPath(TabStyle::PathType::kHighlight, /*scale=*/1.0f, {})
        .getBounds();
  }

  // Returns the alpha painted by the duplicate highlight inside the tab shape,
  // away from its outline, at |fraction| of the shape's width, which only the
  // fill reaches. The shape is inset from the tab's bounds by a margin that
  // varies by platform, so positions are relative to the shape itself.
  int GetDuplicateHighlightInsideAlpha(BraveTab* tab, double fraction = 0.5) {
    const SkRect bounds = GetDuplicateHighlightBounds(tab);
    const SkBitmap bitmap = PaintDuplicateHighlight(tab);
    return SkColorGetA(bitmap.getColor(
        static_cast<int>(bounds.x() + bounds.width() * fraction),
        static_cast<int>(bounds.centerY())));
  }

  std::string DescribeDuplicateHighlightBounds(BraveTab* tab) {
    const SkRect bounds = GetDuplicateHighlightBounds(tab);
    return base::StringPrintf("highlight bounds %.1f,%.1f %.1fx%.1f in %dx%d",
                              bounds.x(), bounds.y(), bounds.width(),
                              bounds.height(), tab->width(), tab->height());
  }

  void TestIconVisibilityAcrossWidths(
      MockTabSlotController& tab_slot_controller,
      int tab_handle_id,
      bool is_pinned,
      bool expect_centered,
      const std::string& description_prefix) {
    constexpr int kMaxWidth = 240;  // Typical max width for vertical tabs
    constexpr int kMinWidth = tabs::kVerticalTabMinWidth;  // 32px
    constexpr int kStep = 20;

    auto widget =
        CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    auto tab = std::make_unique<BraveTab>(tabs::TabHandle(tab_handle_id),
                                          &tab_slot_controller);
    if (is_pinned) {
      tab_slot_controller.set_active_tab(nullptr);
    } else {
      tab_slot_controller.set_active_tab(tab.get());
    }
    widget->SetContentsView(std::move(tab));
    auto* tab_ptr = static_cast<BraveTab*>(widget->GetContentsView());

    if (is_pinned) {
      tabs::TabData data;
      data.pinned = true;
      tab_ptr->SetDataForTesting(std::move(data));
    }

    for (int width = kMaxWidth; width > kMinWidth; width -= kStep) {
      tab_ptr->SetBoundsRect({0, 0, width, 50});
      tab_ptr->UpdateIconVisibility();

      EXPECT_TRUE(tab_ptr->showing_icon())
          << description_prefix << " icon should be visible at width " << width;
      EXPECT_EQ(expect_centered, tab_ptr->center_icon_for_test())
          << description_prefix << " icon centering should be "
          << (expect_centered ? "enabled" : "disabled") << " at width "
          << width;
    }
  }
};

TEST_F(BraveTabTest, DuplicateHighlightCirclesOutlineAndStops) {
  // Tests default to zero-duration animations, which would end it right away.
  gfx::ScopedAnimationDurationScaleMode normal_animations(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  FakeTabSlotController tab_slot_controller;
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* tab = widget->SetContentsView(
      std::make_unique<BraveTab>(tabs::TabHandle(1), &tab_slot_controller));
  tab->SetBoundsRect({0, 0, 240, 40});
  views::test::RunScheduledLayout(tab);

  EXPECT_FALSE(tab->IsDuplicateShimmerPlaying());

  auto& animation = tab->duplicate_shimmer_animation_for_test();
  gfx::AnimationTestApi animation_api(&animation);
  const base::TimeTicks start = base::TimeTicks::Now();

  tab->PlayDuplicateShimmer();
  animation_api.SetStartTime(start);
  EXPECT_TRUE(tab->IsDuplicateShimmerPlaying());

  // Nothing is painted until it fades in.
  animation_api.Step(start);
  EXPECT_EQ(0, GetMaxDuplicateHighlightAlpha(tab));

  // While the light circles the tab, a faint fill follows it, so the inside of
  // the tab is brighter on one side, then on the other.
  bool left_brighter = false;
  bool right_brighter = false;
  for (int i = 1; i < 20; ++i) {
    const double value = i / 20.0;
    animation.SetCurrentValue(value);
    EXPECT_TRUE(tab->IsDuplicateShimmerPlaying());
    EXPECT_GT(GetMaxDuplicateHighlightAlpha(tab), 0) << value;
    const int left = GetDuplicateHighlightInsideAlpha(tab, 0.15);
    const int right = GetDuplicateHighlightInsideAlpha(tab, 0.85);
    EXPECT_LE(std::max(left, right), 255 * 0.2 + 1)
        << value << " " << DescribeDuplicateHighlightBounds(tab);
    left_brighter |= left > right;
    right_brighter |= right > left;
  }
  EXPECT_TRUE(left_brighter);
  EXPECT_TRUE(right_brighter);

  // It has faded out by the end.
  animation.SetCurrentValue(1.0);
  EXPECT_EQ(0, GetMaxDuplicateHighlightAlpha(tab));

  animation_api.Step(start + base::Seconds(10));
  EXPECT_FALSE(tab->IsDuplicateShimmerPlaying());

  // Playing again restarts it.
  tab->PlayDuplicateShimmer();
  EXPECT_TRUE(tab->IsDuplicateShimmerPlaying());
  animation.End();
  EXPECT_FALSE(tab->IsDuplicateShimmerPlaying());
}

TEST_F(BraveTabTest, DuplicateHighlightDoesNotRestartWhilePlaying) {
  // Tests default to zero-duration animations, which would end it right away.
  gfx::ScopedAnimationDurationScaleMode normal_animations(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  FakeTabSlotController tab_slot_controller;
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* tab = widget->SetContentsView(
      std::make_unique<BraveTab>(tabs::TabHandle(1), &tab_slot_controller));
  tab->SetBoundsRect({0, 0, 240, 40});
  views::test::RunScheduledLayout(tab);

  auto& animation = tab->duplicate_shimmer_animation_for_test();
  tab->PlayDuplicateShimmer();
  animation.SetCurrentValue(0.5);

  // Playing again mid-way keeps the light where it is.
  tab->PlayDuplicateShimmer();
  EXPECT_TRUE(tab->IsDuplicateShimmerPlaying());
  EXPECT_DOUBLE_EQ(0.5, animation.GetCurrentValue());

  animation.End();
  EXPECT_FALSE(tab->IsDuplicateShimmerPlaying());
}

TEST_F(BraveTabTest, DuplicateHighlightFadesOutlineWithReducedMotion) {
  // Tests default to zero-duration animations, which would end it right away.
  gfx::ScopedAnimationDurationScaleMode normal_animations(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  auto reduced_motion =
      gfx::AnimationTestApi::SetPrefersReducedMotionForTesting(true);

  FakeTabSlotController tab_slot_controller;
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* tab = widget->SetContentsView(
      std::make_unique<BraveTab>(tabs::TabHandle(1), &tab_slot_controller));
  tab->SetBoundsRect({0, 0, 240, 40});
  views::test::RunScheduledLayout(tab);

  auto& animation = tab->duplicate_shimmer_animation_for_test();
  gfx::AnimationTestApi animation_api(&animation);
  const base::TimeTicks start = base::TimeTicks::Now();

  tab->PlayDuplicateShimmer();
  animation_api.SetStartTime(start);

  animation_api.Step(start);
  EXPECT_EQ(0, GetMaxDuplicateHighlightAlpha(tab));

  // The whole tab is faintly filled, without anything moving.
  animation.SetCurrentValue(0.5);
  EXPECT_GT(GetMaxDuplicateHighlightAlpha(tab), 0);
  const std::string bounds = DescribeDuplicateHighlightBounds(tab);
  const int center_alpha = GetDuplicateHighlightInsideAlpha(tab);
  EXPECT_GT(center_alpha, 0) << bounds;
  EXPECT_LE(center_alpha, 255 * 0.2 + 1) << bounds;
  EXPECT_EQ(center_alpha, GetDuplicateHighlightInsideAlpha(tab, 0.15))
      << bounds;
  EXPECT_EQ(center_alpha, GetDuplicateHighlightInsideAlpha(tab, 0.85))
      << bounds;
  animation.SetCurrentValue(0.25);
  EXPECT_EQ(center_alpha, GetDuplicateHighlightInsideAlpha(tab)) << bounds;

  animation.SetCurrentValue(1.0);
  EXPECT_EQ(0, GetMaxDuplicateHighlightAlpha(tab));

  animation_api.Step(start + base::Seconds(10));
  EXPECT_FALSE(tab->IsDuplicateShimmerPlaying());
}

TEST_F(BraveTabTest, ExtraPaddingLayoutTest) {
  FakeTabSlotController tab_slot_controller;
  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);

  // Our tab should have extra padding always.
  // See the comment at BraveTab::GetInsets().
  LayoutAndCheckBorder(&tab, {0, 0, 30, 50});
  LayoutAndCheckBorder(&tab, {0, 0, 50, 50});
  LayoutAndCheckBorder(&tab, {0, 0, 100, 50});
  LayoutAndCheckBorder(&tab, {0, 0, 150, 50});
  LayoutAndCheckBorder(&tab, {0, 0, 30, 50});
}

// Check tab's region inside of vertical padding.
TEST_F(BraveTabTest, TabHeightTest) {
  FakeTabSlotController tab_slot_controller;
  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);
  tab.SetBoundsRect(
      {0, 0, 100, GetLayoutConstant(LayoutConstant::kTabStripHeight)});
  EXPECT_EQ(tab.GetLocalBounds().height() -
                GetLayoutConstant(LayoutConstant::kTabstripToolbarOverlap),
            tab.GetContentsBounds().height());

  SkPath mask = tab.tab_style_views()->GetPath(
      TabStyle::PathType::kActiveTab,
      /* scale */ 1.0, {.render_units = TabStyle::RenderUnits::kDips});
  SkRegion clip_region;
  clip_region.setRect({0, 0, tab.width(), tab.height()});
  SkRegion mask_region;
  ASSERT_TRUE(mask_region.setPath(mask, clip_region));

  // Check outside of tab region.
  gfx::Rect rect(50, 0, 1, 1);
  EXPECT_FALSE(mask_region.intersects(RectToSkIRect(rect)));
  rect.set_y(GetLayoutConstant(LayoutConstant::kTabStripPadding) - 1);
  EXPECT_FALSE(mask_region.intersects(RectToSkIRect(rect)));

  // Check inside of tab region.
  rect.set_y(GetLayoutConstant(LayoutConstant::kTabStripPadding));
  EXPECT_TRUE(mask_region.intersects(RectToSkIRect(rect)));
  rect.set_y(GetLayoutConstant(LayoutConstant::kTabStripPadding) +
             GetLayoutConstant(LayoutConstant::kTabHeight) - 1);
  EXPECT_TRUE(mask_region.intersects(RectToSkIRect(rect)));

  // Check outside of tab region.
  rect.set_y(GetLayoutConstant(LayoutConstant::kTabStripPadding) +
             GetLayoutConstant(LayoutConstant::kTabHeight));
  EXPECT_FALSE(mask_region.intersects(RectToSkIRect(rect)));
}

TEST_F(BraveTabTest, TabStyleTest) {
  FakeTabSlotController tab_slot_controller;
  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);

  // We use same width for split and non-split tab.
  auto* tab_style = tab.tab_style();
  EXPECT_EQ(tab_style->GetStandardWidth(/*is_split*/ true),
            tab_style->GetStandardWidth(/*is_split*/ false));
  EXPECT_EQ(tab_style->GetMinimumActiveWidth(/*is_split*/ true),
            tab_style->GetMinimumActiveWidth(/*is_split*/ false));
}

// https://github.com/brave/brave-browser/issues/54972 — pinned tab width must
// stay consistent with painting: the classic tab path insets the shape by
// GetBottomCornerRadius() on each side, so the layout width must leave a usable
// content region (including a favicon) after that inset.

// Brave uses its horizontal tab layout for pinned width (see
// BraveTabStyle::GetPinnedWidth in tab_style.cc).
TEST_F(BraveTabTest, PinnedTabWidthMatchesBraveLayout) {
  const auto* tab_style = TabStyle::Get();
  const int expected =
      tabs::GetHorizontalTabHeight() + tabs::GetHorizontalTabInset() * 2;
  EXPECT_EQ(expected, tab_style->GetPinnedWidth(/*is_split=*/false));
  EXPECT_EQ(expected, tab_style->GetPinnedWidth(/*is_split=*/true));
}

// The trailing separator of the last tab is painted at Brave's separator
// bounds, on the tab's rightmost column, not at upstream's position further in.
TEST_F(BraveTabTest, SeparatorPaintedAtBraveBounds) {
  FakeTabSlotController tab_slot_controller;
  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto* tab = widget->SetContentsView(
      std::make_unique<BraveTab>(tabs::TabHandle(1), &tab_slot_controller));
  constexpr gfx::Size kTabSize(200, 40);
  // A hovered tab paints no separator, and `IsMouseHovered()` follows the real
  // cursor on macOS, so keep the tab clear of it.
  const gfx::Point cursor = display::Screen::Get()->GetCursorScreenPoint();
  widget->SetBounds(gfx::Rect(cursor + gfx::Vector2d(1, 1), kTabSize));
  tab->SetBoundsRect(gfx::Rect(kTabSize));
  views::test::RunScheduledLayout(tab);

  gfx::Canvas canvas(kTabSize, /*image_scale=*/1.0f, /*is_opaque=*/false);
  tab->tab_style_views()->PaintTab(&canvas);
  const SkBitmap bitmap = canvas.GetBitmap();

  const int separator_x =
      kTabSize.width() - TabStyle::Get()->GetSeparatorSize().width();
  const SkColor separator_color = widget->GetColorProvider()->GetColor(
      widget->ShouldPaintAsActive() ? kColorTabDividerFrameActive
                                    : kColorTabDividerFrameInactive);
  std::vector<int> separator_columns;
  for (int x = 0; x < kTabSize.width(); ++x) {
    if (bitmap.getColor(x, kTabSize.height() / 2) == separator_color) {
      separator_columns.push_back(x);
    }
  }
  EXPECT_THAT(separator_columns, testing::ElementsAre(separator_x));
}

TEST_F(BraveTabTest, ShouldAlwaysHideTabCloseButton) {
  FakeTabSlotController tab_slot_controller;
  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);
  tab_slot_controller.set_active_tab(&tab);

  ASSERT_FALSE(tab_slot_controller.ShouldAlwaysHideCloseButton());
  tab.SetBoundsRect({0, 0, 100, 50});
  views::test::RunScheduledLayout(&tab);
  EXPECT_TRUE(tab.close_button_for_test()->GetVisible());

  tab_slot_controller.set_should_always_hide_close_button(true);
  tab.InvalidateLayout();
  views::test::RunScheduledLayout(&tab);
  EXPECT_FALSE(tab.close_button_for_test()->GetVisible());
}

TEST_F(BraveTabTest, CanCloseTabViaMiddleButtonClick) {
  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  auto tab =
      std::make_unique<BraveTab>(tabs::TabHandle(2), &tab_slot_controller);
  tab_slot_controller.set_active_tab(tab.get());

  // Create a widget to host the tab
  auto widget =
      CreateTestWidget(views::Widget::InitParams::WIDGET_OWNS_NATIVE_WIDGET);
  widget->SetContentsView(std::move(tab));
  auto* tab_ptr = static_cast<BraveTab*>(widget->GetContentsView());
  tab_ptr->SetBoundsRect({0, 0, 100, 50});
  views::test::RunScheduledLayout(tab_ptr);

  // Default should be enabled (true)
  EXPECT_TRUE(tab_slot_controller.CanCloseTabViaMiddleButtonClick());

  // Simulate middle mouse button click - should close the tab
  ui::MouseEvent press_event(ui::EventType::kMousePressed, gfx::Point(50, 25),
                             gfx::Point(), base::TimeTicks(),
                             ui::EF_MIDDLE_MOUSE_BUTTON, 0);
  ui::MouseEvent release_event(
      ui::EventType::kMouseReleased, gfx::Point(50, 25), gfx::Point(),
      base::TimeTicks(), ui::EF_MIDDLE_MOUSE_BUTTON, 0);
  testing::Mock::VerifyAndClearExpectations(&tab_slot_controller);
  EXPECT_CALL(tab_slot_controller,
              CloseTab(tab_ptr, CloseTabSource::kFromMouse))
      .Times(1);
  tab_ptr->OnMousePressed(press_event);
  tab_ptr->OnMouseReleased(release_event);

  // Test disabling middle click to close
  tab_slot_controller.set_can_close_tab_via_middle_button_click(false);
  EXPECT_FALSE(tab_slot_controller.CanCloseTabViaMiddleButtonClick());

  // Simulate middle mouse button click - should NOT close the tab
  testing::Mock::VerifyAndClearExpectations(&tab_slot_controller);
  EXPECT_CALL(tab_slot_controller,
              CloseTab(tab_ptr, CloseTabSource::kFromMouse))
      .Times(0);
  tab_ptr->OnMousePressed(press_event);
  tab_ptr->OnMouseReleased(release_event);

  // Test re-enabling middle click to close
  tab_slot_controller.set_can_close_tab_via_middle_button_click(true);
  EXPECT_TRUE(tab_slot_controller.CanCloseTabViaMiddleButtonClick());

  // Simulate middle mouse button click - should close the tab again
  testing::Mock::VerifyAndClearExpectations(&tab_slot_controller);
  EXPECT_CALL(tab_slot_controller,
              CloseTab(tab_ptr, CloseTabSource::kFromMouse))
      .Times(1);
  tab_ptr->OnMousePressed(press_event);
  tab_ptr->OnMouseReleased(release_event);
}

// Tests that a pinned vertical tab's icon is centered when floating from
// "completely hidden" collapsed mode. This is the regression fix: before the
// fix, the floating check ran first and set center_icon_ = false, even though
// the icon should remain centered in this mode.
//
// The center_icon_ = true block only fires when:
//   (showing_icon_ || showing_alert_indicator_) && !ShouldRenderAsNormalTab()
// Tab widths are derived from GetTabSizeInfo().pinned_tab_width and
// kPinnedTabExtraWidthToRenderAsNormal (30, from tab.cc) to straddle the exact
// boundary of ShouldRenderAsNormalTab().
//
// See: UpdateIconVisibility() in brave_tab.cc
TEST_F(BraveTabTest,
       PinnedTabIconCenteredWhenFloatingFromCompletelyHiddenMode) {
  // Must be enabled before the profile is created so that
  // kVerticalTabsHideCompletelyWhenCollapsed gets registered.
  base::test::ScopedFeatureList feature_list{
      tabs::kBraveVerticalTabHideCompletely};
  TestingProfile profile;
  profile.GetPrefs()->SetBoolean(brave_tabs::kVerticalTabsEnabled, true);
  profile.GetPrefs()->SetBoolean(
      brave_tabs::kVerticalTabsHideCompletelyWhenCollapsed, true);

  testing::NiceMock<MockBrowserWindowInterfaceWithVerticalTabController>
      mock_browser_window(profile.GetPrefs());
  EXPECT_CALL(mock_browser_window, GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(testing::Const(mock_browser_window), GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(mock_browser_window, GetType())
      .WillRepeatedly(testing::Return(BrowserWindowInterface::TYPE_NORMAL));

  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  EXPECT_CALL(tab_slot_controller, GetBrowserWindowInterface())
      .WillRepeatedly(testing::Return(&mock_browser_window));
  // Tab is floating (user hovered over the completely-hidden collapsed
  // sidebar).
  EXPECT_CALL(tab_slot_controller, IsVerticalTabsFloating())
      .WillRepeatedly(testing::Return(true));
  EXPECT_CALL(tab_slot_controller, IsVerticalTabsAnimatingButNotFinalState())
      .WillRepeatedly(testing::Return(false));

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto tab =
      std::make_unique<BraveTab>(tabs::TabHandle(1), &tab_slot_controller);

  BraveTab* tab_ptr = static_cast<BraveTab*>(tab.get());
  widget->SetContentsView(std::move(tab));

  // data().show_icon defaults to true, so Tab::UpdateIconVisibility() sets
  // showing_icon_ = true for this pinned tab.
  tabs::TabData data;
  data.pinned = true;
  tab_ptr->SetDataForTesting(std::move(data));

  // Compute the exact boundary used by Tab::ShouldRenderAsNormalTab():
  //   width >= pinned_tab_width + kPinnedTabExtraWidthToRenderAsNormal
  // kPinnedTabExtraWidthToRenderAsNormal is defined as 30 in tab.cc.
  const int pinned_tab_width = tab_ptr->GetTabSizeInfo().pinned_tab_width;
  constexpr int kPinnedTabExtraWidthToRenderAsNormal = 30;
  const int render_as_normal_threshold =
      pinned_tab_width + kPinnedTabExtraWidthToRenderAsNormal;

  // One pixel below the threshold: ShouldRenderAsNormalTab() == false, so the
  // center_icon_ = true block fires and the completely-hidden early return
  // preserves it.
  tab_ptr->SetBoundsRect({0, 0, render_as_normal_threshold - 1, 50});

  ASSERT_FALSE(tab_ptr->ShouldRenderAsNormalTab())
      << "Precondition failed: width " << render_as_normal_threshold - 1
      << " should be below the render-as-normal threshold "
      << render_as_normal_threshold;

  tab_ptr->UpdateIconVisibility();

  // After the fix: center_icon_ is set to true before the early return for
  // completely-hidden floating, so the "floating → center_icon_ = false"
  // block is never reached.
  EXPECT_TRUE(tab_ptr->center_icon_for_test())
      << "Pinned tab icon should be centered when floating from "
         "completely-hidden mode";

  // Exactly at the threshold: ShouldRenderAsNormalTab() == true, so the
  // center_icon_ = true block is skipped and center_icon_ stays false.
  tab_ptr->SetBoundsRect({0, 0, render_as_normal_threshold, 50});

  ASSERT_TRUE(tab_ptr->ShouldRenderAsNormalTab())
      << "Precondition failed: width " << render_as_normal_threshold
      << " should be at or above the render-as-normal threshold";

  tab_ptr->UpdateIconVisibility();

  EXPECT_FALSE(tab_ptr->center_icon_for_test())
      << "center_icon_ should remain false when ShouldRenderAsNormalTab() "
         "is true, since the center_icon_ = true block is guarded by "
         "!ShouldRenderAsNormalTab()";
}

// Test that icon visibility is correctly set when vertical tabs are animating
// to collapsed state across various tab widths. This prevents icon flickering
// when the collapse animation occurs during the transition from max to min
// width.
// See: UpdateIconVisibility() in brave_tab.cc
TEST_F(BraveTabTest, IconVisibilityWhenVerticalTabsAnimating) {
  // Set up a profile with vertical tabs enabled
  TestingProfile profile;
  profile.GetPrefs()->SetBoolean(brave_tabs::kVerticalTabsEnabled, true);

  // Set up mock browser window interface
  testing::NiceMock<MockBrowserWindowInterfaceWithVerticalTabController>
      mock_browser_window(profile.GetPrefs());
  // Mock both const and non-const overloads of GetProfile()
  EXPECT_CALL(mock_browser_window, GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(testing::Const(mock_browser_window), GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(mock_browser_window, GetType())
      .WillRepeatedly(testing::Return(BrowserWindowInterface::TYPE_NORMAL));

  // Set up mock tab slot controller
  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  EXPECT_CALL(tab_slot_controller, GetBrowserWindowInterface())
      .WillRepeatedly(testing::Return(&mock_browser_window));
  EXPECT_CALL(tab_slot_controller, IsVerticalTabsAnimatingButNotFinalState())
      .WillRepeatedly(testing::Return(true));

  // Test unpinned tab: icon visible but not centered during animation
  TestIconVisibilityAcrossWidths(tab_slot_controller, /*tab_handle_id=*/1,
                                 /*is_pinned=*/false,
                                 /*expect_centered=*/false, "Unpinned tab");

  // Test pinned tab during floating animation: icon visible but not centered
  EXPECT_CALL(tab_slot_controller, IsVerticalTabsFloating())
      .WillRepeatedly(testing::Return(true));
  TestIconVisibilityAcrossWidths(tab_slot_controller, /*tab_handle_id=*/2,
                                 /*is_pinned=*/true,
                                 /*expect_centered=*/false,
                                 "Pinned tab (floating)");

  // Test pinned tab during non-floating animation: icon visible and centered
  EXPECT_CALL(tab_slot_controller, IsVerticalTabsFloating())
      .WillRepeatedly(testing::Return(false));
  TestIconVisibilityAcrossWidths(tab_slot_controller, /*tab_handle_id=*/3,
                                 /*is_pinned=*/true,
                                 /*expect_centered=*/true,
                                 "Pinned tab (non-floating)");
}

class BraveTabTestWithTreeTab : public BraveTabTest {
 public:
  BraveTabTestWithTreeTab() {
    feature_list_.InitAndEnableFeature(tabs::kBraveTreeTab);
  }
  ~BraveTabTestWithTreeTab() override = default;

 private:
  base::test::ScopedFeatureList feature_list_;
};

TEST_F(BraveTabTestWithTreeTab, TreeToggleButtonVisibleInsteadOfCloseButton) {
  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  auto node_id = tree_tab::TreeTabNodeId::GenerateNew();

  // Create a dummy SplitTabCollection with a new ID and default visual data
  split_tabs::SplitTabId dummy_id = split_tabs::SplitTabId::GenerateNew();
  split_tabs::SplitTabVisualData dummy_visual_data;
  auto split_collection =
      std::make_unique<tabs::SplitTabCollection>(dummy_id, dummy_visual_data);

  tabs::TreeTabNodeTabCollection collection(
      node_id, std::move(split_collection), base::DoNothing(),
      base::DoNothing(), base::DoNothing());

  ASSERT_EQ(collection.node().height(), 0);

  // When tree tab has descendants, the tree toggle button should be visible.
  EXPECT_CALL(tab_slot_controller, GetTreeTabNode(testing::_))
      .WillRepeatedly(testing::Return(&collection.node()));

  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);
  tab.set_tree_tab_node(node_id);
  tab_slot_controller.set_active_tab(&tab);
  ASSERT_TRUE(tab.GetTreeTabNode());
  ASSERT_EQ(tab.GetTreeTabNode()->id(), node_id);
  ASSERT_EQ(tab.GetTreeTabNode()->height(), 0);

  // Tab has no tree_tab_node (FakeTabSlotController returns empty node and
  // height 0), so the tree toggle button should be hidden.
  tab.SetBoundsRect({0, 0, 200, 50});
  views::test::RunScheduledLayout(&tab);

  // Close button should remain visible when tree toggle is hidden.
  ASSERT_TRUE(tab.showing_close_button_for_test());
  EXPECT_FALSE(tab.tree_toggle_button_->GetVisible());
  EXPECT_TRUE(tab.close_button_for_test()->GetVisible());

  // Now tree tab has descendants, so the tree toggle button should be visible.
  collection.node().set_height_for_test(100);
  tab.UpdateIconVisibility();
  tab.LayoutTreeToggleButton();

  ASSERT_TRUE(tab.showing_close_button_for_test());
  EXPECT_TRUE(tab.tree_toggle_button_->GetVisible());
  EXPECT_FALSE(tab.close_button_for_test()->GetVisible());
}

TEST_F(BraveTabTestWithTreeTab,
       TreeToggleButtonAlwaysVisibleWhenCollapsedAndHasDescendants) {
  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  auto node_id = tree_tab::TreeTabNodeId::GenerateNew();

  // Create a dummy SplitTabCollection with a new ID and default visual data
  split_tabs::SplitTabId dummy_id = split_tabs::SplitTabId::GenerateNew();
  split_tabs::SplitTabVisualData dummy_visual_data;
  auto split_collection =
      std::make_unique<tabs::SplitTabCollection>(dummy_id, dummy_visual_data);

  tabs::TreeTabNodeTabCollection collection(
      node_id, std::move(split_collection), base::DoNothing(),
      base::DoNothing(), base::DoNothing());
  ASSERT_EQ(collection.node().height(), 0);

  // When tree tab has descendants, the tree toggle button should be visible.
  EXPECT_CALL(tab_slot_controller, GetTreeTabNode(testing::_))
      .WillRepeatedly(testing::Return(&collection.node()));

  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);
  tab.set_tree_tab_node(node_id);
  ASSERT_TRUE(tab.GetTreeTabNode());
  ASSERT_EQ(tab.GetTreeTabNode()->id(), node_id);
  ASSERT_EQ(tab.GetTreeTabNode()->height(), 0);
  ASSERT_FALSE(tab.GetTreeTabNode()->collapsed());

  // Set narrow width so that show_close_button_ = false.
  tab.SetBoundsRect({0, 0, 10, 50});
  views::test::RunScheduledLayout(&tab);
  ASSERT_FALSE(tab.IsActive());
  ASSERT_FALSE(tab.showing_close_button_for_test());

  // When there's no descendants, the tree toggle button should be hidden.
  EXPECT_FALSE(tab.tree_toggle_button_->GetVisible());

  // Now tree tab has descendants. But not collapsed. So the button is still
  // hidden.
  collection.node().set_height_for_test(100);
  tab.UpdateIconVisibility();
  tab.LayoutTreeToggleButton();
  ASSERT_FALSE(tab.showing_close_button_for_test());
  EXPECT_FALSE(tab.tree_toggle_button_->GetVisible());

  // Now tree tab is collapsed. So the button should be visible.
  collection.node().set_collapsed(true);
  tab.UpdateIconVisibility();
  tab.LayoutTreeToggleButton();
  ASSERT_FALSE(tab.showing_close_button_for_test());
  EXPECT_TRUE(tab.tree_toggle_button_->GetVisible());
}

// Parameterized on whether the tree tab node starts out collapsed or
// expanded; the toggle-visibility expectations are the same in both cases
// once the tab is at minimum width and inactive.
class BraveTabTestWithTreeTabToggleVisibility
    : public BraveTabTestWithTreeTab,
      public testing::WithParamInterface<bool> {};

TEST_P(BraveTabTestWithTreeTabToggleVisibility,
       InactiveVerticalTreeTabAtMinWidthDoesNotShowToggleButton) {
  const bool collapsed = GetParam();

  TestingProfile profile;
  profile.GetPrefs()->SetBoolean(brave_tabs::kVerticalTabsEnabled, true);

  testing::NiceMock<MockBrowserWindowInterfaceWithVerticalTabController>
      mock_browser_window(profile.GetPrefs());
  EXPECT_CALL(mock_browser_window, GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(testing::Const(mock_browser_window), GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(mock_browser_window, GetType())
      .WillRepeatedly(testing::Return(BrowserWindowInterface::TYPE_NORMAL));

  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  EXPECT_CALL(tab_slot_controller, GetBrowserWindowInterface())
      .WillRepeatedly(testing::Return(&mock_browser_window));

  const auto node_id = tree_tab::TreeTabNodeId::GenerateNew();
  auto split_collection = std::make_unique<tabs::SplitTabCollection>(
      split_tabs::SplitTabId::GenerateNew(), split_tabs::SplitTabVisualData());
  tabs::TreeTabNodeTabCollection collection(
      node_id, std::move(split_collection), base::DoNothing(),
      base::DoNothing(), base::DoNothing());
  collection.node().set_height_for_test(100);
  collection.node().set_collapsed(collapsed);
  EXPECT_CALL(tab_slot_controller, GetTreeTabNode(testing::_))
      .WillRepeatedly(testing::Return(&collection.node()));

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  auto tab_ptr =
      std::make_unique<BraveTab>(tabs::TabHandle(1), &tab_slot_controller);
  widget->SetContentsView(std::move(tab_ptr));
  auto* tab = static_cast<BraveTab*>(widget->GetContentsView());
  tab->set_tree_tab_node(node_id);
  tab->SetBoundsRect({0, 0, tabs::kVerticalTabMinWidth, 50});
  views::test::RunScheduledLayout(tab);

  // Not hovered yet: toggle hidden, favicon shown.
  EXPECT_FALSE(tab->tree_toggle_button_->GetVisible());
  EXPECT_TRUE(tab->showing_icon());

  // Regression check: hovering an inactive, min-width parent tab must NOT
  // reveal the toggle button (it would cover the click-to-select area and
  // toggle the tree on click instead of selecting the tab), regardless of
  // whether the tree is collapsed or already expanded.
  tab->MaybeUpdateHoverStatus(ui::MouseEvent(ui::EventType::kMouseMoved,
                                             gfx::Point(16, 25), gfx::Point(),
                                             base::TimeTicks(), 0, 0));
  EXPECT_FALSE(tab->tree_toggle_button_->GetVisible());
  EXPECT_TRUE(tab->showing_icon());

  // Once active, the toggle should reappear.
  tab_slot_controller.set_active_tab(tab);
  tab->UpdateIconVisibility();
  tab->LayoutTreeToggleButton();

  EXPECT_TRUE(tab->tree_toggle_button_->GetVisible());
}

INSTANTIATE_TEST_SUITE_P(,
                         BraveTabTestWithTreeTabToggleVisibility,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return info.param ? "Collapsed" : "Expanded";
                         });

TEST_F(BraveTabTestWithTreeTab,
       TreeToggleButtonVisibleMouseHoveredEvenWhenCloseButtonHiddenByPref) {
  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  auto node_id = tree_tab::TreeTabNodeId::GenerateNew();

  // Create a dummy SplitTabCollection with a new ID and default visual data
  split_tabs::SplitTabId dummy_id = split_tabs::SplitTabId::GenerateNew();
  split_tabs::SplitTabVisualData dummy_visual_data;
  auto split_collection =
      std::make_unique<tabs::SplitTabCollection>(dummy_id, dummy_visual_data);

  tabs::TreeTabNodeTabCollection collection(
      node_id, std::move(split_collection), base::DoNothing(),
      base::DoNothing(), base::DoNothing());
  collection.node().set_height_for_test(100);
  collection.node().set_collapsed(false);

  EXPECT_CALL(tab_slot_controller, GetTreeTabNode(testing::_))
      .WillRepeatedly(testing::Return(&collection.node()));
  tab_slot_controller.set_should_always_hide_close_button(true);

  auto widget = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);
  widget->SetContentsView(&tab);

  tab.set_tree_tab_node(node_id);
  tab.SetBoundsRect({0, 0, 200, 50});
  views::test::RunScheduledLayout(&tab);
  ASSERT_FALSE(tab.showing_close_button_for_test());
  EXPECT_FALSE(tab.tree_toggle_button_->GetVisible());

  tab.MaybeUpdateHoverStatus(ui::MouseEvent(ui::EventType::kMouseMoved,
                                            gfx::Point(100, 25), gfx::Point(),
                                            base::TimeTicks(), 0, 0));
  ASSERT_FALSE(tab.showing_close_button_for_test());
  EXPECT_TRUE(tab.tree_toggle_button_->GetVisible());
}

TEST_F(BraveTabTest, TabMinWidthFloorPixels) {
  EXPECT_EQ(10, BraveTab::GetTabMinWidthForMode(
                    brave_tabs::TabMinWidthMode::kDefault, 10, 100));
  EXPECT_EQ(10, BraveTab::GetTabMinWidthForMode(
                    brave_tabs::TabMinWidthMode::kMinimum, 10, 100));
  EXPECT_EQ(76, BraveTab::GetTabMinWidthForMode(
                    brave_tabs::TabMinWidthMode::kMedium, 10, 100));
  EXPECT_EQ(50, BraveTab::GetTabMinWidthForMode(
                    brave_tabs::TabMinWidthMode::kLarge, 10, 100));
  EXPECT_EQ(100, BraveTab::GetTabMinWidthForMode(
                     brave_tabs::TabMinWidthMode::kFull, 10, 100));
}

TEST_F(BraveTabTest, GetTabSizeInfoFullMinWidthModeUsesStandardWidth) {
  FakeTabSlotController controller;
  BraveTab tab(tabs::TabHandle(1), &controller);
  tab.SetBoundsRect({0, 0, 240, 40});
  views::test::RunScheduledLayout(&tab);

  const int std_w = tab.tab_style()->GetStandardWidth(false);
  controller.set_tab_min_width_mode(brave_tabs::TabMinWidthMode::kFull);
  const TabSizeInfo info = tab.GetTabSizeInfo();
  EXPECT_EQ(info.min_active_width, std_w);
  EXPECT_EQ(info.min_inactive_width, std_w);
}

// When TabSlotController::IsHorizontalScrollingEnabled() is true, inactive tab
// minimum width is at least tab_style()->GetMinimumActiveWidth(false) (wider
// inactive tabs in scrollable strip). When false, the boost is not applied.
TEST_F(BraveTabTest,
       GetTabSizeInfo_MinInactiveBoostedWhenHorizontalScrollingEnabled) {
  FakeTabSlotController controller;
  BraveTab tab(tabs::TabHandle(1), &controller);
  tab.SetBoundsRect({0, 0, 240, 40});
  views::test::RunScheduledLayout(&tab);

  const int style_min_active = tab.tab_style()->GetMinimumActiveWidth(false);
  ASSERT_GT(style_min_active, 0);

  controller.set_horizontal_scrolling_enabled(false);
  const int min_inactive_off = tab.GetTabSizeInfo().min_inactive_width;

  controller.set_horizontal_scrolling_enabled(true);
  const int min_inactive_on = tab.GetTabSizeInfo().min_inactive_width;

  EXPECT_EQ(min_inactive_on, (std::max)(min_inactive_off, style_min_active));
}

// BraveTab::GetAnchorPosition() must return LEFT_TOP in vertical tab mode so
// that the hover card appears to the right of the tab strip, and must
// delegate to Tab::GetAnchorPosition() (TOP_LEFT) in horizontal mode.
TEST_F(BraveTabTest, GetAnchorPositionReflectsTabOrientation) {
  TestingProfile profile;

  testing::NiceMock<MockBrowserWindowInterfaceWithVerticalTabController>
      mock_browser_window(profile.GetPrefs());
  EXPECT_CALL(mock_browser_window, GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(testing::Const(mock_browser_window), GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(mock_browser_window, GetType())
      .WillRepeatedly(
          testing::Return(BrowserWindowInterface::Type::TYPE_NORMAL));

  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  EXPECT_CALL(tab_slot_controller, GetBrowserWindowInterface())
      .WillRepeatedly(testing::Return(&mock_browser_window));

  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);

  // Horizontal tabs: delegate to Tab::GetAnchorPosition() which returns
  // TOP_LEFT.
  profile.GetPrefs()->SetBoolean(brave_tabs::kVerticalTabsEnabled, false);
  EXPECT_EQ(views::BubbleBorder::Arrow::TOP_LEFT, tab.GetAnchorPosition());

  // Vertical tabs: must return LEFT_TOP so the hover card appears to the
  // right of the tab strip for both the first hover (card creation) and
  // subsequent hovers (card update via UpdateOrShowCard).
  profile.GetPrefs()->SetBoolean(brave_tabs::kVerticalTabsEnabled, true);
  EXPECT_EQ(views::BubbleBorder::Arrow::LEFT_TOP, tab.GetAnchorPosition());
}

// The duplicate highlight circles at the same speed on both orientations, but
// ends sooner on vertical tabs.
TEST_F(BraveTabTest, DuplicateHighlightEndsSoonerOnVerticalTabs) {
  TestingProfile profile;

  testing::NiceMock<MockBrowserWindowInterfaceWithVerticalTabController>
      mock_browser_window(profile.GetPrefs());
  EXPECT_CALL(mock_browser_window, GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(testing::Const(mock_browser_window), GetProfile())
      .WillRepeatedly(testing::Return(&profile));
  EXPECT_CALL(mock_browser_window, GetType())
      .WillRepeatedly(
          testing::Return(BrowserWindowInterface::Type::TYPE_NORMAL));

  testing::NiceMock<MockTabSlotController> tab_slot_controller;
  EXPECT_CALL(tab_slot_controller, GetBrowserWindowInterface())
      .WillRepeatedly(testing::Return(&mock_browser_window));

  BraveTab tab(tabs::TabHandle(1), &tab_slot_controller);

  profile.GetPrefs()->SetBoolean(brave_tabs::kVerticalTabsEnabled, false);
  EXPECT_EQ(base::Milliseconds(1600), GetDuplicateHighlightDuration(&tab));

  profile.GetPrefs()->SetBoolean(brave_tabs::kVerticalTabsEnabled, true);
  EXPECT_EQ(base::Seconds(1), GetDuplicateHighlightDuration(&tab));
}
