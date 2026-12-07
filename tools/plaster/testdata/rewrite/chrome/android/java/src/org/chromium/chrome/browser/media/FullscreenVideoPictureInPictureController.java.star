# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "FullscreenVideoPictureInPictureController",
    # Preserve background playback when screen lock stops the PiP activity.
    #
    # Chromium 153 added media suspension in onStop, treating an activity stop
    # as a PiP close:
    # https://chromium.googlesource.com/chromium/src/+/11ba5e6a08d432b71f625f56410410e0b6a6465b
    #
    # Screen lock also stops the activity. When background playback is enabled,
    # this hook prevents screen lock from suspending playback on any website.
    # It keeps the pending stop flag so closing PiP later still pauses playback.
    java.method("onStop", prepend = """if (BraveFullscreenVideoPictureInPictureController.class.cast(this)
        .maybeHandleStopForScreenLock(mShouldSuspendMediaOnStop)) {
    return;
}"""),
    # Keep active PiP when unlocking resumes the activity.
    #
    # A resume after screen lock is not the user expanding PiP. Preserve the
    # window and pending close flag until a real close or normal resume.
    java.method("onResume", prepend = """if (BraveFullscreenVideoPictureInPictureController.class.cast(this)
        .maybeHandleResumeAfterScreenLock(mActivity)) {
    return;
}"""),
    java.method(
        "attemptPictureInPicture",
        # Delegate YouTube PiP entry to Brave.
        #
        # Inserts a guarded early return just before the inline
        # enterPictureInPictureMode() try/catch, handing the entry off to
        # BraveFullscreenVideoPictureInPictureController#braveAttemptPictureInPicture(),
        # which performs the entry, notifies Brave of the attempt, and rolls the
        # session state back if entry is refused or throws. braveAttemptPictureInPicture
        # always returns true ("handled"), so the early return always fires and the
        # upstream try/catch below is left in the source but never executed. The pattern
        # only needs to locate attemptPictureInPicture() and the first try inside it, so
        # it does not depend on the refusal check, the caught exception types, or the log
        # statement. The return value (rather than a bare return) is required because a
        # bare return before the try would make it an unreachable statement, which Java
        # rejects at compile time.
        java.statement("try", insert_before = """if (BraveFullscreenVideoPictureInPictureController.class.cast(this)
        .braveAttemptPictureInPicture(mActivity, webContents, builder, bounds)) {
    return;
}"""),
    ),
    # Let Brave intercept YouTube PiP dismiss signals.
    #
    # At the top of dismissActivityIfNeeded(), gives Brave a chance to handle the
    # dismiss via maybeHandleDismissActivityForYouTubePictureInPicture(),
    # translating the upstream MetricsEndReason enum into individual boolean
    # flags so Brave does not depend on the enum directly. Returns early when
    # Brave handles it.
    java.method("dismissActivityIfNeeded", prepend = """if (BraveFullscreenVideoPictureInPictureController.class.cast(this)
        .maybeHandleDismissActivityForYouTubePictureInPicture(
                activity,
                reason == MetricsEndReason.START,
                reason == MetricsEndReason.RESUME,
                reason == MetricsEndReason.LEFT_FULLSCREEN,
                reason == MetricsEndReason.WEB_CONTENTS_LEFT_FULLSCREEN,
                reason == MetricsEndReason.NEW_TAB)) {
    return;
}"""),
)
