/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

import android.os.Looper;

import kotlin.ResultKt;
import kotlin.coroutines.Continuation;
import kotlin.coroutines.intrinsics.IntrinsicsKt;

import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.RobolectricUtil;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.atomic.AtomicReference;

@RunWith(BaseRobolectricTestRunner.class)
public class SuspendCallAdapterTest {
    private final List<Object> mResults = new ArrayList<>();
    private final List<Throwable> mFailures = new ArrayList<>();
    private final AtomicReference<Continuation<? super Object>> mContinuation =
            new AtomicReference<>();

    private void call(SuspendCallAdapter.SuspendCall<Object> call) {
        SuspendCallAdapter.call(
                call,
                result -> {
                    assertSame(Looper.getMainLooper(), Looper.myLooper());
                    mResults.add(result);
                },
                failure -> {
                    assertSame(Looper.getMainLooper(), Looper.myLooper());
                    mFailures.add(failure);
                });
    }

    private void callAndSuspend() {
        call(
                continuation -> {
                    mContinuation.set(continuation);
                    return IntrinsicsKt.getCOROUTINE_SUSPENDED();
                });
        RobolectricUtil.runAllBackgroundAndUi();
        assertTrue(mResults.isEmpty());
        assertTrue(mFailures.isEmpty());
    }

    private void resumeOnBackgroundThread(Object result) throws InterruptedException {
        Thread thread = new Thread(() -> mContinuation.get().resumeWith(result));
        thread.start();
        thread.join();
    }

    @Test
    public void testImmediateResult_IsPostedNotRunSynchronously() {
        call(continuation -> "text");
        assertTrue(mResults.isEmpty());

        RobolectricUtil.runAllBackgroundAndUi();
        assertEquals(List.of("text"), mResults);
        assertTrue(mFailures.isEmpty());
    }

    @Test
    public void testImmediateNullResult_IsASuccess() {
        call(continuation -> null);
        RobolectricUtil.runAllBackgroundAndUi();

        assertEquals(1, mResults.size());
        assertNull(mResults.get(0));
        assertTrue(mFailures.isEmpty());
    }

    @Test
    public void testSynchronousThrow_IsAFailure() {
        Exception error = new IllegalStateException("boom");
        call(
                continuation -> {
                    throw error;
                });
        RobolectricUtil.runAllBackgroundAndUi();

        assertTrue(mResults.isEmpty());
        assertEquals(List.of(error), mFailures);
    }

    @Test
    public void testSuspendedResult_IsDeliveredOnUiThread() throws Exception {
        callAndSuspend();

        resumeOnBackgroundThread("text");
        RobolectricUtil.runAllBackgroundAndUi();

        assertEquals(List.of("text"), mResults);
        assertTrue(mFailures.isEmpty());
    }

    @Test
    public void testSuspendedFailure_IsDeliveredOnUiThread() throws Exception {
        callAndSuspend();

        Exception error = new IllegalStateException("boom");
        resumeOnBackgroundThread(ResultKt.createFailure(error));
        RobolectricUtil.runAllBackgroundAndUi();

        assertTrue(mResults.isEmpty());
        assertEquals(List.of(error), mFailures);
    }
}
