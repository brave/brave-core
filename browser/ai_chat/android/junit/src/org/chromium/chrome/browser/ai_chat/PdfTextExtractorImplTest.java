/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import android.net.Uri;

import androidx.pdf.PdfDocument;
import androidx.pdf.PdfLoader;
import androidx.pdf.content.PdfPageTextContent;

import kotlin.ResultKt;
import kotlin.coroutines.Continuation;
import kotlin.coroutines.intrinsics.IntrinsicsKt;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.RobolectricUtil;

import java.io.File;
import java.io.IOException;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.atomic.AtomicReference;

@RunWith(BaseRobolectricTestRunner.class)
public class PdfTextExtractorImplTest {
    private static final File PDF_FILE = new File("/tmp/test.pdf");

    /** Answers a suspend call: returns its result, COROUTINE_SUSPENDED, or throws. */
    private interface SuspendAnswer {
        Object answer(Object[] args) throws Exception;
    }

    private final List<String> mResults = new ArrayList<>();
    private final List<PdfDocument.PdfPageContent> mPages = new ArrayList<>();
    private int mCloseCount;
    private int mPageContentCallCount;
    private int mReleaseBindingsCount;

    private SuspendAnswer mOpenAnswer;
    private SuspendAnswer mPageContentAnswer;

    // Mockito strips the trailing Continuation of Kotlin suspend functions when matching, which
    // makes stubbing them from Java awkward. Plain proxies are simpler.
    private final PdfDocument mDocument =
            (PdfDocument)
                    Proxy.newProxyInstance(
                            PdfDocument.class.getClassLoader(),
                            new Class<?>[] {PdfDocument.class},
                            (proxy, method, args) -> {
                                switch (method.getName()) {
                                    case "getPageCount":
                                        return mPages.size();
                                    case "getPageContent":
                                        mPageContentCallCount++;
                                        return mPageContentAnswer.answer(args);
                                    case "close":
                                        mCloseCount++;
                                        return null;
                                    default:
                                        throw new UnsupportedOperationException(method.getName());
                                }
                            });

    private final PdfLoader mLoader =
            (PdfLoader)
                    Proxy.newProxyInstance(
                            PdfLoader.class.getClassLoader(),
                            new Class<?>[] {PdfLoader.class},
                            (proxy, method, args) -> {
                                assertEquals("openDocument", method.getName());
                                assertEquals(Uri.fromFile(PDF_FILE), args[0]);
                                return mOpenAnswer.answer(args);
                            });

    private PdfTextExtractorImpl mExtractor;

    @Before
    public void setUp() {
        mExtractor = new PdfTextExtractorImpl(mLoader, () -> mReleaseBindingsCount++);
        mOpenAnswer = args -> mDocument;
        mPageContentAnswer = args -> mPages.get((int) args[0]);
    }

    private void addPage(String... texts) {
        List<PdfPageTextContent> textContents = new ArrayList<>();
        for (String text : texts) {
            textContents.add(new PdfPageTextContent(List.of(), text));
        }
        mPages.add(new PdfDocument.PdfPageContent(textContents, List.of()));
    }

    private void extract() {
        mExtractor.extract(PDF_FILE, mResults::add);
        RobolectricUtil.runAllBackgroundAndUi();
    }

    @SuppressWarnings("unchecked")
    private static Continuation<Object> lastArgAsContinuation(Object[] args) {
        return (Continuation<Object>) args[args.length - 1];
    }

    @Test
    public void testJoinsPagesAndTextBlocksWithNewlines() {
        addPage("Page one");
        addPage("Two A", "Two B");
        addPage("Page 3");

        extract();

        assertEquals(List.of("Page one\nTwo A\nTwo B\nPage 3"), mResults);
        assertEquals(1, mCloseCount);
        assertEquals(1, mReleaseBindingsCount);
    }

    @Test
    public void testPagesWithoutTextStillGetASeparator() {
        addPage();
        addPage("Text");

        extract();

        assertEquals(List.of("\nText"), mResults);
    }

