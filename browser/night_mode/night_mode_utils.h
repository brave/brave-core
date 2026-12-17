// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_UTILS_H_
#define BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_UTILS_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

class GURL;
class HostContentSettingsMap;
class PrefService;
class Profile;

// Night Mode forces web content into a dark theme while the browser uses a
// dark theme. It's turned on with prefs::kWebKitForceDarkModeEnabled, and
// individual hosts can be excluded.
// Exclusions are stored as ContentSettingsType::AUTO_DARK_WEB_CONTENT BLOCK
// rules scoped to the exact host ("*://host/*").
namespace night_mode {

bool IsEnabled(const PrefService& prefs);

// Whether Night Mode can darken pages in `profile`'s windows. It never does in
// Tor windows: darkened pages, and their dark color scheme, would let sites
// tell apart Tor users who turned Night Mode on in their regular windows.
bool IsSupportedForProfile(const Profile& profile);

// Whether `profile`'s windows use a dark theme: always in private and Tor
// windows, otherwise with the Dark theme, or the Device theme while the OS
// uses a dark theme. Night Mode only darkens pages then.
bool BrowserUsesDarkTheme(Profile& profile);

// Whether `url`'s host can be excluded, i.e. it's an http(s) URL with a host.
bool CanExcludeURL(const GURL& url);

bool IsExcludedForURL(const HostContentSettingsMap& map, const GURL& url);

// Adds or removes the exclusion for `url`'s host. No-op if `url` can't be
// excluded.
void SetExcludedForURL(HostContentSettingsMap& map,
                       const GURL& url,
                       bool excluded);

// Whether Night Mode applies to `url`: it's enabled and `url`'s host isn't
// excluded. It only darkens `url` while BrowserUsesDarkTheme().
bool IsActiveForURL(const PrefService& prefs,
                    const HostContentSettingsMap& map,
                    const GURL& url);

// Whether Night Mode darkens the page at `url` in `profile`'s windows: it's
// supported and active there, the browser uses a dark theme and the page isn't
// WebUI, which has its own dark theme.
bool ShouldDarkenPage(Profile& profile, const GURL& url, bool is_webui);

// Toggles Night Mode for `url`'s host. If Night Mode is off, enables it and
// clears the host's exclusion. Otherwise, toggles the host's exclusion.
void ToggleForURL(PrefService& prefs,
                  HostContentSettingsMap& map,
                  const GURL& url);

// Returns the excluded hosts, sorted.
std::vector<std::string> GetExcludedHosts(const HostContentSettingsMap& map);

// Parses a site typed by the user (e.g. "example.com" or
// "https://example.com/page") into a URL that can be excluded.
std::optional<GURL> ParseSiteInput(std::string_view input);

}  // namespace night_mode

#endif  // BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_UTILS_H_
