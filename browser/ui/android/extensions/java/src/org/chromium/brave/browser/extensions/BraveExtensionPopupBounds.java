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

/** Overrides the native auto-resize bounds and zoom of an extension popup shown in the sheet. */
@NullMarked
@JNINamespace("extensions")
class BraveExtensionPopupBounds {
    private BraveExtensionPopupBounds() {}

    /**
     * Bounds the popup's width and caps its height, in dp. Applies to the loaded page right away.
     */
    static void set(WebContents webContents, int minWidth, int maxWidth, int maxHeight) {
        BraveExtensionPopupBoundsJni.get().set(webContents, minWidth, maxWidth, maxHeight);
    }

    /** Zooms the popup by the factor, on top of the default zoom. Applies right away. */
    static void setZoomFactor(WebContents webContents, double zoomFactor) {
        BraveExtensionPopupBoundsJni.get().setZoomFactor(webContents, zoomFactor);
    }

    @NativeMethods
    interface Natives {
        void set(
                @JniType("content::WebContents*") WebContents webContents,
                int minWidth,
                int maxWidth,
                int maxHeight);

        void setZoomFactor(
                @JniType("content::WebContents*") WebContents webContents, double zoomFactor);
    }
}
