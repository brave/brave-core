/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.build.annotations.NullMarked;
import org.chromium.content_public.browser.WebContents;

/** Overrides the native auto-resize bounds of an extension popup shown in the popup sheet. */
@NullMarked
@JNINamespace("extensions")
class BraveExtensionPopupBounds {
    private BraveExtensionPopupBounds() {}

    /**
     * Fixes the popup's width and caps its height, in dp. Applies to the loaded page right away.
     */
    static void set(WebContents webContents, int width, int maxHeight) {
        BraveExtensionPopupBoundsJni.get().set(webContents, width, maxHeight);
    }

    @NativeMethods
    interface Natives {
        void set(
                @JniType("content::WebContents*") WebContents webContents,
                int width,
                int maxHeight);
    }
}
