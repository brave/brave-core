/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.IBinder;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.shadows.ShadowApplication;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.List;

@RunWith(BaseRobolectricTestRunner.class)
public class ServiceBindingTrackerTest {
    private static final Intent SERVICE_INTENT =
            new Intent().setComponent(new ComponentName("org.chromium.test", "TestService"));

    private ShadowApplication mShadowApplication;
    private ServiceBindingTracker mTracker;

    private static class TestConnection implements ServiceConnection {
        @Override
        public void onServiceConnected(ComponentName name, IBinder service) {}

        @Override
        public void onServiceDisconnected(ComponentName name) {}
    }

    @Before
    public void setUp() {
        Application application = RuntimeEnvironment.getApplication();
        mShadowApplication = shadowOf(application);
        mTracker = new ServiceBindingTracker(application);
    }

    @Test
    public void testIsItsOwnApplicationContext() {
        // So that callers switching to the application context keep going through the tracker.
        assertSame(mTracker, mTracker.getApplicationContext());
    }

    @Test
    public void testUnbindAll_UnbindsOnlyRemainingConnections() {
        ServiceConnection released = new TestConnection();
        ServiceConnection leaked = new TestConnection();
        assertTrue(mTracker.bindService(SERVICE_INTENT, released, Context.BIND_AUTO_CREATE));
        assertTrue(mTracker.bindService(SERVICE_INTENT, leaked, Context.BIND_AUTO_CREATE));

        mTracker.unbindService(released);
        assertEquals(List.of(released), mShadowApplication.getUnboundServiceConnections());

        mTracker.unbindAll();
        assertEquals(List.of(released, leaked), mShadowApplication.getUnboundServiceConnections());
        assertTrue(mShadowApplication.getBoundServiceConnections().isEmpty());
    }

    @Test
    public void testUnbindAfterUnbindAll_IsIgnored() {
        ServiceConnection connection = new TestConnection();
        assertTrue(mTracker.bindService(SERVICE_INTENT, connection, Context.BIND_AUTO_CREATE));

        mTracker.unbindAll();
        // The owner releasing its binding late must not unbind twice, which would throw.
        mTracker.unbindService(connection);

        assertEquals(List.of(connection), mShadowApplication.getUnboundServiceConnections());
    }
}
