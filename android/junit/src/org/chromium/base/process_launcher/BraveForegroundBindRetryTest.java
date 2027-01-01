/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.base.process_launcher;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;

import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.android.controller.ActivityController;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowLooper;

import org.chromium.base.ApplicationStatus;
import org.chromium.base.test.BaseRobolectricTestRunner;

/** Unit tests for {@link BraveForegroundBindRetry}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveForegroundBindRetryTest {
    private final Handler mLauncherHandler = new Handler(Looper.getMainLooper());
    private final BraveForegroundBindRetry mRetry = new BraveForegroundBindRetry();
    private ActivityController<Activity> mActivityController;
    private int mBindCount;
    private int mFailedCount;
    private boolean mBindResult;

    @Before
    public void setUp() {
        mActivityController = Robolectric.buildActivity(Activity.class);
        mBindResult = true;
    }

    @After
    public void tearDown() {
        mActivityController.close();
    }

    private boolean schedule() {
        return mRetry.maybeScheduleRetry(
                mLauncherHandler,
                () -> {
                    mBindCount++;
                    return mBindResult;
                },
                () -> mFailedCount++);
    }

    @Test
    public void testNoRetryWhenForeground() {
        mActivityController.setup();

        assertFalse(schedule());
        ShadowLooper.idleMainLooper();
        assertEquals(0, mBindCount);
    }

    @Test
    public void testNoRetryWhenPaused() {
        mActivityController.setup().pause();

        assertFalse(schedule());
        ShadowLooper.idleMainLooper();
        assertEquals(0, mBindCount);
    }

    @Test
    public void testWaitsWhileInBackground() {
        assertTrue(schedule());
        ShadowLooper.idleMainLooper();

        assertEquals(0, mBindCount);
        assertEquals(0, mFailedCount);
    }

    @Test
    public void testRetriesWhenForegrounded() {
        int listenerCount = ApplicationStatus.getApplicationStateListenerCountForTesting();
        assertTrue(schedule());
        ShadowLooper.idleMainLooper();
        assertEquals(
                listenerCount + 1, ApplicationStatus.getApplicationStateListenerCountForTesting());

        mActivityController.setup();
        ShadowLooper.idleMainLooper();

        assertEquals(1, mBindCount);
        assertEquals(0, mFailedCount);
        assertEquals(listenerCount, ApplicationStatus.getApplicationStateListenerCountForTesting());
    }

    @Test
    public void testRetriesWhenForegroundedBeforeListenerRegistered() {
        assertTrue(schedule());
        mActivityController.setup();
        ShadowLooper.idleMainLooper();

        assertEquals(1, mBindCount);
        assertEquals(0, mFailedCount);
    }

    @Test
    public void testRetriesOnlyOnce() {
        assertTrue(schedule());
        ShadowLooper.idleMainLooper();

        mActivityController.setup().pause().stop();
        ShadowLooper.idleMainLooper();
        mActivityController.start().resume();
        ShadowLooper.idleMainLooper();

        assertEquals(1, mBindCount);
    }

    @Test
    public void testReportsFailureWhenRetryFails() {
        mBindResult = false;
        assertTrue(schedule());
        ShadowLooper.idleMainLooper();

        mActivityController.setup();
        ShadowLooper.idleMainLooper();

        assertEquals(1, mBindCount);
        assertEquals(1, mFailedCount);
    }

    @Test
    public void testCancelDropsPendingRetry() {
        int listenerCount = ApplicationStatus.getApplicationStateListenerCountForTesting();
        assertTrue(schedule());
        ShadowLooper.idleMainLooper();

        mRetry.cancel();
        ShadowLooper.idleMainLooper();
        assertEquals(listenerCount, ApplicationStatus.getApplicationStateListenerCountForTesting());

        mActivityController.setup();
        ShadowLooper.idleMainLooper();

        assertEquals(0, mBindCount);
        assertEquals(0, mFailedCount);
    }

    @Test
    public void testCancelBeforeListenerRegistered() {
        assertTrue(schedule());
        mRetry.cancel();
        mActivityController.setup();
        ShadowLooper.idleMainLooper();

        assertEquals(0, mBindCount);
        assertEquals(0, mFailedCount);
    }
}
