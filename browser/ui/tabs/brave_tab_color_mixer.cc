/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/brave_tab_color_mixer.h"

#include <utility>

#include "base/containers/fixed_flat_map.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_forward.h"
#include "base/logging.h"
#include "brave/browser/ui/color/brave_color_id.h"
#include "brave/ui/color/brave_ref_color_mixer.h"
#include "brave/ui/color/nala/nala_color_id.h"
#include "chrome/browser/themes/theme_properties.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"
#include "ui/color/color_transform.h"
#include "ui/gfx/color_utils.h"

#if defined(TOOLKIT_VIEWS)
#include "brave/browser/ui/darker_theme/darker_theme_color_transform_factory.h"
#include "brave/browser/ui/darker_theme/features.h"
#endif  // defined(TOOLKIT_VIEWS)

namespace tabs {

namespace {

// An achromatic user color carries no hue - SkColorToHSL() reports 0 for it,
// which HSLShift() would then apply as red. Its generated palette is already
// neutral, so use the palette colors without any tinting.
bool ShouldTintWithUserColor(const ui::ColorProviderKey& key) {
  if (!ShouldUseAccentTintedPalette(key)) {
    return false;
  }

  if (!key.user_color.has_value()) {
    return false;
  }

  const SkColor user_color = *key.user_color;
  return SkColorGetR(user_color) != SkColorGetG(user_color) ||
         SkColorGetG(user_color) != SkColorGetB(user_color);
}

SkColor GetActiveVerticalTabBackgroundColor(const ui::ColorProviderKey& key,
                                            SkColor input,
                                            const ui::ColorMixer& mixer) {
  const auto default_color =
      mixer.GetResultColor(nala::kColorDesktopbrowserTabbarActiveTabVertical);
  if (!ShouldTintWithUserColor(key)) {
    return default_color;
  }

  // Extract Hue of tab foreground color and apply Saturation and Lightness for
  // vertical tabs.
  color_utils::HSL hsl;
  color_utils::SkColorToHSL(*key.user_color, &hsl);

  hsl.s = 0.6;    // A little more saturation as default color is grayish.
  hsl.l = 0.485;  // A little bit darker

  return color_utils::HSLShift(default_color, hsl);
}

SkColor GetHoveredTabBackgroundColor(const ui::ColorProviderKey& key,
                                     nala::Color default_color_id,
                                     SkColor input,
                                     const ui::ColorMixer& mixer) {
  CHECK(default_color_id == nala::kColorDesktopbrowserTabbarHoverTabVertical ||
        default_color_id == nala::kColorDesktopbrowserTabbarHoverTabHorizontal);

  const auto default_color = mixer.GetResultColor(default_color_id);
  if (!ShouldTintWithUserColor(key)) {
    // Defaults to Nala if no user color.
    return default_color;
  }

  CHECK_EQ(std::to_underlying(ui::ColorProviderKey::ColorMode::kLight), 0);
  CHECK_EQ(std::to_underlying(ui::ColorProviderKey::ColorMode::kDark), 1);

  constexpr auto kHSLShiftMap =
      base::MakeFixedFlatMap<nala::Color, std::array<color_utils::HSL, 2>>({
          {nala::kColorDesktopbrowserTabbarHoverTabVertical,
           {color_utils::HSL{
                .h = -1, .s = 0.5, .l = 0.8},  // Light mode : lighter
            color_utils::HSL{
                .h = -1, .s = 0.6, .l = 0.5}}},  // Dark mode : More saturation
          {nala::kColorDesktopbrowserTabbarHoverTabHorizontal,
           {color_utils::HSL{
                .h = -1,
                .s = 0.9,
                .l = 0.8},  // Light-mode: More saturation and lighter
            color_utils::HSL{
                .h = -1,
                .s = 0.55,
                .l = 0.52}}},  // Dark-mode: A little more saturation
                               // and a little bit darker
      });

  const color_utils::HSL& shift =
      kHSLShiftMap.at(default_color_id).at(std::to_underlying(key.color_mode));
  return color_utils::HSLShift(default_color, shift);
}

SkColor GetSplitViewTileBackgroundColor(const ui::ColorProviderKey& key,
                                        nala::Color default_color_id,
                                        SkColor input,
                                        const ui::ColorMixer& mixer) {
  const auto default_color = mixer.GetResultColor(default_color_id);
  if (!ShouldTintWithUserColor(key)) {
    return default_color;
  }

  CHECK_EQ(std::to_underlying(ui::ColorProviderKey::ColorMode::kLight), 0);
  CHECK_EQ(std::to_underlying(ui::ColorProviderKey::ColorMode::kDark), 1);

  // Derive split view tile backgrounds similarly to hovered tab backgrounds,
  // keeping the original hue while adjusting saturation and lightness
  // depending on the color mode and orientation.
  constexpr auto kHSLShiftMap =
      base::MakeFixedFlatMap<nala::Color, std::array<color_utils::HSL, 2>>({
          {nala::kColorDesktopbrowserTabbarSplitViewBackgroundHorizontal,
           {color_utils::HSL{.h = -1, .s = 0.65, .l = 0.59},   // Light mode
            color_utils::HSL{.h = -1, .s = 0.55, .l = 0.4}}},  // Dark mode
          {nala::kColorDesktopbrowserTabbarSplitViewBackgroundVertical,
           {color_utils::HSL{.h = -1, .s = 0.5, .l = 0.52},    // Light mode
            color_utils::HSL{.h = -1, .s = 0.6, .l = 0.52}}},  // Dark mode
      });

  const color_utils::HSL& shift =
      kHSLShiftMap.at(default_color_id).at(std::to_underlying(key.color_mode));
  return color_utils::HSLShift(default_color, shift);
}

}  // namespace

void AddBraveTabThemeColorMixer(ui::ColorProvider* provider,
                                const ui::ColorProviderKey& key) {
  auto& mixer = provider->AddMixer();

  if (key.custom_theme) {
    mixer[kColorBraveSplitViewTileBackgroundHorizontal] = {
        SkColorSetARGB(0x1A, 0x00, 0x00, 0x00)};
    mixer[kColorBraveSplitViewTileBackgroundVertical] = {
        kColorBraveSplitViewTileBackgroundHorizontal};
    mixer[kColorBraveSplitViewTileBackgroundBorder] = {
        SkColorSetARGB(0x34, 0xFF, 0xFF, 0xFF)};
    mixer[kColorBraveVerticalTabActiveBackground] = {
        kColorTabBackgroundInactiveFrameActive};
    mixer[kColorBraveVerticalTabHoveredBackground] = {
        ui::AlphaBlend(kColorBraveVerticalTabActiveBackground,
                       kColorBraveVerticalTabInactiveBackground,
                       /* 40% opacity */ 0.4 * SK_AlphaOPAQUE)};
  } else {
    mixer[kColorBraveSplitViewTileBackgroundHorizontal] = {base::BindRepeating(
        &GetSplitViewTileBackgroundColor, key,
        nala::kColorDesktopbrowserTabbarSplitViewBackgroundHorizontal)};
    mixer[kColorBraveSplitViewTileBackgroundVertical] = {base::BindRepeating(
        &GetSplitViewTileBackgroundColor, key,
        nala::kColorDesktopbrowserTabbarSplitViewBackgroundVertical)};
    mixer[kColorBraveSplitViewTileBackgroundBorder] = {SK_ColorTRANSPARENT};
    mixer[kColorBraveVerticalTabActiveBackground] = {
        base::BindRepeating(&GetActiveVerticalTabBackgroundColor, key)};
    mixer[kColorTabBackgroundInactiveHoverFrameActive] = {base::BindRepeating(
        &GetHoveredTabBackgroundColor, key,
        nala::kColorDesktopbrowserTabbarHoverTabHorizontal)};
    mixer[kColorBraveVerticalTabHoveredBackground] = {
        base::BindRepeating(&GetHoveredTabBackgroundColor, key,
                            nala::kColorDesktopbrowserTabbarHoverTabVertical)};
  }

  // The duplicate tab highlight is a thin outline, so it uses opaque colors.
  if (key.custom_theme) {
    mixer[kColorBraveTabDuplicateShimmer] = {
        kColorTabForegroundActiveFrameActive};
  } else {
    // A lighter primary on dark tabs so the outline stands out.
    mixer[kColorBraveTabDuplicateShimmer] = {
        key.color_mode == ui::ColorProviderKey::ColorMode::kDark
            ? nala::kColorPrimary50
            : nala::kColorPrimary40};
  }

  mixer[kColorBraveVerticalTabInactiveBackground] = {kColorToolbar};
  mixer[kColorBraveVerticalTabSeparator] = {
      nala::kColorDesktopbrowserToolbarButtonOutline};
  mixer[kColorBraveVerticalTabNTBIconColor] = {
      kColorTabForegroundInactiveFrameActive};
  mixer[kColorBraveVerticalTabNTBTextColor] = {
      kColorTabForegroundInactiveFrameActive};
  mixer[kColorBraveVerticalTabNTBShortcutTextColor] = {
      kColorTabForegroundActiveFrameActive};
  mixer[kColorBraveSplitViewMenuItemIcon] = {nala::kColorIconDefault};
  mixer[kColorBraveSplitViewUrl] = {nala::kColorTextTertiary};
  mixer[kColorBraveSplitViewMenuButtonBorder] = {nala::kColorDividerSubtle};
  mixer[kColorBraveSplitViewActiveWebViewBorder] = {nala::kColorPrimary50};
  mixer[kColorBraveSplitViewMenuButtonBackground] = {
      nala::kColorContainerBackground};
  mixer[kColorBraveSplitViewMenuButtonIcon] = {nala::kColorIconInteractive};

  mixer[kColorBraveSharedPinnedTabDummyViewThumbnailBorder] = {
      nala::kColorDividerSubtle};
  mixer[kColorBraveSharedPinnedTabDummyViewDescription] = {
      nala::kColorTextSecondary};
  mixer[kColorBraveSharedPinnedTabDummyViewTitle] = {nala::kColorTextPrimary};
  mixer[kColorBraveSharedPinnedTabDummyViewBackground] = {
      nala::kColorContainerBackground};
  mixer[kColorBraveSplitViewInactiveWebViewBorder] = {
      nala::kColorDesktopbrowserToolbarButtonOutline};

  auto& postprocessing_mixer = provider->AddPostprocessingMixer();
  auto apply_opacity_for_inactive_tab_foreground =
      base::BindRepeating([](SkColor input, const ui::ColorMixer& mixer) {
        return SkColorSetA(input,
                           0xFF * 0.7);  // 70% opacity of the input
      });

  // Note that this opacity adjustment will be overriden when darker theme
  // is applied.
  postprocessing_mixer[kColorTabForegroundInactiveFrameActive] =
      ui::ColorTransform(apply_opacity_for_inactive_tab_foreground);
  postprocessing_mixer[kColorTabForegroundInactiveFrameInactive] =
      ui::ColorTransform(apply_opacity_for_inactive_tab_foreground);
  // Upstream's hover IDs reference the ones above, but references skip
  // postprocessing mixers, so repeat the adjustment.
  postprocessing_mixer[kColorTabForegroundInactiveHoverFrameActive] =
      ui::ColorTransform(apply_opacity_for_inactive_tab_foreground);
  postprocessing_mixer[kColorTabForegroundInactiveHoverFrameInactive] =
      ui::ColorTransform(apply_opacity_for_inactive_tab_foreground);

#if defined(TOOLKIT_VIEWS)
  if (!base::FeatureList::IsEnabled(
          darker_theme::features::kBraveDarkerTheme) ||
      key.custom_theme ||
      key.scheme_variant != ui::ColorProviderKey::SchemeVariant::kDarker) {
    return;
  }

  // Tab background
  // : active/inactive tab X active/inactive frame
  postprocessing_mixer[kColorTabBackgroundActiveFrameActive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral20);
  postprocessing_mixer[kColorTabBackgroundActiveFrameInactive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral20);
  postprocessing_mixer[kColorTabBackgroundInactiveFrameActive] = {
      ui::kColorFrameActive};
  postprocessing_mixer[kColorTabBackgroundInactiveFrameInactive] = {
      ui::kColorFrameInactive};

  // Tab foreground - such as title text
  // : active/inactive tab X active/inactive frame
  postprocessing_mixer[kColorTabForegroundActiveFrameActive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral90);
  postprocessing_mixer[kColorTabForegroundActiveFrameInactive] = {
      kColorTabForegroundActiveFrameActive};
  postprocessing_mixer[kColorTabForegroundInactiveFrameActive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral60);
  postprocessing_mixer[kColorTabForegroundInactiveFrameInactive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral60);
  postprocessing_mixer[kColorTabForegroundInactiveHoverFrameActive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral60);
  postprocessing_mixer[kColorTabForegroundInactiveHoverFrameInactive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral60);

  // Tab hovered background
  postprocessing_mixer[kColorTabBackgroundInactiveHoverFrameActive] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral10);

