/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.notifications;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.brave.browser.extensions.BraveAndroidExtensions;
import org.chromium.brave.browser.extensions.BraveAndroidExtensionsJni;
import org.chromium.chrome.browser.notifications.NotificationPlatformBridge.NotificationIdentifyingAttributes;
import org.chromium.components.url_formatter.UrlFormatter;
import org.chromium.components.url_formatter.UrlFormatterJni;

/** Unit tests for {@link BraveNotificationPlatformBridge}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveNotificationPlatformBridgeTest {
    private static final String EXTENSION_ORIGIN =
            "chrome-extension://abcdefghijklmnopabcdefghijklmnop/";
    private static final String WEB_ORIGIN = "https://example.com/";
    private static final String PROFILE_ID = "Default";

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private BraveAndroidExtensions.Natives mExtensionsJni;
    @Mock private UrlFormatter.Natives mUrlFormatterJni;

    @Before
    public void setUp() {
        BraveAndroidExtensionsJni.setInstanceForTesting(mExtensionsJni);
        UrlFormatterJni.setInstanceForTesting(mUrlFormatterJni);
        when(mUrlFormatterJni.formatStringUrlForSecurityDisplay(anyString(), anyInt()))
                .thenAnswer(invocation -> "formatted " + invocation.getArgument(0));
    }

    @Test
    public void testExtensionNotification_showsExtensionName() {
        when(mExtensionsJni.getExtensionName(EXTENSION_ORIGIN, PROFILE_ID))
                .thenReturn("Proton VPN");

        assertEquals("Proton VPN", getOrigin(EXTENSION_ORIGIN, PROFILE_ID));
    }

    @Test
    public void testExtensionNotificationWithoutProfileId_showsExtensionName() {
        when(mExtensionsJni.getExtensionName(EXTENSION_ORIGIN, "")).thenReturn("Proton VPN");

        assertEquals("Proton VPN", getOrigin(EXTENSION_ORIGIN, null));
    }

    // E.g. the extension was uninstalled while its notification was pending.
    @Test
    public void testUnknownExtensionNotification_showsOrigin() {
        when(mExtensionsJni.getExtensionName(EXTENSION_ORIGIN, PROFILE_ID)).thenReturn(null);

        assertEquals("formatted " + EXTENSION_ORIGIN, getOrigin(EXTENSION_ORIGIN, PROFILE_ID));
    }

    @Test
    public void testWebNotification_showsOrigin() {
        assertEquals("formatted " + WEB_ORIGIN, getOrigin(WEB_ORIGIN, PROFILE_ID));
        verify(mExtensionsJni, never()).getExtensionName(anyString(), anyString());
    }

    private static String getOrigin(String origin, String profileId) {
        NotificationBuilderBase builder =
                BraveNotificationPlatformBridge.prepareNotificationBuilder(
                        new NotificationIdentifyingAttributes(
                                "id",
                                NotificationType.WEB_PERSISTENT,
                                origin,
                                origin,
                                profileId,
                                /* incognito= */ false,
                                /* webApkPackage= */ "",
                                /* channelId= */ null),
                        /* vibrateEnabled= */ false,
                        "Title",
                        "Body",
                        /* image= */ null,
                        /* icon= */ null,
                        /* badge= */ null,
                        /* vibrationPattern= */ null,
                        /* timestamp= */ 0,
                        /* renotify= */ false,
                        /* silent= */ false,
                        new ActionInfo[0]);
        return builder.mOrigin.toString();
    }
}
