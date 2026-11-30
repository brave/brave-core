/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import static org.chromium.build.NullUtil.assumeNonNull;
import static org.chromium.chrome.browser.day_zero.DayZeroHelper.DAY_ZERO_VARIANT_X;
import static org.chromium.chrome.browser.day_zero.DayZeroHelper.DAY_ZERO_VARIANT_Y;
import static org.chromium.chrome.browser.day_zero.DayZeroHelper.DAY_ZERO_VARIANT_Z;
import static org.chromium.chrome.browser.set_default_browser.BraveSetDefaultBrowserUtils.isBraveSetAsDefaultBrowser;
import static org.chromium.chrome.browser.set_default_browser.BraveSetDefaultBrowserUtils.setDefaultBrowser;

import android.animation.Animator;
import android.animation.AnimatorInflater;
import android.app.Activity;
import android.content.Intent;
import android.graphics.drawable.Animatable2;
import android.graphics.drawable.AnimatedVectorDrawable;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.text.SpannableString;
import android.view.View;
import android.view.ViewTreeObserver;
import android.view.animation.OvershootInterpolator;
import android.widget.FrameLayout;
import android.widget.ImageView;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.constraintlayout.widget.ConstraintLayout;
import androidx.constraintlayout.widget.Guideline;
import androidx.recyclerview.widget.RecyclerView;
import androidx.viewpager2.widget.ViewPager2;

import com.android.installreferrer.api.InstallReferrerClient;
import com.android.installreferrer.api.InstallReferrerClient.InstallReferrerResponse;
import com.android.installreferrer.api.InstallReferrerStateListener;
import com.android.installreferrer.api.ReferrerDetails;

import org.chromium.base.ActivityState;
import org.chromium.base.ApplicationStatus;
import org.chromium.base.ApplicationStatus.ActivityStateListener;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.Log;
import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveConfig;
import org.chromium.chrome.browser.BraveConstants;
import org.chromium.chrome.browser.BraveLocalState;
import org.chromium.chrome.browser.brave_origin.BraveOriginDeepLinkHandler;
import org.chromium.chrome.browser.customtabs.CustomTabActivity;
import org.chromium.chrome.browser.day_zero.DayZeroHelper;
import org.chromium.chrome.browser.metrics.ChangeMetricsReportingStateCalledFrom;
import org.chromium.chrome.browser.metrics.UmaSessionStats;
import org.chromium.chrome.browser.onboarding.OnboardingPrefManager;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.privacy.settings.PrivacyPreferencesManagerImpl;
import org.chromium.chrome.browser.util.PackageUtils;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.components.web_discovery.WebDiscoveryPrefs;
import org.chromium.ui.text.ChromeClickableSpan;
import org.chromium.ui.text.SpanApplier;
import org.chromium.ui.text.SpanApplier.SpanInfo;

/**
 * Activity that runs the Brave first run onboarding.
 *
 * <p>It plays the splash animation, asks the system to make Brave the default browser, and then
 * shows the onboarding steps from {@link OnboardingStepAdapter}:
 *
 * <ul>
 *   <li>Help Brave Search, skipped when Web Discovery isn't available
 *   <li>Block interruptions
 *   <li>Customize Brave, only for Day Zero variants Y and Z
 *   <li>Make Brave better (P3A and crash reporting), skipped when both are managed by policy
 * </ul>
 *
 * <p>Dismissing the last step accepts the EULA, marks first run as complete, and launches the
 * pending intent.
 */
