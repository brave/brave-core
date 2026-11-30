/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.toolbar.bottom;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.atLeastOnce;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.util.DisplayMetrics;
import android.view.View;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.Callback;
import org.chromium.base.supplier.NullableObservableSupplier;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.browser_controls.BrowserControlsSizer;
import org.chromium.chrome.browser.browser_controls.BrowserControlsStateProvider;
import org.chromium.components.security_state.ConnectionSecurityLevel;

import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicReference;
import java.util.function.Function;
import java.util.function.Supplier;

/** Tests for {@link BraveCollapsedUrlChipMediator}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveCollapsedUrlChipMediatorTest {
    private static final String URL_SPEC = "https://example.com/page";
    private static final String FORMATTED = "example.com";

    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private BrowserControlsSizer mSizer;

    private ArgumentCaptor<BrowserControlsStateProvider.Observer> mObserverCaptor;
    private DelegateFake mDelegate;
    private AtomicReference<String> mUrlSpecRef;
    private AtomicReference<Integer> mSecurityLevelRef;
    private AtomicReference<Boolean> mFullscreenRef;
    private AtomicReference<Boolean> mCanShowRef;
    private Supplier<Boolean> mEnabledSupplier;
    private AtomicBoolean mEnabledRef;
    private Function<String, String> mTextFormatter;
    private BraveCollapsedUrlChipMediator mMediator;

    @Before
    public void setUp() {
        mObserverCaptor = ArgumentCaptor.forClass(BrowserControlsStateProvider.Observer.class);
        mDelegate = new DelegateFake();
        mUrlSpecRef = new AtomicReference<>(URL_SPEC);
        mSecurityLevelRef = new AtomicReference<>(ConnectionSecurityLevel.SECURE);
        mFullscreenRef = new AtomicReference<>(Boolean.FALSE);
        mCanShowRef = new AtomicReference<>(Boolean.TRUE);
        mEnabledRef = new AtomicBoolean(true);
        mEnabledSupplier = mEnabledRef::get;
        mTextFormatter = spec -> URL_SPEC.equals(spec) ? FORMATTED : null;
        // The chip only shows once the browser controls are fully hidden (hidden ratio 1);
        // default the sizer mock to the fully-hidden state.
        when(mSizer.getBrowserControlHiddenRatio()).thenReturn(1f);
        createMediator();
    }

    private void createMediator() {
        mMediator =
                new BraveCollapsedUrlChipMediator(
                        mSizer,
                        mUrlSpecRef::get,
                        mSecurityLevelRef::get,
                        mEnabledSupplier,
                        new NullableObservableSupplier<Boolean>() {
                            @Override
                            public Boolean get() {
                                return mFullscreenRef.get();
                            }

                            @Override
                            public Boolean addObserver(
                                    Callback<? super Boolean> obs, int behavior) {
                                return get();
                            }

                            @Override
                            public void removeObserver(Callback<? super Boolean> obs) {}

                            @Override
                            public int getObserverCount() {
                                return 0;
                            }
                        },
                        mCanShowRef::get,
                        mTextFormatter,
                        mDelegate);
        // Capture the observer registered by the most recent construction.
        verify(mSizer, atLeastOnce()).addObserver(mObserverCaptor.capture());
    }

    private BrowserControlsStateProvider.Observer observer() {
        return mObserverCaptor.getValue();
    }

    /** Simulates Chromium swapping the toolbar's Android view for a composited texture. */
    private void notifyAndroidControlsVisibility(int visibility) {
        observer().onAndroidControlsVisibilityChanged(visibility);
    }

    @Test
    public void testChipHiddenWhileToolbarVisible() {
        notifyOffsetChanged();

        assertFalse(mDelegate.mLastVisible);
        assertEquals(0f, mDelegate.mLastAlpha, 0.001f);
    }

    @Test
    public void testChipShownWhenToolbarScrolledAway() {
        notifyAndroidControlsVisibility(View.INVISIBLE);

        assertTrue(mDelegate.mLastVisible);
        // No alpha pin on the show path: the coordinator fades the chip in; setting 1 here would
        // defeat that animation. The mediator never touches alpha outside destroy(), so mLastAlpha
        // stays at DelegateFake's field default.
        assertEquals(0f, mDelegate.mLastAlpha, 0.001f);
        assertEquals(FORMATTED, mDelegate.mLastText);
    }

    @Test
    public void testChipHidesWhenToolbarShownAgain() {
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertTrue(mDelegate.mLastVisible);

        notifyAndroidControlsVisibility(View.VISIBLE);
        assertFalse(mDelegate.mLastVisible);
        assertEquals(0f, mDelegate.mLastAlpha, 0.001f);
    }

    @Test
    public void testChipShownWhenAndroidControlsGone() {
        notifyAndroidControlsVisibility(View.GONE);
        assertTrue(mDelegate.mLastVisible);
    }

    @Test
    public void testChipHiddenWithoutUrl() {
        mUrlSpecRef.set(null);
        createMediator();

        notifyAndroidControlsVisibility(View.INVISIBLE);

        assertFalse(mDelegate.mLastVisible);
        assertNull(mDelegate.mLastText);
    }

    @Test
    public void testChipHiddenWhenDisabled() {
        mEnabledRef.set(false);
        createMediator();

        notifyAndroidControlsVisibility(View.INVISIBLE);

        assertFalse(mDelegate.mLastVisible);
    }

    @Test
    public void testChipHiddenInPersistentFullscreen() {
        mFullscreenRef.set(Boolean.TRUE);
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertFalse(mDelegate.mLastVisible);

        mFullscreenRef.set(Boolean.FALSE);
        notifyOffsetChanged();
        assertTrue(mDelegate.mLastVisible);
    }

    @Test
    public void testChipHiddenWhenControlsDelegateHidden() {
        // E.g. the omnibox is focused: the visibility delegate is set to HIDDEN, and the chip
        // must not appear even though the toolbar's Android view is not visible.
        mCanShowRef.set(Boolean.FALSE);
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertFalse(mDelegate.mLastVisible);

        mCanShowRef.set(Boolean.TRUE);
        notifyOffsetChanged();
        assertTrue(mDelegate.mLastVisible);
    }

    @Test
    public void testTextStableWhileSpecUnchanged() {
        notifyAndroidControlsVisibility(View.INVISIBLE);
        String before = mDelegate.mLastText;
        assertEquals(FORMATTED, before);

        // Same spec again: text must remain identical (no re-format while scrolling).
        notifyOffsetChanged();
        assertEquals(before, mDelegate.mLastText);
    }

    @Test
    public void testUrlSpecChangedUpdatesText() {
        notifyAndroidControlsVisibility(View.INVISIBLE);
        mUrlSpecRef.set("https://bravesoftware.com/home");
        mTextFormatter =
                spec -> spec.equals("https://bravesoftware.com/home") ? "bravesoftware.com" : null;
        createMediator();
        // Restore the hidden state: the new mediator instance starts with the toolbar visible.
        notifyAndroidControlsVisibility(View.INVISIBLE);

        assertTrue(mDelegate.mLastVisible);
        assertEquals("bravesoftware.com", mDelegate.mLastText);

        mUrlSpecRef.set(null);
        mMediator.onUrlSpecChanged();
        assertFalse(mDelegate.mLastVisible);
        assertNull(mDelegate.mLastText);
    }

    @Test
    public void testDestroyRemovesObserverAndHides() {
        mMediator.destroy();
        verify(mSizer).removeObserver(observer());
        assertFalse(mDelegate.mLastVisible);
        assertEquals(0f, mDelegate.mLastAlpha, 0.001f);
        assertNull(mDelegate.mLastText);
    }

    @Test
    public void testStrayCallbackAfterDestroyDoesNotReshow() {
        mMediator.destroy();
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertFalse(mDelegate.mLastVisible);
    }

    @Test
    public void testIsEligibleUrlSpec() {
        assertTrue(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("https://example.com/page"));
        assertTrue(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("http://example.com/"));
        // The host component (after the userinfo delimiter) is what counts.
        assertTrue(
                BraveCollapsedUrlChipMediator.isEligibleUrlSpec("https://example.com@evil.com/"));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("chrome://version/"));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("about:blank"));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("file:///tmp/x"));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("ftp://example.com/"));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("content://com.example/x"));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("brave://settings"));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec(""));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec(null));
        assertFalse(BraveCollapsedUrlChipMediator.isEligibleUrlSpec("not a url"));
    }

    @Test
    public void testNonSecurePagePinsControlsAndWithholdsChip() {
        mUrlSpecRef.set("http://example.com/");
        mMediator.onUrlSpecChanged();
        assertTrue(mDelegate.mLastPinned);
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertFalse(mDelegate.mLastVisible);
        assertNull(mDelegate.mLastText);
    }

    @Test
    public void testNavigateToSecureUnpins() {
        mUrlSpecRef.set("http://example.com/");
        mMediator.onUrlSpecChanged();
        assertTrue(mDelegate.mLastPinned);

        mUrlSpecRef.set(URL_SPEC);
        mMediator.onUrlSpecChanged();
        assertFalse(mDelegate.mLastPinned);
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertTrue(mDelegate.mLastVisible);
        assertEquals(FORMATTED, mDelegate.mLastText);
    }

    @Test
    public void testDestroyUnpins() {
        mUrlSpecRef.set("http://example.com/");
        mMediator.onUrlSpecChanged();
        assertTrue(mDelegate.mLastPinned);

        mMediator.destroy();
        assertFalse(mDelegate.mLastPinned);
    }

    @Test
    public void testPinnedStatePropagatesOnlyOnTransition() {
        mUrlSpecRef.set("http://example.com/");
        mMediator.onUrlSpecChanged();
        int count = mDelegate.mPinnedCallCount;

        notifyOffsetChanged();
        mMediator.onUrlSpecChanged();
        assertEquals(count, mDelegate.mPinnedCallCount);
    }

    @Test
    public void testEnabledChangeReevaluatesPin() {
        // The pin decision also depends on the runtime-mutable feature flag; a repeated
        // update with an unchanged URL must still re-evaluate it.
        mUrlSpecRef.set("http://example.com/");
        mMediator.onUrlSpecChanged();
        assertTrue(mDelegate.mLastPinned);

        mEnabledRef.set(false);
        notifyOffsetChanged();
        assertFalse(mDelegate.mLastPinned);
    }

    @Test
    public void testFullscreenUnpinsControls() {
        // FullscreenManager owns the control visibility during fullscreen video; the
        // persistent-show token must be released there and reacquired after.
        mUrlSpecRef.set("http://example.com/");
        mMediator.onUrlSpecChanged();
        assertTrue(mDelegate.mLastPinned);

        mFullscreenRef.set(Boolean.TRUE);
        mMediator.onFullscreenChanged();
        assertFalse(mDelegate.mLastPinned);

        mFullscreenRef.set(Boolean.FALSE);
        mMediator.onFullscreenChanged();
        assertTrue(mDelegate.mLastPinned);
    }

    @Test
    public void testMixedContentPinsControlsAndWithholdsChip() {
        // Passive mixed content downgrades an https page to WARNING.
        mSecurityLevelRef.set(ConnectionSecurityLevel.WARNING);
        mMediator.onSecurityLevelChanged();
        assertTrue(mDelegate.mLastPinned);

        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertFalse(mDelegate.mLastVisible);
        assertNull(mDelegate.mLastText);
    }

    @Test
    public void testSecurityLevelUpgradeUnpins() {
        mSecurityLevelRef.set(ConnectionSecurityLevel.DANGEROUS);
        mMediator.onSecurityLevelChanged();
        assertTrue(mDelegate.mLastPinned);

        mSecurityLevelRef.set(ConnectionSecurityLevel.SECURE);
        mMediator.onSecurityLevelChanged();
        assertFalse(mDelegate.mLastPinned);

        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertTrue(mDelegate.mLastVisible);
        assertEquals(FORMATTED, mDelegate.mLastText);
    }

    @Test
    public void testHttpPinsEvenWithSecureLevel() {
        mSecurityLevelRef.set(ConnectionSecurityLevel.SECURE);
        mUrlSpecRef.set("http://example.com/");
        mMediator.onUrlSpecChanged();
        assertTrue(mDelegate.mLastPinned);
    }

    @Test
    public void testUnknownSecurityLevelDoesNotPinHttps() {
        mSecurityLevelRef.set(null);
        mMediator.onSecurityLevelChanged();
        assertFalse(mDelegate.mLastPinned);

        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertTrue(mDelegate.mLastVisible);
        assertEquals(FORMATTED, mDelegate.mLastText);
    }

    @Test
    public void testInternalPageDoesNotPin() {
        // Internal pages have no spoofable origin; they keep scroll-hiding and no chip.
        mSecurityLevelRef.set(ConnectionSecurityLevel.NONE);
        mUrlSpecRef.set("chrome://version/");
        mMediator.onUrlSpecChanged();
        assertFalse(mDelegate.mLastPinned);

        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertFalse(mDelegate.mLastVisible);
        assertNull(mDelegate.mLastText);
    }

    @Test
    public void testChipHiddenWhileControlsPartiallyVisible() {
        // The android-controls visibility flip fires mid-scroll (ratio > 0); the chip must
        // wait until the controls are fully hidden.
        when(mSizer.getBrowserControlHiddenRatio()).thenReturn(0.5f);
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertFalse(mDelegate.mLastVisible);

        when(mSizer.getBrowserControlHiddenRatio()).thenReturn(1f);
        // VISIBLE→INVISIBLE toggle re-triggers the mediator despite the unchanged-visibility
        // early-return.
        notifyAndroidControlsVisibility(View.VISIBLE);
        notifyAndroidControlsVisibility(View.INVISIBLE);
        assertTrue(mDelegate.mLastVisible);
    }

    @Test
    public void testIsLightContentBackground() {
        assertTrue(
                BraveCollapsedUrlChipMediator.isLightContentBackground(
                        android.graphics.Color.WHITE));
        assertTrue(
                BraveCollapsedUrlChipMediator.isLightContentBackground(
                        android.graphics.Color.TRANSPARENT));
        assertTrue(
                BraveCollapsedUrlChipMediator.isLightContentBackground(0xF2FFFFFF)); // chip light
        assertFalse(
                BraveCollapsedUrlChipMediator.isLightContentBackground(
                        android.graphics.Color.BLACK));
        assertFalse(
                BraveCollapsedUrlChipMediator.isLightContentBackground(0xF21F2026)); // chip dark
        // Translucent black composes over white to ~50% luminance -> below the 0.5 threshold.
        assertFalse(
                BraveCollapsedUrlChipMediator.isLightContentBackground(
                        android.graphics.Color.argb(128, 0, 0, 0)));
        // 128/255 = 0.502 >= the upstream 0.5 threshold -> light, like the system pill.
        assertTrue(
                BraveCollapsedUrlChipMediator.isLightContentBackground(
                        android.graphics.Color.rgb(128, 128, 128)));
        assertFalse(
                BraveCollapsedUrlChipMediator.isLightContentBackground(
                        android.graphics.Color.rgb(120, 120, 120)));
    }

    @Test
    public void testNavBarBottomMarginAddsMinGap() {
        DisplayMetrics density2_625 = new DisplayMetrics();
        density2_625.density = 2.625f; // emulator-5556: 8dp gap = 21px
        assertEquals(21, BraveCollapsedUrlChipMediator.navBarBottomMarginPx(0, density2_625));
        // Inset passes through with the gap added: 63px inset + 21px gap = 84px margin.
        assertEquals(84, BraveCollapsedUrlChipMediator.navBarBottomMarginPx(63, density2_625));

        DisplayMetrics density1 = new DisplayMetrics();
        density1.density = 1f;
        // Zero inset must still keep the gap (nav bar can be transparent but present).
        assertEquals(8, BraveCollapsedUrlChipMediator.navBarBottomMarginPx(0, density1));
        assertEquals(63, BraveCollapsedUrlChipMediator.navBarBottomMarginPx(55, density1));

        // Rounding: 8 * 2.7 = 21.6 -> 22.
        DisplayMetrics density2_7 = new DisplayMetrics();
        density2_7.density = 2.7f;
        assertEquals(22, BraveCollapsedUrlChipMediator.navBarBottomMarginPx(0, density2_7));
    }

    private void notifyOffsetChanged() {
        observer().onControlsOffsetChanged(0, 0, false, 60, 0, false, true, false);
    }

    private static class DelegateFake implements BraveCollapsedUrlChipMediator.Delegate {
        private @Nullable String mLastText;
        private boolean mLastVisible;
        private float mLastAlpha;
        private boolean mLastPinned;
        private int mPinnedCallCount;

        @Override
        public void setChipText(@Nullable String text) {
            mLastText = text;
        }

        @Override
        public void setChipVisible(boolean visible) {
            mLastVisible = visible;
        }

        @Override
        public void setChipAlpha(float alpha) {
            mLastAlpha = alpha;
        }

        @Override
        public void setPinnedControlsVisible(boolean pinned) {
            mLastPinned = pinned;
            mPinnedCallCount++;
        }
    }
}
