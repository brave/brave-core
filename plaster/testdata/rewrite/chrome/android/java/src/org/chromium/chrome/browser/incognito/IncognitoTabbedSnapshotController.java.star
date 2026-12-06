# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Instantiate Brave's tabbed incognito snapshot controller instead of
# upstream's.
#
# Part of Brave's Browser Lock feature: lets the "Entire application"
# lock force FLAG_SECURE on the tabbed browser window regardless of
# whether an incognito tab is showing, which is all upstream's own
# controller considers. Same package as the call site, so no import is
# needed.
java.construction("IncognitoTabbedSnapshotController", replace = "BraveIncognitoTabbedSnapshotController")

# Mark the class abstract so it can no longer be constructed directly.
#
# Part of Brave's Browser Lock feature: this file's own factory method is
# already patched (above) to construct
# BraveIncognitoTabbedSnapshotController instead, but that only covers
# today's one call site. Making the class abstract turns any future,
# unpatched call site into a build failure instead of a silent fallback
# to upstream's own (weaker) screenshot decision.
java.type("IncognitoTabbedSnapshotController", add_modifiers = "abstract")
