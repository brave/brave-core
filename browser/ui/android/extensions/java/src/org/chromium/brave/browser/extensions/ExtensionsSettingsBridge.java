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
import org.chromium.ui.base.WindowAndroid;

import java.util.List;

/** Lists the installed extensions for Settings > Extensions and changes their settings. */
@NullMarked
@JNINamespace("extensions")
public class ExtensionsSettingsBridge {
    @JniType("::extensions::ExtensionsSettingsBridge")
    public interface NativeExtensionsSettingsBridge extends JniTypeToken {}

    /** Notified when extensions are installed or removed, or their settings change. */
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
        // False when it has no action, e.g. while disabled, or policy force-pins it.
        public final boolean canPin;
        public final boolean incognitoEnabled;
        public final boolean canChangeIncognito;
        // Null when it has no options page.
        public final @Nullable String optionsUrl;
        public final boolean canUninstall;

        @CalledByNative
        public ExtensionInfo(
                @JniType("std::string") String id,
                @JniType("std::string") String name,
                boolean enabled,
                boolean canToggle,
                boolean pinned,
                boolean canPin,
                boolean incognitoEnabled,
                boolean canChangeIncognito,
                @JniType("std::optional<std::string>") @Nullable String optionsUrl,
                boolean canUninstall) {
            this.id = id;
            this.name = name;
            this.enabled = enabled;
            this.canToggle = canToggle;
            this.pinned = pinned;
            this.canPin = canPin;
            this.incognitoEnabled = incognitoEnabled;
            this.canChangeIncognito = canChangeIncognito;
            this.optionsUrl = optionsUrl;
            this.canUninstall = canUninstall;
        }
    }

    private final JniUniquePtr<NativeExtensionsSettingsBridge> mNative;
    private final Observer mObserver;
    private final @Nullable LifetimeAssert mLifetimeAssert = LifetimeAssert.create(this);
    private boolean mDestroyed;

    public ExtensionsSettingsBridge(Profile profile, Observer observer) {
        mObserver = observer;
        mNative = ExtensionsSettingsBridgeJni.get().init(this, profile);
    }

    /** Returns the extensions in no particular order. */
    public List<ExtensionInfo> getExtensions() {
        return ExtensionsSettingsBridgeJni.get().getExtensions(mNative);
    }

    /** Loads the extension's icon, or null if it has none. May call back synchronously. */
    public void loadIcon(String extensionId, int sizePx, Callback<@Nullable Bitmap> callback) {
        ExtensionsSettingsBridgeJni.get()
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
        return ExtensionsSettingsBridgeJni.get().setEnabled(mNative, extensionId, enabled);
    }

    /** Returns false if the extension can't be pinned or unpinned. */
    public boolean setPinned(String extensionId, boolean pinned) {
        return ExtensionsSettingsBridgeJni.get().setPinned(mNative, extensionId, pinned);
    }

    /** Returns false if the extension can't be allowed in or blocked from Private tabs. */
    public boolean setIncognitoEnabled(String extensionId, boolean enabled) {
        return ExtensionsSettingsBridgeJni.get().setIncognitoEnabled(mNative, extensionId, enabled);
    }

    /** Shows the site settings of the extension's own pages. */
    public void showSiteSettings(String extensionId) {
        ExtensionsSettingsBridgeJni.get().showSiteSettings(mNative, extensionId);
    }

    /** Asks to confirm in a dialog over the window, then uninstalls. */
    public void uninstall(String extensionId, WindowAndroid window) {
        ExtensionsSettingsBridgeJni.get().uninstall(mNative, extensionId, window);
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
        JniUniquePtr<NativeExtensionsSettingsBridge> init(
                ExtensionsSettingsBridge bridge, @JniType("Profile*") Profile profile);

        @JniType("std::vector<base::android::ScopedJavaLocalRef<jobject>>")
        List<ExtensionInfo> getExtensions(JniPtr<NativeExtensionsSettingsBridge> self);

        void loadIcon(
                JniPtr<NativeExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId,
                int sizePx,
                Callback<@Nullable Bitmap> callback);

        boolean setEnabled(
                JniPtr<NativeExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId,
                boolean enabled);

        boolean setPinned(
                JniPtr<NativeExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId,
                boolean pinned);

        boolean setIncognitoEnabled(
                JniPtr<NativeExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId,
                boolean enabled);

        void showSiteSettings(
                JniPtr<NativeExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId);

        void uninstall(
                JniPtr<NativeExtensionsSettingsBridge> self,
                @JniType("std::string") String extensionId,
                @JniType("ui::WindowAndroid*") WindowAndroid window);
    }
}
