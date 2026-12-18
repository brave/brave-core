/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.custom_layout;

import android.content.Context;
import android.util.AttributeSet;

import androidx.appcompat.widget.AppCompatButton;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/**
 * Button that becomes enabled only after a short delay, each time it appears or is enabled, so a
 * tap meant for the page cannot confirm a request a dApp has just opened. Use it for confirmation
 * buttons only, cancel and reject should stay immediate.
 */
@NullMarked
public final class DelayedButton extends AppCompatButton {
    /** How long the button waits before it is enabled, the same as the desktop wallet panel. */
    public static final long DELAY_MS = 500;

    private final Runnable mEndDelay = this::endDelay;

    // True while the button waits to be enabled.
    private boolean mDelayed;

    public DelayedButton(Context context, @Nullable AttributeSet attrs) {
        super(context, attrs);
        if (isEnabled()) {
            restartDelay();
        }
    }

    /**
     * Disables the button and enables it after {@link #DELAY_MS}, called when a new request
     * replaces the one on screen.
     */
    public void restartDelay() {
        removeCallbacks(mEndDelay);
        mDelayed = true;
        super.setEnabled(false);
        postDelayed(mEndDelay, DELAY_MS);
    }

    /** Disables the button right away, or enables it after {@link #DELAY_MS}. */
    @Override
    public void setEnabled(boolean enabled) {
        // The constructor calls this for android:enabled, before mEndDelay is set.
        if (enabled) {
            if (!isEnabled() && !mDelayed) {
                restartDelay();
            }
            return;
        }
        if (mDelayed) {
            removeCallbacks(mEndDelay);
            mDelayed = false;
        }
        super.setEnabled(false);
    }

    @Override
    public boolean performClick() {
        // performClick() calls the click listener even on a disabled view.
        if (!isEnabled()) {
            return false;
        }
        return super.performClick();
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        // Each time the button appears, the delay restarts, unless it should stay disabled.
        if (isEnabled() || mDelayed) {
            restartDelay();
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        // A pending callback would keep this view, and its activity, alive until it runs.
        // mDelayed stays set, so the delay starts again if the button is attached again.
        removeCallbacks(mEndDelay);
        super.onDetachedFromWindow();
    }

    private void endDelay() {
        mDelayed = false;
        super.setEnabled(true);
    }
}
