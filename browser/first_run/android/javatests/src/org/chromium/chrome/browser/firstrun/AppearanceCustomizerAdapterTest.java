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

import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.CompoundButton;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.Switch;

import androidx.recyclerview.widget.RecyclerView;
import androidx.test.core.app.ApplicationProvider;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.brave.browser.firstrun.R;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescription;

/** Unit tests for {@link AppearanceCustomizerAdapter}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class AppearanceCustomizerAdapterTest {
    private static final int ADDRESS_BAR = 0;
    private static final int TOOLBAR_SHORTCUT = 1;
    private static final int MENU = 2;
    private static final int THEME = 3;
    private static final int TOTAL_STEPS = 4;

    private ViewGroup mParent;
    private AppearanceCustomizerAdapter mAdapter;

    /** The latest choices reported to the host. */
    private boolean mAddressBarOnTop;
    private boolean mBottomToolbarEnabled;

    private int mChangeCount;

    @Before
    public void setUp() {
        ContextThemeWrapper themedContext =
                new ContextThemeWrapper(
                        ApplicationProvider.getApplicationContext(),
                        R.style.Theme_Brave_WelcomeOnboarding);
        mParent = new FrameLayout(themedContext);
        mAdapter = createAdapter(/* skipAddressBar= */ false);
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
    public void testSkipAddressBar() {
        final AppearanceCustomizerAdapter adapter = createAdapter(/* skipAddressBar= */ true);
        assertEquals(TOTAL_STEPS - 1, adapter.getItemCount());
        assertEquals(R.layout.appearance_customizer_toolbar_shortcut, adapter.getItemViewType(0));
        assertEquals(R.string.appearance_customizer_next_menu, adapter.getButtonText(0));
        assertEquals(R.layout.appearance_customizer_theme, adapter.getItemViewType(2));
        assertEquals(R.string.appearance_customizer_finish, adapter.getButtonText(2));
    }

    @Test
    public void testButtonText() {
        assertEquals(
                R.string.appearance_customizer_next_toolbar_shortcut,
                mAdapter.getButtonText(ADDRESS_BAR));
        assertEquals(
                R.string.appearance_customizer_next_menu, mAdapter.getButtonText(TOOLBAR_SHORTCUT));
        assertEquals(R.string.appearance_customizer_next_theme, mAdapter.getButtonText(MENU));
        assertEquals(R.string.appearance_customizer_finish, mAdapter.getButtonText(THEME));
    }

    @Test
    public void testStepPosition() {
        assertEquals(
                ADDRESS_BAR, mAdapter.getStepPosition(R.layout.appearance_customizer_address_bar));
        assertEquals(THEME, mAdapter.getStepPosition(R.layout.appearance_customizer_theme));

        // Without the address bar step, the other steps move up and it maps to the first one.
        final AppearanceCustomizerAdapter adapter = createAdapter(/* skipAddressBar= */ true);
        assertEquals(0, adapter.getStepPosition(R.layout.appearance_customizer_address_bar));
        assertEquals(THEME - 1, adapter.getStepPosition(R.layout.appearance_customizer_theme));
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
                createAddressBarPage(
                        /* addressBarOnTop= */ true, /* bottomToolbarEnabled= */ true);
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
                createAddressBarPage(
                        /* addressBarOnTop= */ true, /* bottomToolbarEnabled= */ true);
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

    private AppearanceCustomizerAdapter createAdapter(final boolean skipAddressBar) {
        return createAdapter(
                skipAddressBar, /* addressBarOnTop= */ false, /* bottomToolbarEnabled= */ true);
    }

    private AppearanceCustomizerAdapter createAdapter(
            final boolean skipAddressBar,
            final boolean addressBarOnTop,
            final boolean bottomToolbarEnabled) {
        return new AppearanceCustomizerAdapter(
                skipAddressBar,
                addressBarOnTop,
                bottomToolbarEnabled,
                (onTop, enabled) -> {
                    mAddressBarOnTop = onTop;
                    mBottomToolbarEnabled = enabled;
                    mChangeCount++;
                });
    }

    /** Returns the address bar page showing the given choices. */
    private View createAddressBarPage(
            final boolean addressBarOnTop, final boolean bottomToolbarEnabled) {
        return createAddressBarPage(
                createAdapter(/* skipAddressBar= */ false, addressBarOnTop, bottomToolbarEnabled));
    }

    private View createAddressBarPage(final AppearanceCustomizerAdapter adapter) {
        final RecyclerView.ViewHolder holder =
                adapter.onCreateViewHolder(mParent, R.layout.appearance_customizer_address_bar);
        adapter.onBindViewHolder(holder, ADDRESS_BAR);
        return holder.itemView;
    }
}
