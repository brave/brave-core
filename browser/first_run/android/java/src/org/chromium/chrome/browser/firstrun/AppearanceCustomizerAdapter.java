/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.CompoundButton;
import android.widget.ImageView;
import android.widget.Switch;
import android.widget.TextView;

import androidx.annotation.LayoutRes;
import androidx.annotation.StringRes;
import androidx.recyclerview.widget.RecyclerView;

import org.chromium.brave.browser.firstrun.R;
import org.chromium.build.annotations.NullMarked;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescription;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescriptionLayout;

import java.util.ArrayList;
import java.util.List;

/**
 * RecyclerView adapter for the appearance customizer ViewPager2, showing one page per customization
 * step. The next button lives in the activity, so it stays still while the pages scroll.
 */
@NullMarked
public class AppearanceCustomizerAdapter extends RecyclerView.Adapter<RecyclerView.ViewHolder> {

    /**
     * Listener used by the customization steps to report the user choices to the activity, which
     * saves them across configuration changes, and applies them once the user taps on the finish
     * button.
     *
     * @see BraveAppearanceCustomizerActivity
     */
    public interface AppearanceCustomizerListener {
        void onAddressBarChanged(final boolean addressBarOnTop, final boolean bottomToolbarEnabled);
    }

    /** Layouts of the visible steps, in display order. */
    private final List<Integer> mSteps = new ArrayList<>();

    private final AppearanceCustomizerListener mListener;

    /** The address bar step choices to show, from the current settings or the saved state. */
    private final boolean mAddressBarOnTop;

    private final boolean mBottomToolbarEnabled;

    public AppearanceCustomizerAdapter(
            final boolean skipAddressBar,
            final boolean addressBarOnTop,
            final boolean bottomToolbarEnabled,
            final AppearanceCustomizerListener listener) {
        mAddressBarOnTop = addressBarOnTop;
        mBottomToolbarEnabled = bottomToolbarEnabled;
        mListener = listener;
        // Address bar position customization is skipped on tablets, except foldables.
        if (!skipAddressBar) {
            mSteps.add(R.layout.appearance_customizer_address_bar);
        }
        mSteps.add(R.layout.appearance_customizer_toolbar_shortcut);
        mSteps.add(R.layout.appearance_customizer_menu);
        mSteps.add(R.layout.appearance_customizer_theme);
    }

    @Override
    public RecyclerView.ViewHolder onCreateViewHolder(ViewGroup parent, @LayoutRes int viewType) {
        final LayoutInflater inflater = LayoutInflater.from(parent.getContext());
        final View view = inflater.inflate(viewType, parent, false);

        if (viewType == R.layout.appearance_customizer_address_bar) {
            return new AddressBarViewHolder(view, mListener);
        }

        if (viewType == R.layout.appearance_customizer_toolbar_shortcut) {
            return new ToolbarShortcutViewHolder(view);
        }

        if (viewType == R.layout.appearance_customizer_menu) {
            return new MenuViewHolder(view);
        }

        if (viewType == R.layout.appearance_customizer_theme) {
            return new ThemeViewHolder(view);
        }

        throw new IllegalStateException(
                String.format("View not found for view type %d.", viewType));
    }

    @Override
    public void onBindViewHolder(RecyclerView.ViewHolder holder, int position) {
        if (holder instanceof AddressBarViewHolder addressBarViewHolder) {
            addressBarViewHolder.bind(mAddressBarOnTop, mBottomToolbarEnabled);
        }
    }

    @Override
    public @LayoutRes int getItemViewType(int position) {
        return mSteps.get(position);
    }

    @Override
    public int getItemCount() {
        return mSteps.size();
    }

    /** Returns the position of the given step, or the first position if the step isn't shown. */
    public int getStepPosition(@LayoutRes final int step) {
        return Math.max(mSteps.indexOf(step), 0);
    }

    /** Returns the text of the next button while the step at the given position is shown. */
    public @StringRes int getButtonText(final int position) {
        final int step = mSteps.get(position);

        if (step == R.layout.appearance_customizer_address_bar) {
            return R.string.appearance_customizer_next_toolbar_shortcut;
        }

        if (step == R.layout.appearance_customizer_toolbar_shortcut) {
            return R.string.appearance_customizer_next_menu;
        }

        if (step == R.layout.appearance_customizer_menu) {
            return R.string.appearance_customizer_next_theme;
        }

        if (step == R.layout.appearance_customizer_theme) {
            return R.string.appearance_customizer_finish;
        }

        throw new IllegalStateException(String.format("Text not found for step %d.", step));
    }

