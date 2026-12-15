/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.content.Context;
import android.os.Looper;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Robolectric;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.components.prefs.PrefService;

import java.util.ArrayList;
import java.util.List;

/** Unit tests for {@link NewTabTakeoverDisclosureTooltipController}. */
@RunWith(BaseRobolectricTestRunner.class)
public class NewTabTakeoverDisclosureTooltipControllerTest {
    private static final int REMAINING_DISPLAY_COUNT = 5;

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private PrefService mPrefService;
    @Mock private Tab mTab;

    private int mRemainingDisplayCount = REMAINING_DISPLAY_COUNT;
    private boolean mIsRewardsEnabled;

    private boolean mIsDisclosureLabelAnimating;
    private final List<Runnable> mPendingDisclosureLabelSettledCallbacks = new ArrayList<>();

    private final List<NewTabTakeoverDisclosureTooltip> mTooltips = new ArrayList<>();
    private NewTabTakeoverDisclosureTooltip.Delegate mTooltipDelegate;

    private FrameLayout mRootView;
    private TextView mDisclosureLabel;
    private NewTabTakeoverDisclosureTooltipController mController;

    @Before
    public void setUp() {
        when(mPrefService.getInteger(BravePref.NEW_TAB_TAKEOVER_INFOBAR_REMAINING_DISPLAY_COUNT))
                .thenAnswer(invocation -> mRemainingDisplayCount);
        doAnswer(
                        invocation -> {
                            mRemainingDisplayCount = invocation.getArgument(1);
                            return null;
                        })
                .when(mPrefService)
                .setInteger(
                        eq(BravePref.NEW_TAB_TAKEOVER_INFOBAR_REMAINING_DISPLAY_COUNT), anyInt());

        Activity activity = Robolectric.buildActivity(Activity.class).setup().get();
        mRootView = new FrameLayout(activity);
        mDisclosureLabel = new TextView(activity);
        mDisclosureLabel.setId(R.id.sponsored_label);
        mDisclosureLabel.setText(R.string.new_tab_takeover_disclosure_label);
        mRootView.addView(mDisclosureLabel, new FrameLayout.LayoutParams(100, 40));
        activity.setContentView(mRootView);
        runUiTasks();
    }

    private NewTabTakeoverDisclosureTooltipController createController() {
        return createController(/* shouldAutoDisplay= */ true);
    }

    private NewTabTakeoverDisclosureTooltipController createController(boolean shouldAutoDisplay) {
        return new NewTabTakeoverDisclosureTooltipController(
                mRootView,
                mPrefService,
                () -> mIsRewardsEnabled,
                mTab,
                this::createTooltip,
                this::runWhenDisclosureLabelSettles,
                shouldAutoDisplay);
    }

    private void runWhenDisclosureLabelSettles(Runnable onDisclosureLabelSettled) {
        if (mIsDisclosureLabelAnimating) {
            mPendingDisclosureLabelSettledCallbacks.add(onDisclosureLabelSettled);
            return;
        }
        mRootView.post(onDisclosureLabelSettled);
    }

    private void startAnimatingDisclosureLabel() {
        mIsDisclosureLabelAnimating = true;
    }

    private void settleDisclosureLabel() {
        mIsDisclosureLabelAnimating = false;
        List<Runnable> callbacks = new ArrayList<>(mPendingDisclosureLabelSettledCallbacks);
        mPendingDisclosureLabelSettledCallbacks.clear();
        for (Runnable callback : callbacks) {
            callback.run();
        }
        runUiTasks();
    }

    private NewTabTakeoverDisclosureTooltip createTooltip(
            Context context,
            View disclosureLabel,
            NewTabTakeoverDisclosureTooltip.Delegate delegate) {
        NewTabTakeoverDisclosureTooltip tooltip = mock(NewTabTakeoverDisclosureTooltip.class);
        mTooltipDelegate = delegate;
        mTooltips.add(tooltip);
        return tooltip;
    }

    private void runUiTasks() {
        shadowOf(Looper.getMainLooper()).runToEndOfTasks();
    }

    private void renderNewTabTakeover() {
        runUiTasks();
    }

    private void clipDisclosureLabelBottomAt(int y) {
        mDisclosureLabel.setTranslationY(mRootView.getHeight() - y);
    }

    private NewTabTakeoverDisclosureTooltip getLastTooltip() {
        return mTooltips.get(mTooltips.size() - 1);
    }

    private NewTabTakeoverDisclosureTooltip autoDisplay() {
        mController = createController();
        renderNewTabTakeover();
        return getLastTooltip();
    }

    @Test
    public void testAutoDisplayWhenDisplaysRemain() {
        NewTabTakeoverDisclosureTooltip tooltip = autoDisplay();

        assertEquals(1, mTooltips.size());
        verify(tooltip).showWithFadeIn();
    }

