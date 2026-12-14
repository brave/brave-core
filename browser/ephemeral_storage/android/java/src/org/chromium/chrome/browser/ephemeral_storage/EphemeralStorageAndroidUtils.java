/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ephemeral_storage;

import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.profiles.Profile;

@JNINamespace("ephemeral_storage")
@NullMarked
public class EphemeralStorageAndroidUtils {
    private EphemeralStorageAndroidUtils() {}

    /**
     * Returns whether {@code url}'s domain is already scheduled for Forgetful Browsing
     * (ephemeral storage) cleanup.
     */
    public static boolean isScheduledForCleanup(Profile profile, String url) {
        return EphemeralStorageAndroidUtilsJni.get().isScheduledForCleanup(profile, url);
    }

    @NativeMethods
    interface Natives {
        boolean isScheduledForCleanup(Profile profile, String url);
    }
}
