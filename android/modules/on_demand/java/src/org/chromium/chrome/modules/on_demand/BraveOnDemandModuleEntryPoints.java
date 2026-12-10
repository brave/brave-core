/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.modules.on_demand;

import android.content.Context;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.ai_chat.PdfTextExtractor;

/**
 * Brave entry points into the on_demand split. The interface lives in the chrome split; the
 * implementation, {@code BraveOnDemandModuleEntryPointsImpl}, lives in the on_demand split.
 */
@NullMarked
public interface BraveOnDemandModuleEntryPoints {
    /** Creates a PDF text extractor for AI Chat file uploads. */
    PdfTextExtractor createPdfTextExtractor(Context context);
}
