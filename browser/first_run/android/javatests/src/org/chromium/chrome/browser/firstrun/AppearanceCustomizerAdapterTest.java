/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.firstrun;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;
import static org.robolectric.Shadows.shadowOf;

import android.graphics.Rect;
import android.graphics.drawable.LayerDrawable;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.CompoundButton;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.Switch;
import android.widget.TextView;

import androidx.recyclerview.widget.RecyclerView;
import androidx.test.core.app.ApplicationProvider;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.brave.browser.customize_menu.MenuItemData;
import org.chromium.brave.browser.firstrun.R;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonVariant;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescription;

import java.util.List;
import java.util.Set;

/** Unit tests for {@link AppearanceCustomizerAdapter}. */
// Read by CustomizeBraveMenu, for the menu step icons.
@DisableFeatures({
    BraveFeatureList.BRAVE_SHRED,
    BraveFeatureList.BRAVE_ANDROID_MERGE_INSTALL_PWA_AND_CREATE_SHORTCUT
})
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class AppearanceCustomizerAdapterTest {
    private static final int ADDRESS_BAR = 0;
    private static final int TOOLBAR_SHORTCUT = 1;
    private static final int MENU = 2;
    private static final int THEME = 3;
    private static final int TOTAL_STEPS = 4;

    /** The steps built by the activity when the address bar step isn't skipped. */
    private static final List<Integer> STEPS =
            List.of(
                    R.layout.appearance_customizer_address_bar,
                    R.layout.appearance_customizer_toolbar_shortcut,
                    R.layout.appearance_customizer_menu,
                    R.layout.appearance_customizer_theme);

    /** Some of the menu step items, with Downloads hidden from the menu. */
    private static final List<MenuItemData> MAIN_MENU_ITEMS =
            List.of(
                    new MenuItemData(R.id.new_tab_menu_id, "New tab", true),
                    new MenuItemData(R.id.downloads_menu_id, "Downloads", false));

    private static final List<MenuItemData> PAGE_ACTIONS =
            List.of(new MenuItemData(R.id.find_in_page_id, "Find in page", true));

    private ViewGroup mParent;
    private AppearanceCustomizerAdapter mAdapter;

    /** The latest choices reported to the host. */
    private boolean mAddressBarOnTop;

    private boolean mBottomToolbarEnabled;

    private int mChangeCount;

    private boolean mToolbarShortcutEnabled;

    private @AdaptiveToolbarButtonVariant int mToolbarShortcut;

    private int mMenuItemId;

    private boolean mMenuItemVisible;

    @Before
    public void setUp() {
        ContextThemeWrapper themedContext =
                new ContextThemeWrapper(
                        ApplicationProvider.getApplicationContext(),
                        R.style.Theme_Brave_WelcomeOnboarding);
        mParent = new FrameLayout(themedContext);
        mAdapter = createAdapter();
    }

    @Test
    public void testItemCountAndViewTypes() {
        assertEquals(TOTAL_STEPS, mAdapter.getItemCount());
        assertEquals(
                R.layout.appearance_customizer_address_bar, mAdapter.getItemViewType(ADDRESS_BAR));
        assertEquals(
                R.layout.appearance_customizer_toolbar_shortcut,
                mAdapter.getItemViewType(TOOLBAR_SHORTCUT));
        assertEquals(R.layout.appearance_customizer_menu, mAdapter.getItemViewType(MENU));
        assertEquals(R.layout.appearance_customizer_theme, mAdapter.getItemViewType(THEME));
    }

    @Test
    public void testCreatesEveryStep() {
        for (int position = 0; position < TOTAL_STEPS; position++) {
            RecyclerView.ViewHolder holder =
                    mAdapter.onCreateViewHolder(mParent, mAdapter.getItemViewType(position));
            assertNotNull(holder.itemView.findViewById(R.id.appearance_customizer_preview));
        }
    }

    @Test
    public void testBottomToolbarFollowsAddressBarPosition() {
        final View page = createAddressBarPage(mAdapter);
        final RadioButtonWithDescription bottom =
                page.findViewById(R.id.appearance_customizer_address_bar_bottom);
        final RadioButtonWithDescription top =
                page.findViewById(R.id.appearance_customizer_address_bar_top);
        final View bottomToolbarRow = page.findViewById(R.id.appearance_customizer_bottom_toolbar);
        final CompoundButton bottomToolbar =
                page.findViewById(R.id.appearance_customizer_bottom_toolbar_switch);

        // Starts on the bottom address bar, which can't be combined with the bottom toolbar.
        assertTrue(bottom.isChecked());
        assertFalse(bottomToolbarRow.isEnabled());
        assertFalse(bottomToolbar.isEnabled());
        assertFalse(bottomToolbar.isChecked());

        // Moving the address bar to the top shows the bottom toolbar choice, on here.
        top.performClick();
        assertTrue(bottomToolbarRow.isEnabled());
        assertTrue(bottomToolbar.isEnabled());
        assertTrue(bottomToolbar.isChecked());

        // Tapping anywhere on the row toggles the switch.
        bottomToolbarRow.performClick();
        assertFalse(bottomToolbar.isChecked());

        // Moving the address bar to the bottom turns the switch off and disables it.
        bottom.performClick();
        assertFalse(bottomToolbarRow.isEnabled());
        assertFalse(bottomToolbar.isEnabled());
        assertFalse(bottomToolbar.isChecked());

        // Moving it back to the top restores the previous choice.
        top.performClick();
        assertTrue(bottomToolbar.isEnabled());
        assertFalse(bottomToolbar.isChecked());
    }

    @Test
    public void testStartsOnCurrentTopPosition() {
        final View page =
                createAddressBarPage(/* addressBarOnTop= */ true, /* bottomToolbarEnabled= */ true);
        final RadioButtonWithDescription bottom =
                page.findViewById(R.id.appearance_customizer_address_bar_bottom);
        final RadioButtonWithDescription top =
                page.findViewById(R.id.appearance_customizer_address_bar_top);
        final CompoundButton bottomToolbar =
                page.findViewById(R.id.appearance_customizer_bottom_toolbar_switch);
        final ImageView preview = page.findViewById(R.id.appearance_customizer_preview);

        assertTrue(top.isChecked());
        assertFalse(bottom.isChecked());
        assertTrue(bottomToolbar.isEnabled());
        assertTrue(bottomToolbar.isChecked());
        assertEquals(
                R.drawable.top_toolbar_illustration,
                shadowOf(preview.getDrawable()).getCreatedFromResId());
    }

    @Test
    public void testStartsWithCurrentBottomToolbarOff() {
        final View page =
                createAddressBarPage(
                        /* addressBarOnTop= */ true, /* bottomToolbarEnabled= */ false);
        final CompoundButton bottomToolbar =
                page.findViewById(R.id.appearance_customizer_bottom_toolbar_switch);
        final ImageView preview = page.findViewById(R.id.appearance_customizer_preview);

        assertTrue(bottomToolbar.isEnabled());
        assertFalse(bottomToolbar.isChecked());
        assertEquals(
                R.drawable.top_toolbar_without_bottom_bar_illustration,
                shadowOf(preview.getDrawable()).getCreatedFromResId());

        // The bottom address bar keeps the choice for when the address bar moves to the top.
        final View bottomPage =
                createAddressBarPage(
                        /* addressBarOnTop= */ false, /* bottomToolbarEnabled= */ false);
        bottomPage.findViewById(R.id.appearance_customizer_address_bar_top).performClick();
        assertFalse(
                ((CompoundButton)
                                bottomPage.findViewById(
                                        R.id.appearance_customizer_bottom_toolbar_switch))
                        .isChecked());
    }

    @Test
    public void testReportsChoicesToHost() {
        final View page = createAddressBarPage(mAdapter);

        page.findViewById(R.id.appearance_customizer_address_bar_top).performClick();
        page.findViewById(R.id.appearance_customizer_bottom_toolbar).performClick();
        assertTrue(mAddressBarOnTop);
        assertFalse(mBottomToolbarEnabled);

        // The bottom address bar doesn't change the bottom toolbar choice.
        page.findViewById(R.id.appearance_customizer_address_bar_bottom).performClick();
        assertFalse(mAddressBarOnTop);
        assertFalse(mBottomToolbarEnabled);
    }

    @Test
    public void testReportsEachChangeOnce() {
        final View page = createAddressBarPage(mAdapter);
        mChangeCount = 0;

        // Moving to the top also turns the switch on.
        page.findViewById(R.id.appearance_customizer_address_bar_top).performClick();
        assertEquals(1, mChangeCount);

        page.findViewById(R.id.appearance_customizer_bottom_toolbar).performClick();
        assertEquals(2, mChangeCount);
    }

    @Test
    public void testBottomToolbarRowAnnouncesSwitchState() {
        final View page =
                createAddressBarPage(/* addressBarOnTop= */ true, /* bottomToolbarEnabled= */ true);
        final View bottomToolbarRow = page.findViewById(R.id.appearance_customizer_bottom_toolbar);

        AccessibilityNodeInfo info = bottomToolbarRow.createAccessibilityNodeInfo();
        assertEquals(Switch.class.getName(), info.getClassName().toString());
        assertTrue(info.isCheckable());
        assertTrue(info.isChecked());

        bottomToolbarRow.performClick();
        info = bottomToolbarRow.createAccessibilityNodeInfo();
        assertFalse(info.isChecked());
    }

    @Test
    public void testPreviewFollowsSelectedOptions() {
        final View page = createAddressBarPage(mAdapter);
        final ImageView preview = page.findViewById(R.id.appearance_customizer_preview);
        final View top = page.findViewById(R.id.appearance_customizer_address_bar_top);
        final View bottom = page.findViewById(R.id.appearance_customizer_address_bar_bottom);
        final View bottomToolbarRow = page.findViewById(R.id.appearance_customizer_bottom_toolbar);

        assertEquals(
                R.drawable.bottom_toolbar_illustration,
                shadowOf(preview.getDrawable()).getCreatedFromResId());

        top.performClick();
        assertEquals(
                R.drawable.top_toolbar_illustration,
                shadowOf(preview.getDrawable()).getCreatedFromResId());

        bottomToolbarRow.performClick();
        assertEquals(
                R.drawable.top_toolbar_without_bottom_bar_illustration,
                shadowOf(preview.getDrawable()).getCreatedFromResId());

        bottom.performClick();
        assertEquals(
                R.drawable.bottom_toolbar_illustration,
                shadowOf(preview.getDrawable()).getCreatedFromResId());
    }

    @Test
    public void testToolbarShortcutStartsOnCurrentSettings() {
        final View page =
                createToolbarShortcutPage(
                        /* enabled= */ true, AdaptiveToolbarButtonVariant.BOOKMARKS);
        final RadioButtonWithDescription bookmarks =
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_bookmarks);
        final CompoundButton toggle =
                page.findViewById(R.id.appearance_customizer_show_toolbar_shortcut_switch);

        assertTrue(bookmarks.isChecked());
        assertTrue(bookmarks.isEnabled());
        assertTrue(toggle.isChecked());
        assertEquals(R.drawable.ic_product_bookmarks, getPreviewIcon(page));
        assertTrue(mToolbarShortcutEnabled);
        assertEquals(AdaptiveToolbarButtonVariant.BOOKMARKS, mToolbarShortcut);
    }

    @Test
    public void testToolbarShortcutPreviewFollowsSelection() {
        final View page =
                createToolbarShortcutPage(
                        /* enabled= */ true, AdaptiveToolbarButtonVariant.NEW_TAB);
        assertEquals(R.drawable.new_tab_icon, getPreviewIcon(page));

        page.findViewById(R.id.appearance_customizer_toolbar_shortcut_history).performClick();
        assertEquals(R.drawable.ic_history, getPreviewIcon(page));
        assertEquals(AdaptiveToolbarButtonVariant.HISTORY, mToolbarShortcut);

        page.findViewById(R.id.appearance_customizer_toolbar_shortcut_share).performClick();
        assertEquals(R.drawable.ic_share_white_24dp, getPreviewIcon(page));
        assertEquals(AdaptiveToolbarButtonVariant.SHARE, mToolbarShortcut);
    }

    @Test
    public void testToolbarShortcutPreviewIconStaysLeftInRtl() {
        final View page =
                createToolbarShortcutPage(
                        /* enabled= */ true, AdaptiveToolbarButtonVariant.NEW_TAB);
        final ImageView preview = page.findViewById(R.id.appearance_customizer_preview);
        final LayerDrawable layers = (LayerDrawable) preview.getDrawable();
        final float density = page.getResources().getDisplayMetrics().density;

        // The illustration, 160x280dp, isn't mirrored in RTL, so the icon keeps its left edge.
        layers.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        layers.setBounds(0, 0, Math.round(160 * density), Math.round(280 * density));
        assertEquals(Math.round(91 * density), layers.getDrawable(1).getBounds().left);
    }

    @Test
    @Config(qualifiers = "sw600dp")
    public void testToolbarShortcutPreviewOnTablets() {
        final View page =
                createToolbarShortcutPage(
                        /* enabled= */ true, AdaptiveToolbarButtonVariant.NEW_TAB);
        final ImageView preview = page.findViewById(R.id.appearance_customizer_preview);
        final LayerDrawable layers = (LayerDrawable) preview.getDrawable();
        final float density = page.getResources().getDisplayMetrics().density;

        // The tablet illustration, 435x248dp, has its highlight circle at x=372 and y=57.
        assertEquals(Math.round(435 * density), layers.getDrawable(0).getIntrinsicWidth());
        layers.setBounds(0, 0, Math.round(435 * density), Math.round(248 * density));
        final Rect icon = layers.getDrawable(1).getBounds();
        assertEquals(Math.round(366 * density), icon.left);
        assertEquals(Math.round(51 * density), icon.top);
    }

    @Test
    public void testToolbarShortcutSwitchDisablesOptions() {
        final View page =
                createToolbarShortcutPage(
                        /* enabled= */ true, AdaptiveToolbarButtonVariant.DOWNLOADS);
        final View row = page.findViewById(R.id.appearance_customizer_show_toolbar_shortcut);
        final RadioButtonWithDescription downloads =
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_downloads);

        // Tapping anywhere on the row toggles the switch, which greys the options out and keeps
        // the selected one in the preview.
        row.performClick();
        assertFalse(mToolbarShortcutEnabled);
        assertEquals(AdaptiveToolbarButtonVariant.DOWNLOADS, mToolbarShortcut);
        assertFalse(downloads.isEnabled());
        assertTrue(downloads.isChecked());
        assertEquals(R.drawable.ic_download, getPreviewIcon(page));

        row.performClick();
        assertTrue(mToolbarShortcutEnabled);
        assertTrue(downloads.isEnabled());
    }

    @Test
    public void testToolbarShortcutStartsDisabled() {
        final View page =
                createToolbarShortcutPage(/* enabled= */ false, AdaptiveToolbarButtonVariant.LEO);
        final RadioButtonWithDescription leo =
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_leo);

        assertFalse(
                ((CompoundButton)
                                page.findViewById(
                                        R.id.appearance_customizer_show_toolbar_shortcut_switch))
                        .isChecked());
        assertTrue(leo.isChecked());
        assertFalse(leo.isEnabled());
        assertEquals(R.drawable.ic_product_brave_leo, getPreviewIcon(page));
    }

    @Test
    public void testToolbarShortcutRowAnnouncesSwitchState() {
        final View page =
                createToolbarShortcutPage(
                        /* enabled= */ true, AdaptiveToolbarButtonVariant.NEW_TAB);
        final View row = page.findViewById(R.id.appearance_customizer_show_toolbar_shortcut);

        AccessibilityNodeInfo info = row.createAccessibilityNodeInfo();
        assertEquals(Switch.class.getName(), info.getClassName().toString());
        assertTrue(info.isChecked());

        row.performClick();
        info = row.createAccessibilityNodeInfo();
        assertFalse(info.isChecked());
    }

    @Test
    public void testUnavailableToolbarShortcutsAreHidden() {
        final View page =
                createToolbarShortcutPage(
                        createAdapter(
                                /* isTablet= */ false,
                                Set.of(
                                        AdaptiveToolbarButtonVariant.LEO,
                                        AdaptiveToolbarButtonVariant.VOICE),
                                /* addressBarOnTop= */ true,
                                /* bottomToolbarEnabled= */ true,
                                /* toolbarShortcutEnabled= */ true,
                                AdaptiveToolbarButtonVariant.LEO));

        assertEquals(
                View.GONE,
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_leo).getVisibility());
        assertEquals(
                View.GONE,
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_voice_search)
                        .getVisibility());
        assertEquals(
                View.VISIBLE,
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_wallet)
                        .getVisibility());

        // The selected shortcut isn't available, so it falls back to New tab.
        assertTrue(
                ((RadioButtonWithDescription)
                                page.findViewById(
                                        R.id.appearance_customizer_toolbar_shortcut_new_tab))
                        .isChecked());
        assertEquals(AdaptiveToolbarButtonVariant.NEW_TAB, mToolbarShortcut);
        assertEquals(R.drawable.new_tab_icon, getPreviewIcon(page));
    }

    @Test
    public void testSmallWindowToolbarShortcutsOnPhones() {
        final View page =
                createToolbarShortcutPage(
                        /* enabled= */ true, AdaptiveToolbarButtonVariant.ADD_TO_BOOKMARKS);
        final RadioButtonWithDescription newTab =
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_new_tab);
        final RadioButtonWithDescription addToBookmarks =
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_add_to_bookmarks);
        final String smallWindowsOnly = getSmallWindowsOnlyDescription(page);

        // Same as settings, they're enabled and labeled as shown only on small windows.
        assertTrue(newTab.isEnabled());
        assertEquals(smallWindowsOnly, newTab.getDescriptionText().toString());
        assertTrue(addToBookmarks.isEnabled());
        assertTrue(addToBookmarks.isChecked());
        assertEquals(smallWindowsOnly, addToBookmarks.getDescriptionText().toString());
        assertEquals(AdaptiveToolbarButtonVariant.ADD_TO_BOOKMARKS, mToolbarShortcut);
    }

    @Test
    public void testSmallWindowToolbarShortcutsOnTablets() {
        final View page =
                createToolbarShortcutPage(
                        createAdapter(
                                /* isTablet= */ true,
                                /* unavailableToolbarShortcuts= */ Set.of(),
                                /* addressBarOnTop= */ true,
                                /* bottomToolbarEnabled= */ true,
                                /* toolbarShortcutEnabled= */ true,
                                AdaptiveToolbarButtonVariant.NEW_TAB));
        final RadioButtonWithDescription newTab =
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_new_tab);
        final RadioButtonWithDescription addToBookmarks =
                page.findViewById(R.id.appearance_customizer_toolbar_shortcut_add_to_bookmarks);
        final String smallWindowsOnly = getSmallWindowsOnlyDescription(page);

        // Same as settings, tablets can choose them too, for their small windows.
        assertTrue(newTab.isEnabled());
        assertTrue(newTab.isChecked());
        assertEquals(smallWindowsOnly, newTab.getDescriptionText().toString());
        assertTrue(addToBookmarks.isEnabled());
        assertEquals(smallWindowsOnly, addToBookmarks.getDescriptionText().toString());
        assertEquals(AdaptiveToolbarButtonVariant.NEW_TAB, mToolbarShortcut);
    }

    @Test
    public void testUnavailableToolbarShortcutOnTabletsFallsBackToShare() {
        final View page =
                createToolbarShortcutPage(
                        createAdapter(
                                /* isTablet= */ true,
                                Set.of(AdaptiveToolbarButtonVariant.LEO),
                                /* addressBarOnTop= */ true,
                                /* bottomToolbarEnabled= */ true,
                                /* toolbarShortcutEnabled= */ true,
                                AdaptiveToolbarButtonVariant.LEO));

        // Share is the settings default on tablets.
        assertTrue(
                ((RadioButtonWithDescription)
                                page.findViewById(
                                        R.id.appearance_customizer_toolbar_shortcut_share))
                        .isChecked());
        assertEquals(AdaptiveToolbarButtonVariant.SHARE, mToolbarShortcut);
    }

    @Test
    public void testMenuStepShowsSettingsItems() {
        final View page = createMenuPage();
        final ViewGroup mainMenu = page.findViewById(R.id.appearance_customizer_main_menu_items);
        final ViewGroup pageActions = page.findViewById(R.id.appearance_customizer_page_actions);

        assertEquals(MAIN_MENU_ITEMS.size(), mainMenu.getChildCount());
        for (int i = 0; i < MAIN_MENU_ITEMS.size(); i++) {
            assertMenuItemRow(mainMenu.getChildAt(i), MAIN_MENU_ITEMS.get(i));
        }
        assertEquals(PAGE_ACTIONS.size(), pageActions.getChildCount());
        assertMenuItemRow(pageActions.getChildAt(0), PAGE_ACTIONS.get(0));
    }

    @Test
    public void testMenuStepReportsSwitchedItems() {
        final View page = createMenuPage();
        final View downloadsRow =
                ((ViewGroup) page.findViewById(R.id.appearance_customizer_main_menu_items))
                        .getChildAt(1);
        final CompoundButton downloads =
                downloadsRow.findViewById(R.id.appearance_customizer_menu_item_switch);

        // Tapping anywhere on the row toggles the switch, and the row announces itself as it.
        downloadsRow.performClick();
        assertTrue(downloads.isChecked());
        assertEquals(R.id.downloads_menu_id, mMenuItemId);
        assertTrue(mMenuItemVisible);
        AccessibilityNodeInfo info = downloadsRow.createAccessibilityNodeInfo();
        assertEquals(Switch.class.getName(), info.getClassName().toString());
        assertTrue(info.isChecked());

        downloadsRow.performClick();
        assertFalse(downloads.isChecked());
        assertFalse(mMenuItemVisible);
    }

    @Test
    public void testToolbarShortcutOutsideSettingsFallsBackToNewTab() {
        // Brave has no Auto option, like its Toolbar shortcut settings.
        final View page =
                createToolbarShortcutPage(/* enabled= */ true, AdaptiveToolbarButtonVariant.AUTO);

        assertTrue(
                ((RadioButtonWithDescription)
                                page.findViewById(
                                        R.id.appearance_customizer_toolbar_shortcut_new_tab))
                        .isChecked());
        assertEquals(AdaptiveToolbarButtonVariant.NEW_TAB, mToolbarShortcut);
    }

    private AppearanceCustomizerAdapter createAdapter() {
        return createAdapter(/* addressBarOnTop= */ false, /* bottomToolbarEnabled= */ true);
    }

    private AppearanceCustomizerAdapter createAdapter(
            final boolean addressBarOnTop, final boolean bottomToolbarEnabled) {
        return createAdapter(
                addressBarOnTop,
                bottomToolbarEnabled,
                /* toolbarShortcutEnabled= */ true,
                AdaptiveToolbarButtonVariant.NEW_TAB);
    }

    private AppearanceCustomizerAdapter createAdapter(
            final boolean addressBarOnTop,
            final boolean bottomToolbarEnabled,
            final boolean toolbarShortcutEnabled,
            final @AdaptiveToolbarButtonVariant int toolbarShortcut) {
        return createAdapter(
                /* isTablet= */ false,
                /* unavailableToolbarShortcuts= */ Set.of(),
                addressBarOnTop,
                bottomToolbarEnabled,
                toolbarShortcutEnabled,
                toolbarShortcut);
    }

    private AppearanceCustomizerAdapter createAdapter(
            final boolean isTablet,
            final Set<Integer> unavailableToolbarShortcuts,
            final boolean addressBarOnTop,
            final boolean bottomToolbarEnabled,
            final boolean toolbarShortcutEnabled,
            final @AdaptiveToolbarButtonVariant int toolbarShortcut) {
        return new AppearanceCustomizerAdapter(
                STEPS,
                isTablet,
                unavailableToolbarShortcuts,
                addressBarOnTop,
                bottomToolbarEnabled,
                toolbarShortcutEnabled,
                toolbarShortcut,
                MAIN_MENU_ITEMS,
                PAGE_ACTIONS,
                new AppearanceCustomizerAdapter.AppearanceCustomizerListener() {
                    @Override
                    public void onAddressBarChanged(final boolean onTop, final boolean enabled) {
                        mAddressBarOnTop = onTop;
                        mBottomToolbarEnabled = enabled;
                        mChangeCount++;
                    }

                    @Override
                    public void onToolbarShortcutChanged(
                            final boolean enabled,
                            final @AdaptiveToolbarButtonVariant int shortcut) {
                        mToolbarShortcutEnabled = enabled;
                        mToolbarShortcut = shortcut;
                    }

                    @Override
                    public void onMenuItemVisibilityChanged(
                            final int menuItemId, final boolean visible) {
                        mMenuItemId = menuItemId;
                        mMenuItemVisible = visible;
                    }
                });
    }

    /** Returns the menu page, showing {@link #MAIN_MENU_ITEMS} and {@link #PAGE_ACTIONS}. */
    private View createMenuPage() {
        final RecyclerView.ViewHolder holder =
                mAdapter.onCreateViewHolder(mParent, R.layout.appearance_customizer_menu);
        mAdapter.onBindViewHolder(holder, MENU);
        return holder.itemView;
    }

    /** Asserts that the row shows the item's title, icon, and visibility in the menu. */
    private static void assertMenuItemRow(final View row, final MenuItemData item) {
        assertEquals(
                item.title,
                ((TextView) row.findViewById(R.id.appearance_customizer_menu_item_title))
                        .getText()
                        .toString());
        assertNotNull(
                ((ImageView) row.findViewById(R.id.appearance_customizer_menu_item_icon))
                        .getDrawable());
        assertEquals(
                item.checked,
                ((CompoundButton) row.findViewById(R.id.appearance_customizer_menu_item_switch))
                        .isChecked());
    }

    /** Returns the toolbar shortcut page showing the given choices. */
    private View createToolbarShortcutPage(
            final boolean enabled, final @AdaptiveToolbarButtonVariant int shortcut) {
        return createToolbarShortcutPage(
                createAdapter(
                        /* addressBarOnTop= */ true,
                        /* bottomToolbarEnabled= */ true,
                        enabled,
                        shortcut));
    }

    private View createToolbarShortcutPage(final AppearanceCustomizerAdapter adapter) {
        final RecyclerView.ViewHolder holder =
                adapter.onCreateViewHolder(
                        mParent, R.layout.appearance_customizer_toolbar_shortcut);
        adapter.onBindViewHolder(holder, TOOLBAR_SHORTCUT);
        return holder.itemView;
    }

    /** Returns the label of the toolbar shortcuts shown only on small windows. */
    private static String getSmallWindowsOnlyDescription(final View page) {
        return page.getContext()
                .getString(
                        R.string
                                .adaptive_toolbar_button_preference_based_on_window_width_description);
    }

    /** Returns the icon drawn on the toolbar shortcut preview. */
    private static int getPreviewIcon(final View page) {
        final ImageView preview = page.findViewById(R.id.appearance_customizer_preview);
        final LayerDrawable layers = (LayerDrawable) preview.getDrawable();
        assertEquals(
                R.drawable.toolbar_shortcut_illustration,
                shadowOf(layers.getDrawable(0)).getCreatedFromResId());
        return shadowOf(layers.getDrawable(1)).getCreatedFromResId();
    }

    /** Returns the address bar page showing the given choices. */
    private View createAddressBarPage(
            final boolean addressBarOnTop, final boolean bottomToolbarEnabled) {
        return createAddressBarPage(createAdapter(addressBarOnTop, bottomToolbarEnabled));
    }

    private View createAddressBarPage(final AppearanceCustomizerAdapter adapter) {
        final RecyclerView.ViewHolder holder =
                adapter.onCreateViewHolder(mParent, R.layout.appearance_customizer_address_bar);
        adapter.onBindViewHolder(holder, ADDRESS_BAR);
        return holder.itemView;
    }
}
