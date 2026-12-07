# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "ToolbarPhone",
    # Let Brave update the NTP toolbar background color.
    #
    # The coordinator is in the same Java package, so package-private mutable access is sufficient.
    java.field("mToolbarBackgroundColorForNtp", visibility = java.PACKAGE, drop_modifiers = "final"),
    # Let Brave update the NTP location bar background color.
    #
    # The coordinator is in the same Java package, so package-private mutable access is sufficient.
    java.field("mLocationBarBackgroundColorForNtp", visibility = java.PACKAGE, drop_modifiers = "final"),
    java.constructor(
        # Use Brave's value for mToolbarSidePaddingForNtp.
        #
        # Brave's NTP needs 8dp of toolbar edge padding against upstream's 16dp. This
        # replaces the `BraveOmniboxResourceProvider` bytecode adapter, which
        # redirected the static `OmniboxResourceProvider.getToolbarSidePaddingForNtp()`
        # that upstream deleted; the dimension is now resolved inline here.
        #
        # Only the non-Aurora branch is rewritten. With `kNtpAurora` on, upstream
        # reuses `mToolbarSidePadding` and there is no dimension to substitute.
        re.match(re.literal("R.dimen.toolbar_edge_padding_ntp"), replace = "R.dimen.brave_toolbar_edge_padding_ntp"),
        params = ["Context", "AttributeSet"],
    ),
    # Refresh the Brave toolbar button tint before Chromium's cached-color early return.
    #
    # A private-to-standard tab switch can replace Brave button backgrounds. Refreshing the color
    # at the start of the method ensures the toolbar displays correctly, and this refresh call
    # is not ignored by upstream's early-exit due to the cached color being unchanged.
    java.method("updateModernLocationBarColor", prepend = "BraveToolbarLayout.class.cast(this).updateModernLocationBarColorImpl(color);"),
    # Skip location bar layout when the Brave location bar is unavailable.
    #
    # Check the Brave location bar at the start of the expansion-layout update.
    java.method(
        "updateLocationBarLayoutForExpansionAnimation",
        prepend = "if (!BraveToolbarLayout.class.cast(this).isLocationBarValid(mLocationBar)) return;",
    ),
    java.method(
        "drawWithoutBackground",
        # Draw Brave's toolbar animation overlay with the Chromium toolbar buttons.
        #
        # Place the overlay before the tab-switcher button in the toolbar's custom draw pass.
        re.match(
            re.pattern(r"(\n[ \t]*\n)([ \t]*// Draw the tab stack button and associated text if necessary\.)"),
            replace = "${1}        BraveToolbarLayout.class.cast(this).drawAnimationOverlay(mToolbarButtonsContainer, canvas);\n${2}",
        ),
    ),
    java.method(
        "onHomeButtonIsEnabledUpdate",
        # Keep the home button disabled in the Brave phone toolbar.
        #
        # Override Chromium's home-button state before updating button visibility.
        java.statement("mIsHomeButtonEnabled = homeButtonEnabled;", replace = "mIsHomeButtonEnabled = false;"),
    ),
    # Skip legacy focus animations when the Brave location bar is unavailable.
    #
    # Check the Brave location bar at the start of the legacy focus-animation setup.
    java.method(
        "createAndRunFocusAnimatorLegacy",
        prepend = "if (!BraveToolbarLayout.class.cast(this).isLocationBarValid(mLocationBar)) return;",
    ),
    # Require omnibox focus for the DSE icon focus-animation offset.
    #
    # Upstream moves focus to a 1px thief view inside the location bar when an
    # omnibox session ends, so the View#hasFocus() this is called with stays
    # true once unfocused and the offset that makes room for the DSE icon is
    # never undone. Brave keeps the real omnibox visible on the NTP, where that
    # leaves the status icon shifted out of the location bar background.
    java.method("getLocationBarOffsetForFocusAnimation", prepend = "if (!urlHasFocus()) return 0;"),
)
