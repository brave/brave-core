// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_SIDE_PANEL_CUSTOMIZE_CHROME_CUSTOMIZE_TOOLBAR_BRAVE_ACTION_H_
#define BRAVE_BROWSER_UI_WEBUI_SIDE_PANEL_CUSTOMIZE_CHROME_CUSTOMIZE_TOOLBAR_BRAVE_ACTION_H_

#include "base/containers/fixed_flat_map.h"
#include "brave/app/vector_icons/vector_icons.h"
#include "brave/browser/night_mode/pref_names.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/brave_news/common/buildflags/buildflags.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/webui/side_panel/customize_chrome/customize_toolbar/customize_toolbar.mojom.h"
#include "chrome/common/pref_names.h"
#include "components/grit/brave_components_strings.h"
#include "components/omnibox/browser/vector_icons.h"
#include "ui/gfx/vector_icon_types.h"

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
#include "brave/components/brave_news/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/components/brave_vpn/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_rewards/core/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

namespace customize_chrome {

// This struct holds information about each Brave specific action that will be
// added to the toolbar customization list. Not only it contains the UI data,
// but also the pref name that controls the visibility of the action.
struct BraveAction {
  const side_panel::customize_chrome::mojom::ActionId id;
  const int display_name_resource_id;
  const side_panel::customize_chrome::mojom::ActionId anchor;
  const side_panel::customize_chrome::mojom::CategoryId category;
  const char* pref_name;
  // RAW_PTR_EXCLUSION: #global-scope
  RAW_PTR_EXCLUSION const gfx::VectorIcon& icon;
};

inline constexpr BraveAction kShowAddBookmarkButton = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowAddBookmarkButton,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_BOOKMARK,
    .anchor = side_panel::customize_chrome::mojom::ActionId::kForward,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = kShowBookmarksButton,
    .icon = kLeoBrowserBookmarkNormalIcon};

inline constexpr BraveAction kShowSidePanelAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowSidePanel,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_SIDEBAR,
    .anchor =
        side_panel::customize_chrome::mojom::ActionId::kNewIncognitoWindow,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = kShowSidePanelButton,
    .icon = kLeoBrowserSidebarRightIcon};

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
inline constexpr BraveAction kShowWalletAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowWallet,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_WALLET,
    .anchor = side_panel::customize_chrome::mojom::ActionId::kTabSearch,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = brave_wallet::kShowWalletIconOnToolbar,
    .icon = kLeoProductBraveWalletIcon};
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

#if BUILDFLAG(ENABLE_AI_CHAT)
inline constexpr BraveAction kShowAIChatAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowAIChat,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_AI_CHAT,
    .anchor = side_panel::customize_chrome::mojom::ActionId::kTabSearch,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = ai_chat::prefs::kBraveAIChatShowToolbarButton,
    .icon = kLeoProductBraveLeoIcon};
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_BRAVE_VPN)
inline constexpr BraveAction kShowVPNAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowVPN,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_VPN,
    .anchor = side_panel::customize_chrome::mojom::ActionId::kTabSearch,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = brave_vpn::prefs::kBraveVPNShowButton,
    .icon = kLeoProductVpnIcon};
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
inline constexpr BraveAction kShowReward = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowReward,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_REWARD,
    .anchor = side_panel::customize_chrome::mojom::ActionId::
        kShowReward,  // assign id of itself to append to the end of the list
    .category = side_panel::customize_chrome::mojom::CategoryId::kAddressBar,
    .pref_name = brave_rewards::prefs::kShowLocationBarButton,
    .icon = kLeoProductBatOutlineIcon};
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

#if BUILDFLAG(ENABLE_BRAVE_NEWS)
inline constexpr BraveAction kShowBraveNews = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowBraveNews,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_BRAVE_NEWS,
    .anchor = side_panel::customize_chrome::mojom::ActionId::
        kShowBraveNews,  // assign id of itself to append to the end of the list
    .category = side_panel::customize_chrome::mojom::CategoryId::kAddressBar,
    .pref_name = brave_news::prefs::kShouldShowToolbarButton,
    .icon = kLeoRssIcon};
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)

inline constexpr BraveAction kShowScreenshotAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowScreenshot,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_SCREENSHOT,
    .anchor = side_panel::customize_chrome::mojom::ActionId::kTabSearch,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = kShowScreenshotButton,
    .icon = kLeoScreenshotIcon};

inline constexpr BraveAction kShowNightModeAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowNightMode,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_NIGHT_MODE,
    .anchor = side_panel::customize_chrome::mojom::ActionId::kTabSearch,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = night_mode::prefs::kShowNightModeButton,
    .icon = kLeoThemeDarkIcon};

inline constexpr BraveAction kShowVerticalTabToggleButtonAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::
        kShowVerticalTabToggleButton,
    .display_name_resource_id =
        IDS_CUSTOMIZE_TOOLBAR_TOGGLE_VERTICAL_TAB_BUTTON,
    .anchor =
        side_panel::customize_chrome::mojom::ActionId::kShowAddBookmarkButton,
    .category = side_panel::customize_chrome::mojom::CategoryId::kNavigation,
    .pref_name = brave_tabs::kVerticalTabsShowToggleButton,
    .icon = kLeoWindowTabsVerticalExpandedIcon};

inline constexpr BraveAction kShowPwaInstallAction = {
    .id = side_panel::customize_chrome::mojom::ActionId::kShowPwaInstall,
    .display_name_resource_id = IDS_CUSTOMIZE_TOOLBAR_TOGGLE_PWA_INSTALL,
    .anchor = side_panel::customize_chrome::mojom::ActionId::
        kShowPwaInstall,  // assign id of itself to append to the end of the
                          // list
    .category = side_panel::customize_chrome::mojom::CategoryId::kAddressBar,
    .pref_name = prefs::kPinPwaInstallButton,
    .icon = kInstallDesktopChromeRefreshOldIcon};

inline constexpr auto kBraveActions =
    base::MakeFixedFlatMap<side_panel::customize_chrome::mojom::ActionId,
                           const BraveAction*>({
        {kShowAddBookmarkButton.id, &kShowAddBookmarkButton},
        {kShowSidePanelAction.id, &kShowSidePanelAction},
        {kShowScreenshotAction.id, &kShowScreenshotAction},
        {kShowNightModeAction.id, &kShowNightModeAction},
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
        {kShowWalletAction.id, &kShowWalletAction},
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
#if BUILDFLAG(ENABLE_AI_CHAT)
        {kShowAIChatAction.id, &kShowAIChatAction},
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
#if BUILDFLAG(ENABLE_BRAVE_VPN)
        {kShowVPNAction.id, &kShowVPNAction},
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
        {kShowReward.id, &kShowReward},
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)
#if BUILDFLAG(ENABLE_BRAVE_NEWS)
        {kShowBraveNews.id, &kShowBraveNews},
#endif  // BUILDFLAG(ENABLE_BRAVE_NEWS)
        {kShowVerticalTabToggleButtonAction.id,
         &kShowVerticalTabToggleButtonAction},
        {kShowPwaInstallAction.id, &kShowPwaInstallAction},
    });

}  // namespace customize_chrome

#endif  // BRAVE_BROWSER_UI_WEBUI_SIDE_PANEL_CUSTOMIZE_CHROME_CUSTOMIZE_TOOLBAR_BRAVE_ACTION_H_
