# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.function(
    "CreateTabStrip",
    # Replace TabStrip construction with BraveTabStrip
    re.match(re.pattern(r"std::make_unique<TabStrip>"), replace = "std::make_unique<BraveTabStrip>"),
    # Declare the hover card controller as BraveTabHoverCardController
    re.match(re.pattern(r"std::unique_ptr<TabHoverCardController>"), replace = "std::unique_ptr<BraveTabHoverCardController>"),
    # Construct BraveTabHoverCardController
    re.match(re.pattern(r"std::make_unique<TabHoverCardController>"), replace = "std::make_unique<BraveTabHoverCardController>"),
)

# Use BraveBrowserTabStripController in place of BrowserTabStripController
re.match(re.pattern(r"BrowserTabStripController"), replace = "BraveBrowserTabStripController", expect = 3)

cxx.function(
    "HorizontalTabStripRegionViewOld::HorizontalTabStripRegionViewOld",
    # Construct BraveNewTabButton instead of NewTabButton
    re.match(re.pattern(r"std::make_unique<NewTabButton>"), replace = "std::make_unique<BraveNewTabButton>"),
)

cxx.function(
    "HorizontalTabStripRegionViewOld::UpdateButtonBorders",
    # Read the new tab button size from BraveNewTabButton::GetButtonSize()
    #
    # The Brave new tab button size varies with the tabs update feature flag,
    # so it must be read from the static `BraveNewTabButton::GetButtonSize()`
    # helper.
    re.match(re.pattern(r"NewTabButton::kButtonSize"), replace = "BraveNewTabButton::GetButtonSize()"),
)

# Move BEGIN_METADATA/END_METADATA block to avoid parsing errors
#
# CreateHorizontalTabStripRegionView is the only function declared just
# after the BEGIN_METADATA/END_METADATA block, which causes ast-grep to
# choke, so we move this block to the end of the file.
cxx.metadata("HorizontalTabStripRegionViewNew", move = cxx.END_OF_FILE)

# BraveHorizontalTabStripRegionView not supported with unified tab strip.
#
# If the unified tab strip feature is enabled, construct the upstream
# HorizontalTabStripRegionView instead of BraveHorizontalTabStripRegionView.
cxx.function("CreateHorizontalTabStripRegionView", prepend = "if (!base::FeatureList::IsEnabled(tabs::kTabStripUnification)) {\n  return CreateBraveHorizontalTabStripRegionView(browser_view);\n}")