  // Split view tile background - horizontal/vertical
  postprocessing_mixer[kColorBraveSplitViewTileBackgroundHorizontal] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral5);
  postprocessing_mixer[kColorBraveSplitViewTileBackgroundVertical] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral0);

  // NewTabButton
  postprocessing_mixer[kColorNewTabButtonForegroundFrameActive] = {
      kColorTabForegroundActiveFrameActive};
  postprocessing_mixer[kColorNewTabButtonForegroundFrameInactive] = {
      kColorTabForegroundActiveFrameInactive};
  postprocessing_mixer[kColorNewTabButtonBackgroundFrameActive] = {
      ui::kColorFrameActive};
  postprocessing_mixer[kColorNewTabButtonBackgroundFrameInactive] = {
      ui::kColorFrameInactive};

  // Tab-strip control / combo-button icons (tab search, horizontal +,
  // workspaces, scroll chevrons, vertical-tab toolbar search). Chromium maps
  // these CR color IDs through regular-mixer ColorId references, which cannot
  // see this postprocessing mixer's overrides of tab-foreground colors — so
  // without an explicit recipe here the icons keep the regular dark-theme
  // (near-white) color. Match toolbar icons instead.
  const SkColor toolbar_icon =
      postprocessing_mixer.GetResultColor(kColorToolbarButtonIcon);
  const SkColor toolbar_icon_inactive =
      postprocessing_mixer.GetResultColor(kColorToolbarButtonIconInactive);
  postprocessing_mixer[kColorNewTabButtonCRForegroundFrameActive] = {
      toolbar_icon};
  postprocessing_mixer[kColorNewTabButtonCRForegroundFrameInactive] = {
      toolbar_icon_inactive};
  postprocessing_mixer[kColorTabSearchButtonCRForegroundFrameActive] = {
      toolbar_icon};
  postprocessing_mixer[kColorTabSearchButtonCRForegroundFrameInactive] = {
      toolbar_icon_inactive};

  // Vertical tabs
  postprocessing_mixer[kColorBraveVerticalTabActiveBackground] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral20);
  postprocessing_mixer[kColorBraveVerticalTabHoveredBackground] =
      darker_theme::ApplyDarknessFromColor(nala::kColorPrimitiveNeutral10);
  postprocessing_mixer[kColorBraveVerticalTabInactiveBackground] = {
      kColorToolbar};
  postprocessing_mixer[kColorBraveVerticalTabSeparator] = {
      nala::kColorPrimitiveNeutral15};

  postprocessing_mixer[kColorBraveVerticalTabNTBIconColor] = {toolbar_icon};
  postprocessing_mixer[kColorBraveVerticalTabNTBTextColor] = {toolbar_icon};
  postprocessing_mixer[kColorBraveVerticalTabNTBShortcutTextColor] = {
      toolbar_icon};
