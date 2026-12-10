/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ai_chat;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.ServiceConnection;

import org.chromium.build.annotations.NullMarked;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Application context that records the service bindings made through it, so they can be released if
 * their owner fails to do so.
 *
 * <p>{@code SandboxedPdfLoader} binds a new isolated service process for every document it opens,
 * and unbinds it when the document is closed. If opening fails, there is no document to close and
 * the binding is never released, keeping the process alive.
 */
@NullMarked
public final class ServiceBindingTracker extends ContextWrapper {
    private final Set<ServiceConnection> mConnections = new HashSet<>();

    public ServiceBindingTracker(Context context) {
        super(context.getApplicationContext());
    }

    @Override
    public Context getApplicationContext() {
        // Callers such as SandboxedPdfLoader switch to the application context.
        return this;
    }

    @Override
    public boolean bindService(Intent service, ServiceConnection conn, int flags) {
        boolean bound = super.bindService(service, conn, flags);
        if (bound) {
            synchronized (mConnections) {
                mConnections.add(conn);
            }
        }
        return bound;
    }

    @Override
    public void unbindService(ServiceConnection conn) {
        synchronized (mConnections) {
            // Already released by unbindAll().
            if (!mConnections.remove(conn)) return;
        }
        super.unbindService(conn);
    }

    /** Releases every binding that has not been released yet. */
    public void unbindAll() {
        List<ServiceConnection> connections;
        synchronized (mConnections) {
            connections = new ArrayList<>(mConnections);
            mConnections.clear();
        }
        for (ServiceConnection conn : connections) {
            super.unbindService(conn);
        }
    }
}
