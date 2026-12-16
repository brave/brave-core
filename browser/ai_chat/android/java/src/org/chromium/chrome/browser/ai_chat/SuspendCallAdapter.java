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
 * Calls Kotlin suspend functions from Java. These take a trailing {@link Continuation}, and either
 * return the result or return {@code COROUTINE_SUSPENDED} and later call {@link
 * Continuation#resumeWith} on any thread. Failures are thrown or passed as a {@link
 * Result.Failure}.
 */
@NullMarked
final class SuspendCallAdapter {
    interface SuspendCall<T extends @Nullable Object> {
        @Nullable Object invoke(Continuation<? super T> continuation) throws Exception;
    }

    private SuspendCallAdapter() {}

    /**
     * Posts the outcome to {@code onSuccess} or {@code onFailure} on the UI thread, never
     * synchronously. Declare {@code T} nullable if the function can return null; it isn't checked.
     */
    static <T extends @Nullable Object> void call(
            SuspendCall<T> call, Callback<T> onSuccess, Callback<Throwable> onFailure) {
        Continuation<T> continuation =
                new Continuation<T>() {
                    @Override
                    public CoroutineContext getContext() {
                        // No dispatcher, as deliver() posts to the UI thread. No Job, as callers
                        // cancel by closing the document.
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
            result = new Result.Failure(e);
        }
        if (result != IntrinsicsKt.getCOROUTINE_SUSPENDED()) {
            deliver(result, onSuccess, onFailure);
        }
    }

    // NullAway can't tie the result's nullness to T's.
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
