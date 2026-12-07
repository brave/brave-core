# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "FullscreenHtmlApiHandlerBase",
    java.method(
        "initialize",
        java.anonymous(
            "TabModelSelectorTabObserver",
            # Preserve fullscreen when a tab hide interrupts video PiP.
            #
            # The Brave hook preserves active YouTube sessions and any locked PiP with
            # background playback enabled. It also records tab switches for cleanup.
            java.method("onHidden", prepend = """if (BraveFullscreenHtmlApiHandlerBase.class.cast(
                FullscreenHtmlApiHandlerBase.this)
        .maybeSkipExitFullscreenOnTabHidden(mActivity, reason)) {
    return;
}"""),
        ),
    ),
    java.method(
        "onActivityStateChange",
        # Preserve fullscreen when an activity stop interrupts video PiP.
        #
        # Exiting fullscreen on screen lock also suspends media. The Brave hook
        # preserves active YouTube sessions and any locked PiP with background
        # playback enabled. Activity destruction still performs normal cleanup.
        java.condition("newState == ActivityState.STOPPED && mExitFullscreenOnStop", prepend = """if (BraveFullscreenHtmlApiHandlerBase.class.cast(FullscreenHtmlApiHandlerBase.this)
            .shouldPreservePersistentFullscreenForPictureInPicture(activity)) {
    return;
}"""),
    ),
)
