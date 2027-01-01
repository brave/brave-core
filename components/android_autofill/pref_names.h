/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_ANDROID_AUTOFILL_PREF_NAMES_H_
#define BRAVE_COMPONENTS_ANDROID_AUTOFILL_PREF_NAMES_H_

namespace brave_autofill::prefs {

// Whether the OS/platform autofill service should also be offered as a fill
// suggestion source while the local password manager is active.
inline constexpr char kUseOsAutofillAsFallback[] =
    "brave.autofill.use_os_autofill_as_fallback";

}  // namespace brave_autofill::prefs

#endif  // BRAVE_COMPONENTS_ANDROID_AUTOFILL_PREF_NAMES_H_