@NullMarked
public class WelcomeOnboardingActivity extends FirstRunActivityBase
        implements OnboardingStepAdapter.OnboardingNavigationListener {
    private static final String WDP_LINK =
            "https://www.brave.com/browser/privacy/#web-discovery-project";

    private static final String TAG = "WelcomeOnboarding";

    private static final String KEY_SPLASH_ANIMATION_FINISHED =
            "WelcomeOnboardingActivity.SplashAnimationFinished";
    private static final String KEY_PAGE_INDEX = "WelcomeOnboardingActivity.PageIndex";
    private static final String KEY_CRASH_REPORTING_CHECKED =
            "WelcomeOnboardingActivity.CrashReportingChecked";
    private static final String KEY_P3A_CHECKED = "WelcomeOnboardingActivity.P3aChecked";

    private static final float REDUCED_TENSION_OVERSHOOT_INTERPOLATOR = 1f;
    private static final float BRAVE_SPLASH_SCALE_ANIMATION = 0.4f;
    // Bottom 16.8% of the drawable is transparent.
    private static final float BRAVE_SPLASH_BOTTOM_TRANSPARENT_RATIO = 0.168f;
    private static final int BRAVE_SPLASH_ANIMATION_DURATION_MS = 600;

    private boolean mSplashAnimationFinished;
    private int mRestoredPageIndex;

    private ImageView mBraveSplash;
    @Nullable private FrameLayout mBraveSplashContainer;

    private Guideline mSplashGuideline;
    private ViewPager2 mOnboardingPager;

    private PageBounceAnimator mPageBounceAnimator;

    // Blocks a second launch from a quick double tap on Customize.
    private boolean mAppearanceCustomizerOpen;

    private final ActivityResultLauncher<Intent> mAppearanceCustomizerLauncher =
            registerForActivityResult(
                    new ActivityResultContracts.StartActivityForResult(),
                    result -> {
                        mAppearanceCustomizerOpen = false;
                        if (result.getResultCode() == RESULT_OK) {
                            showStepAfterAppearanceCustomizer();
                        }
                    });

    private SpannableString mWdpLearnMore;

    private boolean mIsP3aManaged;
    private boolean mIsCrashReportingManaged;
    private boolean mHasRestoredState;
    private boolean mCrashReportingChecked;
    private boolean mP3aChecked;

    private void checkReferral() {
        InstallReferrerClient referrerClient = InstallReferrerClient.newBuilder(this).build();
        referrerClient.startConnection(
                new InstallReferrerStateListener() {
                    @Override
                    public void onInstallReferrerSetupFinished(int responseCode) {
                        switch (responseCode) {
                            case InstallReferrerResponse.OK:
                                try {
                                    ReferrerDetails response = referrerClient.getInstallReferrer();
                                    String referrerUrl = response.getInstallReferrer();
                                    if (referrerUrl == null) return;

                                    if (referrerUrl.equals(
                                            BraveConstants.DEEPLINK_ANDROID_PLAYLIST)) {
                                        ChromeSharedPreferences.getInstance()
                                                .writeBoolean(
                                                        BravePreferenceKeys
                                                                .BRAVE_DEFERRED_DEEPLINK_PLAYLIST,
                                                        true);
                                    } else if (referrerUrl.equals(
                                            BraveConstants.DEEPLINK_ANDROID_VPN)) {
                                        ChromeSharedPreferences.getInstance()
                                                .writeBoolean(
                                                        BravePreferenceKeys
                                                                .BRAVE_DEFERRED_DEEPLINK_VPN,
                                                        true);
                                    } else if (referrerUrl.equals(
                                            BraveOriginDeepLinkHandler.PATH_TOKEN)) {
                                        ChromeSharedPreferences.getInstance()
                                                .writeBoolean(
                                                        BravePreferenceKeys
                                                                .BRAVE_DEFERRED_DEEPLINK_ORIGIN_PROMO, // presubmit: ignore-long-line
                                                        true);
                                    }
                                } catch (Exception e) {
                                    // Play Store may return a null bundle alongside an OK
                                    // response code, which makes ReferrerDetails throw.
                                    Log.e(TAG, "Could not get referral", e);
                                }
                                // Connection established.
                                break;
                            case InstallReferrerResponse.FEATURE_NOT_SUPPORTED:
                                // API not available on the current Play Store app.
                                Log.e(TAG, "InstallReferrerResponse.FEATURE_NOT_SUPPORTED");
                                break;
                            case InstallReferrerResponse.SERVICE_UNAVAILABLE:
                                // Connection couldn't be established.
                                Log.e(TAG, "InstallReferrerResponse.SERVICE_UNAVAILABLE");
                                break;
                        }
                    }

                    @Override
                    public void onInstallReferrerServiceDisconnected() {}
                });
    }

    private void enableWebDiscoverPreference() {
        UserPrefs.get(assumeNonNull(getProfileProviderSupplier().get()).getOriginalProfile())
                .setBoolean(BravePref.WEB_DISCOVERY_ENABLED, true);
    }

    private void finalStep() {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(OnboardingPrefManager.SHOULD_SHOW_SEARCH_WIDGET_PROMO, true);
        CustomizeBraveMenu.initDefaultInvisibleItems(getResources());
        OnboardingPrefManager.getInstance().setP3aOnboardingShown(true);

        FirstRunStatus.setFirstRunFlowComplete(true);

        FirstRunUtils.setEulaAccepted();

        launchPendingIntentAndFinish();
    }

    /**
     * Sends the post-FRE intent first and delays finishing this activity until either another
     * activity is resumed or this activity is already stopped/destroyed.
     *
     * <p>This avoids handoff races where finishing too early can cause a brief re-show/flash of the
     * onboarding activity during task/window transitions (for example around fold/unfold state
     * changes).
     *
     * <p>This mirrors the upstream robust pattern used in FirstRunActivity and is specifically
     * meant to avoid transition glitches (for example on foldable state changes).
     */
    private void launchPendingIntentAndFinish() {
        if (!sendFirstRunCompleteIntent()) {
            finish();
        } else {
            ApplicationStatus.registerStateListenerForAllActivities(
                    new ActivityStateListener() {
                        @Override
                        public void onActivityStateChange(Activity activity, int newState) {
                            boolean shouldFinish;
                            if (activity == WelcomeOnboardingActivity.this) {
                                shouldFinish =
                                        (newState == ActivityState.STOPPED
                                                || newState == ActivityState.DESTROYED);
                            } else {
                                shouldFinish = newState == ActivityState.RESUMED;
                            }
                            if (shouldFinish) {
                                finish();
                                ApplicationStatus.unregisterActivityStateListener(this);
                            }
                        }
                    });
        }
    }

    private boolean isWDPSettingAvailable() {
        if (!BraveConfig.WEB_DISCOVERY_ENABLED) {
            return false;
        }
        return !UserPrefs.get(
                        assumeNonNull(getProfileProviderSupplier().get()).getOriginalProfile())
                .isManagedPreference(WebDiscoveryPrefs.WEB_DISCOVERY_ENABLED);
    }

    private void setMetricsReportingConsent(final boolean enabled, final boolean markAsShown) {
        try {
            // Updates reporting consent for first run.
            UmaSessionStats.changeMetricsReportingState(
                    enabled, ChangeMetricsReportingStateCalledFrom.UI_FIRST_RUN);
        } catch (Exception e) {
            Log.e(TAG, "CrashReportingOnboarding", e);
        }
        if (markAsShown) {
            // Marks crash reporting message as shown.
            OnboardingPrefManager.getInstance().setP3aCrashReportingMessageShown(true);
        }
    }

    private void setP3aConsent(final boolean consent) {
        try {
            BraveLocalState.get().setBoolean(BravePref.P3A_ENABLED, consent);
            BraveLocalState.get().setBoolean(BravePref.P3A_NOTICE_ACKNOWLEDGED, true);
            BraveLocalState.commitPendingWrite();
        } catch (Exception e) {
            Log.e(TAG, "P3aOnboarding", e);
        }
    }

    @Override
    public void triggerLayoutInflation() {
        super.triggerLayoutInflation();
        setContentView(R.layout.activity_welcome_onboarding);

        mSplashGuideline = findViewById(R.id.splash_anchor);
        mOnboardingPager = findViewById(R.id.onboarding_steps_pager);

        final ChromeClickableSpan wdpLearnMoreClickableSpan =
                new ChromeClickableSpan(
                        getColor(R.color.brave_blue_tint_color),
                        (textView) -> CustomTabActivity.showInfoPage(this, WDP_LINK));
        final String wdpText = getResources().getString(R.string.wdp_text);

        mWdpLearnMore =
                SpanApplier.applySpans(
                        wdpText,
                        new SpanInfo("<learn_more>", "</learn_more>", wdpLearnMoreClickableSpan));

        mOnboardingPager.setUserInputEnabled(false);
        mPageBounceAnimator = new PageBounceAnimator(mOnboardingPager);

        mBraveSplash = findViewById(R.id.brave_splash);
        // Only the wide layout (tablets in any orientation and phones in landscape) declares the
        // splash container, and it is what tells the two splash treatments apart.
        mBraveSplashContainer = findViewById(R.id.brave_splash_container);

        checkReferral();
        if (PackageUtils.isFirstInstall(this)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(
                            BravePreferenceKeys.BRAVE_TAB_GROUPS_ENABLED_DEFAULT_VALUE, false);
        }
        onInitialLayoutInflationComplete();
    }

    @Override
    public void finishNativeInitialization() {
        super.finishNativeInitialization();

        final String dayZeroVariant = getDayZeroVariant();

        mIsP3aManaged = BraveLocalState.get().isManagedPreference(BravePref.P3A_ENABLED);
        mIsCrashReportingManaged =
                !PrivacyPreferencesManagerImpl.getInstance()
                        .isUsageAndCrashReportingPermittedByPolicy();

        // If both settings are managed by policy, skip this page entirely.
        final boolean skipMakeBraveBetter = mIsP3aManaged && mIsCrashReportingManaged;
        final OnboardingStepAdapter stepAdapter =
                new OnboardingStepAdapter(
                        mWdpLearnMore,
                        dayZeroVariant,
                        skipMakeBraveBetter,
                        mPageBounceAnimator,
                        this);
        mOnboardingPager.setAdapter(stepAdapter);

        if (!mIsCrashReportingManaged) {
            if (!mHasRestoredState) {
                mCrashReportingChecked = getCrashReportingPreference();
            }
            stepAdapter.setCrashReportingChecked(mCrashReportingChecked);
        } else {
            stepAdapter.setCrashReportingManaged(true);
        }

        if (!mIsP3aManaged) {
            if (!mHasRestoredState) {
                mP3aChecked = getP3aPreference();
            }
            stepAdapter.setP3aChecked(mP3aChecked);
        } else {
            stepAdapter.setP3aManaged(true);
        }
        if (mSplashAnimationFinished) {
            if (mBraveSplashContainer != null) {
                mBraveSplashContainer.setVisibility(View.GONE);
            } else {
                // The logo stays on screen in this layout, so put it straight into its
                // post-animation state instead of replaying the animation.
                restoreBraveSplashEndState();
            }
            // The appearance customizer can move the restored page past the last step.
            if (mRestoredPageIndex >= stepAdapter.getItemCount()) {
                finalStep();
                return;
            }
            mOnboardingPager.setCurrentItem(mRestoredPageIndex, false);
            mOnboardingPager.setVisibility(View.VISIBLE);
        } else {
            playAnimatedVectorDrawable();
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        outState.putBoolean(KEY_SPLASH_ANIMATION_FINISHED, mSplashAnimationFinished);
        // If the activity is recreated before finishNativeInitialization() sets the adapter, keep
        // the restored page instead of the empty pager's position.
        final int pageIndex =
                mOnboardingPager.getAdapter() != null
                        ? mOnboardingPager.getCurrentItem()
                        : mRestoredPageIndex;
        outState.putInt(KEY_PAGE_INDEX, pageIndex);
        outState.putBoolean(KEY_CRASH_REPORTING_CHECKED, mCrashReportingChecked);
        outState.putBoolean(KEY_P3A_CHECKED, mP3aChecked);
    }

    @Override
    protected void onRestoreInstanceState(Bundle state) {
        super.onRestoreInstanceState(state);
        mSplashAnimationFinished = state.getBoolean(KEY_SPLASH_ANIMATION_FINISHED, false);
        mRestoredPageIndex = state.getInt(KEY_PAGE_INDEX, 0);
        mCrashReportingChecked = state.getBoolean(KEY_CRASH_REPORTING_CHECKED);
        mP3aChecked = state.getBoolean(KEY_P3A_CHECKED);
        mHasRestoredState = true;
    }

    /**
     * Returns the active Day Zero experiment variant, or {@link
     * DayZeroHelper#DAY_ZERO_DEFAULT_VARIANT} when the stored one is unset or unknown to this
     * build.
     */
    private String getDayZeroVariant() {
        final String variant = DayZeroHelper.getDayZeroVariant();
        // Filter out day zero variants different from X, Y, and Z.
        if (DAY_ZERO_VARIANT_X.equals(variant)
                || DAY_ZERO_VARIANT_Y.equals(variant)
                || DAY_ZERO_VARIANT_Z.equals(variant)) {
            return variant;
        }
        return DayZeroHelper.DAY_ZERO_DEFAULT_VARIANT;
    }

    private void playAnimatedVectorDrawable() {
        final AnimatedVectorDrawable vectorDrawable =
                (AnimatedVectorDrawable) mBraveSplash.getDrawable();
        vectorDrawable.registerAnimationCallback(
                new Animatable2.AnimationCallback() {

                    @Override
                    public void onAnimationStart(Drawable drawable) {
                        super.onAnimationStart(drawable);
                        mBraveSplash.setAlpha(1f);
                    }

                    @Override
                    public void onAnimationEnd(Drawable drawable) {
                        if (isActivityFinishingOrDestroyed()) {
                            return;
                        }
                        if (mBraveSplashContainer != null) {
                            fadeBraveSplashContainer();
                        } else {
                            animateBraveSplash(vectorDrawable);
                        }
                    }
                });
        vectorDrawable.start();
    }

    private boolean getCrashReportingPreference() {
        if (PackageUtils.isFirstInstall(this)
                && !OnboardingPrefManager.getInstance().isP3aCrashReportingMessageShown()) {
            setMetricsReportingConsent(true, true);
            return true;
        }

        boolean isCrashReporting = false;
        try {
            isCrashReporting =
                    PrivacyPreferencesManagerImpl.getInstance()
                            .isUsageAndCrashReportingPermittedByUser();
        } catch (Exception e) {
            Log.e(TAG, "CrashReportingOnboarding", e);
        }
        return isCrashReporting;
    }

    private boolean getP3aPreference() {
        boolean isP3aEnabled = true;
        try {
            isP3aEnabled = BraveLocalState.get().getBoolean(BravePref.P3A_ENABLED);
        } catch (Exception e) {
            Log.e(TAG, "P3aOnboarding", e);
        }
        return isP3aEnabled;
    }

    private void showPagerAfterSplash() {
        mOnboardingPager.setCurrentItem(isWDPSettingAvailable() ? 0 : 1, false);
        mOnboardingPager.setVisibility(View.VISIBLE);
        mSplashAnimationFinished = true;
        maybeRequestDefaultBrowser();
    }

    private void fadeBraveSplashContainer() {
        Animator animator =
                AnimatorInflater.loadAnimator(
                        WelcomeOnboardingActivity.this, R.animator.ic_brave_splash_fade_out);
        animator.setTarget(mBraveSplashContainer);
        animator.addListener(
                new Animator.AnimatorListener() {
                    @Override
                    public void onAnimationCancel(@NonNull Animator animation) {
                        /* No-op. */
                    }

                    @Override
                    public void onAnimationEnd(@NonNull Animator animation) {
                        assumeNonNull(mBraveSplashContainer).setVisibility(View.GONE);
                        showPagerAfterSplash();
                    }

                    @Override
                    public void onAnimationRepeat(@NonNull Animator animation) {
                        /* No-op. */
                    }

                    @Override
                    public void onAnimationStart(@NonNull Animator animation) {
                        /* No-op. */
                    }
                });
        animator.start();
    }

    /** Moves the pager anchor right below the visible bottom of the shrunken logo. */
    private void updateSplashGuideline() {
        final View parent = (View) mBraveSplash.getParent();
        final int splashHeight = mBraveSplash.getHeight();
        // Splash visual bottom in parent coordinates (center pivot scaling).
        final float splashBottomPx =
                mBraveSplash.getBottom()
                        + mBraveSplash.getTranslationY()
                        - splashHeight * (1f - mBraveSplash.getScaleY()) / 2f;
        // Discard the transparent band the drawable paints below the logo, so the guideline
        // lands on the visible logo bottom.
        final float logoBottomPx =
                splashBottomPx
                        - splashHeight
                                * mBraveSplash.getScaleY()
                                * BRAVE_SPLASH_BOTTOM_TRANSPARENT_RATIO;

        ConstraintLayout.LayoutParams guidelineLayoutParams =
                (ConstraintLayout.LayoutParams) mSplashGuideline.getLayoutParams();
        // guideBegin is relative to the padded content box, while logoBottomPx already
        // includes the parent top padding.
        guidelineLayoutParams.guideBegin = Math.round(logoBottomPx) - parent.getPaddingTop();
        mSplashGuideline.setLayoutParams(guidelineLayoutParams);
    }

    /**
     * Applies the state {@link #animateBraveSplash} ends on, without animating. Used after a
     * configuration change, where the splash must not play again but the logo has to stay put.
     */
    private void restoreBraveSplashEndState() {
        mBraveSplash
                .getViewTreeObserver()
                .addOnPreDrawListener(
                        new ViewTreeObserver.OnPreDrawListener() {
                            @Override
                            public boolean onPreDraw() {
                                mBraveSplash.getViewTreeObserver().removeOnPreDrawListener(this);

                                final View parent = (View) mBraveSplash.getParent();
                                final int splashHeight = mBraveSplash.getHeight();
                                // Compensate because shrinking around center moves the top edge
                                // down.
                                final float compensation =
                                        (splashHeight * (1f - BRAVE_SPLASH_SCALE_ANIMATION)) / 2f;

                                mBraveSplash.setTranslationY(
                                        parent.getPaddingTop()
                                                - mBraveSplash.getTop()
                                                - compensation);
                                mBraveSplash.setScaleX(BRAVE_SPLASH_SCALE_ANIMATION);
                                mBraveSplash.setScaleY(BRAVE_SPLASH_SCALE_ANIMATION);
                                mBraveSplash.setAlpha(1f);
                                updateSplashGuideline();
                                return false;
                            }
                        });
    }

    private void animateBraveSplash(final AnimatedVectorDrawable vectorDrawable) {
        vectorDrawable.clearAnimationCallbacks();

        final View parent = (View) mBraveSplash.getParent();
        final float deltaY = parent.getPaddingTop() - mBraveSplash.getY();
        final int splashHeight = mBraveSplash.getHeight();
        // Compensate because shrinking around center moves the top edge down.
        final float compensation = (splashHeight * (1f - BRAVE_SPLASH_SCALE_ANIMATION)) / 2f;

        mBraveSplash
                .animate()
                .translationY(deltaY - compensation)
                .scaleX(BRAVE_SPLASH_SCALE_ANIMATION)
                .scaleY(BRAVE_SPLASH_SCALE_ANIMATION)
                .setDuration(BRAVE_SPLASH_ANIMATION_DURATION_MS)
                .setInterpolator(new OvershootInterpolator(REDUCED_TENSION_OVERSHOOT_INTERPOLATOR))
                .setListener(
                        new Animator.AnimatorListener() {
                            @Override
                            public void onAnimationCancel(@NonNull Animator animation) {
                                /* No-op. */
                            }

                            @Override
                            public void onAnimationEnd(@NonNull Animator animation) {
                                updateSplashGuideline();
                                showPagerAfterSplash();
                            }

                            @Override
                            public void onAnimationRepeat(@NonNull Animator animation) {
                                /* No-op. */
                            }

                            @Override
                            public void onAnimationStart(@NonNull Animator animation) {
                                /* No-op. */
                            }
                        })
                .start();
    }

    private void maybeRequestDefaultBrowser() {
        if (isActivityFinishingOrDestroyed()) {
            return;
        }
        if (!isBraveSetAsDefaultBrowser(this)) {
            setDefaultBrowser(this);
        }
    }

    @Override
    public @BackPressResult int handleBackPress() {
        return BackPressResult.SUCCESS;
    }

    @Override
    public void onDismiss() {
        finalStep();
    }

    @Override
    public void onOpenAppearanceCustomizer() {
        if (mAppearanceCustomizerOpen) {
            return;
        }
        mAppearanceCustomizerOpen = true;
        mAppearanceCustomizerLauncher.launch(
                new Intent(this, BraveAppearanceCustomizerActivity.class));
    }

    /** Moves past the customize step without animating, as it is hidden behind the customizer. */
    private void showStepAfterAppearanceCustomizer() {
        final RecyclerView.Adapter<?> adapter = mOnboardingPager.getAdapter();
        if (adapter == null) {
            // Recreated while the customizer was open and finishNativeInitialization() has not set
            // the adapter yet, so move the page it is going to restore instead.
            mRestoredPageIndex++;
            return;
        }
        final int nextPosition = mOnboardingPager.getCurrentItem() + 1;
        if (nextPosition < adapter.getItemCount()) {
            mOnboardingPager.setCurrentItem(nextPosition, false);
        } else {
            finalStep();
        }
    }

    @Override
    public void onWebDiscoverPreferenceEnabled() {
        enableWebDiscoverPreference();
    }

    @Override
    public void onCrashReportingPreferenceChanged(final boolean enabled) {
        mCrashReportingChecked = enabled;
        setMetricsReportingConsent(enabled, false);
    }

    @Override
    public void onP3aPreferenceChanged(final boolean enabled) {
        mP3aChecked = enabled;
        setP3aConsent(enabled);
    }
}
