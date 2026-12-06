# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Replace creation of ExtensionMenuItemView with our sub-classed
# implementation.
#
# The Brave header is supplied by the chromium_src override.
cxx.construction("ExtensionMenuItemView", replace = "BraveExtensionMenuItemView")
