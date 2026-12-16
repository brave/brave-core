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
 * Context that tracks service bindings so leaked ones can be released. SandboxedPdfLoader never
 * unbinds its isolated service when opening a document fails.
 */
@NullMarked
public final class ServiceBindingTracker extends ContextWrapper {
    private final Set<ServiceConnection> mConnections = new HashSet<>();

    public ServiceBindingTracker(Context context) {
        super(context.getApplicationContext());
    }

    @Override
    public Context getApplicationContext() {
        // SandboxedPdfLoader binds through the application context.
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
