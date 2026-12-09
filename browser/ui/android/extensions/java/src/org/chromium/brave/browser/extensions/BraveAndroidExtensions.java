/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;

/** Exposes native's effective Android extensions gate. */
@NullMarked
@JNINamespace("extensions")
public final class BraveAndroidExtensions {
    private BraveAndroidExtensions() {}

    /** Unlike the Brave flag alone, also requires the companion features. */
    public static boolean areAllowed() {
        return BraveAndroidExtensionsJni.get().areAllowed();
    }

    @NativeMethods
    public interface Natives {
        boolean areAllowed();
    }
}
