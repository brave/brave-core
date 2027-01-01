/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;

import android.os.Bundle;
import android.view.View;
import android.widget.FrameLayout;

import androidx.activity.ComponentDialog;
import androidx.core.graphics.Insets;
import androidx.core.view.WindowInsetsCompat;
import androidx.recyclerview.widget.RecyclerView;
import androidx.test.core.app.ApplicationProvider;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.Callback;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.brave.browser.custom_search_engines.settings.AddCustomSearchEnginePreferenceFragment;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.autofill.settings.AutofillLocalCardEditor;
import org.chromium.chrome.browser.browsing_data.BraveClearBrowsingDataFragment;
import org.chromium.components.browser_ui.site_settings.AllSiteSettings;
import org.chromium.components.browser_ui.site_settings.SiteSettingsCategory;
import org.chromium.ui.modaldialog.DialogDismissalCause;
import org.chromium.ui.modaldialog.ModalDialogManager;
import org.chromium.ui.modaldialog.ModalDialogManager.ModalDialogType;
import org.chromium.ui.modaldialog.ModalDialogProperties;
import org.chromium.ui.modelutil.PropertyModel;

import java.util.Map;

/** Tests inset handling on Settings pages with footer buttons, and Settings dialogs. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveSettingsActivityTest {
    private FrameLayout mRoot;
    private RecyclerView mList;

    @Before
    public void setUp() {
        mRoot = new FrameLayout(ApplicationProvider.getApplicationContext());
        mList = new RecyclerView(mRoot.getContext());
        mList.setId(R.id.recycler_view);
        mRoot.addView(mList);
    }

    @Test
    public void testCustomSearchEngineInsetsIncludeFooter() {
        assertSame(
                mRoot,
                BraveSettingsActivity.getInsetView(
                        new AddCustomSearchEnginePreferenceFragment(), mRoot));
    }

    @Test
    public void testCardEditorInsetsIncludeFooter() {
        assertSame(mRoot, BraveSettingsActivity.getInsetView(new AutofillLocalCardEditor(), mRoot));
    }

    @Test
    public void testClearBrowsingDataInsetsIncludeFooter() {
        assertSame(
                mRoot,
                BraveSettingsActivity.getInsetView(new BraveClearBrowsingDataFragment(), mRoot));
    }

    @Test
    public void testStorageInsetsIncludeFooter() {
        assertSame(
                mRoot,
                BraveSettingsActivity.getInsetView(
                        createSiteSettings(SiteSettingsCategory.Type.USE_STORAGE), mRoot));
    }

    @Test
    public void testZoomInsetsIncludeFooter() {
        assertSame(
                mRoot,
                BraveSettingsActivity.getInsetView(
                        createSiteSettings(SiteSettingsCategory.Type.ZOOM), mRoot));
    }

    @Test
    public void testAllSitesInsetsOnlyTheList() {
        assertSame(
                mList,
                BraveSettingsActivity.getInsetView(
                        createSiteSettings(SiteSettingsCategory.Type.ALL_SITES), mRoot));
    }

    @Test
    public void testKeyboardDoesNotAddNavigationPaddingTwice() {
        Map<View, Integer> originalBottomPaddings = Map.of(mList, 8);
        WindowInsetsCompat.Builder insets =
                new WindowInsetsCompat.Builder()
                        .setInsets(WindowInsetsCompat.Type.navigationBars(), Insets.of(0, 0, 0, 48))
                        .setInsets(WindowInsetsCompat.Type.ime(), Insets.NONE);

        BraveSettingsActivity.applyContentInsets(mRoot, originalBottomPaddings, insets.build());
        assertEquals(0, mRoot.getPaddingBottom());
        assertEquals(56, mList.getPaddingBottom());

        insets.setInsets(WindowInsetsCompat.Type.ime(), Insets.of(0, 0, 0, 300));
        BraveSettingsActivity.applyContentInsets(mRoot, originalBottomPaddings, insets.build());
        assertEquals(300, mRoot.getPaddingBottom());
        assertEquals(8, mList.getPaddingBottom());

        insets.setInsets(WindowInsetsCompat.Type.ime(), Insets.NONE);
        BraveSettingsActivity.applyContentInsets(mRoot, originalBottomPaddings, insets.build());
        assertEquals(0, mRoot.getPaddingBottom());
        assertEquals(56, mList.getPaddingBottom());
    }

    @Test
    public void testTabModalDialogShowsAsAppModal() {
        ModalDialogManager.Presenter presenter = createPresenter();
        ModalDialogManager manager = BraveSettingsActivity.createAppModalDialogManager(presenter);
        PropertyModel model = createDialog(mock(ModalDialogProperties.Controller.class));

        manager.showDialog(model, ModalDialogType.TAB);
        assertEquals(ModalDialogType.APP, manager.getCurrentType());
        assertSame(model, presenter.getDialogModel());
    }

    @Test
    public void testTabModalDialogDismissesOnBackOrTouchOutside() {
        ModalDialogManager manager =
                BraveSettingsActivity.createAppModalDialogManager(createPresenter());
        ModalDialogProperties.Controller controller = mock(ModalDialogProperties.Controller.class);
        PropertyModel model = createDialog(controller);

        manager.showDialog(model, ModalDialogType.TAB);
        // Asserts if the dialog was shown as tab modal.
        manager.dismissDialog(model, DialogDismissalCause.NAVIGATE_BACK_OR_TOUCH_OUTSIDE);
        assertFalse(manager.isShowing());
        verify(controller).onDismiss(model, DialogDismissalCause.NAVIGATE_BACK_OR_TOUCH_OUTSIDE);
    }

    private static ModalDialogManager.Presenter createPresenter() {
        return new ModalDialogManager.Presenter() {
            @Override
            protected void addDialogView(
                    PropertyModel model,
                    Callback<ComponentDialog> onDialogCreatedCallback,
                    Callback<View> onDialogShownCallback) {}

            @Override
            protected void removeDialogView(PropertyModel model) {}
        };
    }

    private static PropertyModel createDialog(ModalDialogProperties.Controller controller) {
        return new PropertyModel.Builder(ModalDialogProperties.ALL_KEYS)
                .with(ModalDialogProperties.CONTROLLER, controller)
                .build();
    }

    private static AllSiteSettings createSiteSettings(@SiteSettingsCategory.Type int category) {
        AllSiteSettings fragment = new AllSiteSettings();
        Bundle args = new Bundle();
        args.putString(
                AllSiteSettings.EXTRA_CATEGORY, SiteSettingsCategory.preferenceKey(category));
        fragment.setArguments(args);
        return fragment;
    }
}
