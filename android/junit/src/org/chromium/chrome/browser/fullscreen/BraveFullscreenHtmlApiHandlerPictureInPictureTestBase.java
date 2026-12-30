/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.fullscreen;

import static android.view.Display.INVALID_DISPLAY;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.doReturn;

import android.app.Activity;
import android.content.res.Configuration;
import android.os.Build;
import android.os.OutcomeReceiver;
import android.view.Display;

import androidx.activity.ComponentActivity;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Robolectric;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowDisplay;

import org.chromium.base.ActivityState;
import org.chromium.base.UserDataHost;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableNonNullObservableSupplier;
import org.chromium.base.test.util.Features;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.media.YouTubePictureInPictureHost;
import org.chromium.chrome.browser.multiwindow.MultiWindowModeStateDispatcher;
import org.chromium.chrome.browser.multiwindow.MultiWindowModeStateDispatcherImpl;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabBrowserControlsConstraintsHelper;
import org.chromium.chrome.browser.tab.TabHidingType;
import org.chromium.components.embedder_support.view.ContentView;
import org.chromium.content_public.browser.WebContents;

/**
 * Tests how the Brave fullscreen handlers deal with a page that leaves fullscreen while the
 * activity is in picture-in-picture. {@link BraveFullscreenHtmlApiHandlerCompatTest} and {@link
 * BraveFullscreenHtmlApiHandlerLegacyTest} run the same scenarios on each handler.
 */
@Features.EnableFeatures({
    ChromeFeatureList.DISPLAY_EDGE_TO_EDGE_FULLSCREEN,
    ChromeFeatureList.ENABLE_FULLSCREEN_TO_ANY_SCREEN_ANDROID
})
@Config(sdk = Build.VERSION_CODES.UPSIDE_DOWN_CAKE)
public abstract class BraveFullscreenHtmlApiHandlerPictureInPictureTestBase {
    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private TabBrowserControlsConstraintsHelper mTabBrowserControlsConstraintsHelper;
    @Mock private Tab mTab;
    @Mock private WebContents mWebContents;

    private TestActivity mActivity;
    private ContentView mContentView;
    private FullscreenHtmlApiHandlerBase mHandler;
    private SettableNonNullObservableSupplier<Boolean> mAreControlsHidden;

    /** Lets a test put the activity in and out of picture-in-picture. */
    public static class TestActivity extends ComponentActivity
            implements YouTubePictureInPictureHost {
        private boolean mInPictureInPicture;
        private boolean mYouTubePictureInPictureActive;

        @Override
        public boolean isInPictureInPictureMode() {
            return mInPictureInPicture;
        }

        @Override
        public void onYouTubePictureInPictureRequested(WebContents webContents) {}

        @Override
        public void onYouTubePictureInPictureEnterFailed() {}

        @Override
        public boolean isYouTubePictureInPictureActive() {
            return mYouTubePictureInPictureActive;
        }

        @Override
        public void onYouTubePictureInPictureFullscreenInterrupted() {}

        @Override
        public void onYouTubePictureInPictureNewTab() {}

        @Override
        public void requestFullscreenMode(
                int request, OutcomeReceiver<Void, Throwable> approvalCallback) {
            if (approvalCallback != null) approvalCallback.onResult(null);
        }

        // Robolectric does not associate the Activity's context with a display.
        @Override
        public Display getDisplay() {
            return ShadowDisplay.getDefaultDisplay();
        }
    }

    @Before
    public void setUp() {
        mActivity = Robolectric.buildActivity(TestActivity.class).setup().get();
        mContentView = ContentView.createContentView(mActivity, /* webContents= */ null);
        doReturn(new UserDataHost()).when(mTab).getUserDataHost();
        doReturn(true).when(mTab).isUserInteractable();
        mAreControlsHidden = ObservableSuppliers.createNonNull(false);
        mHandler =
                createHandler(
                        mActivity,
                        mAreControlsHidden,
                        new MultiWindowModeStateDispatcherImpl(mActivity));
    }

    /**
     * Returns the handler under test. Its {@code destroySelectActionMode} and {@code
     * updateMultiTouchZoomSupport} must do nothing: they need services the test does not have, as
     * in Chromium's FullscreenHtmlApiHandlerCompatUnitTest.
     */
    protected abstract FullscreenHtmlApiHandlerBase createHandler(
            Activity activity,
            SettableNonNullObservableSupplier<Boolean> areControlsHidden,
            MultiWindowModeStateDispatcher multiWindowDispatcher);

