/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyFloat;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.appcompat.app.AppCompatActivity;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Robolectric;
import org.robolectric.shadows.ShadowLooper;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.Callback;
import org.chromium.base.UnownedUserDataHost;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableNullableObservableSupplier;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.ui.extensions.ExtensionAction;
import org.chromium.chrome.browser.ui.extensions.ExtensionAction.HoverCardState;
import org.chromium.chrome.browser.ui.extensions.ExtensionActionPopupContents;
import org.chromium.chrome.browser.ui.extensions.ExtensionsToolbarBridge;
import org.chromium.chrome.browser.ui.extensions.ExtensionsToolbarBridge.ActionListDelegate;
import org.chromium.chrome.browser.ui.extensions.ExtensionsToolbarBridge.MenuDelegate;
import org.chromium.chrome.browser.ui.messages.snackbar.Snackbar;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManagerProvider;
import org.chromium.chrome.browser.ui.toolbar.AdminPolicy;
import org.chromium.chrome.browser.ui.toolbar.InvocationSource;
import org.chromium.chrome.browser.ui.toolbar.SiteAccess;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetContent;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController.ShowContentResult;
import org.chromium.components.thinwebview.ThinWebView;
import org.chromium.components.thinwebview.ThinWebViewFactory;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.display.DisplayAndroid;

/** Unit tests for {@link BraveExtensionsMenuCoordinator}. */
@RunWith(BaseRobolectricTestRunner.class)
@DisableFeatures(BraveFeatureList.BRAVE_ANDROID_DYNAMIC_COLORS_BY_DEFAULT)
public class BraveExtensionsMenuCoordinatorTest {
    private static final String RUNNABLE_ID = "runnable";
    private static final String CANT_RUN_ID = "cant_run";
    private static final String CANT_RUN_NAME = "Grammarly";

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private ExtensionsToolbarBridge mBridge;
    @Mock private ActivityWindowAndroid mWindowAndroid;
    @Mock private DisplayAndroid mDisplay;
    @Mock private BottomSheetController mBottomSheetController;
    @Mock private SnackbarManager mSnackbarManager;
    @Mock private Callback<String> mOpenUrl;
    @Mock private Runnable mOpenSettings;
    @Mock private Tab mTab;
    @Mock private Tab mOtherTab;
    @Mock private WebContents mWebContents;
    @Mock private ExtensionActionPopupContents mPopupContents;
    @Mock private WebContents mPopupWebContents;
    @Mock private ThinWebView mThinWebView;
    @Mock private BraveExtensionPopupBounds.Natives mPopupBoundsJni;

    private final SettableNullableObservableSupplier<Tab> mTabSupplier =
            ObservableSuppliers.createNullable();
    private final UnownedUserDataHost mUserDataHost = new UnownedUserDataHost();

    private AppCompatActivity mActivity;
    private BraveExtensionsMenuCoordinator mCoordinator;
    private ActionListDelegate mActionListDelegate;
    private MenuDelegate mMenuDelegate;
    private ExtensionsToolbarBridge.Observer mBridgeObserver;

