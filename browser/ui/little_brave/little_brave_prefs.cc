/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_prefs.h"

#include <string>

#include "build/build_config.h"
#include "components/prefs/pref_registry_simple.h"

namespace little_brave::prefs {

namespace {

// Same keys on every platform: Cmd+Option+Shift+N on macOS and
// Ctrl+Alt+Shift+N elsewhere. Cmd+Option+N is taken by "New Private Window
// with Tor" on macOS.
#if BUILDFLAG(IS_MAC)
constexpr char kDefaultHotkey[] = "Command+Alt+Shift+KeyN";
#else
constexpr char kDefaultHotkey[] = "Control+Alt+Shift+KeyN";
#endif

}  // namespace

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kEnabled, true);
  registry->RegisterBooleanPref(kOpenExternalLinks, true);
  registry->RegisterBooleanPref(kHotkeyEnabled, true);
  registry->RegisterStringPref(kHotkey, kDefaultHotkey);
  registry->RegisterStringPref(kProfile, std::string());
}

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kWindowPlacement);
}

}  // namespace little_brave::prefs
