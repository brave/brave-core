/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.content.Context;
import android.view.View;

import androidx.annotation.VisibleForTesting;
import androidx.preference.PreferenceViewHolder;

import org.chromium.base.Callback2;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;

/** An installed extension in Settings > Extensions: its icon, name, switch and more button. */
@NullMarked
public class BraveExtensionPreference extends ChromeSwitchPreference {
    private final String mExtensionId;
    private boolean mHasExtensionIcon;
    private boolean mPinned;
    private @Nullable Callback2<View, View> mOnMoreClicked;

    public BraveExtensionPreference(Context context, String extensionId) {
        super(context);
        mExtensionId = extensionId;
        setWidgetLayoutResource(R.layout.brave_extension_preference_widget);
        setPersistent(false);
    }

    public String getExtensionId() {
        return mExtensionId;
    }

    /** Whether the icon is the extension's own, which mustn't be tinted. */
    public boolean hasExtensionIcon() {
        return mHasExtensionIcon;
    }

    public void setHasExtensionIcon(boolean hasExtensionIcon) {
        mHasExtensionIcon = hasExtensionIcon;
    }

    /** Shows whether the extension is pinned; the user can't change it here. */
    public void setPinned(boolean pinned) {
        if (mPinned == pinned) return;
        mPinned = pinned;
        notifyChanged();
    }

    /** Called with the row and the more button when it's tapped. */
    public void setOnMoreClickListener(Callback2<View, View> onMoreClicked) {
        mOnMoreClicked = onMoreClicked;
    }

    @VisibleForTesting
    boolean isPinned() {
        return mPinned;
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);

        holder.findViewById(R.id.extension_pinned_icon)
                .setVisibility(mPinned ? View.VISIBLE : View.GONE);

        View moreButton = holder.findViewById(R.id.extension_more_button);
        moreButton.setContentDescription(
                getContext()
                        .getString(R.string.brave_extensions_settings_more_options, getTitle()));
        // Stays usable when the switch is locked.
        moreButton.setEnabled(true);
        moreButton.setOnClickListener(
                v -> {
                    if (mOnMoreClicked != null) mOnMoreClicked.onResult(holder.itemView, v);
                });
    }
}
