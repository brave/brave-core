/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.modules.on_demand;

import android.content.Context;

import androidx.pdf.SandboxedPdfLoader;

import kotlin.coroutines.EmptyCoroutineContext;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.ServiceImpl;
import org.chromium.chrome.browser.ai_chat.PdfTextExtractor;
import org.chromium.chrome.browser.ai_chat.PdfTextExtractorImpl;
import org.chromium.chrome.browser.ai_chat.ServiceBindingTracker;

/** Implementation of {@link BraveOnDemandModuleEntryPoints}, in the on_demand split. */
@NullMarked
@ServiceImpl(OnDemandModuleInternalEntryPoints.class)
public class BraveOnDemandModuleEntryPointsImpl
        implements OnDemandModuleInternalEntryPoints, BraveOnDemandModuleEntryPoints {
    @Override
    public PdfTextExtractor createPdfTextExtractor(Context context) {
        ServiceBindingTracker bindingTracker = new ServiceBindingTracker(context);
        // An empty coroutine context makes the loader use its default IO dispatcher.
        return new PdfTextExtractorImpl(
                new SandboxedPdfLoader(bindingTracker, EmptyCoroutineContext.INSTANCE),
                bindingTracker::unbindAll);
    }
}