#endif  // defined(TOOLKIT_VIEWS)
}

void AddBraveTabPrivateThemeColorMixer(ui::ColorProvider* provider,
                                       const ui::ColorProviderKey& key) {
  auto& mixer = provider->AddMixer();
  mixer[kColorBraveVerticalTabActiveBackground] = {
      nala::kColorPrimitivePrivateWindow30};
  mixer[kColorBraveVerticalTabInactiveBackground] = {
      mixer.GetResultColor(kColorToolbar)};
  mixer[kColorBraveVerticalTabHoveredBackground] = {
      nala::kColorPrimitivePrivateWindow15};
  mixer[kColorBraveSplitViewTileBackgroundHorizontal] = {
      nala::kColorPrimitivePrivateWindow10};
  mixer[kColorBraveSplitViewTileBackgroundVertical] = {
      nala::kColorPrimitivePrivateWindow5};
  mixer[kColorBraveSplitViewTileBackgroundBorder] = {SK_ColorTRANSPARENT};
}

void AddBraveTabTorThemeColorMixer(ui::ColorProvider* provider,
                                   const ui::ColorProviderKey& key) {
  auto& mixer = provider->AddMixer();
  mixer[kColorBraveVerticalTabActiveBackground] = {
      nala::kColorPrimitiveTorWindow30};
  mixer[kColorBraveVerticalTabInactiveBackground] = {
      mixer.GetResultColor(kColorToolbar)};
  mixer[kColorBraveVerticalTabHoveredBackground] = {
      nala::kColorPrimitiveTorWindow15};
  mixer[kColorBraveSplitViewTileBackgroundHorizontal] = {
      nala::kColorPrimitiveTorWindow10};
  mixer[kColorBraveSplitViewTileBackgroundVertical] = {
      nala::kColorPrimitiveTorWindow5};
  mixer[kColorBraveSplitViewTileBackgroundBorder] = {SK_ColorTRANSPARENT};
}

}  // namespace tabs
