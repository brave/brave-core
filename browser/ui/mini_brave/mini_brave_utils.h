/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_UTILS_H_
#define BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_UTILS_H_

class BrowserWindowInterface;
class GURL;
class PrefService;
class Profile;

namespace mini_brave {

// Returns true if the Mini Brave feature flag is enabled.
bool IsMiniBraveEnabled();

// Returns true if `browser` is a Mini Brave window.
bool IsMiniBrowser(const BrowserWindowInterface* browser);

// Returns true if the feature flag is enabled and the user has Mini Brave
// turned on in settings.
bool IsMiniBraveTurnedOn(const PrefService* local_state);

// Returns true if links opened from other apps should open in Mini Brave.
bool ShouldOpenExternalLinksInMiniBrave(const PrefService* local_state);

// Returns true if the global Mini Brave hotkey should be registered.
bool IsHotkeyEnabled(const PrefService* local_state);

// Returns true if `profile` can host a Mini Brave window. Mini Brave never
// opens in Private, Tor or Guest windows.
bool CanOpenMiniBrowserForProfile(Profile* profile);

// Returns true if `url` should open in Mini Brave when it is opened from
// another app.
bool IsUrlSupportedForExternalLink(const GURL& url);

}  // namespace mini_brave

#endif  // BRAVE_BROWSER_UI_MINI_BRAVE_MINI_BRAVE_UTILS_H_
