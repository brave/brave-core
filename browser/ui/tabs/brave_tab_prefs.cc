/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/tabs/brave_tab_prefs.h"

#include <string>

#include "base/command_line.h"
#include "base/feature_list.h"
#include "brave/browser/ui/tabs/public/switches.h"
#include "brave/components/constants/pref_names.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace brave_tabs {

void RegisterBraveProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterIntegerPref(kTabHoverMode, TabHoverMode::CARD);
#if !BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(IS_WIN)
  // On Windows, we show window title by default
  // https://github.com/brave/brave-browser/issues/30027
  registry->RegisterBooleanPref(prefs::kVerticalTabsShowTitleOnWindow, true);
#else
  registry->RegisterBooleanPref(prefs::kVerticalTabsShowTitleOnWindow, false);
#endif

  if (base::FeatureList::IsEnabled(tabs::kBraveVerticalTabHideCompletely)) {
    registry->RegisterBooleanPref(
        prefs::kVerticalTabsHideCompletelyWhenCollapsed, false);
  }
  registry->RegisterBooleanPref(prefs::kVerticalTabsCollapsed, false);
  registry->RegisterBooleanPref(prefs::kVerticalTabsExpandedStatePerWindow,
                                false);
  registry->RegisterBooleanPref(prefs::kVerticalTabsOnRight, false);
  registry->RegisterBooleanPref(prefs::kVerticalTabsShowToggleButton, true);
  registry->RegisterBooleanPref(prefs::kVerticalTabsShowScrollbar, false);
  registry->RegisterBooleanPref(prefs::kVerticalTabsFloatingEnabled, true);
  registry->RegisterIntegerPref(prefs::kVerticalTabsExpandedWidth, 220);
#endif

  registry->RegisterBooleanPref(kShowHorizontalTabScrollButtons, false);

  registry->RegisterBooleanPref(kSharedPinnedTab, false);

  if (base::FeatureList::IsEnabled(tabs::kBraveTreeTab)) {
    registry->RegisterBooleanPref(kTreeTabsEnabled, false);
  }

  registry->RegisterBooleanPref(kAlwaysHideTabCloseButton, false);
  registry->RegisterBooleanPref(kMiddleClickCloseTabEnabled, true);
  registry->RegisterIntegerPref(kTabMinWidthMode,
                                static_cast<int>(TabMinWidthMode::kMinimum));
  registry->RegisterBooleanPref(kScrollableHorizontalTabStrip, false);
  registry->RegisterBooleanPref(kAlwaysUseMiniAccentIcon, false);
  registry->RegisterBooleanPref(kDuplicateTabShimmerEnabled, true);
}

void MigrateBraveProfilePrefs(PrefService* prefs) {
  // Added 10/2026.
  if (auto* pref = prefs->FindPreference(kMRUCyclingEnabled);
      pref && !pref->IsDefaultValue()) {
    prefs->SetBoolean(prefs::kCtrlTabMru, pref->GetValue()->GetBool());
    prefs->ClearPref(kMRUCyclingEnabled);
  }

#if !BUILDFLAG(IS_ANDROID)
  if (auto* pref = prefs->FindPreference(prefs::kVerticalTabsShowScrollbar);
      pref && pref->IsDefaultValue() &&
      base::FeatureList::IsEnabled(tabs::kBraveVerticalTabScrollBar)) {
    prefs->SetBoolean(prefs::kVerticalTabsShowScrollbar, true);
  }

  // When upstream vertical tabs are forced, move Brave's vertical tabs pref to
  // upstream's one and clear it.
  if (tabs::IsUpstreamVerticalTabsForceEnabled()) {
    if (auto* pref = prefs->FindPreference(prefs::kBraveVerticalTabsEnabled);
        pref && !pref->IsDefaultValue()) {
      prefs->SetBoolean(prefs::kVerticalTabsEnabled,
                        pref->GetValue()->GetBool());
      prefs->ClearPref(prefs::kBraveVerticalTabsEnabled);
    }
  }
#endif  // !BUILDFLAG(IS_ANDROID)
}

#if !BUILDFLAG(IS_ANDROID)
void MaybeApplyVerticalTabMigrationTestingOverride(PrefService* prefs) {
  auto* command_line = base::CommandLine::ForCurrentProcess();
  const std::string value =
      command_line->HasSwitch(tabs::switches::kVerticalTabMigrationSwitch)
          ? command_line->GetSwitchValueASCII(
                tabs::switches::kVerticalTabMigrationSwitch)
          : "";
  if (value == tabs::switches::kVerticalTabMigrationForceUpstreamValue) {
    prefs->SetBoolean(prefs::kVerticalTabsEnabled, true);
    return;
  }

  // Unset/Default -> falls back to upstream's own default (false);
  // VerticalTabController::SupportsBraveVerticalTabs() only considers the
  // switch value, and having the pref turned on simultaneously would cause
  // crash.
  prefs->ClearPref(prefs::kVerticalTabsEnabled);
}
#endif  // !BUILDFLAG(IS_ANDROID)

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kCompactHorizontalTabs, false);
}

bool AreTooltipsEnabled(PrefService* prefs) {
  return prefs->GetInteger(kTabHoverMode) == TabHoverMode::TOOLTIP;
}

bool AreCardPreviewsEnabled(PrefService* prefs) {
  return prefs->GetInteger(kTabHoverMode) == TabHoverMode::CARD_WITH_PREVIEW;
}

bool IsScrollableHorizontalTabStripEnabled(const PrefService* prefs) {
  return base::FeatureList::IsEnabled(tabs::kBraveScrollableTabStrip) &&
         prefs->GetBoolean(kScrollableHorizontalTabStrip);
}

bool IsDuplicateTabShimmerEnabled(const PrefService* prefs) {
  return base::FeatureList::IsEnabled(tabs::kBraveDuplicateTabShimmer) &&
         prefs->GetBoolean(kDuplicateTabShimmerEnabled);
}

}  // namespace brave_tabs