    @Before
    public void setUp() {
        mActivity = Robolectric.buildActivity(AppCompatActivity.class).setup().get();
        mActivity.setTheme(R.style.Theme_BrowserUI_DayNight);

        when(mDisplay.getDipScale()).thenReturn(1f);
        when(mWindowAndroid.getDisplay()).thenReturn(mDisplay);
        when(mWindowAndroid.getUnownedUserDataHost()).thenReturn(mUserDataHost);
        SnackbarManagerProvider.attach(mWindowAndroid, mSnackbarManager);

        BraveExtensionPopupBoundsJni.setInstanceForTesting(mPopupBoundsJni);
        // With the sheet controller mocked, its sizes are 0, so the popup sheet doesn't reach
        // into native for its bounds or zoom.
        when(mPopupContents.getWebContents()).thenReturn(mPopupWebContents);
        // Keeps the popup's ContentView from using the mock as a real WebContents, e.g. on focus.
        when(mPopupWebContents.isDestroyed()).thenReturn(true);
        when(mThinWebView.getView()).thenReturn(new View(mActivity));
        ThinWebViewFactory.setInstanceForTesting(mThinWebView);

        when(mTab.getWebContents()).thenReturn(mWebContents);
        mTabSupplier.set(mTab);

        when(mBottomSheetController.requestShowContentWithResult(any(), anyBoolean()))
                .thenReturn(ShowContentResult.SHOWN);

        HoverCardState hoverCardState =
                new HoverCardState(SiteAccess.ALL_EXTENSIONS_ALLOWED, "", "", AdminPolicy.NONE, "");
        when(mBridge.getAllActionIds()).thenReturn(new String[] {RUNNABLE_ID, CANT_RUN_ID});
        when(mBridge.getAction(eq(RUNNABLE_ID), any()))
                .thenReturn(
                        new ExtensionAction(
                                RUNNABLE_ID, "Dark Reader", "", "Dark Reader", hoverCardState));
        when(mBridge.getAction(eq(CANT_RUN_ID), any()))
                .thenReturn(
                        new ExtensionAction(
                                CANT_RUN_ID, CANT_RUN_NAME, "", CANT_RUN_NAME, hoverCardState));
        when(mBridge.getIcon(anyString(), any(), anyInt(), anyInt(), anyFloat()))
                .thenAnswer(invocation -> Bitmap.createBitmap(16, 16, Bitmap.Config.ARGB_8888));

        // Mirrors native ExtensionActionViewModel::ExecuteUserAction: a "can't run" action falls
        // back to the context menu, and both kinds of actions post a menu close.
        doAnswer(
                        invocation -> {
                            postCloseMenu();
                            mActionListDelegate.showContextMenu(CANT_RUN_ID);
                            return null;
                        })
                .when(mBridge)
                .executeUserAction(eq(CANT_RUN_ID), anyInt());
        doAnswer(
                        invocation -> {
                            postCloseMenu();
                            return null;
                        })
                .when(mBridge)
                .executeUserAction(eq(RUNNABLE_ID), anyInt());

        mCoordinator =
                new BraveExtensionsMenuCoordinator(
                        mActivity,
                        mWindowAndroid,
                        mBottomSheetController,
                        mTabSupplier,
                        mOpenUrl,
                        mOpenSettings,
                        mBridge);

        ArgumentCaptor<ActionListDelegate> actionListDelegate =
                ArgumentCaptor.forClass(ActionListDelegate.class);
        verify(mBridge).setActionListDelegate(actionListDelegate.capture());
        mActionListDelegate = actionListDelegate.getValue();
        ArgumentCaptor<MenuDelegate> menuDelegate = ArgumentCaptor.forClass(MenuDelegate.class);
        verify(mBridge).setMenuDelegate(menuDelegate.capture());
        mMenuDelegate = menuDelegate.getValue();
        ArgumentCaptor<ExtensionsToolbarBridge.Observer> observer =
                ArgumentCaptor.forClass(ExtensionsToolbarBridge.Observer.class);
        verify(mBridge).addObserver(observer.capture());
        mBridgeObserver = observer.getValue();
    }

    // Releases any popup, which owns a real window.
    @After
    public void tearDown() {
        mCoordinator.onFeatureRemoved();
    }

    @Test
    public void testRunnableTap_dismissesSheet() {
        BottomSheetContent content = showSheet();

        tap(content, 0);

        verify(mBridge).executeUserAction(RUNNABLE_ID, InvocationSource.MENU_ENTRY);
        verify(mBottomSheetController).hideContent(content, /* animate= */ true);
    }

    @Test
    public void testSettingsTap_dismissesSheetAndOpensSettings() {
        BottomSheetContent content = showSheet();

        content.getContentView().findViewById(R.id.extensions_menu_settings).performClick();

        verify(mBottomSheetController).hideContent(content, /* animate= */ true);
        verify(mOpenSettings).run();
    }

