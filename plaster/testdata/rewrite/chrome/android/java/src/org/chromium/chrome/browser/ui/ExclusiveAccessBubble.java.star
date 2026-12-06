# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add the Brave top-center notice.
#
# It replaces the bottom snackbar, which covers subtitles and video
# controls and can outlive its timeout behind other snackbars.
java.type(
    "ExclusiveAccessBubble",
    # Create the Brave notice with the bubble.
    java.constructor(prepend = "mBraveNotice = new BraveExclusiveAccessNotice(parentContext);"),
    # Show the Brave notice instead of the snackbar.
    #
    # The snackbar remains the fallback when the activity has no content view.
    java.method("show", prepend = "if (mBraveNotice.show(mText)) return;"),
    # Update the Brave notice instead of the snackbar.
    java.method("update", prepend = """if (mBraveNotice.update(text)) {
    mText = text;
    return;
}"""),
    # Hide the Brave notice with the bubble.
    java.method("hide", prepend = "mBraveNotice.hide();"),
    # Report the Brave notice's visibility.
    java.method("isVisible", prepend = "if (mBraveNotice.isVisible()) return true;"),
    prepend = "private final BraveExclusiveAccessNotice mBraveNotice;",
)
