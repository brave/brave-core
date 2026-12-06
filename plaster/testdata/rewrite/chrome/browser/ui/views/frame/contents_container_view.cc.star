# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Build Brave's mini toolbar in place of upstream's.
#
# `CreateBraveMiniToolbar` is declared in the chromium_src override of this
# source and defined in //brave/browser/ui/views/frame/split_view, so
# upstream gains no compile-time dependency on Brave's view. Replacing the
# construction here lets BraveContentsContainerView skip removing and
# destroying the toolbar this constructor would otherwise have created.
cxx.construction("MultiContentsViewMiniToolbar", factory = "CreateBraveMiniToolbar")

# Build Brave's contents outline in place of upstream's.
#
# Brave's outline draws per-corner radii and its own active/inactive
# styles. Declared and defined alongside `CreateBraveMiniToolbar`.
cxx.construction("ContentsContainerOutline", factory = "CreateBraveContainerOutline")
