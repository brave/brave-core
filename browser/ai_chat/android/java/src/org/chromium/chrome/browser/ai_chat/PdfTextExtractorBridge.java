/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import android.os.Build;
import android.os.ext.SdkExtensions;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.base.ContextUtils;
import org.chromium.base.ThreadUtils;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.modules.on_demand.BraveOnDemandModule;
import org.chromium.chrome.modules.on_demand.BraveOnDemandModuleEntryPoints;

import java.io.File;

/** Native bridge for ai_chat::PdfTextExtractorAndroid. */
@JNINamespace("ai_chat")
@NullMarked
class PdfTextExtractorBridge {
    private long mNativePdfTextExtractorAndroid;
    private @Nullable PdfTextExtractor mExtractor;

    private PdfTextExtractorBridge(long nativePdfTextExtractorAndroid) {
        mNativePdfTextExtractorAndroid = nativePdfTextExtractorAndroid;
    }

    /**
     * Whether the platform PDF renderer can extract text: Android 15+, or Android 12+ with the S
     * extension 13 update. Matches Chrome's PDF viewer requirement (PdfUtils).
     */
    @CalledByNative
    private static boolean isSupported() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.VANILLA_ICE_CREAM) return true;
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.S
                && SdkExtensions.getExtensionVersion(Build.VERSION_CODES.S) >= 13;
    }

    @CalledByNative
    private static PdfTextExtractorBridge create(long nativePdfTextExtractorAndroid) {
        return new PdfTextExtractorBridge(nativePdfTextExtractorAndroid);
    }

    @CalledByNative
    private void extract(@JniType("std::string") String filePath) {
        ThreadUtils.assertOnUiThread();
        BraveOnDemandModuleEntryPoints entryPoints = BraveOnDemandModule.getEntryPoints();
        if (entryPoints == null) {
            // Never call back into native synchronously.
            PostTask.postTask(TaskTraits.UI_DEFAULT, () -> onResult(null));
            return;
        }
        mExtractor = entryPoints.createPdfTextExtractor(ContextUtils.getApplicationContext());
        mExtractor.extract(new File(filePath), this::onResult);
    }

    @CalledByNative
    private void destroy() {
        mNativePdfTextExtractorAndroid = 0;
        if (mExtractor != null) {
            mExtractor.cancel();
            mExtractor = null;
        }
    }

    private void onResult(@Nullable String text) {
        if (mNativePdfTextExtractorAndroid == 0) return;
        long nativePtr = mNativePdfTextExtractorAndroid;
        mNativePdfTextExtractorAndroid = 0;
        mExtractor = null;
        PdfTextExtractorBridgeJni.get().onTextExtracted(nativePtr, text);
    }

    @NativeMethods
    interface Natives {
        void onTextExtracted(
                long nativePdfTextExtractorAndroid,
                @JniType("std::optional<std::string>") @Nullable String text);
    }
}
