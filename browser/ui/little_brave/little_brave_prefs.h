/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_PREFS_H_
#define BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_PREFS_H_

class PrefRegistrySimple;

namespace little_brave::prefs {

// Local state: whether Little Brave is turned on. When off, links from other
// apps open as usual and the hotkey isn't registered.
inline constexpr char kEnabled[] = "brave.little_brave.enabled";

// Local state: whether links opened from other apps open in Little Brave.
inline constexpr char kOpenExternalLinks[] =
    "brave.little_brave.open_external_links";

// Local state: whether the global Little Brave hotkey is registered.
inline constexpr char kHotkeyEnabled[] = "brave.little_brave.hotkey_enabled";

// Local state: the global Little Brave hotkey, as an accelerator string
// (see //brave/components/commands/common/accelerator_parsing.h).
inline constexpr char kHotkey[] = "brave.little_brave.hotkey";

// Local state: the directory name (within the user data directory) of the
// profile Little Brave windows open in, picked from the profile button of a
// Little Brave window. Empty to use the last used profile.
inline constexpr char kProfile[] = "brave.little_brave.profile";

// Profile: the saved size and position of Little Brave windows. Must match
// the window name used for TYPE_LITTLE in chrome/browser/ui/
// browser_window_state.cc.
inline constexpr char kWindowPlacement[] =
    "brave.little_brave.window_placement";

void RegisterLocalStatePrefs(PrefRegistrySimple* registry);
void RegisterProfilePrefs(PrefRegistrySimple* registry);

}  // namespace little_brave::prefs

#endif  // BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_PREFS_H_
