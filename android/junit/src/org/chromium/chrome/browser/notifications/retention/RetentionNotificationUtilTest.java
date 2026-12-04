/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.notifications.retention;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import android.app.Notification;
import android.content.Context;
import android.content.Intent;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Shadows;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;

/** Unit tests for {@link RetentionNotificationUtil}. */
@RunWith(BaseRobolectricTestRunner.class)
public class RetentionNotificationUtilTest {
    @Test
    public void contentIntentResolvesTheLauncherEntryWhenTapped() {
        Context context = ContextUtils.getApplicationContext();
        Notification notification =
                RetentionNotificationUtil.getNotification(
                        context, RetentionNotificationUtil.HOUR_3, "text");

        Intent intent = Shadows.shadowOf(notification.contentIntent).getSavedIntent();

        // No fixed component: the user may switch app icons, which disables the launcher entry
        // that was enabled when the notification was posted.
        assertNull(intent.getComponent());
        assertEquals(context.getPackageName(), intent.getPackage());
        assertEquals(Intent.ACTION_MAIN, intent.getAction());
        assertTrue(intent.hasCategory(Intent.CATEGORY_LAUNCHER));
        assertEquals(
                RetentionNotificationUtil.HOUR_3,
                intent.getStringExtra(RetentionNotificationUtil.NOTIFICATION_TYPE));
    }
}
