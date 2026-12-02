/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import android.graphics.Bitmap;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.JniPtr;
import org.jni_zero.JniType;
import org.jni_zero.JniTypeToken;
import org.jni_zero.JniUniquePtr;
import org.jni_zero.NativeMethods;

import org.chromium.base.Callback;
import org.chromium.base.lifetime.LifetimeAssert;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.profiles.Profile;

import java.util.List;

/** Lists the installed extensions for Settings > Extensions and toggles them. */
@NullMarked
@JNINamespace("extensions")
public class BraveExtensionsSettingsBridge {
    @JniType("::extensions::BraveExtensionsSettingsBridge")
    public interface NativeBraveExtensionsSettingsBridge extends JniTypeToken {}

    /** Notified when extensions are installed, removed, toggled, pinned or unpinned. */
    public interface Observer {
        void onExtensionsChanged();
    }

    /** An installed extension as shown in settings. */
    public static class ExtensionInfo {
        public final String id;
        public final String name;
        public final boolean enabled;
        // False when the switch can't be flipped from settings, e.g. for policy-managed ones.
        public final boolean canToggle;
        public final boolean pinned;

        @CalledByNative
        public ExtensionInfo(
                @JniType("std::string") String id,
                @JniType("std::string") String name,
                boolean enabled,
                boolean canToggle,
                boolean pinned) {
            this.id = id;
            this.name = name;
            this.enabled = enabled;
            this.canToggle = canToggle;
            this.pinned = pinned;
        }
    }

    private final JniUniquePtr<NativeBraveExtensionsSettingsBridge> mNative;
    private final Observer mObserver;
    private final @Nullable LifetimeAssert mLifetimeAssert = LifetimeAssert.create(this);
    private boolean mDestroyed;

    public BraveExtensionsSettingsBridge(Profile profile, Observer observer) {
        mObserver = observer;
        mNative = BraveExtensionsSettingsBridgeJni.get().init(this, profile);
    }

    /** Returns the extensions in no particular order. */
    public List<ExtensionInfo> getExtensions() {
        return BraveExtensionsSettingsBridgeJni.get().getExtensions(mNative);
    }

    /** Loads the extension's icon, or null if it has none. May call back synchronously. */
    public void loadIcon(String extensionId, int sizePx, Callback<@Nullable Bitmap> callback) {
        BraveExtensionsSettingsBridgeJni.get()
                .loadIcon(
                        mNative,
                        extensionId,
                        sizePx,
                        bitmap -> {
                            if (!mDestroyed) callback.onResult(bitmap);
                        });
    }

    /** Returns false if the extension can't be toggled from settings. */
    public boolean setEnabled(String extensionId, boolean enabled) {
        return BraveExtensionsSettingsBridgeJni.get().setEnabled(mNative, extensionId, enabled);
    }

    public void destroy() {
        if (mDestroyed) return;
        mDestroyed = true;
        mNative.destroy();
        LifetimeAssert.destroy(mLifetimeAssert);
    }

    @CalledByNative
    private void onExtensionsChanged() {
        mObserver.onExtensionsChanged();
    }

    @NativeMethods
    public interface Natives {
        JniUniquePtr<NativeBraveExtensionsSettingsBridge> init(
                BraveExtensionsSettingsBridge bridge, @JniType("Profile*") Profile profile);

        @JniType("std::vector<base::android::ScopedJavaLocalRef<jobject>>")
        List<ExtensionInfo> getExtensions(JniPtr<NativeBraveExtensionsSettingsBridge> self);

        void loadIcon(
                JniPtr<NativeBraveExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId,
                int sizePx,
                Callback<@Nullable Bitmap> callback);

        boolean setEnabled(
                JniPtr<NativeBraveExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId,
                boolean enabled);
    }
}
