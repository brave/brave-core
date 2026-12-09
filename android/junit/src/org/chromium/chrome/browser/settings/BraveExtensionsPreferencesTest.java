/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.graphics.Bitmap;
import android.graphics.Rect;
import android.graphics.drawable.BitmapDrawable;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentFactory;
import androidx.fragment.app.testing.FragmentScenario;
import androidx.lifecycle.Lifecycle;
import androidx.preference.PreferenceCategory;
import androidx.recyclerview.widget.RecyclerView;

import com.google.android.material.materialswitch.MaterialSwitch;

import org.jni_zero.JniUniquePtr;
import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowLooper;

import org.chromium.base.Callback;
import org.chromium.base.supplier.OneshotSupplierImpl;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.brave.browser.extensions.ExtensionsSettingsBridge.ExtensionInfo;
import org.chromium.brave.browser.extensions.ExtensionsSettingsBridge.NativeExtensionsSettingsBridge;
import org.chromium.brave.browser.extensions.ExtensionsSettingsBridge.Natives;
import org.chromium.brave.browser.extensions.ExtensionsSettingsBridgeJni;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveRewardsNativeWorker;
import org.chromium.chrome.browser.BraveRewardsNativeWorkerJni;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.ui.base.WindowAndroid;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;

/** Unit tests for {@link BraveExtensionsPreferences}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveExtensionsPreferencesTest {
    private static final String SHAZAM_ID = "shazam";
    private static final String DARK_READER_ID = "dark_reader";
    private static final String MANAGED_ID = "managed";
    private static final String OPTIONS_URL = "chrome-extension://shazam/options.html";

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private Profile mProfile;
    @Mock private Natives mNatives;
    @Mock private BraveRewardsNativeWorker.Natives mRewardsNatives;
    @Mock private JniUniquePtr<NativeExtensionsSettingsBridge> mNativePtr;
    @Mock private WindowAndroid mWindowAndroid;

    private final OneshotSupplierImpl<WindowAndroid> mWindowAndroidSupplier =
            new OneshotSupplierImpl<>();

    private @Nullable FragmentScenario<BraveExtensionsPreferences> mScenario;

    @Before
    public void setUp() {
        ExtensionsSettingsBridgeJni.setInstanceForTesting(mNatives);
        // Keeps BravePreferenceFragment.onResume() off the Rewards natives.
        BraveRewardsNativeWorkerJni.setInstanceForTesting(mRewardsNatives);
        when(mNatives.init(any(), any())).thenReturn(mNativePtr);
        setExtensions(
                createInfo(SHAZAM_ID, "Shazam", true, true, true, OPTIONS_URL, true),
                createInfo(DARK_READER_ID, "Dark Reader", false, true, false, null, true),
                createInfo(MANAGED_ID, "Managed", true, false, false, null, false));
    }

    @After
    public void tearDown() {
        // Destroys the fragment and with it the bridge.
        if (mScenario != null) mScenario.close();
    }

    @Test
    public void testListsExtensionsByName() {
        launch().onFragment(
                        fragment -> {
                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertEquals(3, rows.size());
                            assertEquals("Dark Reader", rows.get(0).getTitle().toString());
                            assertEquals("Managed", rows.get(1).getTitle().toString());
                            assertEquals("Shazam", rows.get(2).getTitle().toString());
                        });
    }

    @Test
    public void testSwitchesReflectState() {
        launch().onFragment(
                        fragment -> {
                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertFalse(rows.get(0).isChecked());
                            assertTrue(rows.get(0).isEnabled());
                            assertTrue(rows.get(1).isChecked());
                            assertFalse(rows.get(1).isEnabled());
                            assertTrue(rows.get(2).isChecked());
                        });
    }

    @Test
    public void testPinReflectsState() {
        launch().onFragment(
                        fragment -> {
                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertFalse(rows.get(0).isPinned());
                            assertFalse(rows.get(1).isPinned());
                            assertTrue(rows.get(2).isPinned());
                        });
    }

    @Test
    public void testToggleDisablesExtension() {
        when(mNatives.setEnabled(any(), eq(SHAZAM_ID), eq(false))).thenReturn(true);
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference shazam = getRows(fragment).get(2);

                            shazam.performClick();

                            verify(mNatives).setEnabled(mNativePtr, SHAZAM_ID, false);
                            assertFalse(shazam.isChecked());
                        });
    }

    @Test
    public void testRejectedToggleKeepsSwitch() {
        when(mNatives.setEnabled(any(), anyString(), anyBoolean())).thenReturn(false);
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference shazam = getRows(fragment).get(2);

                            shazam.performClick();

                            assertTrue(shazam.isChecked());
                        });
    }

    @Test
    public void testLockedRowIgnoresClick() {
        launch().onFragment(
                        fragment -> {
                            getRows(fragment).get(1).performClick();

                            verify(mNatives, never()).setEnabled(any(), anyString(), anyBoolean());
                        });
    }

    @Test
    public void testChangeUpdatesList() {
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference darkReader = getRows(fragment).get(0);
                            setExtensions(
                                    createInfo(
                                            DARK_READER_ID,
                                            "Dark Reader",
                                            true,
                                            true,
                                            true,
                                            null,
                                            true));

                            fragment.onExtensionsChanged();

                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertEquals(1, rows.size());
                            // Reused, so its icon isn't loaded again.
                            assertSame(darkReader, rows.get(0));
                            assertTrue(darkReader.isChecked());
                            assertTrue(darkReader.isPinned());
                            verify(mNatives).loadIcon(any(), eq(DARK_READER_ID), anyInt(), any());
                        });
    }

    @Test
    public void testLoadedIconReplacesPlaceholder() {
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference shazam = getRows(fragment).get(2);

                            captureIconCallback(SHAZAM_ID).onResult(createBitmap());

                            assertTrue(shazam.hasExtensionIcon());
                            assertTrue(shazam.getIcon() instanceof BitmapDrawable);
                        });
    }

    @Test
    public void testIconAfterDestroyIsDropped() {
        FragmentScenario<BraveExtensionsPreferences> scenario = launch();
        BraveExtensionPreference[] shazam = new BraveExtensionPreference[1];
        scenario.onFragment(fragment -> shazam[0] = getRows(fragment).get(2));
        Callback<@Nullable Bitmap> callback = captureIconCallback(SHAZAM_ID);

        scenario.moveToState(Lifecycle.State.DESTROYED);
        callback.onResult(createBitmap());

        assertFalse(shazam[0].hasExtensionIcon());
    }

    @Test
    public void testNoExtensionsHidesCategory() {
        setExtensions();
        launch().onFragment(fragment -> assertFalse(getCategory(fragment).isVisible()));
    }

    @Test
    public void testDestroyReleasesNative() {
        FragmentScenario<BraveExtensionsPreferences> scenario = launch();
        verify(mNativePtr, never()).destroy();

        scenario.moveToState(Lifecycle.State.DESTROYED);

        verify(mNativePtr).destroy();
    }

    @Test
    public void testMenuPinsExtension() {
        when(mNatives.setPinned(any(), anyString(), anyBoolean())).thenReturn(true);
        launch().onFragment(
                        fragment -> {
                            MaterialSwitch pin =
                                    (MaterialSwitch)
                                            getMenuView(
                                                    fragment, SHAZAM_ID, R.id.extension_menu_pin);
                            assertTrue(pin.isChecked());

                            clickRow(pin);

                            verify(mNatives).setPinned(mNativePtr, SHAZAM_ID, false);
                            assertFalse(pin.isChecked());
                        });
    }

    @Test
    public void testMenuRejectedPinKeepsSwitch() {
        when(mNatives.setPinned(any(), anyString(), anyBoolean())).thenReturn(false);
        launch().onFragment(
                        fragment -> {
                            MaterialSwitch pin =
                                    (MaterialSwitch)
                                            getMenuView(
                                                    fragment, SHAZAM_ID, R.id.extension_menu_pin);

                            clickRow(pin);

                            assertTrue(pin.isChecked());
                        });
    }

    @Test
    public void testMenuAllowsInPrivate() {
        when(mNatives.setIncognitoEnabled(any(), anyString(), anyBoolean())).thenReturn(true);
        launch().onFragment(
                        fragment -> {
                            MaterialSwitch allow =
                                    (MaterialSwitch)
                                            getMenuView(
                                                    fragment,
                                                    SHAZAM_ID,
                                                    R.id.extension_menu_allow_in_private);
                            assertFalse(allow.isChecked());

                            clickRow(allow);

                            verify(mNatives).setIncognitoEnabled(mNativePtr, SHAZAM_ID, true);
                            assertTrue(allow.isChecked());
                        });
    }

    @Test
    public void testMenuShowsWebPermissions() {
        launch().onFragment(
                        fragment -> {
                            getMenuView(fragment, SHAZAM_ID, R.id.extension_menu_web_permissions)
                                    .performClick();

                            verify(mNatives).showSiteSettings(mNativePtr, SHAZAM_ID);
                        });
    }

    @Test
    public void testMenuHidesMissingOptionsAndRemove() {
        launch().onFragment(
                        fragment -> {
                            assertEquals(
                                    View.VISIBLE,
                                    getMenuView(fragment, SHAZAM_ID, R.id.extension_menu_options)
                                            .getVisibility());
                            assertEquals(
                                    View.GONE,
                                    getMenuView(fragment, MANAGED_ID, R.id.extension_menu_options)
                                            .getVisibility());
                            assertEquals(
                                    View.GONE,
                                    getMenuView(fragment, MANAGED_ID, R.id.extension_menu_remove)
                                            .getVisibility());
                        });
    }

    @Test
    public void testRemoveConfirmsOverWindow() {
        mWindowAndroidSupplier.set(mWindowAndroid);
        launch().onFragment(
                        fragment -> {
                            getMenuView(fragment, SHAZAM_ID, R.id.extension_menu_remove)
                                    .performClick();

                            verify(mNatives).uninstall(mNativePtr, SHAZAM_ID, mWindowAndroid);
                        });
    }

    @Test
    public void testRemoveWithoutWindowDoesNothing() {
        launch().onFragment(
                        fragment -> {
                            getMenuView(fragment, SHAZAM_ID, R.id.extension_menu_remove)
                                    .performClick();

                            verify(mNatives, never()).uninstall(any(), anyString(), any());
                        });
    }

    @Test
    public void testRemovedExtensionClosesMenu() {
        launch().onFragment(
                        fragment -> {
                            getMenuView(fragment, SHAZAM_ID, R.id.extension_menu_pin);
                            assertNotNull(fragment.getMenu());
                            setExtensions();

                            fragment.onExtensionsChanged();

                            assertNull(fragment.getMenu());
                        });
    }

    @Test
    public void testMoreButtonIsWithinItsRow() {
        launch().onFragment(
                        fragment -> {
                            ShadowLooper.idleMainLooper();
                            View view =
                                    fragment.requireView().findViewById(R.id.extension_more_button);
                            assertNotNull(view);
                            assertTrue(view.getWidth() > 0);
                            assertEquals(((View) view.getParent()).getHeight(), view.getHeight());

                            // Otherwise part of the button toggles the row's switch.
                            while (!(view.getParent() instanceof RecyclerView)) {
                                View parent = (View) view.getParent();
                                assertTrue(view.getLeft() >= 0);
                                assertTrue(view.getRight() <= parent.getWidth());
                                assertTrue(view.getTop() >= 0);
                                assertTrue(view.getBottom() <= parent.getHeight());
                                view = parent;
                            }
                        });
    }

    @Test
    public void testTapInRowPaddingAboveMoreButtonOpensMenu() {
        launch().onFragment(
                        fragment -> {
                            ShadowLooper.idleMainLooper();
                            View moreButton =
                                    fragment.requireView().findViewById(R.id.extension_more_button);
                            ViewGroup row = (ViewGroup) moreButton.getParent();
                            while (!(row.getParent() instanceof RecyclerView)) {
                                row = (ViewGroup) row.getParent();
                            }
                            // As settings cards do, after the row is bound.
                            row.setPadding(row.getPaddingLeft(), 40, row.getPaddingRight(), 40);
                            row.measure(
                                    View.MeasureSpec.makeMeasureSpec(
                                            row.getWidth(), View.MeasureSpec.EXACTLY),
                                    View.MeasureSpec.makeMeasureSpec(
                                            0, View.MeasureSpec.UNSPECIFIED));
                            row.layout(
                                    row.getLeft(),
                                    row.getTop(),
                                    row.getRight(),
                                    row.getTop() + row.getMeasuredHeight());
                            Rect button =
                                    new Rect(0, 0, moreButton.getWidth(), moreButton.getHeight());
                            row.offsetDescendantRectToMyCoords(moreButton, button);
                            assertTrue(button.top > 0);

                            tap(row, button.centerX(), 1);

                            assertNotNull(fragment.getMenu());
                            verify(mNatives, never()).setEnabled(any(), anyString(), anyBoolean());
                        });
    }

    private static void tap(View view, float x, float y) {
        long time = SystemClock.uptimeMillis();
        MotionEvent down = MotionEvent.obtain(time, time, MotionEvent.ACTION_DOWN, x, y, 0);
        MotionEvent up = MotionEvent.obtain(time, time, MotionEvent.ACTION_UP, x, y, 0);
        view.dispatchTouchEvent(down);
        view.dispatchTouchEvent(up);
        down.recycle();
        up.recycle();
        ShadowLooper.idleMainLooper();
    }

    // Opens the extension's menu and returns its view with the id.
    private static View getMenuView(
            BraveExtensionsPreferences fragment, String extensionId, int id) {
        View view = fragment.requireView();
        fragment.showMenu(extensionId, view, view);
        ShadowLooper.idleMainLooper();
        BraveExtensionMenu menu = fragment.getMenu();
        assertNotNull(menu);
        return menu.getContentView().findViewById(id);
    }

    // Taps the switch's row, which toggles it.
    private static void clickRow(View switchView) {
        ((View) switchView.getParent()).performClick();
    }

    private static ExtensionInfo createInfo(
            String id,
            String name,
            boolean enabled,
            boolean canToggle,
            boolean pinned,
            @Nullable String optionsUrl,
            boolean canUninstall) {
        return new ExtensionInfo(
                id,
                name,
                enabled,
                canToggle,
                pinned,
                /* canPin= */ enabled,
                /* incognitoEnabled= */ false,
                /* canChangeIncognito= */ canToggle,
                optionsUrl,
                canUninstall);
    }

    @SuppressWarnings("unchecked")
    private Callback<@Nullable Bitmap> captureIconCallback(String extensionId) {
        ArgumentCaptor<Callback<@Nullable Bitmap>> callback =
                ArgumentCaptor.forClass(Callback.class);
        verify(mNatives).loadIcon(any(), eq(extensionId), anyInt(), callback.capture());
        return callback.getValue();
    }

    private static Bitmap createBitmap() {
        return Bitmap.createBitmap(24, 24, Bitmap.Config.ARGB_8888);
    }

    private void setExtensions(ExtensionInfo... extensions) {
        when(mNatives.getExtensions(any())).thenReturn(List.of(extensions));
    }

    private static PreferenceCategory getCategory(BraveExtensionsPreferences fragment) {
        return fragment.findPreference(BraveExtensionsPreferences.PREF_INSTALLED_EXTENSIONS);
    }

    // In display order, which comes from setOrder() rather than insertion.
    private static List<BraveExtensionPreference> getRows(BraveExtensionsPreferences fragment) {
        PreferenceCategory category = getCategory(fragment);
        List<BraveExtensionPreference> rows = new ArrayList<>();
        for (int i = 0; i < category.getPreferenceCount(); i++) {
            rows.add((BraveExtensionPreference) category.getPreference(i));
        }
        rows.sort(Comparator.comparingInt(BraveExtensionPreference::getOrder));
        return rows;
    }

    private FragmentScenario<BraveExtensionsPreferences> launch() {
        mScenario =
                FragmentScenario.launchInContainer(
                        BraveExtensionsPreferences.class,
                        Bundle.EMPTY,
                        R.style.Theme_Chromium_Settings,
                        new FragmentFactory() {
                            @Override
                            public Fragment instantiate(
                                    @NonNull ClassLoader classLoader, @NonNull String className) {
                                Fragment fragment = super.instantiate(classLoader, className);
                                if (fragment instanceof ProfileDependentSetting setting) {
                                    setting.setProfile(mProfile);
                                }
                                if (fragment instanceof BraveExtensionsPreferences preferences) {
                                    preferences.setWindowAndroidSupplier(mWindowAndroidSupplier);
                                }
                                return fragment;
                            }
                        });
        return mScenario;
    }
}