    @Test
    public void testDoNotAutoDisplayWhileDisclosureLabelIsAnimating() {
        startAnimatingDisclosureLabel();

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT, mRemainingDisplayCount);
    }

    @Test
    public void testAutoDisplayWhenDisclosureLabelSettles() {
        startAnimatingDisclosureLabel();
        mController = createController();
        renderNewTabTakeover();

        settleDisclosureLabel();

        assertEquals(1, mTooltips.size());
        verify(getLastTooltip()).showWithFadeIn();
    }

    @Test
    public void testKeepClickedTooltipWhenDisclosureLabelSettlesAfterLabelIsClicked() {
        startAnimatingDisclosureLabel();
        mController = createController();
        renderNewTabTakeover();
        mController.onDisclosureLabelClicked(mDisclosureLabel);
        NewTabTakeoverDisclosureTooltip clickedTooltip = getLastTooltip();

        settleDisclosureLabel();

        verify(clickedTooltip, never()).dismiss();
        assertEquals(1, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT - 1, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayWhenDismissedBeforeDisclosureLabelSettles() {
        startAnimatingDisclosureLabel();
        mController = createController();
        renderNewTabTakeover();

        mController.dismiss();
        settleDisclosureLabel();

        assertEquals(0, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayWhenCreatedWithoutAutoDisplay() {
        mController = createController(/* shouldAutoDisplay= */ false);

        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT, mRemainingDisplayCount);
    }

    @Test
    public void testOpenTooltipWhenLabelIsClickedAfterControllerIsCreatedWithoutAutoDisplay() {
        mController = createController(/* shouldAutoDisplay= */ false);

        mController.onDisclosureLabelClicked(mDisclosureLabel);

        assertEquals(1, mTooltips.size());
        verify(getLastTooltip()).show();
        verify(getLastTooltip(), never()).showWithFadeIn();
    }

    @Test
    public void testDoNotAutoDisplayWhenDisclosureLabelIsHiddenBeforeSettling() {
        startAnimatingDisclosureLabel();
        mController = createController();
        renderNewTabTakeover();

        mDisclosureLabel.setVisibility(View.GONE);
        settleDisclosureLabel();

        assertEquals(0, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayWhenNoDisplaysRemain() {
        mRemainingDisplayCount = 0;

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenRemainingDisplayCountIsNegative() {
        mRemainingDisplayCount = -1;

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenRewardsIsEnabled() {
        mIsRewardsEnabled = true;

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenDisclosureLabelIsHidden() {
        mDisclosureLabel.setVisibility(View.GONE);

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenDisclosureLabelIsOffScreen() {
        mDisclosureLabel.setTranslationY(mRootView.getHeight());

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testAutoDisplayWhenDisclosureLabelIsClippedBelowBaseline() {
        clipDisclosureLabelBottomAt(mDisclosureLabel.getBaseline());

        mController = createController();
        renderNewTabTakeover();

        assertEquals(1, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenDisclosureLabelIsClippedAboveBaseline() {
        clipDisclosureLabelBottomAt(mDisclosureLabel.getBaseline() - 1);

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenDisclosureLabelIsClippedAtTop() {
        mDisclosureLabel.setTranslationY(-1f);

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testAutoDisplayWhenDisclosureLabelHasFractionalPosition() {
        mDisclosureLabel.setTranslationY(0.6f);

        mController = createController();
        renderNewTabTakeover();

        assertEquals(1, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenDisclosureLabelIsTransparent() {
        mDisclosureLabel.setAlpha(0f);

        mController = createController();
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayWhenRewardsIsEnabledBeforeDisclosureLabelSettles() {
        startAnimatingDisclosureLabel();
        mController = createController();
        renderNewTabTakeover();

        mIsRewardsEnabled = true;
        settleDisclosureLabel();

        assertEquals(0, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayWhenNoDisplaysRemainBeforeDisclosureLabelSettles() {
        startAnimatingDisclosureLabel();
        mController = createController();
        renderNewTabTakeover();

        mRemainingDisplayCount = 0;
        settleDisclosureLabel();

        assertEquals(0, mTooltips.size());
        assertEquals(0, mRemainingDisplayCount);
    }

    @Test
    public void testDecrementRemainingDisplayCountWhenAutoDisplayed() {
        autoDisplay();

        assertEquals(REMAINING_DISPLAY_COUNT - 1, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayAgainWhenLayoutRunsAfterTooltipIsDismissed() {
        autoDisplay();
        mController.dismiss();

        renderNewTabTakeover();

        assertEquals(1, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT - 1, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayOnceRemainingDisplayCountIsExhausted() {
        mRemainingDisplayCount = 1;
        autoDisplay();
        mController.dismiss();

        mController = createController();
        renderNewTabTakeover();

        assertEquals(1, mTooltips.size());
        assertEquals(0, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotDecrementRemainingDisplayCountWhenLabelIsClickedAndRewardsIsEnabled() {
        mDisclosureLabel.setVisibility(View.GONE);
        mController = createController();
        mIsRewardsEnabled = true;

        mController.onDisclosureLabelClicked(mDisclosureLabel);

        assertEquals(1, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT, mRemainingDisplayCount);
    }

    @Test
    public void testSuppressAutoDisplayWhenLearnMoreIsClicked() {
        NewTabTakeoverDisclosureTooltip tooltip = autoDisplay();

        mTooltipDelegate.onLearnMoreClicked(tooltip);

        verify(tooltip).dismiss();
        assertEquals(0, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayAfterLearnMoreIsClicked() {
        mController = createController();
        mController.onDisclosureLabelClicked(mDisclosureLabel);
        mTooltipDelegate.onLearnMoreClicked(getLastTooltip());

        mController = createController();
        renderNewTabTakeover();

        assertEquals(1, mTooltips.size());
    }

    @Test
    public void testSuppressAutoDisplayWhenCloseIsClicked() {
        NewTabTakeoverDisclosureTooltip tooltip = autoDisplay();

        mTooltipDelegate.onCloseClicked(tooltip);

        verify(tooltip).dismiss();
        assertEquals(0, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotAutoDisplayAfterCloseIsClicked() {
        NewTabTakeoverDisclosureTooltip tooltip = autoDisplay();
        mTooltipDelegate.onCloseClicked(tooltip);

        mController = createController();
        renderNewTabTakeover();

        assertEquals(1, mTooltips.size());
    }

    @Test
    public void testOpenTooltipWhenLabelIsClickedAfterCloseIsClicked() {
        NewTabTakeoverDisclosureTooltip tooltip = autoDisplay();
        mTooltipDelegate.onCloseClicked(tooltip);

        mController.onDisclosureLabelClicked(mDisclosureLabel);

        assertEquals(2, mTooltips.size());
        verify(getLastTooltip()).show();
    }

    @Test
    public void testDismissShownTooltipWhenControllerIsDismissed() {
        NewTabTakeoverDisclosureTooltip tooltip = autoDisplay();

        mController.dismiss();

        verify(tooltip).dismiss();
    }

    @Test
    public void testDoNotDismissTooltipWhenPreviousPopupWindowTooltipIsDismissed() {
        mController = createController();
        mController.onDisclosureLabelClicked(mDisclosureLabel);
        NewTabTakeoverDisclosureTooltip previousTooltip = getLastTooltip();
        mController.dismiss();
        mController.onDisclosureLabelClicked(mDisclosureLabel);
        NewTabTakeoverDisclosureTooltip tooltip = getLastTooltip();

        mTooltipDelegate.onPopupWindowTooltipDismissed(previousTooltip);
        mController.onDisclosureLabelClicked(mDisclosureLabel);

        verify(tooltip, never()).dismiss();
        assertEquals(2, mTooltips.size());
    }

    @Test
    public void testDoNotAutoDisplayAfterControllerIsDismissed() {
        mDisclosureLabel.setVisibility(View.GONE);
        mController = createController();

        mController.dismiss();
        mDisclosureLabel.setVisibility(View.VISIBLE);
        renderNewTabTakeover();

        assertEquals(0, mTooltips.size());
    }

    @Test
    public void testDoNotDecrementRemainingDisplayCountWhenLabelIsClickedAfterAutoDisplay() {
        autoDisplay();
        mController.dismiss();

        mController.onDisclosureLabelClicked(mDisclosureLabel);

        verify(getLastTooltip()).show();
        assertEquals(2, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT - 1, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotDecrementRemainingDisplayCountWhenLabelIsClickedAndNoDisplaysRemain() {
        mRemainingDisplayCount = 0;
        mController = createController();

        mController.onDisclosureLabelClicked(mDisclosureLabel);

        verify(getLastTooltip()).show();
        assertEquals(0, mRemainingDisplayCount);
    }

    @Test
    public void testKeepClickedTooltipWhenDisclosureLabelIsShownAfterLabelIsClicked() {
        mDisclosureLabel.setVisibility(View.GONE);
        mController = createController();
        mController.onDisclosureLabelClicked(mDisclosureLabel);
        NewTabTakeoverDisclosureTooltip clickedTooltip = getLastTooltip();

        mDisclosureLabel.setVisibility(View.VISIBLE);
        renderNewTabTakeover();

        verify(clickedTooltip, never()).dismiss();
        assertEquals(1, mTooltips.size());
        assertEquals(REMAINING_DISPLAY_COUNT - 1, mRemainingDisplayCount);
    }

    @Test
    public void testDoNotOpenAnotherTooltipWhenLabelIsClickedWhileOneIsShown() {
        mController = createController();
        mController.onDisclosureLabelClicked(mDisclosureLabel);

        mController.onDisclosureLabelClicked(mDisclosureLabel);

        assertEquals(1, mTooltips.size());
    }

    @Test
    public void testOpenNewTooltipWhenLabelIsClickedAfterPopupWindowTooltipIsDismissed() {
        mController = createController();
        mController.onDisclosureLabelClicked(mDisclosureLabel);
        mTooltipDelegate.onPopupWindowTooltipDismissed(getLastTooltip());

        mController.onDisclosureLabelClicked(mDisclosureLabel);

        assertEquals(2, mTooltips.size());
    }
}
