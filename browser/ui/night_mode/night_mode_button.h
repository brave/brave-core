// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_NIGHT_MODE_NIGHT_MODE_BUTTON_H_
#define BRAVE_BROWSER_UI_NIGHT_MODE_NIGHT_MODE_BUTTON_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/command_observer.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/native_theme/native_theme.h"
#include "ui/native_theme/native_theme_observer.h"

class BrowserWindowInterface;

// Turns Night Mode off for the active tab's site, or back on. Shows the
// "theme-dark" icon while Night Mode darkens the site, and "theme-light"
// otherwise. Disabled while the browser uses a light theme, since Night Mode
// doesn't darken any page then.
class NightModeButton : public ToolbarButton,
                        public CommandObserver,
                        public content_settings::Observer,
                        public ui::NativeThemeObserver {
  METADATA_HEADER(NightModeButton, ToolbarButton)
 public:
  // What the button reflects about the active tab.
  enum class State {
    // The browser uses a light theme, so Night Mode doesn't darken any page.
    kNeedsDarkTheme,
    // Night Mode is off.
    kOff,
    // Night Mode darkens the active tab's site.
    kActiveForSite,
    // Night Mode is on, but the active tab's site is excluded.
    kExcludedForSite,
    // Night Mode is on, but never applies to the active page, e.g. WebUI.
    kNotApplicable,
  };

  explicit NightModeButton(BrowserWindowInterface* browser_window_interface);
  NightModeButton(const NightModeButton&) = delete;
  NightModeButton& operator=(const NightModeButton&) = delete;
  ~NightModeButton() override;

  // Refreshes the icon, tooltip and enabled state for the active tab's site.
  void UpdateState();

  State state_for_testing() const { return state_; }

 private:
  void ButtonPressed();

  // CommandObserver:
  void EnabledStateChangedForCommand(int id, bool enabled) override;

  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  // ToolbarButton:
  void OnThemeChanged() override;

  // ui::NativeThemeObserver:
  void OnNativeThemeUpdated(ui::NativeTheme* observed_theme) override;

  State state_ = State::kOff;
  bool command_enabled_ = false;
  PrefChangeRegistrar pref_change_registrar_;
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      content_settings_observation_{this};
  base::ScopedObservation<ui::NativeTheme, ui::NativeThemeObserver>
      native_theme_observation_{this};
  raw_ptr<BrowserWindowInterface> browser_window_interface_;
};

#endif  // BRAVE_BROWSER_UI_NIGHT_MODE_NIGHT_MODE_BUTTON_H_
