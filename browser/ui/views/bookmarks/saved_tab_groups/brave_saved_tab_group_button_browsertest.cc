/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/views/bookmarks/saved_tab_groups/brave_saved_tab_group_button.h"

#include <memory>

#include "base/test/run_until.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_group_theme.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/saved_tab_groups/public/saved_tab_group.h"
#include "components/saved_tab_groups/test_support/saved_tab_group_test_utils.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "content/public/test/browser_test.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_provider.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/widget/widget.h"

namespace tab_groups {

namespace {

constexpr TabGroupColorId kGroupColor = TabGroupColorId::kBlue;

SkColor Opaque(SkColor color) {
  return SkColorSetA(color, SK_AlphaOPAQUE);
}

// The color Brave derives the chip's text, background and border from.
SkColor GetChipBaseColor(const BraveSavedTabGroupButton& button) {
  return button.GetColorProvider()->GetColor(GetTabGroupTabStripColorId(
      kGroupColor, button.GetWidget()->ShouldPaintAsActive()));
}

// Whether the chip's background and border are Brave's, resolved from the
// button's current color provider. They only differ from the base color by
// their alpha.
bool ChipFollowsColorProvider(const BraveSavedTabGroupButton& button) {
  const ui::ColorProvider* color_provider = button.GetColorProvider();
  const SkColor base_color = GetChipBaseColor(button);
  return Opaque(button.background()->color().ResolveToSkColor(
             color_provider)) == base_color &&
         Opaque(button.GetBorder()->color().ResolveToSkColor(color_provider)) ==
             base_color;
}

}  // namespace

class BraveSavedTabGroupButtonBrowserTest : public InProcessBrowserTest {
 public:
  // The button is owned by the browser view.
  BraveSavedTabGroupButton* AddButton() {
    SavedTabGroup group = test::CreateTestSavedTabGroup();
    group.SetColor(kGroupColor);
    // The border is only drawn for groups that are open in a tab strip.
    group.SetLocalGroupId(TabGroupId::GenerateNew());

    return BrowserView::GetBrowserViewForBrowser(browser())->AddChildView(
        std::make_unique<BraveSavedTabGroupButton>(
            group, views::Button::PressedCallback(), browser(),
            /*animations_enabled=*/false));
  }

  void SetBrowserColorScheme(ThemeService::BrowserColorScheme scheme) {
    ThemeServiceFactory::GetForProfile(browser()->GetProfile())
        ->SetBrowserColorScheme(scheme);
  }
};

// The base constructor lays the chip out before it has a widget, so the chip
// must be styled once it is added to one.
IN_PROC_BROWSER_TEST_F(BraveSavedTabGroupButtonBrowserTest,
                       ChipIsStyledWhenAddedToWidget) {
  BraveSavedTabGroupButton* button = AddButton();
  ASSERT_TRUE(button->GetColorProvider());
  EXPECT_TRUE(ChipFollowsColorProvider(*button));
}

IN_PROC_BROWSER_TEST_F(BraveSavedTabGroupButtonBrowserTest,
                       ChipColorsFollowThemeChange) {
  SetBrowserColorScheme(ThemeService::BrowserColorScheme::kLight);
  BraveSavedTabGroupButton* button = AddButton();
  ASSERT_TRUE(button->GetColorProvider());
  ASSERT_TRUE(ChipFollowsColorProvider(*button));
  const SkColor light_color = GetChipBaseColor(*button);

  // The color provider may update asynchronously, so wait for it to change
  // first. The chip is then restyled in the same theme notification.
  SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return GetChipBaseColor(*button) != light_color; }));
  EXPECT_TRUE(ChipFollowsColorProvider(*button));

  SetBrowserColorScheme(ThemeService::BrowserColorScheme::kLight);
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return GetChipBaseColor(*button) == light_color; }));
  EXPECT_TRUE(ChipFollowsColorProvider(*button));
}

}  // namespace tab_groups
