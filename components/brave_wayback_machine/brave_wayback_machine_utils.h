/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WAYBACK_MACHINE_BRAVE_WAYBACK_MACHINE_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_WAYBACK_MACHINE_BRAVE_WAYBACK_MACHINE_UTILS_H_

class GURL;
class PrefService;

bool IsWaybackMachineEnabledFor(const GURL& url);
bool IsWaybackMachineEnabled(PrefService* prefs);
GURL FixupWaybackQueryURL(const GURL& url);
bool ShouldCheckWaybackMachine(int response_code);

// Returns whether |response_code| is eligible for automatic Wayback Machine
// lookups.
bool ShouldAutoCheckWaybackMachine(int response_code);

#endif  // BRAVE_COMPONENTS_BRAVE_WAYBACK_MACHINE_BRAVE_WAYBACK_MACHINE_UTILS_H_
