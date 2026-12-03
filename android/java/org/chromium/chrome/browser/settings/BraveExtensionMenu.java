/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.view.LayoutInflater;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.ImageView;
import android.widget.Switch;
import android.widget.TextView;

import androidx.annotation.VisibleForTesting;
import androidx.appcompat.content.res.AppCompatResources;

import com.google.android.material.materialswitch.MaterialSwitch;

import org.chromium.brave.browser.extensions.ExtensionsSettingsBridge.ExtensionInfo;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.ui.widget.AnchoredPopupWindow;
import org.chromium.ui.widget.ViewRectProvider;

/** The more options menu of an extension in Settings > Extensions. */
@NullMarked
class BraveExtensionMenu {
    /** Acts on the menu's extension. */
    interface Delegate {
        /** Returns false if the change was rejected. */
        boolean setPinned(boolean pinned);

        /** Returns false if the change was rejected. */
        boolean setIncognitoEnabled(boolean enabled);

        void showSitePermissions();

        void showWebPermissions();

        void showOptions();

        void remove();
    }

    private final View mContentView;
    private final AnchoredPopupWindow mPopup;

    /**
     * @param row The extension's row, which the menu drops below.
     * @param moreButton The row's more button, which the menu lines up with.
     * @param info The extension as it was when the menu opened.
     * @param icon The extension's own icon, or null for the placeholder.
     */
    BraveExtensionMenu(
            View row,
            View moreButton,
            ExtensionInfo info,
            @Nullable Drawable icon,
            Delegate delegate) {
        Context context = row.getContext();
        mContentView = LayoutInflater.from(context).inflate(R.layout.brave_extension_menu, null);

        if (icon != null) {
            ImageView iconView = mContentView.findViewById(R.id.extension_menu_icon);
            // Not shared with the row's view.
            Drawable.ConstantState state = icon.getConstantState();
            iconView.setImageDrawable(state != null ? state.newDrawable().mutate() : icon);
            iconView.setImageTintList(null);
        }
        TextView title = mContentView.findViewById(R.id.extension_menu_title);
        title.setText(info.name);

        bindSwitch(
                R.id.extension_menu_pin_row,
                R.id.extension_menu_pin,
                info.pinned,
                info.canPin,
                delegate::setPinned);
        bindSwitch(
                R.id.extension_menu_allow_in_private_row,
                R.id.extension_menu_allow_in_private,
                info.incognitoEnabled,
                info.canChangeIncognito,
                delegate::setIncognitoEnabled);

        bindItem(R.id.extension_menu_site_permissions, delegate::showSitePermissions);
        bindItem(R.id.extension_menu_web_permissions, delegate::showWebPermissions);
        View options = bindItem(R.id.extension_menu_options, delegate::showOptions);
        options.setVisibility(info.optionsUrl.isEmpty() ? View.GONE : View.VISIBLE);
        // The page doesn't load while the extension is off.
        options.setEnabled(info.enabled);
        View remove = bindItem(R.id.extension_menu_remove, delegate::remove);
        int removeVisibility = info.canUninstall ? View.VISIBLE : View.GONE;
        remove.setVisibility(removeVisibility);
        mContentView
                .findViewById(R.id.extension_menu_remove_divider)
                .setVisibility(removeVisibility);

        // Spans the row vertically, so the menu drops below it, and the more button
        // horizontally, so the menu's end lines up with it.
        int[] rowLocation = new int[2];
        int[] buttonLocation = new int[2];
        row.getLocationOnScreen(rowLocation);
        moreButton.getLocationOnScreen(buttonLocation);
        int insetLeft = buttonLocation[0] - rowLocation[0];
        int insetRight = row.getWidth() - insetLeft - moreButton.getWidth();
        ViewRectProvider rectProvider = new ViewRectProvider(row);
        rectProvider.setInsetPx(insetLeft, 0, insetRight, 0);

        // The divider would otherwise stretch the menu to the window's width.
        mContentView.measure(View.MeasureSpec.UNSPECIFIED, View.MeasureSpec.UNSPECIFIED);

        // Otherwise the same as upstream's ListMenuHost. The window casts the shadow, as a
        // content view's shadow is clipped square at the window's edges.
        mPopup =
                new AnchoredPopupWindow.Builder(
                                context,
                                row,
                                assumeNonNull(
                                        AppCompatResources.getDrawable(
                                                context,
                                                R.drawable.brave_extension_menu_background)),
                                () -> mContentView,
                                rectProvider)
                        .setElevation(
                                context.getResources().getDimension(R.dimen.list_menu_elevation))
                        .setDismissOnScreenSizeChange(true)
                        .setVerticalOverlapAnchor(false)
                        .setHorizontalOverlapAnchor(true)
                        .setDesiredContentWidth(mContentView.getMeasuredWidth())
                        .setMargin(
                                context.getResources()
                                        .getDimensionPixelSize(R.dimen.brave_extension_menu_margin))
                        .setFocusable(true)
                        .setAnimateFromAnchor(true)
                        .setOutsideTouchable(true)
                        .build();
    }

    void show() {
        mPopup.show();
    }

    void dismiss() {
        mPopup.dismiss();
    }

    @VisibleForTesting
    View getContentView() {
        return mContentView;
    }

    private interface SwitchHandler {
        boolean onChanged(boolean checked);
    }

    private void bindSwitch(
            int rowId, int switchId, boolean checked, boolean enabled, SwitchHandler handler) {
        View row = mContentView.findViewById(rowId);
        MaterialSwitch view = mContentView.findViewById(switchId);
        view.setChecked(checked);
        view.setEnabled(enabled);
        row.setEnabled(enabled);
        row.setOnClickListener(
                v -> {
                    view.toggle();
                    if (!handler.onChanged(view.isChecked())) view.toggle();
                });
        // The switch isn't focusable, so the row reads as one.
        row.setAccessibilityDelegate(
                new View.AccessibilityDelegate() {
                    @Override
                    public void onInitializeAccessibilityNodeInfo(
                            View host, AccessibilityNodeInfo info) {
                        super.onInitializeAccessibilityNodeInfo(host, info);
                        info.setClassName(Switch.class.getName());
                        info.setCheckable(true);
                        info.setChecked(view.isChecked());
                    }
                });
    }

    private View bindItem(int id, Runnable action) {
        View view = mContentView.findViewById(id);
        view.setOnClickListener(
                v -> {
                    dismiss();
                    action.run();
                });
        return view;
    }
}