    private static final class AddressBarViewHolder extends RecyclerView.ViewHolder {
        private final View mBottomToolbar;
        private final TextView mBottomToolbarTitle;
        private final TextView mBottomToolbarSummary;
        private final CompoundButton mBottomToolbarSwitch;
        private final ImageView mPreview;
        private final AppearanceCustomizerListener mListener;

        private boolean mAddressBarOnTop;

        /**
         * The switch is enabled only when the address bar is set at the top, as the bottom toolbar
         * can't be used with a bottom address bar.
         */
        private boolean mShowBottomToolbar;

        private AddressBarViewHolder(
                final View itemView, final AppearanceCustomizerListener listener) {
            super(itemView);
            mListener = listener;

            itemView.findViewById(R.id.appearance_customizer_scroll).setClipToOutline(true);

            mBottomToolbar = itemView.findViewById(R.id.appearance_customizer_bottom_toolbar);
            mBottomToolbarTitle =
                    itemView.findViewById(R.id.appearance_customizer_bottom_toolbar_title);
            mBottomToolbarSummary =
                    itemView.findViewById(R.id.appearance_customizer_bottom_toolbar_summary);
            mBottomToolbarSwitch =
                    itemView.findViewById(R.id.appearance_customizer_bottom_toolbar_switch);
            mPreview = itemView.findViewById(R.id.appearance_customizer_preview);
            mBottomToolbarSwitch.setOnCheckedChangeListener(
                    (button, isChecked) -> {
                        if (button.isEnabled()) {
                            mShowBottomToolbar = isChecked;
                        }
                        onChanged();
                    });
            mBottomToolbar.setOnClickListener(view -> mBottomToolbarSwitch.toggle());
            // The switch itself isn't focusable, so the row announces itself as the switch.
            mBottomToolbar.setAccessibilityDelegate(
                    new View.AccessibilityDelegate() {
                        @Override
                        public void onInitializeAccessibilityNodeInfo(
                                View host, AccessibilityNodeInfo info) {
                            super.onInitializeAccessibilityNodeInfo(host, info);
                            info.setClassName(Switch.class.getName());
                            info.setCheckable(true);
                            info.setChecked(mBottomToolbarSwitch.isChecked());
                        }
                    });

            final RadioButtonWithDescriptionLayout position =
                    itemView.findViewById(R.id.appearance_customizer_address_bar_position);
            position.setOnCheckedChangeListener(
                    (group, checkedId) ->
                            updateBottomToolbar(
                                    checkedId == R.id.appearance_customizer_address_bar_top));
        }

        private void bind(final boolean addressBarOnTop, final boolean bottomToolbarEnabled) {
            mShowBottomToolbar = bottomToolbarEnabled;
            // Checking a radio button from code doesn't notify the group listener.
            final RadioButtonWithDescription selected =
                    itemView.findViewById(
                            addressBarOnTop
                                    ? R.id.appearance_customizer_address_bar_top
                                    : R.id.appearance_customizer_address_bar_bottom);
            selected.setChecked(true);
            updateBottomToolbar(addressBarOnTop);
        }

        private void updateBottomToolbar(final boolean addressBarOnTop) {
            mAddressBarOnTop = addressBarOnTop;
            mBottomToolbar.setEnabled(addressBarOnTop);
            mBottomToolbarTitle.setEnabled(addressBarOnTop);
            mBottomToolbarSummary.setEnabled(addressBarOnTop);
            // Disable before unchecking, so the listener keeps the user choice.
            mBottomToolbarSwitch.setEnabled(addressBarOnTop);
            final boolean checked = addressBarOnTop && mShowBottomToolbar;
            if (mBottomToolbarSwitch.isChecked() != checked) {
                // The switch listener reports the change.
                mBottomToolbarSwitch.setChecked(checked);
            } else {
                onChanged();
            }
        }

        private void onChanged() {
            updatePreview();
            mListener.onAddressBarChanged(mAddressBarOnTop, mShowBottomToolbar);
        }

        private void updatePreview() {
            if (!mAddressBarOnTop) {
                mPreview.setImageResource(R.drawable.bottom_toolbar_illustration);
            } else if (mBottomToolbarSwitch.isChecked()) {
                mPreview.setImageResource(R.drawable.top_toolbar_illustration);
            } else {
                mPreview.setImageResource(R.drawable.top_toolbar_without_bottom_bar_illustration);
            }
        }
    }

    private static final class ToolbarShortcutViewHolder extends RecyclerView.ViewHolder {
        private ToolbarShortcutViewHolder(final View itemView) {
            super(itemView);
        }
    }

    private static final class MenuViewHolder extends RecyclerView.ViewHolder {
        private MenuViewHolder(final View itemView) {
            super(itemView);
        }
    }

    private static final class ThemeViewHolder extends RecyclerView.ViewHolder {
        private ThemeViewHolder(final View itemView) {
            super(itemView);
        }
    }
}
