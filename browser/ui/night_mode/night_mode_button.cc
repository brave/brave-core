// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/night_mode/night_mode_button.h"

#include "base/functional/bind.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/night_mode/night_mode_utils.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/pref_names.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "url/gurl.h"

NightModeButton::NightModeButton(
    BrowserWindowInterface* browser_window_interface)
    : ToolbarButton(base::BindRepeating(&NightModeButton::ButtonPressed,
                                        base::Unretained(this))),
      browser_window_interface_(browser_window_interface) {
  Profile* profile = browser_window_interface_->GetProfile();
  // Night Mode is turned on for the regular profile, and private windows read
  // it through their own prefs.
  pref_change_registrar_.Init(profile->GetPrefs());
  pref_change_registrar_.Add(prefs::kWebKitForceDarkModeEnabled,
                             base::BindRepeating(&NightModeButton::UpdateState,
                                                 base::Unretained(this)));
  if (auto* map = HostContentSettingsMapFactory::GetForProfile(profile)) {
    content_settings_observation_.Observe(map);
  }
  // The Device theme follows the OS theme. The browser window doesn't always
  // propagate OS theme changes to its views, e.g. in private windows.
  native_theme_observation_.Observe(ui::NativeTheme::GetInstanceForNativeUi());

  chrome::AddCommandObserver(browser_window_interface_,
                             IDC_TOGGLE_NIGHT_MODE_FOR_SITE, this);
  command_enabled_ = chrome::IsCommandEnabled(browser_window_interface_,
                                              IDC_TOGGLE_NIGHT_MODE_FOR_SITE);
  UpdateState();
}

NightModeButton::~NightModeButton() {
  chrome::RemoveCommandObserver(browser_window_interface_,
                                IDC_TOGGLE_NIGHT_MODE_FOR_SITE, this);
  SetCallback(PressedCallback());
}

void NightModeButton::UpdateState() {
  Profile* profile = browser_window_interface_->GetProfile();
  const PrefService& prefs = *profile->GetPrefs();
  const auto* map = HostContentSettingsMapFactory::GetForProfile(profile);
  GURL url;
  bool is_webui = false;
  if (auto* tab = browser_window_interface_->GetActiveTabInterface()) {
    content::WebContents* contents = tab->GetContents();
    url = contents->GetLastCommittedURL();
    is_webui = contents->GetWebUI() != nullptr;
  }

  if (!night_mode::BrowserUsesDarkTheme(*profile)) {
    state_ = State::kNeedsDarkTheme;
  } else if (!night_mode::IsEnabled(prefs)) {
    state_ = State::kOff;
  } else if (is_webui) {
    // Like UpdateNightModeWebPreferences(), WebUI is never darkened.
    state_ = State::kNotApplicable;
  } else if (map && night_mode::IsExcludedForURL(*map, url)) {
    state_ = State::kExcludedForSite;
  } else {
    state_ = State::kActiveForSite;
  }

  SetVectorIcon(state_ == State::kActiveForSite ? kLeoThemeDarkIcon
                                                : kLeoThemeLightIcon);
  int tooltip_id = 0;
  switch (state_) {
    case State::kNeedsDarkTheme:
      tooltip_id = IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_NEEDS_DARK_THEME;
      break;
    case State::kOff:
      tooltip_id = IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_TURN_ON;
      break;
    case State::kActiveForSite:
      tooltip_id = IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_TURN_OFF_FOR_SITE;
      break;
    case State::kExcludedForSite:
      tooltip_id = IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_TURN_ON_FOR_SITE;
      break;
    case State::kNotApplicable:
      tooltip_id = IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_NOT_APPLICABLE;
      break;
  }
  const std::u16string tooltip = l10n_util::GetStringUTF16(tooltip_id);
  SetTooltipText(tooltip);
  GetViewAccessibility().SetName(tooltip);
  SetEnabled(command_enabled_ && state_ != State::kNeedsDarkTheme);
}

void NightModeButton::ButtonPressed() {
  chrome::ExecuteCommand(browser_window_interface_,
                         IDC_TOGGLE_NIGHT_MODE_FOR_SITE);
}

void NightModeButton::EnabledStateChangedForCommand(int id, bool enabled) {
  command_enabled_ = enabled;
  UpdateState();
}

void NightModeButton::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (content_type_set.Contains(ContentSettingsType::AUTO_DARK_WEB_CONTENT)) {
    UpdateState();
  }
}

void NightModeButton::OnThemeChanged() {
  ToolbarButton::OnThemeChanged();
  // Browser theme changes, e.g. from Light to Dark.
  UpdateState();
}

void NightModeButton::OnNativeThemeUpdated(ui::NativeTheme* observed_theme) {
  UpdateState();
}

BEGIN_METADATA(NightModeButton)
END_METADATA
