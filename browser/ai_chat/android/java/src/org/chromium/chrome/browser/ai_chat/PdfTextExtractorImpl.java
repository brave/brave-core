/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import android.net.Uri;

import androidx.pdf.PdfDocument;
import androidx.pdf.PdfLoader;
import androidx.pdf.content.PdfPageTextContent;

import org.chromium.base.Callback;
import org.chromium.base.StreamUtil;
import org.chromium.base.ThreadUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.io.File;

@NullMarked
public class PdfTextExtractorImpl implements PdfTextExtractor {
    private final PdfLoader mLoader;
    private final Runnable mReleaseServiceBindings;
    private final StringBuilder mText = new StringBuilder();
    private @Nullable Callback<@Nullable String> mCallback;
    private @Nullable PdfDocument mDocument;
    private boolean mOpening;
    private boolean mDone;

    /**
     * @param releaseServiceBindings Releases bindings {@code loader} leaks when opening fails.
     */
    public PdfTextExtractorImpl(PdfLoader loader, Runnable releaseServiceBindings) {
        mLoader = loader;
        mReleaseServiceBindings = releaseServiceBindings;
    }

    @Override
    public void extract(File file, Callback<@Nullable String> callback) {
        ThreadUtils.assertOnUiThread();
        assert mCallback == null && !mDone : "extract() may only be called once";
        mCallback = callback;
        mOpening = true;
        SuspendCallAdapter.<@Nullable PdfDocument>call(
                continuation ->
                        mLoader.openDocument(
                                Uri.fromFile(file), /* password= */ null, continuation),
                this::onDocumentOpened,
                error -> onDocumentOpened(null));
    }

    @Override
    public void cancel() {
        ThreadUtils.assertOnUiThread();
        release();
    }

    private void onDocumentOpened(@Nullable PdfDocument document) {
        mOpening = false;
        if (mDone) {
            // Cancelled mid-open; release() left cleanup to us.
            StreamUtil.closeQuietly(document);
            mReleaseServiceBindings.run();
            return;
        }
        if (document == null) {
            finish(null);
            return;
        }
        mDocument = document;
        readPage(document, 0);
    }

    private void readPage(PdfDocument document, int pageNum) {
        if (pageNum >= document.getPageCount()) {
            String text = mText.toString();
            // "" for text-less PDFs (e.g. scans), so AI Chat sends the PDF itself.
            finish(text.trim().isEmpty() ? "" : text);
            return;
        }
        SuspendCallAdapter.<PdfDocument.@Nullable PdfPageContent>call(
                continuation -> document.getPageContent(pageNum, continuation),
                content -> onPageContent(document, pageNum, content),
                error -> finish(null));
    }

    private void onPageContent(
            PdfDocument document, int pageNum, PdfDocument.@Nullable PdfPageContent content) {
        if (mDone) return;
        // Newline-separated pages, as on desktop.
        if (pageNum > 0) mText.append('\n');
        if (content != null) {
            boolean first = true;
            for (PdfPageTextContent textContent : content.getTextContents()) {
                if (!first) mText.append('\n');
                mText.append(textContent.getText());
                first = false;
            }
        }
        readPage(document, pageNum + 1);
    }

    private void finish(@Nullable String text) {
        if (mDone) return;
        Callback<@Nullable String> callback = mCallback;
        release();
        if (callback != null) callback.onResult(text);
    }

    private void release() {
        if (mDone) return;
        mDone = true;
        mCallback = null;
        // Also cancels pending page requests and unbinds the service.
        StreamUtil.closeQuietly(mDocument);
        mDocument = null;
        // Unbinding mid-open hangs the loader; onDocumentOpened() unbinds instead.
        if (!mOpening) mReleaseServiceBindings.run();
    }
}