    private void enterFullscreen() {
        // Upstream records the fullscreen tab only when it has a WebContents and a content view.
        doReturn(mWebContents).when(mTab).getWebContents();
        doReturn(mContentView).when(mTab).getContentView();
        doReturn(true).when(mWebContents).isFullscreenForCurrentTab();
        mHandler.setTabForTesting(mTab);
        mHandler.onEnterFullscreen(mTab, new FullscreenOptions(false, false, INVALID_DISPLAY));
        TabBrowserControlsConstraintsHelper.setForTesting(
                mTab, mTabBrowserControlsConstraintsHelper);
        mAreControlsHidden.set(true);
        assertTrue(mHandler.getPersistentFullscreenMode());
        assertSame(mTab, mHandler.getTabInFullscreenForTesting());
    }

    /** The page leaves fullscreen while the activity is in picture-in-picture. */
    private void pageLeavesFullscreenInPictureInPicture() {
        enterFullscreen();
        mActivity.mInPictureInPicture = true;
        mHandler.onExitFullscreen(mTab);
        doReturn(false).when(mWebContents).isFullscreenForCurrentTab();
    }

    @Test
    public void pageExit_leavesFullscreen() {
        enterFullscreen();

        mHandler.onExitFullscreen(mTab);

        assertFalse(mHandler.getPersistentFullscreenMode());
    }

    @Test
    public void pageExitDuringPictureInPicture_isFinishedWhenTheActivityResumes() {
        pageLeavesFullscreenInPictureInPicture();

        // The browser controls stay hidden while the picture-in-picture window shows the page.
        assertTrue(mHandler.getPersistentFullscreenMode());

        mActivity.mInPictureInPicture = false;
        mHandler.onActivityStateChange(mActivity, ActivityState.RESUMED);

        assertFalse(mHandler.getPersistentFullscreenMode());
    }

    @Test
    public void resumedWhileStillInPictureInPicture_isFinishedWhenPictureInPictureEnds() {
        pageLeavesFullscreenInPictureInPicture();

        // The activity resumes while it still reports picture-in-picture. Nothing is finished yet.
        mHandler.onActivityStateChange(mActivity, ActivityState.RESUMED);
        assertTrue(mHandler.getPersistentFullscreenMode());

        // The change callback says it ended, even though the activity still reports it.
        mActivity.onPictureInPictureModeChanged(false, new Configuration());

        assertFalse(mHandler.getPersistentFullscreenMode());
    }

    @Test
    public void pageStillFullscreenWhenPictureInPictureEnds_staysFullscreen() {
        enterFullscreen();
        mActivity.mInPictureInPicture = true;
        // Something other than the page, such as the activity stopping, asks to exit.
        mHandler.exitPersistentFullscreenMode();

        // The user expands the window to the video: it resumes with the page still fullscreen.
        mActivity.mInPictureInPicture = false;
        mHandler.onActivityStateChange(mActivity, ActivityState.RESUMED);
        assertTrue(mHandler.getPersistentFullscreenMode());

        // The same through the picture-in-picture change callback.
        mActivity.mInPictureInPicture = true;
        mHandler.exitPersistentFullscreenMode();
        mActivity.mInPictureInPicture = false;
        mActivity.onPictureInPictureModeChanged(false, new Configuration());
        assertTrue(mHandler.getPersistentFullscreenMode());
    }

    @Test
    public void youTubeSessionActive_keepsTheExitPendingUntilItEnds() {
        pageLeavesFullscreenInPictureInPicture();
        mActivity.mYouTubePictureInPictureActive = true;

        mActivity.mInPictureInPicture = false;
        mActivity.onPictureInPictureModeChanged(false, new Configuration());

        // Brave keeps fullscreen for its own YouTube sessions; the exit is still pending.
        assertTrue(mHandler.getPersistentFullscreenMode());

        mActivity.mYouTubePictureInPictureActive = false;
        mHandler.onActivityStateChange(mActivity, ActivityState.RESUMED);

        assertFalse(mHandler.getPersistentFullscreenMode());
    }

    @Test
    public void tabSwitchDuringPictureInPicture_exitsFullscreen() {
        enterFullscreen();
        mActivity.mInPictureInPicture = true;
        BraveFullscreenHtmlApiHandlerBase.class
                .cast(mHandler)
                .maybeSkipExitFullscreenOnTabHidden(mActivity, TabHidingType.CHANGED_TABS);

        mHandler.onExitFullscreen(mTab);

        assertFalse(mHandler.getPersistentFullscreenMode());
    }
}
