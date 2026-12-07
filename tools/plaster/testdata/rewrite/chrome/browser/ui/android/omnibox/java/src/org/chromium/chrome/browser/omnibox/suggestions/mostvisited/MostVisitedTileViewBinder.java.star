# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Import ViewUtils to convert the highlight radius to pixels.
#
# Import RoundedCornerOutlineProvider for the tile highlight.
re.match(re.pattern(r"^([ \t]*package org\.chromium\.chrome\.browser\.omnibox\.suggestions\.mostvisited;[ \t]*)(?:\n|\z)", multiline = True), replace = "${1}\nimport org.chromium.ui.base.ViewUtils;\nimport org.chromium.components.browser_ui.widget.RoundedCornerOutlineProvider;\n")

# Round the most-visited tile's selected/hover highlight.
#
# getStatefulSuggestionBackground() returns a flat, unrounded
# ColorDrawable (it is shared with full-width suggestion rows, where
# square is correct), so the carousel tile needs its own clip to match
# the squircle highlight used elsewhere in the omnibox.
re.match(re.pattern(r"^([ \t]*view\.setBackground\(background\);[ \t]*)(?:\n|\z)", multiline = True), replace = "${1}\nview.setOutlineProvider(new \nRoundedCornerOutlineProvider(ViewUtils.dpToPx(view.getContext(),\n12)));\nview.setClipToOutline(true);\n")
