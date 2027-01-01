/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.fullscreen;

import android.app.Activity;

import org.chromium.base.ActivityState;
import org.chromium.base.supplier.NonNullObservableSupplier;
import org.chromium.chrome.browser.multiwindow.MultiWindowModeStateDispatcher;

public class BraveFullscreenHtmlApiHandlerLegacy extends FullscreenHtmlApiHandlerLegacy {

    /**
     * Constructs the legacy handler that will manage the UI transitions from the HTML fullscreen
     * API.
     *
     * @param activity The activity that supports fullscreen.
     * @param areControlsHidden Supplier of a flag indicating if browser controls are hidden.
     * @param exitFullscreenOnStop Whether fullscreen mode should exit on stop - should be true for
     *     Activities that are not always fullscreen.
     */
    public BraveFullscreenHtmlApiHandlerLegacy(
            Activity activity,
            NonNullObservableSupplier<Boolean> areControlsHidden,
            boolean exitFullscreenOnStop,
            MultiWindowModeStateDispatcher multiWindowDispatcher) {
        super(activity, areControlsHidden, exitFullscreenOnStop, multiWindowDispatcher);
        BraveFullscreenHtmlApiHandlerBase.class
                .cast(this)
                .observePictureInPicture(
                        activity, () -> mTabInFullscreen, this::exitAfterPictureInPicture);
    }

    @Override
    public void onActivityStateChange(Activity activity, int newState) {
        BraveFullscreenHtmlApiHandlerBase brave =
                BraveFullscreenHtmlApiHandlerBase.class.cast(this);
        if (newState == ActivityState.RESUMED
                && brave.shouldFinishExitAfterPictureInPicture(
                        activity, activity.isInPictureInPictureMode(), mTabInFullscreen)) {
            exitAfterPictureInPicture();
        } else if (newState == ActivityState.DESTROYED) {
            brave.stopObservingPictureInPicture(activity);
        }
        super.onActivityStateChange(activity, newState);
    }

    @Override
    public void destroy() {
        BraveFullscreenHtmlApiHandlerBase.class.cast(this).stopObservingPictureInPicture(mActivity);
        super.destroy();
    }

    // Skips the picture-in-picture check of exitPersistentFullscreenMode(), which can still report
    // picture-in-picture here.
    private void exitAfterPictureInPicture() {
        super.exitPersistentFullscreenMode();
    }

    @Override
    public void exitPersistentFullscreenMode() {
        if (BraveFullscreenHtmlApiHandlerBase.class
                .cast(this)
                .shouldExitPersistentFullscreen(mActivity, getPersistentFullscreenMode())) {
            super.exitPersistentFullscreenMode();
        }
    }
}
