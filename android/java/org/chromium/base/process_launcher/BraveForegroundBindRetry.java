/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.base.process_launcher;

import android.os.Handler;

import org.chromium.base.ApplicationState;
import org.chromium.base.ApplicationStatus;
import org.chromium.base.Log;
import org.chromium.base.ThreadUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.util.function.BooleanSupplier;

/**
 * Retries a child service bind that was refused while the app was in the background.
 *
 * <p>Some OEMs (e.g. MagicOS iAware) refuse to start the GPU and renderer services when the browser
 * is cold-started in the background, and upstream never retries, so the browser later crashes
 * waiting for the GPU channel. See https://github.com/brave/brave-browser/issues/61880.
 *
 * <p>All methods must be called on the launcher thread.
 */
@NullMarked
final class BraveForegroundBindRetry {
    private static final String TAG = "BraveBindRetry";

    private ApplicationStatus.@Nullable ApplicationStateListener mListener;

    /**
     * Schedules {@code bind} to run again once the app reaches the foreground, if the app is in the
     * background now. {@code onFailed} runs if the retried bind fails too.
     *
     * @return true if a retry was scheduled, in which case the caller must not report the failure.
     */
    boolean maybeScheduleRetry(Handler launcherHandler, BooleanSupplier bind, Runnable onFailed) {
        assert mListener == null;
        if (!ApplicationStatus.isInitialized()
                || isForegroundState(ApplicationStatus.getStateForApplication())) {
            return false;
        }
        Log.w(TAG, "Bind refused in background, retrying when foregrounded.");

        ApplicationStatus.ApplicationStateListener listener =
                new ApplicationStatus.ApplicationStateListener() {
                    @Override
                    public void onApplicationStateChange(int newState) {
                        if (!isForegroundState(newState)) return;
                        ApplicationStatus.unregisterApplicationStateListener(this);
                        ApplicationStatus.ApplicationStateListener self = this;
                        launcherHandler.post(() -> onForegrounded(self, bind, onFailed));
                    }
                };
        mListener = listener;
        ThreadUtils.postOnUiThread(
                () -> {
                    ApplicationStatus.registerApplicationStateListener(listener);
                    // The app may have been foregrounded before the listener was registered.
                    listener.onApplicationStateChange(ApplicationStatus.getStateForApplication());
                });
        return true;
    }

    /** Drops a pending retry, if any. */
    void cancel() {
        ApplicationStatus.ApplicationStateListener listener = mListener;
        if (listener == null) return;
        mListener = null;
        ThreadUtils.postOnUiThread(
                () -> ApplicationStatus.unregisterApplicationStateListener(listener));
    }

    private void onForegrounded(
            ApplicationStatus.ApplicationStateListener listener,
            BooleanSupplier bind,
            Runnable onFailed) {
        // Cancelled after the retry was posted.
        if (mListener != listener) return;
        mListener = null;
        if (!bind.getAsBoolean()) {
            Log.e(TAG, "Failed to establish the service connection after retry.");
            onFailed.run();
        }
    }

    private static boolean isForegroundState(@ApplicationState int state) {
        return state == ApplicationState.HAS_RUNNING_ACTIVITIES
                || state == ApplicationState.HAS_PAUSED_ACTIVITIES;
    }
}
