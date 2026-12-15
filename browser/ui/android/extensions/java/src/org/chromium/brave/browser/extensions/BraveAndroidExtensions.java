/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/** Native extensions state for code outside this module. */
@NullMarked
@JNINamespace("extensions")
public final class BraveAndroidExtensions {
    private BraveAndroidExtensions() {}

    /** Unlike the Brave flag alone, also requires the companion features. */
    public static boolean areAllowed() {
        return BraveAndroidExtensionsJni.get().areAllowed();
    }

    /**
     * The name of the extension {@code origin} belongs to, in the profile notifications identify by
     * {@code profileId}. Null if it's not an installed extension's origin.
     */
    public static @Nullable String getExtensionName(String origin, @Nullable String profileId) {
        String name =
                BraveAndroidExtensionsJni.get()
                        .getExtensionName(origin, profileId != null ? profileId : "");
        return name.isEmpty() ? null : name;
    }

    @NativeMethods
    public interface Natives {
        boolean areAllowed();

        @JniType("std::string")
        String getExtensionName(
                @JniType("std::string") String origin, @JniType("std::string") String profileId);
    }
}
