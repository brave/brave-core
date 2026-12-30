/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.fullscreen;

import android.app.Activity;

import androidx.activity.ComponentActivity;
import androidx.core.app.PictureInPictureModeChangedInfo;
import androidx.core.util.Consumer;
import androidx.lifecycle.Lifecycle;

import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.media.BraveFullscreenVideoPictureInPictureController;
import org.chromium.chrome.browser.media.YouTubePictureInPictureHost;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabHidingType;
import org.chromium.content_public.browser.WebContents;

import java.util.function.Supplier;

/**
 * Super class of {@link FullscreenHtmlApiHandlerBase} introduced via bytecode changes. For more
 * info see {@link org.brave.bytecode.BraveFullscreenHtmlApiHandlerBaseClassAdapter}.
 *
 * <p>The hooks below are called from upstream FullscreenHtmlApiHandlerBase via Plaster
 * substitutions; if the names or signatures change, update the corresponding entries in {@code
 * rewrite/chrome/android/.../FullscreenHtmlApiHandlerBase.java.yaml}.
 */
public abstract class BraveFullscreenHtmlApiHandlerBase {
    /**
     * Field accessed using {@code BraveFullscreenHtmlApiHandlerBase.class.cast(this)}. Used to keep
     * track whether a tab was hidden by {@code TabHidingType.CHANGED_TABS} reason.
     *
     * <p>Note: {@link FullscreenHtmlApiHandlerBase} contains a change introduced by a patch.
     */
    protected boolean mTabHiddenByChangedTabs;

    /** Whether an exit was skipped because picture-in-picture was keeping fullscreen in place. */
    private boolean mExitSkippedForPictureInPicture;

    private @Nullable Consumer<PictureInPictureModeChangedInfo> mPictureInPictureListener;

    /** Keeps fullscreen state when hiding or stopping the activity interrupts an active PiP. */
    public boolean shouldPreservePersistentFullscreenForPictureInPicture(Activity activity) {
        // Screen lock must not turn a playing PiP into a fullscreen-exit pause.
        if (activity.isInPictureInPictureMode()
                && BraveFullscreenVideoPictureInPictureController
                        .shouldPreservePlaybackOnScreenLock()) {
            return true;
        }

        return activity instanceof final YouTubePictureInPictureHost host
                && host.isYouTubePictureInPictureActive();
    }

    /**
     * Tab-hidden variant of {@link #shouldPreservePersistentFullscreenForPictureInPicture}. Records
     * whether the tab was hidden because of a tab switch (so the Compat/Legacy {@code
     * exitPersistentFullscreenMode} override can still tear down fullscreen UI in that case) and
     * returns whether upstream should skip its tab-hidden fullscreen exit.
     */
    protected boolean maybeSkipExitFullscreenOnTabHidden(
            Activity activity, @TabHidingType int reason) {
        mTabHiddenByChangedTabs = reason == TabHidingType.CHANGED_TABS;
        return shouldPreservePersistentFullscreenForPictureInPicture(activity);
    }

    /**
     * Whether {@code exitPersistentFullscreenMode()} should run now. While the activity is in
     * picture-in-picture the browser controls stay hidden, so the exit is skipped and finished
     * later by {@link #shouldFinishExitAfterPictureInPicture}. A tab switch always exits.
     */
    protected boolean shouldExitPersistentFullscreen(
            Activity activity, boolean inPersistentFullscreen) {
        if (!activity.isInPictureInPictureMode() || mTabHiddenByChangedTabs) {
            mExitSkippedForPictureInPicture = false;
            return true;
        }
        // Only an exit that would change something needs finishing later.
        if (inPersistentFullscreen) mExitSkippedForPictureInPicture = true;
        return false;
    }

    /**
     * Whether an exit that was skipped during picture-in-picture should be finished now that
     * picture-in-picture has ended. The page may have left fullscreen while only the
     * picture-in-picture window was showing, and it can say so only once. If it is still
     * fullscreen, as when the user expands the picture-in-picture window to the video, nothing is
     * exited.
     */
    protected boolean shouldFinishExitAfterPictureInPicture(
            Activity activity, boolean inPictureInPicture, @Nullable Tab tabInFullscreen) {
        if (!mExitSkippedForPictureInPicture || inPictureInPicture) return false;
        // A Brave-managed YouTube session keeps fullscreen on purpose, even when the page reports
        // leaving it. The skipped exit stays pending for the next trigger.
        if (activity instanceof final YouTubePictureInPictureHost host
                && host.isYouTubePictureInPictureActive()) {
            return false;
        }
        mExitSkippedForPictureInPicture = false;
        WebContents webContents = tabInFullscreen != null ? tabInFullscreen.getWebContents() : null;
        return webContents == null
                || webContents.isDestroyed()
                || !webContents.isFullscreenForCurrentTab();
    }

    /**
     * Finishes a skipped exit as soon as picture-in-picture ends. The activity can resume before or
     * after that, and {@code isInPictureInPictureMode()} can disagree with the change callback, so
     * the activity state alone cannot be relied on to give a second chance.
     */
    protected void observePictureInPicture(
            Activity activity, Supplier<@Nullable Tab> tabInFullscreen, Runnable finishExit) {
        if (!(activity instanceof ComponentActivity componentActivity)) return;
        mPictureInPictureListener =
                info -> {
                    // A picture-in-picture window dismissed while the activity is stopping must not
                    // run the exit, which can move the task to the front. The next resume does.
                    if (!componentActivity
                            .getLifecycle()
                            .getCurrentState()
                            .isAtLeast(Lifecycle.State.RESUMED)) {
                        return;
                    }
                    if (shouldFinishExitAfterPictureInPicture(
                            activity, info.isInPictureInPictureMode(), tabInFullscreen.get())) {
                        finishExit.run();
                    }
                };
        componentActivity.addOnPictureInPictureModeChangedListener(mPictureInPictureListener);
    }

    protected void stopObservingPictureInPicture(Activity activity) {
        if (mPictureInPictureListener != null
                && activity instanceof ComponentActivity componentActivity) {
            componentActivity.removeOnPictureInPictureModeChangedListener(
                    mPictureInPictureListener);
        }
        mPictureInPictureListener = null;
        mExitSkippedForPictureInPicture = false;
    }
}