    @Test
    public void testCantRunTap_keepsSheetOpenAndShowsSnackbar() {
        BottomSheetContent content = showSheet();

        tap(content, 1);

        verify(mBottomSheetController, never()).hideContent(any(), anyBoolean());
        ArgumentCaptor<Snackbar> snackbar = ArgumentCaptor.forClass(Snackbar.class);
        verify(mSnackbarManager).showSnackbar(snackbar.capture());
        assertEquals(
                mActivity.getString(R.string.brave_extensions_popup_cant_run, CANT_RUN_NAME),
                snackbar.getValue().getTextForTesting().toString());
    }

    @Test
    public void testCantRunTap_dimsRow() {
        BottomSheetContent content = showSheet();

        tap(content, 1);

        assertRowDimmed(content, 1);
    }

    @Test
    public void testCantRunTapTwice_showsSnackbarAgain() {
        BottomSheetContent content = showSheet();

        tap(content, 1);
        tap(content, 1);

        verify(mBottomSheetController, never()).hideContent(any(), anyBoolean());
        verify(mSnackbarManager, times(2)).showSnackbar(any());
        assertRowDimmed(content, 1);
    }

    // Both menu closes arrive after the second tap.
    @Test
    public void testCantRunDoubleTap_keepsSheetOpen() {
        BottomSheetContent content = showSheet();

        getRow(content, 1).performClick();
        getRow(content, 1).performClick();
        ShadowLooper.idleMainLooper();

        verify(mBottomSheetController, never()).hideContent(any(), anyBoolean());
    }

    @Test
    public void testRunnableTapAfterCantRunTap_dismissesSheet() {
        BottomSheetContent content = showSheet();

        tap(content, 1);
        tap(content, 0);

        verify(mBottomSheetController).hideContent(content, /* animate= */ true);
    }

    @Test
    public void testTabChange_clearsDimmedRows() {
        BottomSheetContent content = showSheet();
        tap(content, 1);

        mTabSupplier.set(mOtherTab);

        assertRowNotDimmed(content, 1);
    }

    @Test
    public void testReopen_clearsDimmedRows() {
        BottomSheetContent content = showSheet();
        tap(content, 1);
        // Called by the sheet once it's dismissed.
        content.destroy();

        BottomSheetContent reopened = showSheet();

        assertRowNotDimmed(reopened, 1);
    }

    @Test
    public void testQueuedSheet_isDroppedAndCanReopen() {
        when(mBottomSheetController.requestShowContentWithResult(any(), anyBoolean()))
                .thenReturn(ShowContentResult.QUEUED);
        mCoordinator.showSheet();
        ArgumentCaptor<BottomSheetContent> queued =
                ArgumentCaptor.forClass(BottomSheetContent.class);
        verify(mBottomSheetController).requestShowContentWithResult(queued.capture(), eq(true));
        verify(mBottomSheetController).hideContent(queued.getValue(), /* animate= */ false);
        clearInvocations(mBottomSheetController);

        when(mBottomSheetController.requestShowContentWithResult(any(), anyBoolean()))
                .thenReturn(ShowContentResult.SHOWN);
        BottomSheetContent reopened = showSheet();

        assertNotEquals(queued.getValue(), reopened);
    }

    @Test
    public void testFeatureRemoved_releasesBridge() {
        showSheet();

        mCoordinator.onFeatureRemoved();

        verify(mBridge).setActionListDelegate(null);
        verify(mBridge).setMenuDelegate(null);
        verify(mBridge).destroy();
    }

    @Test
    public void testExecuteAction_runsAsToolbarButtonWithoutSheet() {
        mCoordinator.executeAction(RUNNABLE_ID);
        ShadowLooper.idleMainLooper();

        verify(mBridge).executeUserAction(RUNNABLE_ID, InvocationSource.TOOLBAR_BUTTON);
        verify(mBottomSheetController, never()).requestShowContentWithResult(any(), anyBoolean());
    }

    @Test
    public void testExecuteCantRunAction_showsSnackbar() {
        mCoordinator.executeAction(CANT_RUN_ID);
        ShadowLooper.idleMainLooper();

        verify(mSnackbarManager).showSnackbar(any());
    }

