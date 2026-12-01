/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_UTILS_H_
#define BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_UTILS_H_

class BrowserWindowInterface;
class GURL;
class PrefService;
class Profile;

namespace little_brave {

// Returns true if the Little Brave feature flag is enabled.
bool IsLittleBraveEnabled();

// Returns true if `browser` is a Little Brave window.
bool IsLittleBrowser(const BrowserWindowInterface* browser);

// Returns true if the feature flag is enabled and the user has Little Brave
// turned on in settings.
bool IsLittleBraveTurnedOn(const PrefService* local_state);

// Returns true if links opened from other apps should open in Little Brave.
bool ShouldOpenExternalLinksInLittleBrave(const PrefService* local_state);

// Returns true if the global Little Brave hotkey should be registered.
bool IsHotkeyEnabled(const PrefService* local_state);

// Returns true if `profile` can host a Little Brave window. Little Brave never
// opens in Private, Tor or Guest windows.
bool CanOpenLittleBrowserForProfile(Profile* profile);

// Returns true if `url` should open in Little Brave when it is opened from
// another app.
bool IsUrlSupportedForExternalLink(const GURL& url);

}  // namespace little_brave

#endif  // BRAVE_BROWSER_UI_LITTLE_BRAVE_LITTLE_BRAVE_UTILS_H_
