# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Instantiate Brave's incognito tab switcher pane.
#
# BraveIncognitoTabSwitcherPane replaces the pane's reference button data so
# that the tab switcher shows Brave's private tab icon rather than
# Chromium's incognito one. This factory holds the only construction site,
# so redirecting it is enough to make Brave's subclass the pane used
# everywhere.
java.construction("IncognitoTabSwitcherPane", replace = "BraveIncognitoTabSwitcherPane")
