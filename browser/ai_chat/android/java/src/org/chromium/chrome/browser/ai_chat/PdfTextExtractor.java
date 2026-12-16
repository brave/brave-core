/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.io.File;

/** Chrome-split interface; the androidx.pdf implementation is in the on_demand split. */
@NullMarked
public interface PdfTextExtractor {
    /**
     * Call at most once, on the UI thread. {@code callback} runs later with the text, or null on
     * failure, unless {@link #cancel()} runs first.
     */
    void extract(File file, Callback<@Nullable String> callback);

    /** After this, the callback won't run. */
    void cancel();
}
