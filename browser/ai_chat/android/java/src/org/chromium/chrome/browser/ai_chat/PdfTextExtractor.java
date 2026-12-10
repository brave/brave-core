/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.io.File;

/**
 * Extracts the text of a PDF. Lives in the chrome split so callers can use it without depending on
 * the on_demand split, where the implementation and androidx.pdf live.
 */
@NullMarked
public interface PdfTextExtractor {
    /**
     * Starts extracting the text of the PDF at {@code file}. Must be called at most once, on the UI
     * thread. {@code callback} runs asynchronously on the UI thread with the text, or null on
     * failure, unless {@link #cancel()} is called first.
     */
    void extract(File file, Callback<@Nullable String> callback);

    /** Stops the extraction and releases its resources. The callback will not run. */
    void cancel();
}