    @Test
    public void testNoTextOnAnyPage_ReturnsEmptyText() {
        addPage();
        addPage("  ");
        addPage();

        extract();

        assertEquals(List.of(""), mResults);
    }

    @Test
    public void testEmptyDocument_ReturnsEmptyText() {
        extract();

        assertEquals(List.of(""), mResults);
        assertEquals(1, mCloseCount);
    }

    @Test
    public void testOpenFailure_ReturnsNull() {
        mOpenAnswer =
                args -> {
                    throw new IOException("bad pdf");
                };

        extract();

        assertEquals(Arrays.asList((String) null), mResults);
        assertEquals(1, mReleaseBindingsCount);
    }

    @Test
    public void testOpenReturnsNull_ReturnsNull() {
        mOpenAnswer = args -> null;

        extract();

        assertEquals(Arrays.asList((String) null), mResults);
        assertEquals(1, mReleaseBindingsCount);
    }

    @Test
    public void testPageFailure_ReturnsNullAndClosesDocument() {
        addPage("Page one");
        addPage("Page two");
        mPageContentAnswer =
                args -> {
                    if ((int) args[0] == 1) throw new IllegalStateException("service died");
                    return mPages.get(0);
                };

        extract();

        assertEquals(Arrays.asList((String) null), mResults);
        assertEquals(1, mCloseCount);
        assertEquals(1, mReleaseBindingsCount);
    }

    @Test
    public void testCancelWhileOpening_ClosesDocumentWhenItArrives() {
        addPage("Text");
        AtomicReference<Continuation<Object>> openContinuation = new AtomicReference<>();
        mOpenAnswer =
                args -> {
                    openContinuation.set(lastArgAsContinuation(args));
                    return IntrinsicsKt.getCOROUTINE_SUSPENDED();
                };

        extract();
        mExtractor.cancel();
        // The loader still needs its binding to finish opening.
        assertEquals(0, mReleaseBindingsCount);

        openContinuation.get().resumeWith(mDocument);
        RobolectricUtil.runAllBackgroundAndUi();

        assertTrue(mResults.isEmpty());
        assertEquals(1, mCloseCount);
        assertEquals(0, mPageContentCallCount);
        assertEquals(1, mReleaseBindingsCount);
    }

    @Test
    public void testCancelWhileOpening_ReleasesBindingsWhenOpeningFails() {
        AtomicReference<Continuation<Object>> openContinuation = new AtomicReference<>();
        mOpenAnswer =
                args -> {
                    openContinuation.set(lastArgAsContinuation(args));
                    return IntrinsicsKt.getCOROUTINE_SUSPENDED();
                };

        extract();
        mExtractor.cancel();
        openContinuation.get().resumeWith(ResultKt.createFailure(new IOException("bad pdf")));
        RobolectricUtil.runAllBackgroundAndUi();

        assertTrue(mResults.isEmpty());
        assertEquals(1, mReleaseBindingsCount);
    }

    @Test
    public void testCancelWhileReadingPage_ClosesDocumentAndDropsResult() {
        addPage("Too late");
        AtomicReference<Continuation<Object>> pageContinuation = new AtomicReference<>();
        mPageContentAnswer =
                args -> {
                    pageContinuation.set(lastArgAsContinuation(args));
                    return IntrinsicsKt.getCOROUTINE_SUSPENDED();
                };

        extract();
        mExtractor.cancel();
        assertEquals(1, mCloseCount);
        assertEquals(1, mReleaseBindingsCount);

        pageContinuation.get().resumeWith(mPages.get(0));
        RobolectricUtil.runAllBackgroundAndUi();

        assertTrue(mResults.isEmpty());
    }

    @Test
    public void testCancelAfterResult_IsANoOp() {
        addPage("Text");

        extract();
        mExtractor.cancel();
        RobolectricUtil.runAllBackgroundAndUi();

        assertEquals(List.of("Text"), mResults);
        assertEquals(1, mCloseCount);
        assertEquals(1, mReleaseBindingsCount);
    }
}
