/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.base.process_launcher;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Intent;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Robolectric;
import org.robolectric.android.controller.ActivityController;
import org.robolectric.shadows.ShadowLooper;

import org.chromium.base.BaseFeatures;
import org.chromium.base.ChildBindingState;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features;

/** Tests the {@link BraveForegroundBindRetry} hook in {@link ChildProcessConnection#start}. */
@RunWith(BaseRobolectricTestRunner.class)
// The retry re-binds, which only the legacy controller supports.
@Features.DisableFeatures(BaseFeatures.REBINDING_CHILD_SERVICE_CONNECTION_CONTROLLER)
public class BraveChildProcessConnectionTest {
    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private ChildProcessConnection.ServiceCallback mServiceCallback;

    private ActivityController<Activity> mActivityController;
    private boolean mBindResult;

    private class FakeServiceConnection implements ChildServiceConnection {
        private boolean mBound;

        @Override
        public boolean bindServiceConnection() {
            mBound = mBindResult;
            return mBindResult;
        }

        @Override
        public void unbindServiceConnection(Runnable onStateChangeCallback) {
            mBound = false;
            if (onStateChangeCallback != null) onStateChangeCallback.run();
        }

        @Override
        public boolean isBound() {
            return mBound;
        }

        @Override
        public boolean updateGroupImportance(int group, int importanceInGroup) {
            return true;
        }

        @Override
        public void retire() {
            mBound = false;
        }

        @Override
        public void rebindService(int bindFlags, boolean urgent) {}
    }

    private final ChildServiceConnectionFactory mServiceConnectionFactory =
            new ChildServiceConnectionFactory() {
                @Override
                public ChildServiceConnection createConnection(
                        Intent bindIntent,
                        int bindFlags,
                        ChildServiceConnectionDelegate delegate,
                        String instanceName) {
                    return new FakeServiceConnection();
                }
            };

    @Before
    public void setUp() {
        mActivityController = Robolectric.buildActivity(Activity.class);
        mBindResult = true;
    }

    @After
    public void tearDown() {
        mActivityController.close();
    }

    private ChildProcessConnection startConnection() {
        ChildProcessConnection connection =
                new ChildProcessConnection(
                        /* context= */ null,
                        new ComponentName("org.chromium.test", "TestService"),
                        /* fallbackServiceName= */ null,
                        /* bindAsExternalService= */ false,
                        /* serviceBundle= */ null,
                        mServiceConnectionFactory,
                        /* instanceName= */ null,
                        /* independentFallback= */ false,
                        /* allowBindFailure= */ false,
                        /* isSandboxedForHistograms= */ false);
        connection.start(ChildBindingState.VISIBLE, mServiceCallback);
        ShadowLooper.idleMainLooper();
        return connection;
    }

    @Test
    public void testBindFailureInForegroundReportsDeath() {
        mActivityController.setup();
        mBindResult = false;

        ChildProcessConnection connection = startConnection();

        assertEquals(ChildBindingState.UNBOUND, connection.bindingStateCurrent());
        verify(mServiceCallback, times(1)).onChildProcessDied(connection);
    }

    @Test
    public void testBindFailureInBackgroundWaits() {
        mBindResult = false;

        ChildProcessConnection connection = startConnection();

        assertEquals(ChildBindingState.UNBOUND, connection.bindingStateCurrent());
        verify(mServiceCallback, never()).onChildProcessDied(any());
    }

    @Test
    public void testBindFailureInBackgroundRetriesWhenForegrounded() {
        mBindResult = false;
        ChildProcessConnection connection = startConnection();

        mBindResult = true;
        mActivityController.setup();
        ShadowLooper.idleMainLooper();

        assertEquals(ChildBindingState.VISIBLE, connection.bindingStateCurrent());
        verify(mServiceCallback, never()).onChildProcessDied(any());
    }

    @Test
    public void testStopDropsPendingRetry() {
        mBindResult = false;
        ChildProcessConnection connection = startConnection();

        connection.stop();
        mBindResult = true;
        mActivityController.setup();
        ShadowLooper.idleMainLooper();

        assertEquals(ChildBindingState.UNBOUND, connection.bindingStateCurrent());
        verify(mServiceCallback, times(1)).onChildProcessDied(connection);
    }
}