    @Test
    public void testActionUpdated_updatesPopupIcon() {
        ImageView icon = getPopupIcon(showPopup(RUNNABLE_ID));
        Bitmap updated = stubNextIcon();

        mBridgeObserver.onActionUpdated(RUNNABLE_ID);

        assertSame(updated, ((BitmapDrawable) icon.getDrawable()).getBitmap());
    }

    @Test
    public void testOtherActionUpdated_keepsPopupIcon() {
        ImageView icon = getPopupIcon(showPopup(RUNNABLE_ID));
        Bitmap original = ((BitmapDrawable) icon.getDrawable()).getBitmap();
        stubNextIcon();

        mBridgeObserver.onActionUpdated(CANT_RUN_ID);

        assertSame(original, ((BitmapDrawable) icon.getDrawable()).getBitmap());
    }

    @Test
    public void testGetActionName() {
        assertEquals(CANT_RUN_NAME, mCoordinator.getActionName(CANT_RUN_ID));
        assertNull(mCoordinator.getActionName("unknown"));
    }

    private Bitmap stubNextIcon() {
        Bitmap icon = Bitmap.createBitmap(16, 16, Bitmap.Config.ARGB_8888);
        when(mBridge.getIcon(anyString(), any(), anyInt(), anyInt(), anyFloat())).thenReturn(icon);
        return icon;
    }

    // Opens the popup as native does, and returns the sheet once it has loaded.
    private BottomSheetContent showPopup(String actionId) {
        mActionListDelegate.triggerPopup(
                actionId, mPopupContents, /* inspectWithDevTools= */ false);
        ArgumentCaptor<ExtensionActionPopupContents.Delegate> delegate =
                ArgumentCaptor.forClass(ExtensionActionPopupContents.Delegate.class);
        verify(mPopupContents).setDelegate(delegate.capture());
        delegate.getValue().onLoaded();
        ArgumentCaptor<BottomSheetContent> content =
                ArgumentCaptor.forClass(BottomSheetContent.class);
        verify(mBottomSheetController).requestShowContentWithResult(content.capture(), eq(true));
        return content.getValue();
    }

    private static ImageView getPopupIcon(BottomSheetContent content) {
        return content.getContentView().findViewById(R.id.extensions_popup_icon);
    }

    private void postCloseMenu() {
        new Handler(Looper.getMainLooper()).post(mMenuDelegate::closeExtensionsMenuIfOpen);
    }

    // Taps the row and runs the menu close native posts after it.
    private static void tap(BottomSheetContent content, int index) {
        getRow(content, index).performClick();
        ShadowLooper.idleMainLooper();
    }

    private BottomSheetContent showSheet() {
        mCoordinator.showSheet();
        ArgumentCaptor<BottomSheetContent> content =
                ArgumentCaptor.forClass(BottomSheetContent.class);
        verify(mBottomSheetController).requestShowContentWithResult(content.capture(), eq(true));
        clearInvocations(mBottomSheetController);
        return content.getValue();
    }

    // The list is rebuilt on every change, so rows are looked up again after each tap.
    private static TextView getRow(BottomSheetContent content, int index) {
        ViewGroup list = content.getContentView().findViewById(R.id.extensions_menu_list);
        return (TextView) list.getChildAt(index);
    }

    // Compared with the runnable row, which is never dimmed.
    private static void assertRowDimmed(BottomSheetContent content, int index) {
        TextView row = getRow(content, index);
        TextView reference = getRow(content, 0);
        assertTrue(getTextAlpha(row) < getTextAlpha(reference));
        // Robolectric's Paint shadow doesn't report an untouched drawable's alpha as opaque.
        assertNotEquals(getIconAlpha(reference), getIconAlpha(row));
    }

    private static void assertRowNotDimmed(BottomSheetContent content, int index) {
        TextView row = getRow(content, index);
        TextView reference = getRow(content, 0);
        assertEquals(reference.getCurrentTextColor(), row.getCurrentTextColor());
        assertEquals(getIconAlpha(reference), getIconAlpha(row));
    }

    private static int getTextAlpha(TextView row) {
        return Color.alpha(row.getCurrentTextColor());
    }

    private static int getIconAlpha(TextView row) {
        return row.getCompoundDrawablesRelative()[0].getAlpha();
    }
}
