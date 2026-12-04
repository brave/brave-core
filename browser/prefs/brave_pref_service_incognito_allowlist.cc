/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/prefs/brave_pref_service_incognito_allowlist.h"

#include <array>

#include "base/containers/span.h"
#include "base/strings/cstring_view.h"
#include "brave/browser/ui/bookmark/brave_bookmark_prefs.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "build/build_config.h"
#include "chrome/common/pref_names.h"

#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/night_mode/pref_names.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/pref_names.h"
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

namespace brave {

base::span<const base::cstring_view> GetBravePersistentPrefNames() {
  static constexpr auto kAllowlist = std::to_array<base::cstring_view>({
      kBraveAutofillPrivateWindows,
#if !BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      brave_wallet::kShowWalletIconOnToolbar,
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
      kShowScreenshotButton,
      night_mode::prefs::kShowNightModeButton,
      prefs::kSidePanelHorizontalAlignment,
      kTabMuteIndicatorNotClickable,
      brave_tabs::kVerticalTabsExpandedWidth,
      brave_tabs::kVerticalTabsEnabled,
      brave_tabs::kVerticalTabsCollapsed,
      brave_tabs::kVerticalTabsFloatingEnabled,
      brave_tabs::kVerticalTabsShowToggleButton,
      brave_tabs::kVerticalTabsShowTitleOnWindow,
      brave_tabs::kVerticalTabsOnRight,
      brave_tabs::kVerticalTabsShowScrollbar,
      brave_tabs::kSharedPinnedTab,
      brave_tabs::kTreeTabsEnabled,
      brave_tabs::kAlwaysHideTabCloseButton,
      brave_tabs::kMiddleClickCloseTabEnabled,
      brave_tabs::kTabMinWidthMode,
      brave_tabs::kScrollableHorizontalTabStrip,
      brave_tabs::kShowHorizontalTabScrollButtons,
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
      ai_chat::prefs::kLastAcceptedDisclaimer,
      ai_chat::prefs::kBraveChatAutocompleteProviderEnabled,
#endif  // BUILDFLAG(ENABLE_AI_CHAT)
      brave::bookmarks::prefs::kShowAllBookmarksButton,
  });

  return kAllowlist;
}

}  // namespace brave
