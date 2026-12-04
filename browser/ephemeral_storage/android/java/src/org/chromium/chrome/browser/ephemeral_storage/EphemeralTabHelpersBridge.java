/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ephemeral_storage;

import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;
import org.chromium.content_public.browser.WebContents;

/**
 * Attaches the privacy-sensitive tab helpers (ephemeral storage/shred, Shields, content
 * settings) to a WebContents that was created outside the normal Tab/TabFeatures path, e.g. the
 * "Preview page" ephemeral tab bottom sheet.
 */
@JNINamespace("ephemeral_storage")
@NullMarked
public class EphemeralTabHelpersBridge {
    private EphemeralTabHelpersBridge() {}

    public static void attachPrivacySensitiveTabHelpers(WebContents webContents) {
        EphemeralTabHelpersBridgeJni.get().attachPrivacySensitiveTabHelpers(webContents);
    }

    @NativeMethods
    interface Natives {
        void attachPrivacySensitiveTabHelpers(WebContents webContents);
    }
}
