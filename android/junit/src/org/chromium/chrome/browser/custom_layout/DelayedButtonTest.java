/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.custom_layout;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.content.Context;
import android.os.Looper;
import android.view.ContextThemeWrapper;
import android.view.ViewGroup;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowLooper;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.R;

import java.util.concurrent.TimeUnit;

/** Tests for {@link DelayedButton}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class DelayedButtonTest {
    private Activity mActivity;
    private Context mContext;
    private ShadowLooper mLooper;
    private int mClickCount;

    @Before
    public void setUp() {
        mActivity = Robolectric.buildActivity(Activity.class).setup().get();
        // AppCompat widgets need an AppCompat based theme.
        mContext = new ContextThemeWrapper(mActivity, R.style.Theme_BrowserUI_DayNight);
        mLooper = shadowOf(Looper.getMainLooper());
    }

    private DelayedButton createAttachedButton() {
        return attach(new DelayedButton(mContext, null));
    }

    private DelayedButton attach(final DelayedButton button) {
        button.setOnClickListener(v -> mClickCount++);
        mActivity.setContentView(button);
        mLooper.idle();
        // The delay counts from when the button is attached.
        assertTrue(button.isAttachedToWindow());
        return button;
    }

    private void idleFor(final long millis) {
        mLooper.idleFor(millis, TimeUnit.MILLISECONDS);
    }

    @Test
    public void testDisabledUntilDelayElapses() {
        final DelayedButton button = createAttachedButton();
        assertFalse(button.isEnabled());

        idleFor(DelayedButton.DELAY_MS - 1);
        assertFalse(button.isEnabled());

        idleFor(1);
        assertTrue(button.isEnabled());
    }

    @Test
    public void testIgnoresClicksWhileDelayed() {
        final DelayedButton button = createAttachedButton();
        // performClick() would call the listener even though the button is disabled.
        assertFalse(button.performClick());
        assertEquals(0, mClickCount);

        idleFor(DelayedButton.DELAY_MS);
        assertTrue(button.performClick());
        assertEquals(1, mClickCount);
    }

    @Test
    public void testRestartDelay() {
        final DelayedButton button = createAttachedButton();
        idleFor(DelayedButton.DELAY_MS);
        assertTrue(button.isEnabled());

        button.restartDelay();
        assertFalse(button.isEnabled());
        assertFalse(button.performClick());
        assertEquals(0, mClickCount);

        idleFor(DelayedButton.DELAY_MS);
        assertTrue(button.isEnabled());
    }

    @Test
    public void testRestartDelayReplacesPendingDelay() {
        final DelayedButton button = createAttachedButton();
        idleFor(DelayedButton.DELAY_MS - 1);
        button.restartDelay();

        idleFor(1);
        assertFalse(button.isEnabled());

        idleFor(DelayedButton.DELAY_MS - 1);
        assertTrue(button.isEnabled());
    }

    @Test
    public void testAttachRestartsDelay() {
        final DelayedButton button = createAttachedButton();
        idleFor(DelayedButton.DELAY_MS);
        assertTrue(button.isEnabled());

        // Setting the same content view again detaches and attaches the button.
        attach(button);
        assertFalse(button.isEnabled());

        idleFor(DelayedButton.DELAY_MS);
        assertTrue(button.isEnabled());
    }

    @Test
    public void testDetachCancelsDelay() {
        final DelayedButton button = createAttachedButton();
        ((ViewGroup) button.getParent()).removeView(button);
        assertFalse(button.isAttachedToWindow());

        // The callback was removed, so it does not run on the detached button.
        idleFor(DelayedButton.DELAY_MS);
        assertFalse(button.isEnabled());

        attach(button);
        assertFalse(button.isEnabled());

        idleFor(DelayedButton.DELAY_MS);
        assertTrue(button.isEnabled());
    }

    @Test
    public void testDisablingCancelsDelay() {
        final DelayedButton button = createAttachedButton();
        button.setEnabled(false);

        idleFor(DelayedButton.DELAY_MS);
        assertFalse(button.isEnabled());
    }

    @Test
    public void testDisabledButtonIgnoresClicks() {
        final DelayedButton button = createAttachedButton();
        idleFor(DelayedButton.DELAY_MS);
        button.setEnabled(false);

        assertFalse(button.performClick());
        assertEquals(0, mClickCount);
    }

    @Test
    public void testEnablingWaitsForDelay() {
        final DelayedButton button = createAttachedButton();
        idleFor(DelayedButton.DELAY_MS);
        button.setEnabled(false);

        button.setEnabled(true);
        assertFalse(button.isEnabled());

        idleFor(DelayedButton.DELAY_MS - 1);
        assertFalse(button.isEnabled());

        idleFor(1);
        assertTrue(button.isEnabled());
    }

    @Test
    public void testEnablingEnabledButtonKeepsItEnabled() {
        final DelayedButton button = createAttachedButton();
        idleFor(DelayedButton.DELAY_MS);

        button.setEnabled(true);
        assertTrue(button.isEnabled());
    }

    @Test
    public void testDisabledInXmlStaysDisabled() {
        final DelayedButton button =
                attach(
                        new DelayedButton(
                                mContext,
                                Robolectric.buildAttributeSet()
                                        .addAttribute(android.R.attr.enabled, "false")
                                        .build()));

        idleFor(DelayedButton.DELAY_MS);
        assertFalse(button.isEnabled());

        button.setEnabled(true);
        assertFalse(button.isEnabled());

        idleFor(DelayedButton.DELAY_MS);
        assertTrue(button.isEnabled());
    }
}
