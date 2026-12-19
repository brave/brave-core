/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_PREFS_H_
#define BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_PREFS_H_

class PrefRegistrySimple;

namespace mini_brave::prefs {

// Local state: whether Mini Brave is turned on. When off, links from other
// apps open as usual and the hotkey isn't registered.
inline constexpr char kEnabled[] = "brave.mini_brave.enabled";

// Local state: whether links opened from other apps open in Mini Brave.
inline constexpr char kOpenExternalLinks[] =
    "brave.mini_brave.open_external_links";

// Local state: whether the global Mini Brave hotkey is registered.
inline constexpr char kHotkeyEnabled[] = "brave.mini_brave.hotkey_enabled";

// Local state: the global Mini Brave hotkey, as an accelerator string
// (see //brave/components/commands/common/accelerator_parsing.h).
inline constexpr char kHotkey[] = "brave.mini_brave.hotkey";

// Local state: the directory name (within the user data directory) of the
// profile Mini Brave windows open in, picked from the profile button of a
// Mini Brave window. Empty to use the last used profile.
inline constexpr char kProfile[] = "brave.mini_brave.profile";

// Profile: the saved size and position of Mini Brave windows. Must match
// the window name used for TYPE_MINI in chrome/browser/ui/
// browser_window_state.cc.
inline constexpr char kWindowPlacement[] = "brave.mini_brave.window_placement";

void RegisterLocalStatePrefs(PrefRegistrySimple* registry);
void RegisterProfilePrefs(PrefRegistrySimple* registry);

}  // namespace mini_brave::prefs

#endif  // BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_PREFS_H_
