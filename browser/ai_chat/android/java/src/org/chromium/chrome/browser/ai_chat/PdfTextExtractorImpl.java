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

/**
 * {@link PdfTextExtractor} backed by androidx.pdf. With a {@code SandboxedPdfLoader}, the PDF is
 * parsed by the platform renderer inside an isolated process, never in the browser process.
 *
 * <p>Lives in the on_demand split alongside androidx.pdf; see {@code BraveOnDemandModule}.
 */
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
     * @param loader Opens the PDF.
     * @param releaseServiceBindings Releases any service bindings {@code loader} left behind, such
     *     as when it fails to open a document. Run once extraction is over.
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
            // Cancelled while opening; release() left the cleanup to us.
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
            // Report a PDF with no text, e.g. a scan, as empty rather than as page separators,
            // so that AI Chat falls back to sending the PDF itself.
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
        // Match the desktop extractor, which joins pages with newlines.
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
        // Also cancels any in-flight page requests, and unbinds the isolated service.
        StreamUtil.closeQuietly(mDocument);
        mDocument = null;
        // Unbinding mid-open would leave the loader waiting for a connection forever, so in that
        // case onDocumentOpened() does it instead.
        if (!mOpening) mReleaseServiceBindings.run();
    }
}
