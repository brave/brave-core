/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import kotlin.Result;
import kotlin.coroutines.Continuation;
import kotlin.coroutines.CoroutineContext;
import kotlin.coroutines.EmptyCoroutineContext;
import kotlin.coroutines.intrinsics.IntrinsicsKt;

import org.chromium.base.Callback;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/**
 * Calls Kotlin suspend functions from Java.
 *
 * <p>A suspend function compiles to a method taking a trailing {@link Continuation}. It either
 * returns its result directly, or returns {@code COROUTINE_SUSPENDED} and later delivers the result
 * through {@link Continuation#resumeWith}, on whatever thread it finished on. Failures are either
 * thrown synchronously or delivered as a {@link Result.Failure}.
 */
@NullMarked
final class SuspendCallAdapter {
    /** Invokes a suspend function, passing {@code continuation} as its last argument. */
    interface SuspendCall<T extends @Nullable Object> {
        @Nullable Object invoke(Continuation<? super T> continuation) throws Exception;
    }

    private SuspendCallAdapter() {}

    /**
     * Runs {@code call} and posts its outcome to the UI thread: the result to {@code onSuccess}, or
     * the error to {@code onFailure}. Exactly one of them runs, never synchronously. Declare {@code
     * T} nullable for functions that may return null: Kotlin's nullability is not checked.
     */
    static <T extends @Nullable Object> void call(
            SuspendCall<T> call, Callback<T> onSuccess, Callback<Throwable> onFailure) {
        Continuation<T> continuation =
                new Continuation<T>() {
                    @Override
                    public CoroutineContext getContext() {
                        // No dispatcher, so resumeWith() runs on the callee's thread. A Job is
                        // also omitted: cancellation is done by closing the PDF document instead.
                        return EmptyCoroutineContext.INSTANCE;
                    }

                    @Override
                    public void resumeWith(Object result) {
                        deliver(result, onSuccess, onFailure);
                    }
                };

        @Nullable Object result;
        try {
            result = call.invoke(continuation);
        } catch (Exception e) {
            // Kotlin does not declare checked exceptions, so anything may be thrown here.
            result = new Result.Failure(e);
        }
        if (result != IntrinsicsKt.getCOROUTINE_SUSPENDED()) {
            deliver(result, onSuccess, onFailure);
        }
    }

    // NullAway cannot express that the result is non-null only when T is @NonNull.
    @SuppressWarnings({"NullAway", "unchecked"})
    private static <T extends @Nullable Object> void deliver(
            @Nullable Object result, Callback<T> onSuccess, Callback<Throwable> onFailure) {
        PostTask.postTask(
                TaskTraits.UI_DEFAULT,
                () -> {
                    if (result instanceof Result.Failure failure) {
                        onFailure.onResult(failure.exception);
                    } else {
                        onSuccess.onResult((T) result);
                    }
                });
    }
}
