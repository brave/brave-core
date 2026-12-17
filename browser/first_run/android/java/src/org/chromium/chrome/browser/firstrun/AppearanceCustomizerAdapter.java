/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.res.Resources;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.CompoundButton;
import android.widget.ImageView;
import android.widget.Switch;
import android.widget.TextView;

import androidx.annotation.DrawableRes;
import androidx.annotation.IdRes;
import androidx.annotation.LayoutRes;
import androidx.appcompat.content.res.AppCompatResources;
import androidx.recyclerview.widget.RecyclerView;

import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.brave.browser.customize_menu.MenuItemData;
import org.chromium.brave.browser.firstrun.R;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonVariant;
import org.chromium.components.browser_ui.widget.BraveRadioButtonWithDescriptionRight;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescriptionLayout;

import java.util.List;
import java.util.Set;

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

        void onToolbarShortcutChanged(
                final boolean enabled, final @AdaptiveToolbarButtonVariant int shortcut);

        void onMenuItemVisibilityChanged(final @IdRes int menuItemId, final boolean visible);
    }

    /** Layouts of the visible steps, in display order. */
    private final List<Integer> mSteps;

    private final AppearanceCustomizerListener mListener;

    /** The address bar step choices to show, from the current settings or the saved state. */
    private final boolean mAddressBarOnTop;

    private final boolean mBottomToolbarEnabled;

    /** The toolbar shortcut step choices to show, from the current settings or the saved state. */
    private final boolean mToolbarShortcutEnabled;

    private final @AdaptiveToolbarButtonVariant int mToolbarShortcut;

    /** Whether it's a tablet, where the default toolbar shortcut is Share instead of New tab. */
    private final boolean mIsTablet;

    /** Shortcuts whose feature is off, hidden from the toolbar shortcut step. */
    private final Set<Integer> mUnavailableToolbarShortcuts;

    /** The menu step items, the same ones as the Customize menu settings, with their switches. */
    private final List<MenuItemData> mMainMenuItems;

    private final List<MenuItemData> mPageActions;

    public AppearanceCustomizerAdapter(
            final List<Integer> steps,
            final boolean isTablet,
            final Set<Integer> unavailableToolbarShortcuts,
            final boolean addressBarOnTop,
            final boolean bottomToolbarEnabled,
            final boolean toolbarShortcutEnabled,
            final @AdaptiveToolbarButtonVariant int toolbarShortcut,
            final List<MenuItemData> mainMenuItems,
            final List<MenuItemData> pageActions,
            final AppearanceCustomizerListener listener) {
        mSteps = steps;
        mIsTablet = isTablet;
        mUnavailableToolbarShortcuts = unavailableToolbarShortcuts;
        mAddressBarOnTop = addressBarOnTop;
        mBottomToolbarEnabled = bottomToolbarEnabled;
        mToolbarShortcutEnabled = toolbarShortcutEnabled;
        mToolbarShortcut = toolbarShortcut;
        mMainMenuItems = mainMenuItems;
        mPageActions = pageActions;
        mListener = listener;
    }

    @Override
    public RecyclerView.ViewHolder onCreateViewHolder(ViewGroup parent, @LayoutRes int viewType) {
        final LayoutInflater inflater = LayoutInflater.from(parent.getContext());
        final View view = inflater.inflate(viewType, parent, false);

        if (viewType == R.layout.appearance_customizer_address_bar) {
            return new AddressBarViewHolder(view, mListener);
        }

        if (viewType == R.layout.appearance_customizer_toolbar_shortcut) {
            return new ToolbarShortcutViewHolder(view, mIsTablet, mListener);
        }

        if (viewType == R.layout.appearance_customizer_menu) {
            return new MenuViewHolder(view, mListener);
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
        } else if (holder instanceof ToolbarShortcutViewHolder toolbarShortcutViewHolder) {
            toolbarShortcutViewHolder.bind(
                    mToolbarShortcutEnabled, mToolbarShortcut, mUnavailableToolbarShortcuts);
        } else if (holder instanceof MenuViewHolder menuViewHolder) {
            menuViewHolder.bind(mMainMenuItems, mPageActions);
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

    /**
     * Lets a tap anywhere on the row toggle its switch, which isn't focusable itself, so the row
     * announces itself as the switch.
     */
    private static void setUpSwitchRow(final View row, final CompoundButton toggle) {
        row.setOnClickListener(view -> toggle.toggle());
        row.setAccessibilityDelegate(
                new View.AccessibilityDelegate() {
                    @Override
                    public void onInitializeAccessibilityNodeInfo(
                            View host, AccessibilityNodeInfo info) {
                        super.onInitializeAccessibilityNodeInfo(host, info);
                        info.setClassName(Switch.class.getName());
                        info.setCheckable(true);
                        info.setChecked(toggle.isChecked());
                    }
                });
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
            setUpSwitchRow(mBottomToolbar, mBottomToolbarSwitch);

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
            final BraveRadioButtonWithDescriptionRight selected =
                    itemView.findViewById(
                            addressBarOnTop
                                    ? R.id.appearance_customizer_address_bar_top
                                    : R.id.appearance_customizer_address_bar_bottom);
            selected.setCheckedWithNoFocusChange(true);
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

    /** A toolbar shortcut the step offers, with its radio button and icon. */
    private static final class ToolbarShortcutOption {
        private final BraveRadioButtonWithDescriptionRight mButton;
        private final @AdaptiveToolbarButtonVariant int mVariant;
        private final @DrawableRes int mIcon;

        private ToolbarShortcutOption(
                final View page,
                final @IdRes int buttonId,
                final @AdaptiveToolbarButtonVariant int variant,
                final @DrawableRes int icon) {
            mButton = page.findViewById(buttonId);
            mVariant = variant;
            mIcon = icon;
            mButton.setIcon(icon);
            final ImageView iconView = mButton.findViewById(R.id.icon);
            iconView.setImageTintList(page.getContext().getColorStateList(R.color.icon_default));
        }
    }

    private static final class ToolbarShortcutViewHolder extends RecyclerView.ViewHolder {
        /** The icon's index among the preview layers, above the illustration at index 0. */
        private static final int PREVIEW_ICON_LAYER = 1;

        /** The Toolbar shortcut settings options, with their icons, in the same order. */
        private final List<ToolbarShortcutOption> mOptions;

        /** The default shortcut initially selected. */
        private final ToolbarShortcutOption mDefault;

        private final RadioButtonWithDescriptionLayout mOptionGroup;
        private final CompoundButton mSwitch;
        private final ImageView mPreview;
        private final AppearanceCustomizerListener mListener;

        private boolean mEnabled;
        private ToolbarShortcutOption mSelected;

        private ToolbarShortcutViewHolder(
                final View itemView,
                final boolean isTablet,
                final AppearanceCustomizerListener listener) {
            super(itemView);
            mListener = listener;

            itemView.findViewById(R.id.appearance_customizer_scroll).setClipToOutline(true);
            mPreview = itemView.findViewById(R.id.appearance_customizer_preview);

            final ToolbarShortcutOption newTab =
                    new ToolbarShortcutOption(
                            itemView,
                            R.id.appearance_customizer_toolbar_shortcut_new_tab,
                            AdaptiveToolbarButtonVariant.NEW_TAB,
                            R.drawable.new_tab_icon);
            final ToolbarShortcutOption share =
                    new ToolbarShortcutOption(
                            itemView,
                            R.id.appearance_customizer_toolbar_shortcut_share,
                            AdaptiveToolbarButtonVariant.SHARE,
                            R.drawable.ic_share_white_24dp);
            final ToolbarShortcutOption addToBookmarks =
                    new ToolbarShortcutOption(
                            itemView,
                            R.id.appearance_customizer_toolbar_shortcut_add_to_bookmarks,
                            AdaptiveToolbarButtonVariant.ADD_TO_BOOKMARKS,
                            R.drawable.ic_star_24dp);
            mOptions =
                    List.of(
                            newTab,
                            new ToolbarShortcutOption(
                                    itemView,
                                    R.id.appearance_customizer_toolbar_shortcut_bookmarks,
                                    AdaptiveToolbarButtonVariant.BOOKMARKS,
                                    R.drawable.ic_product_bookmarks),
                            new ToolbarShortcutOption(
                                    itemView,
                                    R.id.appearance_customizer_toolbar_shortcut_history,
                                    AdaptiveToolbarButtonVariant.HISTORY,
                                    R.drawable.ic_history),
                            new ToolbarShortcutOption(
                                    itemView,
                                    R.id.appearance_customizer_toolbar_shortcut_downloads,
                                    AdaptiveToolbarButtonVariant.DOWNLOADS,
                                    R.drawable.ic_download),
                            new ToolbarShortcutOption(
                                    itemView,
                                    R.id.appearance_customizer_toolbar_shortcut_leo,
                                    AdaptiveToolbarButtonVariant.LEO,
                                    R.drawable.ic_product_brave_leo),
                            new ToolbarShortcutOption(
                                    itemView,
                                    R.id.appearance_customizer_toolbar_shortcut_wallet,
                                    AdaptiveToolbarButtonVariant.WALLET,
                                    R.drawable.ic_product_brave_wallet),
                            share,
                            new ToolbarShortcutOption(
                                    itemView,
                                    R.id.appearance_customizer_toolbar_shortcut_voice_search,
                                    AdaptiveToolbarButtonVariant.VOICE,
                                    R.drawable.ic_mic_white_24dp),
                            new ToolbarShortcutOption(
                                    itemView,
                                    R.id.appearance_customizer_toolbar_shortcut_translate,
                                    AdaptiveToolbarButtonVariant.TRANSLATE,
                                    R.drawable.ic_translate),
                            addToBookmarks);
            // Same default as settings, Share on tablets, as their large windows show New tab in
            // the tab strip instead.
            mDefault = isTablet ? share : newTab;
            mSelected = mDefault;
            // Same as settings, these are labeled as shown only on small windows, as large windows
            // have them in the tab strip and the address bar.
            final String smallWindowsOnly =
                    itemView.getContext()
                            .getString(
                                    R.string
                                            .adaptive_toolbar_button_preference_based_on_window_width_description);
            newTab.mButton.setDescriptionText(smallWindowsOnly);
            addToBookmarks.mButton.setDescriptionText(smallWindowsOnly);

            mSwitch =
                    itemView.findViewById(R.id.appearance_customizer_show_toolbar_shortcut_switch);
            mSwitch.setOnCheckedChangeListener(
                    (button, isChecked) -> {
                        mEnabled = isChecked;
                        onChanged();
                    });
            setUpSwitchRow(
                    itemView.findViewById(R.id.appearance_customizer_show_toolbar_shortcut),
                    mSwitch);

            mOptionGroup =
                    itemView.findViewById(R.id.appearance_customizer_toolbar_shortcut_options);
            mOptionGroup.setOnCheckedChangeListener(
                    (group, checkedId) -> {
                        for (final ToolbarShortcutOption option : mOptions) {
                            if (option.mButton.getId() == checkedId) {
                                select(option);
                                onChanged();
                                return;
                            }
                        }
                    });
        }

        private void bind(
                final boolean enabled,
                final @AdaptiveToolbarButtonVariant int shortcut,
                final Set<Integer> unavailable) {
            // Unavailable shortcuts fall back to the default one.
            ToolbarShortcutOption selected = mDefault;
            for (final ToolbarShortcutOption option : mOptions) {
                final boolean available = !unavailable.contains(option.mVariant);
                option.mButton.setVisibility(available ? View.VISIBLE : View.GONE);
                if (available && option.mVariant == shortcut) {
                    selected = option;
                }
            }
            // Checking a radio button from code doesn't notify the group listener.
            selected.mButton.setCheckedWithNoFocusChange(true);
            select(selected);

            mEnabled = enabled;
            if (mSwitch.isChecked() != enabled) {
                // The switch listener reports the change.
                mSwitch.setChecked(enabled);
            } else {
                onChanged();
            }

            // The list is shown from the top, also after a rotation, so it scrolls just enough to
            // show the selected option, even when disabled. Posted, as the option has no size
            // until the page is laid out.
            final View button = selected.mButton;
            button.post(
                    () ->
                            button.requestRectangleOnScreen(
                                    new Rect(0, 0, button.getWidth(), button.getHeight()), true));
        }

        private void select(final ToolbarShortcutOption option) {
            mSelected = option;
            updatePreview();
        }

        private void onChanged() {
            // Turning the shortcut off keeps the selected option, and its preview.
            mOptionGroup.setEnabled(mEnabled);
            mListener.onToolbarShortcutChanged(mEnabled, mSelected.mVariant);
        }

        /** Draws the selected icon on the highlighted button of the illustration. */
        @SuppressLint("RtlHardcoded")
        private void updatePreview() {
            final Context context = itemView.getContext();
            // Tinted like the other toolbar icons of the illustration, as some icons are white.
            final Drawable icon = getDrawable(context, mSelected.mIcon).mutate();
            icon.setTint(context.getColor(R.color.schemes_on_surface_variant));
            final LayerDrawable preview =
                    new LayerDrawable(
                            new Drawable[] {
                                getDrawable(context, R.drawable.toolbar_shortcut_illustration), icon
                            });
            // The icon dimens have the same qualifiers as the illustration, so they always match.
            final Resources resources = context.getResources();
            final int iconSize =
                    resources.getDimensionPixelSize(
                            R.dimen.appearance_customizer_toolbar_shortcut_icon_size);
            preview.setLayerSize(PREVIEW_ICON_LAYER, iconSize, iconSize);
            // Left rather than start, for both the gravity and the inset, as the illustration isn't
            // mirrored in RTL.
            preview.setLayerGravity(PREVIEW_ICON_LAYER, Gravity.LEFT | Gravity.TOP);
            preview.setLayerInsetLeft(
                    PREVIEW_ICON_LAYER,
                    resources.getDimensionPixelSize(
                            R.dimen.appearance_customizer_toolbar_shortcut_icon_left));
            preview.setLayerInsetTop(
                    PREVIEW_ICON_LAYER,
                    resources.getDimensionPixelSize(
                            R.dimen.appearance_customizer_toolbar_shortcut_icon_top));
            mPreview.setImageDrawable(preview);
        }

        private static Drawable getDrawable(final Context context, final @DrawableRes int id) {
            return assumeNonNull(AppCompatResources.getDrawable(context, id));
        }
    }

    private static final class MenuViewHolder extends RecyclerView.ViewHolder {
        private final ViewGroup mMainMenuItems;
        private final ViewGroup mPageActions;
        private final AppearanceCustomizerListener mListener;

        private MenuViewHolder(final View itemView, final AppearanceCustomizerListener listener) {
            super(itemView);
            mListener = listener;

            itemView.findViewById(R.id.appearance_customizer_scroll).setClipToOutline(true);
            mMainMenuItems = itemView.findViewById(R.id.appearance_customizer_main_menu_items);
            mPageActions = itemView.findViewById(R.id.appearance_customizer_page_actions);
        }

        private void bind(
                final List<MenuItemData> mainMenuItems, final List<MenuItemData> pageActions) {
            addRows(mMainMenuItems, mainMenuItems);
            addRows(mPageActions, pageActions);
        }

        /** Adds a row per item, made by icon, title and switch. */
        private void addRows(final ViewGroup list, final List<MenuItemData> items) {
            list.removeAllViews();
            final Context context = list.getContext();
            final LayoutInflater inflater = LayoutInflater.from(context);
            for (final MenuItemData item : items) {
                final View row =
                        inflater.inflate(R.layout.appearance_customizer_menu_item, list, false);

                final ImageView icon = row.findViewById(R.id.appearance_customizer_menu_item_icon);
                icon.setImageResource(CustomizeBraveMenu.getDrawableResFromMenuItemId(item.id));
                icon.setImageTintList(context.getColorStateList(R.color.icon_default));

                final TextView title = row.findViewById(R.id.appearance_customizer_menu_item_title);
                title.setText(item.title);

                final CompoundButton toggle =
                        row.findViewById(R.id.appearance_customizer_menu_item_switch);
                toggle.setChecked(item.checked);
                toggle.setOnCheckedChangeListener(
                        (button, isChecked) ->
                                mListener.onMenuItemVisibilityChanged(item.id, isChecked));
                setUpSwitchRow(row, toggle);

                list.addView(row);
            }
        }
    }

    private static final class ThemeViewHolder extends RecyclerView.ViewHolder {
        private ThemeViewHolder(final View itemView) {
            super(itemView);
        }
    }
}
