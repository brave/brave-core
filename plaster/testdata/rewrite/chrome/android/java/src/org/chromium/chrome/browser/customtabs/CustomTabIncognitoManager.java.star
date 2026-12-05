# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Instantiate Brave's incognito Custom Tab snapshot controller instead of
# upstream's.
#
# Part of Brave's Browser Lock feature: lets the "Entire application"
# lock force FLAG_SECURE on this Custom Tab window regardless of whether
# an incognito tab is showing, which is all upstream's own controller
# considers. Same package as the call site, so no import is needed.
java.construction("IncognitoCustomTabSnapshotController", replace = "BraveIncognitoCustomTabSnapshotController")
